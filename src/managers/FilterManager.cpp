/*
    This file is part of Photoflare.

    Photoflare is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Photoflare is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Photoflare.  If not, see <https://www.gnu.org/licenses/>.
*/

/*
  Filter manager class.

  Some of the filters are implemented by ImageMagick through the Magick++ API.
  Others use Qt QGraphics methods.
*/

//#include <QDebug>

#include <QApplication>
#include <Magick++.h>
#include <QBuffer>
#include <QPainter>
#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QColorSpace>
#include <QHash>
#include <QVector>
#include <climits>

#include <array>
#include <cmath>

//#include <QElapsedTimer>

#include "FilterManager.h"

namespace {

// Canonical canvas format for filter results. PaintWidget::setImage() stores
// the image as-is, and its painting/eraser logic distinguishes opaque
// (Format_RGB32) from alpha images, so a filter must not hand back whatever
// format the PNG round-trip through GraphicsMagick happened to produce
// (bilevel/grayscale results can come back as Mono/Grayscale8, with no
// alpha channel at all). Fully opaque results become RGB32;
// results with any non-opaque pixel become ARGB32_Premultiplied, matching
// the format the canvas itself uses for alpha images.
QImage canonicalFormat(const QImage &image)
{
    if (image.isNull() || image.format() == QImage::Format_RGB32)
        return image;

    QImage result = image;
    if (result.format() != QImage::Format_ARGB32 &&
        result.format() != QImage::Format_ARGB32_Premultiplied)
        result = result.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    bool hasNonOpaque = false;
    for (int y = 0; y < result.height() && !hasNonOpaque; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(result.constScanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            if (qAlpha(line[x]) < 255) {
                hasNonOpaque = true;
                break;
            }
        }
    }

    if (!hasNonOpaque)
        return result.convertToFormat(QImage::Format_RGB32);
    if (result.format() == QImage::Format_ARGB32_Premultiplied)
        return result;
    return result.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// True if any pixel is not fully opaque. The image must already be in a
// 32-bit ARGB layout (Format_ARGB32 or Format_ARGB32_Premultiplied).
bool hasNonOpaqueAlpha(const QImage &argb32)
{
    for (int y = 0; y < argb32.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(argb32.constScanLine(y));
        for (int x = 0; x < argb32.width(); ++x) {
            if (qAlpha(line[x]) < 255)
                return true;
        }
    }
    return false;
}

// Re-apply the original alpha channel to a same-size filtered image.
//
// For colour/point filters (blackwhite, grayscale, brightness, ...) the
// alpha channel is semantically unchanged by the filter, but the
// GraphicsMagick round-trip may drop it: type conversions such as
// BilevelType or a saturation-0 modulate can make the PNG encoder write a
// bilevel/grayscale image with no alpha at all, turning transparent pixels
// opaque black/white. Restoring the alpha is a no-op when GraphicsMagick
// preserved it, and corrective when it did not. Do NOT use this for filters
// that legitimately move or reshape alpha (swirl, wave, blur, drop shadow,
// frames, trim, ...).
QImage restoreAlpha(const QImage &original, const QImage &filtered)
{
    if (filtered.isNull())
        return original;
    if (original.isNull() || original.size() != filtered.size())
        return canonicalFormat(filtered);

    QImage result = filtered.convertToFormat(QImage::Format_ARGB32);
    const QImage orig = original.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < result.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        const QRgb *origLine = reinterpret_cast<const QRgb *>(orig.constScanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            line[x] = qRgba(qRed(line[x]), qGreen(line[x]), qBlue(line[x]),
                            qAlpha(origLine[x]));
        }
    }
    return canonicalFormat(result);
}

// Per-channel value maps for the alpha-aware equalize/normalize below.
using ChannelMaps = std::array<std::array<quint8, 256>, 3>;
using Histograms = std::array<std::array<qint64, 256>, 3>;

// Histograms weighted by alpha: fully transparent pixels contribute
// nothing (their RGB is meaningless -- in premultiplied form it is always
// black, which otherwise drags every statistic towards black), and
// semi-transparent pixels contribute in proportion to their coverage.
Histograms alphaWeightedHistograms(const QImage &argb32)
{
    Histograms hist{};
    for (int y = 0; y < argb32.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(argb32.constScanLine(y));
        for (int x = 0; x < argb32.width(); ++x) {
            const int weight = qAlpha(line[x]);
            if (weight == 0)
                continue;
            hist[0][qRed(line[x])] += weight;
            hist[1][qGreen(line[x])] += weight;
            hist[2][qBlue(line[x])] += weight;
        }
    }
    return hist;
}

ChannelMaps equalizeMaps(const Histograms &hist)
{
    ChannelMaps maps{};
    for (int c = 0; c < 3; ++c) {
        qint64 cdf[256];
        qint64 running = 0;
        qint64 cdfMin = 0;
        for (int v = 0; v < 256; ++v) {
            running += hist[c][v];
            cdf[v] = running;
            if (cdfMin == 0 && hist[c][v] > 0)
                cdfMin = running;
        }
        const qint64 total = running;
        for (int v = 0; v < 256; ++v) {
            if (total <= cdfMin) {
                maps[c][v] = static_cast<quint8>(v); // single value: identity
            } else {
                const double scaled = 255.0 * double(cdf[v] - cdfMin) / double(total - cdfMin);
                maps[c][v] = static_cast<quint8>(qBound(0, qRound(scaled), 255));
            }
        }
    }
    return maps;
}

ChannelMaps normalizeMaps(const Histograms &hist)
{
    ChannelMaps maps{};
    for (int c = 0; c < 3; ++c) {
        qint64 total = 0;
        for (int v = 0; v < 256; ++v)
            total += hist[c][v];

        // Clip the extreme 0.1% at each end so a handful of outlier pixels
        // do not decide the stretch.
        int low = 0;
        int high = 255;
        if (total > 0) {
            qint64 running = 0;
            for (int v = 0; v < 256; ++v) {
                running += hist[c][v];
                if (running > total / 1000) { low = v; break; }
            }
            running = 0;
            for (int v = 0; v < 256; ++v) {
                running += hist[c][v];
                if (running >= total - total / 1000) { high = v; break; }
            }
        }

        for (int v = 0; v < 256; ++v) {
            if (high <= low) {
                maps[c][v] = static_cast<quint8>(v); // flat channel: identity
            } else {
                const double scaled = double(v - low) * 255.0 / double(high - low);
                maps[c][v] = static_cast<quint8>(qBound(0, qRound(scaled), 255));
            }
        }
    }
    return maps;
}

// Apply per-channel maps to the RGB of non-transparent pixels; alpha and
// the (invisible) RGB of fully transparent pixels are left untouched.
QImage applyChannelMaps(const QImage &argb32, const ChannelMaps &maps)
{
    QImage result = argb32;
    for (int y = 0; y < result.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            if (qAlpha(line[x]) == 0)
                continue;
            line[x] = qRgba(maps[0][qRed(line[x])],
                            maps[1][qGreen(line[x])],
                            maps[2][qBlue(line[x])],
                            qAlpha(line[x]));
        }
    }
    return result;
}

} // namespace

