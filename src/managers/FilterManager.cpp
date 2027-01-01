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
#include <utility>

//#include <QElapsedTimer>

#include "FilterManager.h"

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

        return img;
    }
};

FilterManager* FilterManager::m_instance = nullptr;

FilterManager::~FilterManager()
{
    delete d;
}

FilterManager *FilterManager::instance()
{
    if (!m_instance)
        m_instance = new FilterManager;

    return m_instance;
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
    return res;
}

QImage FilterManager::colorize(const QImage &image, QColor color, double str, bool useContrast)
{
    QGraphicsColorizeEffect *e = new QGraphicsColorizeEffect;
    e->setColor(color);
    e->setStrength(str);

    if(useContrast)
    {
        QImage modifiedImage = applyEffectToImage(image, e);
        QImage newImage = setContrast(modifiedImage,5);
        return newImage;
    }
    else
    {
        QImage modifiedImage = applyEffectToImage(image, e);
        return modifiedImage;
    }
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
    return result;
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
    magickImage->type(Magick::BilevelType);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::colourthreshold(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->adaptiveThreshold(image.width(),image.height());

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::oilPaint(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->oilPaint();

    QImage modifiedImage = d->toQtImage(magickImage);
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
    magickImage->solarize();

    QImage modifiedImage = d->toQtImage(magickImage);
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
    magickImage->sharpen(0.1,1.0);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::reinforce(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->sharpen(0.5,1.0);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::grayscale(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->modulate(100,0,0);

    QImage modifiedImage = d->toQtImage(magickImage);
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
    QImage modifiedImage = image;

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
    return modifiedImage;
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

    return surface;
}

QImage FilterManager::fitImage(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->thumbnail(Magick::Geometry(640,400,0,0,false,false));

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::explode(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->spread(25);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::skew(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->shear(1.5,20.5);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::advFrame(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->raise(Magick::Geometry(15,15,0,0,false,false));

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::normalize(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->normalize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::motionBlur(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->motionBlur(55.5,22.5,1.2);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::simpleFrame(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->frame(15,15,6,6);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::cropToCenter(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->extent(Magick::Geometry(640,400,0,0,false,false),Magick::Color(127,127,127),Magick::StaticGravity);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::equalizeColours(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->equalize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::monoChromeEdges(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->edge(0.1);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::gaussianNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->addNoise(Magick::GaussianNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::impulseNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->addNoise(Magick::ImpulseNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::laplacianNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->addNoise(Magick::LaplacianNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::poissonNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->addNoise(Magick::PoissonNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::emboss(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->shade(30,30,true);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::trim(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->trim();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::dustreduction(const QImage &image)
{
    const int w = image.width();
    const int h = image.height();

    // Auto-detect a uniform frame border by scanning from each edge inward.
    // A frame added by outsideFrame() is a solid-colour rectangle; we use the
    // top-left corner pixel as the reference colour and a small tolerance to
    // handle slight JPEG compression artifacts.
    QImage img = image.convertToFormat(QImage::Format_ARGB32);
    const QRgb cornerColor = img.pixel(0, 0);
    const int cr = qRed(cornerColor), cg = qGreen(cornerColor), cb = qBlue(cornerColor);
    const int tolerance = 10;

    auto matchesFrame = [&](QRgb px) {
        return qAbs(qRed(px)   - cr) <= tolerance &&
               qAbs(qGreen(px) - cg) <= tolerance &&
               qAbs(qBlue(px)  - cb) <= tolerance;
    };

    int top = 0;
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        bool uniform = true;
        for (int x = 0; x < w; ++x)
            if (!matchesFrame(line[x])) { uniform = false; break; }
        if (uniform) ++top; else break;
    }
    int bottom = 0;
    for (int y = h - 1; y >= top; --y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        bool uniform = true;
        for (int x = 0; x < w; ++x)
            if (!matchesFrame(line[x])) { uniform = false; break; }
        if (uniform) ++bottom; else break;
    }
    int left = 0;
    for (int x = 0; x < w; ++x) {
        bool uniform = true;
        for (int y = top; y < h - bottom; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            if (!matchesFrame(line[x])) { uniform = false; break; }
        }
        if (uniform) ++left; else break;
    }
    int right = 0;
    for (int x = w - 1; x >= left; --x) {
        bool uniform = true;
        for (int y = top; y < h - bottom; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            if (!matchesFrame(line[x])) { uniform = false; break; }
        }
        if (uniform) ++right; else break;
    }

    const int contentX = left;
    const int contentY = top;
    const int contentW  = w - left - right;
    const int contentH  = h - top - bottom;

    // Only skip the frame if all four sides have a detected border (the expected
    // shape for outsideFrame()), and the remaining content area is valid.
    if (top > 0 && bottom > 0 && left > 0 && right > 0 && contentW > 0 && contentH > 0) {
        // Filter only the content area; the frame is left completely untouched.
        QImage content = image.copy(contentX, contentY, contentW, contentH);
        Magick::Image *magickImage = d->fromQtImage(content);
        magickImage->reduceNoise();
        QImage filteredContent = d->toQtImage(magickImage);
        delete magickImage;

        QImage result = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&result);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.drawImage(contentX, contentY, filteredContent);
        painter.end();
        return result;
    }

    // No frame detected — apply to the whole image.
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->reduceNoise();
    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;
    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::flipHorz(const QImage &image)
{
    return image.mirrored(true,false);
}

QImage FilterManager::flipVert(const QImage &image)
{
    return image.mirrored(false,true);
}

QImage FilterManager::rotateCCW(const QImage &image)
{
    return image.transformed(QTransform().rotate(270.0));
}

QImage FilterManager::rotateCW(const QImage &image)
{
    return image.transformed(QTransform().rotate(90.0));
}

QImage FilterManager::rotate(const QImage &image, double degrees)
{
    return image.transformed(QTransform().rotate(degrees));
}

QImage FilterManager::setBrightness(const QImage &image, int brightness)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->modulate(brightness + 100.0f, 100.0f, 100.0f);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::setSaturation(const QImage &image, int saturation)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->modulate(100.0f, saturation + 100.0f, 100.0f);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::setContrast(const QImage &image, int contrast)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->contrast(contrast);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::setGamma(const QImage &image, double gamma)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->gamma(gamma, gamma, gamma);

    QImage modifiedImage = d->toQtImage(magickImage);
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

    return modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::deSpeckle(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->despeckle();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::negative(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->negate(false);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

QImage FilterManager::autoLevels(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->equalize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

namespace {

// Separable box blur of one plane, edge-clamped, using a sliding
// window so the cost is O(width * height) regardless of radius.
// radius <= 0 leaves the plane unchanged.
void boxBlurPlane(QVector<double> &plane, int width, int height, int radius)
{
    if (radius <= 0 || width <= 0 || height <= 0)
        return;
    const double window = 2.0 * radius + 1.0;
    QVector<double> tmp(plane.size());

    // Horizontal pass.
    for (int y = 0; y < height; ++y) {
        const int row = y * width;
        double sum = 0.0;
        for (int i = -radius; i <= radius; ++i)
            sum += plane[row + qBound(0, i, width - 1)];
        for (int x = 0; x < width; ++x) {
            tmp[row + x] = sum / window;
            sum -= plane[row + qBound(0, x - radius, width - 1)];
            sum += plane[row + qBound(0, x + radius + 1, width - 1)];
        }
    }
    // Vertical pass.
    for (int x = 0; x < width; ++x) {
        double sum = 0.0;
        for (int i = -radius; i <= radius; ++i)
            sum += tmp[qBound(0, i, height - 1) * width + x];
        for (int y = 0; y < height; ++y) {
            plane[y * width + x] = sum / window;
            sum -= tmp[qBound(0, y - radius, height - 1) * width + x];
            sum += tmp[qBound(0, y + radius + 1, height - 1) * width + x];
        }
    }
}

} // namespace

QImage FilterManager::applyShadowsHighlights(const QImage &image, int shadows,
                                             int highlights, int radius)
{
    shadows = qBound(0, shadows, 100);
    highlights = qBound(0, highlights, 100);
    radius = qBound(0, radius, 100);
    if (image.isNull() || (shadows == 0 && highlights == 0))
        return image; // Identity: exact no-op, no format round-trip.

    const double shadowAmount = shadows / 100.0;
    const double highlightAmount = highlights / 100.0;
    // Maximum luminance shift at full amount. 0.30 keeps the
    // uniform-image tone curve monotonic: with the masks below the
    // curve is L + k * s * (1 - L)^3 - k * h * L^3, whose derivative
    // stays >= 1 - 3k = 0.1 for s, h <= 1.
    const double kStrength = 0.30;

    const bool hasAlpha = image.hasAlphaChannel();
    QImage result = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int width = result.width();
    const int height = result.height();

    // First pass: straight (unpremultiplied) colours and tonal masks
    // from Rec. 709 luminance L in 0..1:
    //   shadow mask    = (1 - L)^2   (1 in black, 0 in white)
    //   highlight mask = L^2         (0 in black, 1 in white)
    // Masks are stored alpha-weighted so fully transparent pixels
    // (whose colour is undefined) do not leak into the blur; dividing
    // by the blurred weight below renormalises them.
    struct StraightPixel { int r, g, b, a; double luminance; };
    QVector<StraightPixel> pixels(width * height);
    QVector<double> shadowMask(width * height);
    QVector<double> highlightMask(width * height);
    QVector<double> weight(width * height);

    for (int y = 0; y < height; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(result.constScanLine(y));
        for (int x = 0; x < width; ++x) {
            const int index = y * width + x;
            const QRgb pixel = line[x];
            const int a = qAlpha(pixel);
            if (a == 0) {
                pixels[index] = {0, 0, 0, 0, 0.0};
                shadowMask[index] = 0.0;
                highlightMask[index] = 0.0;
                weight[index] = 0.0;
                continue;
            }
            int r = qRed(pixel);
            int g = qGreen(pixel);
            int b = qBlue(pixel);
            if (a != 255) {
                r = qMin(255, (r * 255 + a / 2) / a);
                g = qMin(255, (g * 255 + a / 2) / a);
                b = qMin(255, (b * 255 + a / 2) / a);
            }
            const double luminance =
                (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0;
            const double w = a / 255.0;
            const double shadow = 1.0 - luminance;
            pixels[index] = {r, g, b, a, luminance};
            shadowMask[index] = shadow * shadow * w;
            highlightMask[index] = luminance * luminance * w;
            weight[index] = w;
        }
    }

    // Blur the masks so the adjustment varies smoothly across tonal
    // edges instead of switching per pixel. A larger radius softens
    // the transition further but can show a mild halo next to strong
    // edges (the usual Shadows/Highlights trade-off).
    boxBlurPlane(shadowMask, width, height, radius);
    boxBlurPlane(highlightMask, width, height, radius);
    boxBlurPlane(weight, width, height, radius);

    // Second pass: target luminance
    //   L' = clamp(L + k * s * shadowMask * (1 - L)
    //                - k * h * highlightMask * L, 0, 1)
    // applied as one scale factor (L' / L) to all three channels, so
    // channel ratios -- and therefore hue -- are preserved. The factor
    // is capped so the strongest channel cannot clip past 255, which
    // would shift hue for saturated colours. Pure black (L == 0) has
    // no detail to lift and stays black.
    for (int y = 0; y < height; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const int index = y * width + x;
            const StraightPixel &p = pixels[index];
            if (p.a == 0) {
                line[x] = qRgba(0, 0, 0, 0);
                continue;
            }
            const double denom = weight[index];
            const double shadowM = denom > 1e-9 ? shadowMask[index] / denom : 0.0;
            const double highlightM = denom > 1e-9 ? highlightMask[index] / denom : 0.0;
            const double delta = kStrength * shadowAmount * shadowM * (1.0 - p.luminance)
                               - kStrength * highlightAmount * highlightM * p.luminance;
            const double target = qBound(0.0, p.luminance + delta, 1.0);

            int r = p.r;
            int g = p.g;
            int b = p.b;
            if (p.luminance > 1e-9) {
                double factor = target / p.luminance;
                const int strongest = qMax(r, qMax(g, b));
                if (factor > 1.0 && strongest > 0)
                    factor = qMin(factor, 255.0 / strongest);
                r = qBound(0, qRound(r * factor), 255);
                g = qBound(0, qRound(g * factor), 255);
                b = qBound(0, qRound(b * factor), 255);
            }
            if (p.a != 255) {
                r = (r * p.a + 127) / 255;
                g = (g * p.a + 127) / 255;
                b = (b * p.a + 127) / 255;
            }
            line[x] = qRgba(r, g, b, p.a);
        }
    }

    if (!hasAlpha)
        result = result.convertToFormat(QImage::Format_RGB32);
    return result;
}

QImage FilterManager::autoContrast(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    magickImage->normalize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage;
}

// Marks the pixels of a 32-bit image which match the colour at pos, either
// everywhere in the image or only those connected to pos
static QVector<char> matchMask(const QImage &img, const QPoint &pos, int tolerance, bool everywhere)
{
    const int w = img.width();
    const int h = img.height();
    auto pixelAt = [&](int x, int y) {
        return reinterpret_cast<const QRgb *>(img.constScanLine(y))[x];
    };
    const QRgb target = pixelAt(pos.x(), pos.y());

    // Tolerance is a percentage, applied as an RGBA distance from the clicked colour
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
    if (everywhere) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x)
                if (matches(pixelAt(x, y)))
                    mask[y * w + x] = 1;
        }
    } else {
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
                if (!mask[nidx] && matches(pixelAt(nx, ny))) {
                    mask[nidx] = 1;
                    stack.append(nidx);
                }
            }
        }
    }

    return mask;
}

QImage FilterManager::floodFill(const QImage &image, const QPoint &pos, const QColor &color, int tolerance)
{
    if (image.isNull() || !image.rect().contains(pos))
        return image;

    // Premultiplied, so that all fully transparent pixels compare as equal
    const QVector<char> mask = matchMask(image.convertToFormat(QImage::Format_ARGB32_Premultiplied), pos, tolerance, false);

    QImage result = image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    const QRgb src = qPremultiply(color.rgba());
    const int inverse = 255 - qAlpha(src);
    for (int y = 0; y < result.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            if (!mask[y * result.width() + x])
                continue;
            // Blend the fill colour over the pixel according to its opacity
            const QRgb dst = qPremultiply(line[x]);
            line[x] = qUnpremultiply(qRgba(qRed(src) + (qRed(dst) * inverse + 127) / 255,
                                           qGreen(src) + (qGreen(dst) * inverse + 127) / 255,
                                           qBlue(src) + (qBlue(dst) * inverse + 127) / 255,
                                           qAlpha(src) + (qAlpha(dst) * inverse + 127) / 255));
        }
    }

    return result;
}

QPolygon FilterManager::selectArea(const QImage &image, const QPoint &pos, int tolerance, bool color)
{
    if (image.isNull() || !image.rect().contains(pos))
        return QPolygon();

    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    const int w = img.width();
    const int h = img.height();
    const QVector<char> mask = matchMask(img, pos, tolerance, color);

    auto selected = [&](int x, int y) {
        return x >= 0 && x < w && y >= 0 && y < h && mask[y * w + x];
    };

    // Trace the mask boundary along pixel corners, keeping the selection on the right of each edge
    const int vw = w + 1;
    QHash<int, QVector<int>> outgoing;
    QVector<int> starts;
    auto addEdge = [&](int x1, int y1, int x2, int y2) {
        const int from = y1 * vw + x1;
        outgoing[from].append(y2 * vw + x2);
        starts.append(from);
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (!selected(x, y))
                continue;
            if (!selected(x, y - 1)) addEdge(x, y, x + 1, y);
            if (!selected(x + 1, y)) addEdge(x + 1, y, x + 1, y + 1);
            if (!selected(x, y + 1)) addEdge(x + 1, y + 1, x, y + 1);
            if (!selected(x - 1, y)) addEdge(x, y + 1, x, y);
        }
    }

    QPolygon polygon;
    int loopCount = 0;
    // Walking starts once is linear; repeatedly asking the shrinking hash for begin() is not
    for (const int start : std::as_const(starts)) {
        if (!outgoing.contains(start))
            continue;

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

        // Drop collinear vertices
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

        ++loopCount;
        if (polygon.isEmpty()) {
            polygon = loop;
        } else {
            // Join holes and separate regions with a bridge walked both ways,
            // which cancels out under the odd-even fill rule
            const QPoint anchor = polygon.first();
            int nearest = 0;
            int nearestDist = INT_MAX;
            for (int i = 0; i < loop.size(); ++i) {
                const QPoint delta = loop[i] - anchor;
                const int dist = delta.x() * delta.x() + delta.y() * delta.y();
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

    // A plain rectangle uses the same inclusive corners as the Rectangle tool,
    // so that copy and crop take exactly the selected pixels
    if (loopCount == 1 && polygon.size() == 4) {
        const QRect bounds = polygon.boundingRect();
        return QPolygon(QRect(bounds.topLeft(), bounds.bottomRight() - QPoint(1, 1)));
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
    return small.scaled(image.width(), image.height(),
                        Qt::IgnoreAspectRatio, Qt::FastTransformation);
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
    return result;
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
    return result;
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
