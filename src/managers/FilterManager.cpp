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
        // Convert to sRGB first so wide-gamut images keep their colours
        // once the profile is stripped below.
        QImage stripped = image;
        stripped.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
        stripped.setColorSpace(QColorSpace());

        if (!stripped.save(&buffer, "PNG"))
            return nullptr;

        Magick::Blob blob(byteArray.data(), byteArray.length());
        return new Magick::Image(blob);
    }

    QImage toQtImage(Magick::Image *image)
    {
        if (!image)
            return QImage();

        Magick::Blob blob;
        image->write(&blob);

        QByteArray arr((char *)blob.data(), blob.length());
        QImage img;
        if (!img.loadFromData(arr))
            return QImage();

        return img;
    }

    // Some Magick filters (charcoal, edge, adaptiveThreshold, grayscale
    // type conversion) drop or invert the alpha channel. Save a copy of
    // the image beforehand and copy its opacity back afterwards.
    // Returns nullptr when the source has no alpha to preserve.
    Magick::Image *saveAlpha(Magick::Image *image, const QImage &original) const
    {
        if (!image || !original.hasAlphaChannel())
            return nullptr;
        return new Magick::Image(*image);
    }

    void restoreAlpha(Magick::Image *image, Magick::Image *savedAlpha) const
    {
        if (!image || !savedAlpha)
            return;
        image->matte(true);
        image->composite(*savedAlpha, 0, 0, Magick::CopyOpacityCompositeOp);
    }
};

FilterManager::~FilterManager()
{
    delete d;
}

FilterManager *FilterManager::instance()
{
    // Meyers singleton: thread-safe initialisation (the MP worker calls
    // this from several threads) and no leaked heap instance.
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
        return modifiedImage.isNull() ? image : modifiedImage;
    }
}