class FilterManagerPrivate
{
public:
    Magick::Image* fromQtImage(const QImage &image) const
    {
        // TODO: May need to convert images pixel by pixel.
        // Also need to take into account whether the image has an alpha channel or not.
        QByteArray byteArray;
        QBuffer buffer(&byteArray);
        buffer.open(QIODevice::WriteOnly);

        // Strip the Qt color space profile before saving to PNG. Qt 6 embeds an
        // sRGB ICC chunk which causes GraphicsMagick to read the image as
        // sRGBColorspace. Multi-step filters like charcoal then attempt an
        // internal colorspace conversion that fails with the prebuilt lib.
        // With no profile, GraphicsMagick reads the PNG as plain RGBColorspace.
        QImage stripped = image;
        stripped.setColorSpace(QColorSpace());

        if (!stripped.save(&buffer, "PNG"))
            return nullptr;

        Magick::Blob blob(byteArray.data(), byteArray.length());
        return new Magick::Image(blob);
    }

    QImage toQtImage(Magick::Image *image)
    {
        Magick::Blob blob;
        image->write(&blob);

        QByteArray arr((char *)blob.data(), blob.length());
        QImage img;
        img.loadFromData(arr);

        // Never hand back the raw PNG-decoded format (Mono/Grayscale8/
        // straight-alpha ARGB32 depending on the filter); see
        // canonicalFormat().
        return canonicalFormat(img);
    }

    // Histogram equalization. Opaque images keep the GraphicsMagick path
    // unchanged. When the image has non-opaque pixels, GraphicsMagick's
    // histogram includes the RGB of transparent pixels (black in
    // premultiplied form), skewing the mapping by however much of the
    // canvas is transparent; use alpha-weighted statistics instead and
    // leave the alpha channel untouched.
    QImage equalize(const QImage &image)
    {
        const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
        if (hasNonOpaqueAlpha(argb))
            return canonicalFormat(applyChannelMaps(argb, equalizeMaps(alphaWeightedHistograms(argb))));

        Magick::Image *magickImage = fromQtImage(image);
        if (!magickImage)
            return image;
        magickImage->equalize();
        QImage modifiedImage = restoreAlpha(image, toQtImage(magickImage));
        delete magickImage;
        return modifiedImage;
    }

    // Contrast normalization; same alpha-statistics reasoning as equalize().
    QImage normalize(const QImage &image)
    {
        const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
        if (hasNonOpaqueAlpha(argb))
            return canonicalFormat(applyChannelMaps(argb, normalizeMaps(alphaWeightedHistograms(argb))));

        Magick::Image *magickImage = fromQtImage(image);
        if (!magickImage)
            return image;
        magickImage->normalize();
        QImage modifiedImage = restoreAlpha(image, toQtImage(magickImage));
        delete magickImage;
        return modifiedImage;
    }

    // Colour threshold. adaptiveThreshold(width, height) thresholds against
    // the mean of the whole image, which transparent (black) pixels drag
    // down just as they do in equalize/normalize; with non-opaque pixels
    // present, threshold against the alpha-weighted mean luminance instead.
    QImage colourThreshold(const QImage &image)
    {
        const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
        if (hasNonOpaqueAlpha(argb)) {
            qint64 weightedSum = 0;
            qint64 totalWeight = 0;
            for (int y = 0; y < argb.height(); ++y) {
                const QRgb *line = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
                for (int x = 0; x < argb.width(); ++x) {
                    const int weight = qAlpha(line[x]);
                    if (weight == 0)
                        continue;
                    weightedSum += qint64(qGray(line[x])) * weight;
                    totalWeight += weight;
                }
            }
            if (totalWeight == 0)
                return canonicalFormat(argb); // fully transparent: nothing to threshold

            const int threshold = int(weightedSum / totalWeight);
            QImage result = argb;
            for (int y = 0; y < result.height(); ++y) {
                QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
                for (int x = 0; x < result.width(); ++x) {
                    if (qAlpha(line[x]) == 0)
                        continue;
                    const int v = qGray(line[x]) > threshold ? 255 : 0;
                    line[x] = qRgba(v, v, v, qAlpha(line[x]));
                }
            }
            return canonicalFormat(result);
        }

        Magick::Image *magickImage = fromQtImage(image);
        if (!magickImage)
            return image;
        magickImage->adaptiveThreshold(image.width(), image.height());
        QImage modifiedImage = restoreAlpha(image, toQtImage(magickImage));
        delete magickImage;
        return modifiedImage;
    }
};

FilterManager::~FilterManager()
{
    delete d;
}

FilterManager *FilterManager::instance()
{
    // Function-local static: initialisation is thread-safe in C++11 and
    // later, which matters because FilterWorker/FilterWorkerMP/
    // BatchProcessWorker call instance() from worker threads (the old
    // unsynchronised lazy pointer could be constructed twice, or read
    // half-constructed, on a first concurrent call). Note the
    // constructor still runs on whichever thread calls first; it calls
    // Magick::InitializeMagick, so first use on the GUI thread remains
    // preferable -- this only removes the data race.
    static FilterManager instance;
    return &instance;
}

int FilterManager::changeBrightness( int value, int brightness) {
    return qBound<int>(0, value + brightness * 255 / 100, 255);
}

QImage FilterManager::applyEffectToImage(QImage src, QGraphicsEffect *effect, int extent)
{
    if(src.isNull()) return QImage();   //No need to do anything else!
    if(!effect) return src;             //No need to do anything else!
    QGraphicsScene scene;
    QGraphicsPixmapItem item;
    item.setPixmap(QPixmap::fromImage(src));
    item.setGraphicsEffect(effect);
    scene.addItem(&item);
    QImage res(src.size()+QSize(extent*2, extent*2), QImage::Format_ARGB32);
    res.fill(Qt::transparent);
    QPainter ptr(&res);
    scene.render(&ptr, QRectF(), QRectF( -extent, -extent, src.width()+extent*2, src.height()+extent*2 ) );
    return canonicalFormat(res);
}

QImage FilterManager::colorize(const QImage &image, QColor color, double str, bool useContrast)
{
    QGraphicsColorizeEffect *e = new QGraphicsColorizeEffect;
    e->setColor(color);
    e->setStrength(str);

    QImage modifiedImage = applyEffectToImage(image, e);
    if(useContrast)
        modifiedImage = setContrast(modifiedImage,5);
    // Colorize recolours pixels; it must not change their alpha.
    return restoreAlpha(image, modifiedImage);
}

QImage FilterManager::blurImage(const QImage &image, int radius)
{
    QGraphicsBlurEffect *e = new QGraphicsBlurEffect;
    e->setBlurRadius(radius);
    QImage modifiedImage = applyEffectToImage(image, e);

    return modifiedImage;
}

QImage FilterManager::setOpacity(const QImage &image, double dV)
{
    QImage result = image.convertToFormat(QImage::Format_ARGB32);
    const int newAlpha = qRound(dV * 255);
    for (int y = 0; y < result.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) > 0) {
                line[x] = qRgba(qRed(pixel), qGreen(pixel), qBlue(pixel), newAlpha);
            }
        }
    }
    return canonicalFormat(result);
}