QImage FilterManager::blurImage(const QImage &image, int radius)
{
    QGraphicsBlurEffect *e = new QGraphicsBlurEffect;
    e->setBlurRadius(radius);
    // Render with an extent of one radius so the blur halo is not clipped
    // at the edges, then crop back so the filter does not resize the image.
    QImage modifiedImage = applyEffectToImage(image, e, radius);
    if (modifiedImage.size() != image.size())
        modifiedImage = modifiedImage.copy(radius, radius, image.width(), image.height());

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::setOpacity(const QImage &image, double dV)
{
    QImage result = image.convertToFormat(QImage::Format_ARGB32);
    // Scale the existing alpha instead of replacing it, so already
    // semi-transparent pixels stay proportionally more transparent.
    const double factor = qBound(0.0, dV, 1.0);
    for (int y = 0; y < result.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const QRgb pixel = line[x];
            line[x] = qRgba(qRed(pixel), qGreen(pixel), qBlue(pixel),
                            qRound(qAlpha(pixel) * factor));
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

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::blackwhite(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->type(Magick::BilevelType);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::colourthreshold(const QImage &image)
{
    if (image.isNull())
        return image;
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    QScopedPointer<Magick::Image> savedAlpha(d->saveAlpha(magickImage, image));
    // A window the size of the whole image makes adaptiveThreshold a
    // global threshold; use a small local window instead.
    const int window = qMin(15, qMin(image.width(), image.height()));
    magickImage->adaptiveThreshold(window, window);
    d->restoreAlpha(magickImage, savedAlpha.data());

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::oilPaint(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->oilPaint();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::charcoal(const QImage &image)
{
    Magick::Image *magickImage = nullptr;
    try {
        magickImage = d->fromQtImage(image);
        if (!magickImage)
            return image;
        QScopedPointer<Magick::Image> savedAlpha(d->saveAlpha(magickImage, image));
        magickImage->charcoal();
        d->restoreAlpha(magickImage, savedAlpha.data());
        QImage modifiedImage = d->toQtImage(magickImage);
        delete magickImage;
        return modifiedImage.isNull() ? image : modifiedImage;
    } catch (...) {
        delete magickImage;
        return image;
    }
}

QImage FilterManager::swirl(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->swirl(90);

    // Performance testing (filter speed/elapsed time)
    //QElapsedTimer timer;
    //timer.start();
    QImage modifiedImage = d->toQtImage(magickImage);
    //qDebug() << timer.elapsed();
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::solarize(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->solarize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::wave(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->wave();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::implode(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->implode(0.5);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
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
    magickImage->sharpen(0,1.0); // radius 0 = auto-size from sigma

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::reinforce(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->sharpen(0,1.5); // radius 0 = auto; larger sigma than sharpen()

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::grayscale(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    QScopedPointer<Magick::Image> savedAlpha(d->saveAlpha(magickImage, image));
    // Luminance-based grayscale type; modulate(100,0,0) desaturated via
    // HSL lightness, which is not perceived luminance.
    magickImage->type(image.hasAlphaChannel() ? Magick::GrayscaleMatteType
                                              : Magick::GrayscaleType);
    d->restoreAlpha(magickImage, savedAlpha.data());

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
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
    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::gradient(const QImage &image, QPoint startPoint, QPoint stopPoint, QColor startColor, QColor stopColor)
{
    QImage surface = QImage(image.size(), QImage::Format_ARGB32_Premultiplied);
    surface.fill(Qt::transparent);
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
    if (!magickImage)
        return image;
    magickImage->thumbnail(Magick::Geometry(640,400,0,0,false,false));

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::explode(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->spread(25);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::skew(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->shear(1.5,20.5);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::advFrame(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->raise(Magick::Geometry(15,15,0,0,false,false));

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::normalize(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->normalize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::motionBlur(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->motionBlur(0,10.0,45.0); // radius 0 = auto, sigma 10, 45 degrees

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::simpleFrame(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->frame(15,15,6,6);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::cropToCenter(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->extent(Magick::Geometry(640,400,0,0,false,false),Magick::ColorRGB(127.0/255.0,127.0/255.0,127.0/255.0),Magick::CenterGravity);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::equalizeColours(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->equalize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::monoChromeEdges(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    QScopedPointer<Magick::Image> savedAlpha(d->saveAlpha(magickImage, image));
    magickImage->edge(0.1);
    d->restoreAlpha(magickImage, savedAlpha.data());

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::gaussianNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->addNoise(Magick::GaussianNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::impulseNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->addNoise(Magick::ImpulseNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::laplacianNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->addNoise(Magick::LaplacianNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::poissonNoise(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->addNoise(Magick::PoissonNoise);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::emboss(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->shade(30,30,true);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::trim(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->trim();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::dustreduction(const QImage &image)
{
    if (image.isNull())
        return image;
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
        if (!magickImage)
            return image;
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
    if (!magickImage)
        return image;
    magickImage->reduceNoise();
    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;
    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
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
    if (!magickImage)
        return image;
    magickImage->modulate(brightness + 100.0f, 100.0f, 100.0f);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::setSaturation(const QImage &image, int saturation)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->modulate(100.0f, saturation + 100.0f, 100.0f);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::setContrast(const QImage &image, int contrast)
{
    // contrast is a signed amount (batch slider is -100..100): 0 is a
    // no-op, positive increases, negative decreases. Magick::Image::
    // contrast() takes a bool (sharpen/soften), so repeat it in steps
    // instead of passing the amount through (a negative value would
    // wrap/behave as "sharpen" and 0 would soften).
    if (contrast == 0 || image.isNull())
        return image;
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    const int steps = qMin(10, qMax(1, qRound(qAbs(contrast) / 10.0)));
    for (int i = 0; i < steps; ++i)
        magickImage->contrast(contrast > 0);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::setGamma(const QImage &image, double gamma)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->gamma(gamma, gamma, gamma);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::outsideFrame(const QImage &image, int width, QColor color)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->borderColor(Magick::ColorRGB(color.redF(), color.greenF(), color.blueF()));
    magickImage->border(Magick::Geometry(width,width));

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image
           : modifiedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage FilterManager::deSpeckle(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->despeckle();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::negative(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->negate(false);

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::autoLevels(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->equalize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::autoContrast(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    magickImage->normalize();

    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;

    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::floodFill(const QImage &image, const QPoint &pos, const QColor &color)
{
    if (image.isNull() || !image.rect().contains(pos))
        return image;

    // Done in Qt rather than Magick floodFillColor: the fill colour's
    // alpha is applied exactly, pixels outside the region keep their
    // alpha, and no black-colour workaround is needed. Matching is
    // exact (the paint bucket has no tolerance), 4-connected.
    QImage result = image.convertToFormat(QImage::Format_ARGB32);
    const QRgb target = result.pixel(pos);
    const QRgb fill = color.rgba();
    if (target == fill)
        return result;

    const int w = result.width();
    const int h = result.height();
    QVector<QPoint> stack;
    stack.append(pos);
    while (!stack.isEmpty()) {
        const QPoint p = stack.takeLast();
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(p.y()));
        if (line[p.x()] != target)
            continue;
        line[p.x()] = fill;
        if (p.x() > 0)     stack.append(QPoint(p.x() - 1, p.y()));
        if (p.x() < w - 1) stack.append(QPoint(p.x() + 1, p.y()));
        if (p.y() > 0)     stack.append(QPoint(p.x(), p.y() - 1));
        if (p.y() < h - 1) stack.append(QPoint(p.x(), p.y() + 1));
    }
    return result;
}

QPolygon FilterManager::selectArea(const QImage &image, const QPoint &pos, int tolerance, bool color)
{
    if (image.isNull() || !image.rect().contains(pos))
        return QPolygon();

    //RAII - magickImage will be deleted automatically after func return
    QScopedPointer<Magick::Image> magickImage( d->fromQtImage(image) );
    if (!magickImage)
        return QPolygon();

    //Workaround to make it work on black color. May be it could be done more gracefully
    bool changeStartColor = (QColor(image.pixel(pos)) == QColor("black")) ? true : false;

    Magick::Color targetColor = magickImage->pixelColor(pos.x(), pos.y());

    if(changeStartColor)
        magickImage->opaque(Magick::ColorRGB(0, 0, 0), Magick::ColorRGB(0.01f, 0, 0));

    magickImage->colorFuzz((double)tolerance / 100.0 * MaxRGBDouble);
    magickImage->floodFillColor(pos.x(), pos.y(), Magick::ColorRGB(0,0,0));

    QPolygon polygon;
    for(unsigned int j=0; j<magickImage->rows(); j++)
    {
        bool marked = false;
        for(unsigned int i=0; i<magickImage->columns(); i++)
        {
            if(color && magickImage->pixelColor(i,j) == targetColor)
            {
                magickImage->floodFillColor(i, j, Magick::ColorRGB(0,0,0));
            }

            if((i == magickImage->columns() - 1) && marked)
                marked = false;

            if( (magickImage->pixelColor(i,j) == Magick::ColorRGB (0, 0, 0) && !marked) || (magickImage->pixelColor(i,j) != Magick::ColorRGB(0, 0, 0) && marked) )
            {
                polygon<<QPoint(i,j);
                break;
            }
        }
    }

    // Reverse scan: start at the last valid row/column. rows()/columns()
    // are counts, so starting there (and stopping above 0) read one row
    // and column out of bounds and never visited row/column 0.
    for(long j=(long)magickImage->rows() - 1; j>=0; j--)
    {
        bool marked = false;
        for(long i=(long)magickImage->columns() - 1; i>=0; i--)
        {
            if((i == (long)magickImage->columns() - 1) && marked)
                marked = false;

            if((magickImage->pixelColor(i,j) == Magick::ColorRGB(0, 0, 0) && !marked) || (magickImage->pixelColor(i,j) != Magick::ColorRGB(0, 0, 0) && marked) )
            {
                polygon<<QPoint((int)i,(int)j);
                break;
            }
        }
    }

    if(changeStartColor)
        magickImage->opaque(Magick::ColorRGB(0.01f, 0, 0), Magick::ColorRGB(0, 0, 0));

    return polygon;
}

QImage FilterManager::floodFillOpacity(const QImage &image, const QColor &color, int tolerance)
{
    if (image.isNull())
        return image;

    // Make every pixel whose RGB is within tolerance of the chosen
    // colour transparent. The previous Magick version seeded a flood
    // fill from every matching pixel (so the net effect was already
    // global, not one contiguous region), required an exact colour
    // match despite setting colorFuzz, and compared alpha against a
    // value the target colour never has. Matching here ignores the
    // pixel's alpha, as the seed selection should.
    QImage result = image.convertToFormat(QImage::Format_ARGB32);
    const int fuzz = qRound(qBound(0, tolerance, 100) / 100.0 * 255.0);
    const int tr = color.red(), tg = color.green(), tb = color.blue();
    for (int y = 0; y < result.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAbs(qRed(pixel) - tr) <= fuzz &&
                qAbs(qGreen(pixel) - tg) <= fuzz &&
                qAbs(qBlue(pixel) - tb) <= fuzz) {
                line[x] = qRgba(qRed(pixel), qGreen(pixel), qBlue(pixel), 0);
            }
        }
    }
    return result;
}

QImage FilterManager::pixelate(const QImage &image)
{
    if (image.isNull())
        return image;
    const int blockSize = 12;
    // Smooth downscale averages each block; FastTransformation just
    // sampled one pixel per block. Upscale stays Fast so blocks are sharp.
    QImage small = image.scaled(
        qMax(1, image.width() / blockSize),
        qMax(1, image.height() / blockSize),
        Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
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
    if (!magickImage)
        return image;
    magickImage->spread(5);
    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;
    return modifiedImage.isNull() ? image : modifiedImage;
}

QImage FilterManager::sketch(const QImage &image)
{
    Magick::Image *magickImage = d->fromQtImage(image);
    if (!magickImage)
        return image;
    QScopedPointer<Magick::Image> savedAlpha(d->saveAlpha(magickImage, image));
    magickImage->edge(1.0);
    magickImage->negate();
    // negate() also inverts alpha; restore the original opacity.
    d->restoreAlpha(magickImage, savedAlpha.data());
    QImage modifiedImage = d->toQtImage(magickImage);
    delete magickImage;
    return modifiedImage.isNull() ? image : modifiedImage;
}

FilterManager::FilterManager()
    : d(new FilterManagerPrivate)
{
    Magick::InitializeMagick(qApp->applicationDirPath().toLocal8Bit());
}