QImage FilterManager::dropShadow(const QImage &image, int radius, int padding, QColor color, int offsetx, int offsety)
{
    QGraphicsDropShadowEffect *e = new QGraphicsDropShadowEffect;
    e->setColor(color);
    e->setOffset(offsetx,offsety);
    e->setBlurRadius(radius);
    QImage modifiedImage = applyEffectToImage(image, e, padding);

    return modifiedImage;
}

QImage FilterManager::blackwhite(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->type(Magick::BilevelType);

    // The bilevel PNG round-trip can drop the alpha channel, which would
    // turn transparent pixels opaque; restore the original alpha.
    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::colourthreshold(const QImage &image)
{
    return d->colourThreshold(image);
}

QImage FilterManager::oilPaint(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->oilPaint();

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::charcoal(const QImage &image)
{
    Magick::Image *magickImage = nullptr;
    try {
        magickImage = d->fromQtImage(image);
        if (!magickImage)
            return image;
        magickImage->charcoal();
        QImage modifiedImage = d->toQtImage(magickImage);
        delete magickImage;
        return modifiedImage;
    } catch (...) {
        delete magickImage;
        return image;
    }
}

QImage FilterManager::swirl(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->swirl(90);

    // Performance testing (filter speed/elapsed time)
    //QElapsedTimer timer;
    //timer.start();
    QImage modifiedImage = d->toQtImage(magickImage);
    //qDebug() << timer.elapsed();
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::solarize(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->solarize();

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::wave(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->wave();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::implode(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->implode(0.5);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::soften(const QImage &image)
{
    return blurImage(image,2);
}

QImage FilterManager::blur(const QImage &image)
{
    return blurImage(image,6);
}

QImage FilterManager::sharpen(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->sharpen(0.1,1.0);

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::reinforce(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->sharpen(0.5,1.0);

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::grayscale(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->modulate(100,0,0);

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::oldPhoto(const QImage &image)
{
    QImage modifiedImage = grayscale(image);
    return colorize(modifiedImage,QColor(234, 227, 10),0.3, true);
}

QImage FilterManager::sepia(const QImage &image)
{
    QImage modifiedImage = grayscale(image);
    return colorize(modifiedImage,QColor(255, 170, 0),0.3, true);
}

QImage FilterManager::colorize(const QImage &image, QColor color)
{
    return colorize(image,color,0.5,false);
}

QImage FilterManager::hue(const QImage &image, int degrees)
{
    // Work in straight-alpha ARGB32 regardless of the canvas format, so
    // pixelColor/setPixelColor behave the same for every input format.
    QImage modifiedImage = image.convertToFormat(QImage::Format_ARGB32);

    for(int i=0; i<modifiedImage.width(); i++)
    {
        for(int j=0; j<modifiedImage.height(); j++)
        {
            QColor color = modifiedImage.pixelColor(i,j);
            // modify hue as you’d like and write back to the image
            color.setHsv(degrees, color.saturation(), color.value(), color.alpha());
            modifiedImage.setPixelColor(i, j, color);
        }
    }
    return canonicalFormat(modifiedImage);
}

QImage FilterManager::gradient(const QImage &image, QPoint startPoint, QPoint stopPoint, QColor startColor, QColor stopColor)
{
    QImage surface = QImage(image.size(), QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&surface);
    painter.drawImage(0,0,image);

    QLinearGradient brush(startPoint, stopPoint);
    brush.setColorAt(0.0, startColor);
    brush.setColorAt(1.0, stopColor);

    painter.setBrush(brush);
    painter.fillRect(surface.rect(), brush);

    return canonicalFormat(surface);
}

QImage FilterManager::fitImage(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->thumbnail(Magick::Geometry(640,400,0,0,false,false));

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::explode(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->spread(25);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::skew(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->shear(1.5,20.5);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::advFrame(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->raise(Magick::Geometry(15,15,0,0,false,false));

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::normalize(const QImage &image)
{
    return d->normalize(image);
}

QImage FilterManager::motionBlur(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->motionBlur(55.5,22.5,1.2);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::simpleFrame(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->frame(15,15,6,6);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::cropToCenter(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->extent(Magick::Geometry(640,400,0,0,false,false),Magick::Color(127,127,127),Magick::StaticGravity);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::equalizeColours(const QImage &image)
{
    return d->equalize(image);
}

QImage FilterManager::monoChromeEdges(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->edge(0.1);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::gaussianNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->addNoise(Magick::GaussianNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::impulseNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->addNoise(Magick::ImpulseNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::laplacianNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->addNoise(Magick::LaplacianNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::poissonNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->addNoise(Magick::PoissonNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::emboss(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->shade(30,30,true);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::trim(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->trim();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::dustreduction(const QImage &image)
{
    if (image.isNull())
        return image;

    const int w = image.width();
    const int h = image.height();

    // Auto-detect a frame added by outsideFrame() so reduceNoise() can be
    // kept off it. outsideFrame() adds a solid-colour border of equal
    // thickness on all four sides, and its dialog limits the width to the
    // QSpinBox default range (0-99). The detection therefore requires that
    // exact shape; anything else is treated as picture content and the
    // whole image is filtered. The previous version used the top-left
    // corner pixel alone as the reference, ignored alpha, and accepted any
    // four uniform borders of any thickness, so e.g. a foggy/product shot
    // with pale margins was misjudged as a frame and large areas were
    // silently excluded from filtering, with a seam where the filtered
    // content met the untouched "frame"; and because alpha was ignored,
    // the scan could also eat from a transparent margin (which reads as
    // black) straight into black content.
    const int tolerance = 10; // per channel, for slight JPEG artifacts
    const int maxFrame = 99;  // OuterFrameDialog spin box maximum
    int top = 0, bottom = 0, left = 0, right = 0;
    bool frameDetected = false;

    if (w >= 3 && h >= 3) {
        const QImage img = image.convertToFormat(QImage::Format_ARGB32);
        const QRgb corners[4] = { img.pixel(0, 0), img.pixel(w - 1, 0),
                                  img.pixel(0, h - 1), img.pixel(w - 1, h - 1) };

        // All four corners of a real frame have the same colour and alpha.
        // Averaging them also makes the reference robust against a single
        // dust/JPEG-artifact corner pixel.
        int ref[4] = {0, 0, 0, 0};
        int lo[4] = {255, 255, 255, 255};
        int hi[4] = {0, 0, 0, 0};
        for (const QRgb corner : corners) {
            const int channels[4] = { qRed(corner), qGreen(corner), qBlue(corner), qAlpha(corner) };
            for (int c = 0; c < 4; ++c) {
                ref[c] += channels[c];
                lo[c] = qMin(lo[c], channels[c]);
                hi[c] = qMax(hi[c], channels[c]);
            }
        }
        bool cornersAgree = true;
        for (int c = 0; c < 4; ++c) {
            ref[c] = (ref[c] + 2) / 4;
            if (hi[c] - lo[c] > tolerance)
                cornersAgree = false;
        }

        if (cornersAgree) {
            auto matchesFrame = [&](QRgb px) {
                return qAbs(qRed(px)   - ref[0]) <= tolerance &&
                       qAbs(qGreen(px) - ref[1]) <= tolerance &&
                       qAbs(qBlue(px)  - ref[2]) <= tolerance &&
                       qAbs(qAlpha(px) - ref[3]) <= tolerance;
            };
            auto rowUniform = [&](int y) {
                const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
                for (int x = 0; x < w; ++x)
                    if (!matchesFrame(line[x]))
                        return false;
                return true;
            };
            auto columnUniform = [&](int x, int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
                    if (!matchesFrame(line[x]))
                        return false;
                }
                return true;
            };

            // Scan at most maxFrame+1 lines per side: a thicker uniform
            // border cannot be an outsideFrame() frame.
            while (top <= maxFrame && top < h && rowUniform(top))
                ++top;
            while (bottom <= maxFrame && bottom < h - top && rowUniform(h - 1 - bottom))
                ++bottom;
            if (top + bottom < h) {
                while (left <= maxFrame && left < w && columnUniform(left, top, h - bottom))
                    ++left;
                while (right <= maxFrame && right < w - left && columnUniform(w - 1 - right, top, h - bottom))
                    ++right;
            }

            const int thickest = qMax(qMax(top, bottom), qMax(left, right));
            const int thinnest = qMin(qMin(top, bottom), qMin(left, right));
            // Equal thickness on all sides, allowing 2px for JPEG ringing
            // eating into the inner edge of the frame on one side. A real
            // content edge that happens to match the frame colour can then
            // be excluded by at most that margin, instead of the scan
            // eating arbitrarily far into the picture.
            frameDetected = thinnest > 0 && thickest <= maxFrame &&
                            thickest - thinnest <= 2 &&
                            w - left - right > 0 && h - top - bottom > 0;
        }
    }

    if (frameDetected) {
        // Filter only the content area; the frame is left completely untouched.
        const QImage content = image.copy(left, top, w - left - right, h - top - bottom);
        Magick::Image *magickImage = d->fromQtImage(content);
        if (!magickImage)
            return image;
        magickImage->reduceNoise();
        const QImage filteredContent = restoreAlpha(content, d->toQtImage(magickImage));
        delete magickImage;

        QImage result = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&result);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.drawImage(left, top, filteredContent);
        painter.end();
        return canonicalFormat(result);
    }

    // No frame detected — apply to the whole image.
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->reduceNoise();
    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;
    return modifiedImage;
}

QImage FilterManager::flipHorz(const QImage &image)
{
    return canonicalFormat(image.mirrored(true,false));
}

QImage FilterManager::flipVert(const QImage &image)
{
    return canonicalFormat(image.mirrored(false,true));
}

// Quarter turns map pixel centres exactly onto pixel centres, so
// FastTransformation (nearest neighbour) is an exact pixel permutation
// here. SmoothTransformation would only add floating-point sampling
// (cos(90deg) != 0 exactly) and risk a one-pixel size change, so the
// exactness is kept deliberately; smoothing is for free rotation below.
QImage FilterManager::rotateCCW(const QImage &image)
{
    return canonicalFormat(image.transformed(QTransform().rotate(270.0), Qt::FastTransformation));
}

QImage FilterManager::rotateCW(const QImage &image)
{
    return canonicalFormat(image.transformed(QTransform().rotate(90.0), Qt::FastTransformation));
}

QImage FilterManager::rotate(const QImage &image, double degrees)
{
    if (image.isNull())
        return image;

    double normalized = std::fmod(degrees, 360.0);
    if (normalized < 0.0)
        normalized += 360.0;

    // Exact quarter turns (the dialog allows entering 90/180/270 here too)
    // stay exact permutations, as in rotateCW()/rotateCCW() above.
    const double quarterTurns = normalized / 90.0;
    if (qAbs(quarterTurns - qRound(quarterTurns)) < 1e-9) {
        if (qRound(quarterTurns) % 4 == 0)
            return canonicalFormat(image);
        return canonicalFormat(image.transformed(QTransform().rotate(normalized),
                                                 Qt::FastTransformation));
    }

    // Free rotation: bilinear smoothing instead of the jagged
    // nearest-neighbour default. Interpolate in premultiplied space when
    // the image has alpha, so transparent (black) pixels do not darken
    // the edges of opaque content.
    const QImage src = image.hasAlphaChannel()
        ? image.convertToFormat(QImage::Format_ARGB32_Premultiplied)
        : image;
    return canonicalFormat(src.transformed(QTransform().rotate(normalized),
                                           Qt::SmoothTransformation));
}

QImage FilterManager::setBrightness(const QImage &image, int brightness)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->modulate(brightness + 100.0f, 100.0f, 100.0f);

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::setSaturation(const QImage &image, int saturation)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->modulate(100.0f, saturation + 100.0f, 100.0f);

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::setContrast(const QImage &image, int contrast)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->contrast(contrast);

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::setGamma(const QImage &image, double gamma)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->gamma(gamma, gamma, gamma);

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::outsideFrame(const QImage &image, int width, QColor color)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->borderColor(Magick::ColorRGB(color.redF(), color.greenF(), color.blueF()));
    magickImage->border(Magick::Geometry(width,width));

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::deSpeckle(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->despeckle();

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::negative(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->negate(false);

    QImage modifiedImage = restoreAlpha(image, d->toQtImage(magickImage));
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::autoLevels(const QImage &image)
{
    return d->equalize(image);
}

QImage FilterManager::autoContrast(const QImage &image)
{
    return d->normalize(image);
}

QImage FilterManager::floodFill(const QImage &image, const QPoint &pos, const QColor &color)
{
    //RAII - magickImage will be deleted automatically after func return
    QScopedPointer<Magick::Image> magickImage( d->fromQtImage(image) );

    //Workaround to make it work on black color. May be it could be done more gracefully
    bool changeStartColor = (QColor(image.pixel(pos)) == QColor("black")) ? true : false;

    if(changeStartColor)
        magickImage->opaque(Magick::ColorRGB(0, 0, 0), Magick::ColorRGB(0.01f, 0, 0));

    magickImage->floodFillColor(pos.x(), pos.y(), Magick::ColorRGB(color.redF(), color.greenF(), color.blueF()));

    if(changeStartColor)
        magickImage->opaque(Magick::ColorRGB(0.01f, 0, 0), Magick::ColorRGB(0, 0, 0));

    return d->toQtImage(magickImage.data());
}

QPolygon FilterManager::selectArea(const QImage &image, const QPoint &pos, int tolerance, bool color)
{
    // Magic-wand selection as mask + boundary contour.
    //
    // The previous implementation flood-filled to black with ImageMagick
    // and then scanned each row for black pixels, but its `marked` flag
    // was never set, so it only ever recorded the leftmost black pixel
    // of each row (then the rightmost, bottom-up, reading one row/column
    // past the image). That outline is only the selection for row-convex
    // shapes: concave notches, holes and disjoint same-colour regions
    // were all filled in, pre-existing black pixels counted as selected,
    // and the global-colour pass matched the target colour exactly,
    // ignoring tolerance.
    //
    // This version builds an explicit pixel mask in plain QImage terms
    // (no Magick round-trip, no sentinel colour to collide with), then
    // traces the mask boundary on the pixel-corner grid, so the returned
    // polygon's interior is exactly the union of the selected pixel
    // squares. A single QPolygon is the contract every consumer uses
    // (PaintWidget outline, QPainterPath clip in copy/crop/filter/fill,
    // PointerTool::containsPoint); holes and disjoint regions therefore
    // become extra boundary loops joined to the first loop by a
    // degenerate bridge segment traversed once in each direction. Under
    // the odd-even fill rule those consumers use, the bridge cancels and
    // the filled region is still exactly the mask (verified against a
    // prototype of this algorithm on random masks); the only artifact is
    // that the dashed outline also strokes the bridge line. For the
    // common single-region, hole-free case there is no bridge at all.
    //
    // Vertices are pixel corners, so boundingRect() extends one pixel
    // past the rightmost/bottommost selected pixel, unlike the old
    // pixel-centre points; copy/crop therefore include one extra
    // transparent row/column at that edge, while clipping now covers
    // the full selected pixels instead of cutting their outer half.
    if (image.isNull() || !image.rect().contains(pos))
        return QPolygon();

    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    const int w = img.width();
    const int h = img.height();
    const QRgb target = img.pixel(pos);

    // Tolerance is a percentage, as before (spin box range 0-100, passed
    // to ImageMagick as colorFuzz = tolerance/100 * MaxRGB). Match that
    // scale with a Euclidean RGBA distance: a pixel matches when its
    // distance from the clicked colour is at most tolerance% of 255.
    // Alpha participates, so a transparent region does not select an
    // opaque region of the same RGB (or vice versa).
    const double maxDist = qBound(0, tolerance, 100) / 100.0 * 255.0;
    const double maxDist2 = maxDist * maxDist;
    auto matches = [&](QRgb px) {
        const int dr = qRed(px) - qRed(target);
        const int dg = qGreen(px) - qGreen(target);
        const int db = qBlue(px) - qBlue(target);
        const int da = qAlpha(px) - qAlpha(target);
        return dr * dr + dg * dg + db * db + da * da <= maxDist2;
    };

    QVector<char> mask(w * h, 0);
    if (color) {
        // Global colour select: every matching pixel, connected or not.
        for (int y = 0; y < h; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < w; ++x)
                if (matches(line[x]))
                    mask[y * w + x] = 1;
        }
    } else {
        // Contiguous select: 4-connected flood from the click point,
        // matching against the clicked colour (not the neighbour), so
        // the region cannot creep across a gradient.
        QVector<int> stack;
        stack.append(pos.y() * w + pos.x());
        mask[pos.y() * w + pos.x()] = 1;
        while (!stack.isEmpty()) {
            const int idx = stack.takeLast();
            const int x = idx % w;
            const int y = idx / w;
            const int neighbours[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
            for (const auto &n : neighbours) {
                const int nx = n[0], ny = n[1];
                if (nx < 0 || nx >= w || ny < 0 || ny >= h)
                    continue;
                const int nidx = ny * w + nx;
                if (!mask[nidx] && matches(img.pixel(nx, ny))) {
                    mask[nidx] = 1;
                    stack.append(nidx);
                }
            }
        }
    }

    auto selected = [&](int x, int y) {
        return x >= 0 && x < w && y >= 0 && y < h && mask[y * w + x];
    };

    // Directed boundary edges on the corner grid ((w+1) x (h+1) vertices),
    // each keeping the selected interior on its right. Every boundary
    // edge is emitted exactly once, so following unused edges decomposes
    // the boundary into closed loops (outer contours, hole contours and
    // disjoint-region contours alike).
    const int vw = w + 1;
    QHash<int, QVector<int>> outgoing;
    auto addEdge = [&](int x1, int y1, int x2, int y2) {
        outgoing[y1 * vw + x1].append(y2 * vw + x2);
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (!selected(x, y))
                continue;
            if (!selected(x, y - 1)) addEdge(x, y, x + 1, y);         // top, east
            if (!selected(x + 1, y)) addEdge(x + 1, y, x + 1, y + 1); // right, south
            if (!selected(x, y + 1)) addEdge(x + 1, y + 1, x, y + 1); // bottom, west
            if (!selected(x - 1, y)) addEdge(x, y + 1, x, y);         // left, north
        }
    }

    QPolygon polygon;
    while (!outgoing.isEmpty()) {
        const int start = outgoing.constBegin().key();
        QPolygon loop;
        int cur = start;
        do {
            loop.append(QPoint(cur % vw, cur / vw));
            QVector<int> &edges = outgoing[cur];
            const int next = edges.takeLast();
            if (edges.isEmpty())
                outgoing.remove(cur);
            cur = next;
        } while (cur != start);

        // Drop collinear vertices (long straight runs become one segment).
        if (loop.size() > 2) {
            QPolygon simplified;
            for (int i = 0; i < loop.size(); ++i) {
                const QPoint prev = loop[(i + loop.size() - 1) % loop.size()];
                const QPoint here = loop[i];
                const QPoint next = loop[(i + 1) % loop.size()];
                if (here - prev != next - here)
                    simplified.append(here);
            }
            if (simplified.size() >= 3)
                loop = simplified;
        }

        if (polygon.isEmpty()) {
            polygon = loop;
        } else {
            // Join this loop with a degenerate bridge from the first
            // loop's start point: go there, traverse the loop, and come
            // back along the same segment, so odd-even fill is unchanged
            // outside the loop itself. Start the loop at its vertex
            // nearest the anchor to keep the bridge short.
            const QPoint anchor = polygon.first();
            int nearest = 0;
            int nearestDist = INT_MAX;
            for (int i = 0; i < loop.size(); ++i) {
                const QPoint d = loop[i] - anchor;
                const int dist = d.x() * d.x() + d.y() * d.y();
                if (dist < nearestDist) {
                    nearestDist = dist;
                    nearest = i;
                }
            }
            polygon.append(anchor);
            for (int i = 0; i < loop.size(); ++i)
                polygon.append(loop[(nearest + i) % loop.size()]);
            polygon.append(loop[nearest]);
            polygon.append(anchor);
        }
    }

    return polygon;
}

QImage FilterManager::floodFillOpacity(const QImage &image, const QColor &color, int tolerance)
{
    Magick::Image *magickImage = nullptr;
    try {
        magickImage = d->fromQtImage(image);
        // fromQtImage can fail to encode/decode the blob; don't dereference a null image.
        if (!magickImage)
            return image;

        Magick::Color targetColor = Magick::ColorRGB(color.redF(), color.greenF(), color.blueF());
        bool changeStartColor = (targetColor == Magick::ColorRGB(0, 0, 0)) ? true : false;
        if(targetColor.alpha() == 1.0f) {
            delete magickImage;
            return image;
        }

        magickImage->colorFuzz((double)tolerance / 100.0 * MaxRGBDouble);
        for(unsigned int j=0; j<magickImage->rows(); j++)
        {
            for(unsigned int i=0; i<magickImage->columns(); i++)
            {
                Magick::Color color = magickImage->pixelColor(i,j);
                if(color.alpha() != 1.0f && color == targetColor)
                {
                    if(changeStartColor)
                        magickImage->opaque(Magick::ColorRGB(0, 0, 0), Magick::ColorRGB(0.97f, 0.82f, 0.65f));

                    magickImage->floodFillColor(i, j, targetColor);

                    if(changeStartColor)
                        magickImage->opaque(Magick::ColorRGB(0.97f, 0.82f, 0.65f), Magick::ColorRGB(0, 0, 0));

                    magickImage->transparent(targetColor);
                }
            }
        }
        QImage modifiedImage = d->toQtImage(magickImage);
        delete magickImage;
        return modifiedImage;
    } catch (...) {
        delete magickImage;
        throw;
    }
}

QImage FilterManager::pixelate(const QImage &image)
{
    if (image.isNull())
        return image;
    const int blockSize = 12;
    QImage small = image.scaled(
        qMax(1, image.width() / blockSize),
        qMax(1, image.height() / blockSize),
        Qt::IgnoreAspectRatio, Qt::FastTransformation);
    return canonicalFormat(small.scaled(image.width(), image.height(),
                        Qt::IgnoreAspectRatio, Qt::FastTransformation));
}

QImage FilterManager::vignette(const QImage &image)
{
    if (image.isNull())
        return image;
    QImage result = image.convertToFormat(QImage::Format_ARGB32);
    QPainter painter(&result);
    painter.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    QRadialGradient gradient(QPointF(result.width() / 2.0, result.height() / 2.0),
                             qMin(result.width(), result.height()) * 0.7);
    gradient.setColorAt(0.0, QColor(0, 0, 0, 0));
    gradient.setColorAt(1.0, QColor(0, 0, 0, 200));
    painter.fillRect(result.rect(), gradient);
    return canonicalFormat(result);
}

QImage FilterManager::posterize(const QImage &image)
{
    if (image.isNull())
        return image;
    QImage result = image.convertToFormat(QImage::Format_ARGB32);
    const int levels = 4;
    const float step = 255.0f / (levels - 1);
    for (int y = 0; y < result.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            QRgb px = line[x];
            int r = qBound(0, qRound(qRound(qRed(px)   / step) * step), 255);
            int g = qBound(0, qRound(qRound(qGreen(px) / step) * step), 255);
            int b = qBound(0, qRound(qRound(qBlue(px)  / step) * step), 255);
            line[x] = qRgba(r, g, b, qAlpha(px));
        }
    }
    return canonicalFormat(result);
}

QImage FilterManager::pixelScatter(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->spread(5);
    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;
    return modifiedImage;
}

QImage FilterManager::sketch(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->edge(1.0);
    magickImage->negate();
    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;
    return modifiedImage;
}

FilterManager::FilterManager()
    : d(new FilterManagerPrivate)
{
    Magick::InitializeMagick(qApp->applicationDirPath().toLocal8Bit());
}
