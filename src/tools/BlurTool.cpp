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

// BlurTool - Blur while dragging the mouse.

#include "BlurTool.h"
#include "PaintWidget.h"

#include <QPainter>
#include <QImage>

namespace {

// Blend two straight-alpha colours by weight (0 = dst, 1 = src).
// The blend is done in premultiplied space: averaging the RGB channels
// independently lets transparent black (0,0,0,0) leak into
// semi-transparent pixels and darkens/saturates them.
QRgb blendPremultiplied(QRgb src, QRgb dst, float weight)
{
    const float srcAlpha = qAlpha(src) / 255.0f;
    const float dstAlpha = qAlpha(dst) / 255.0f;
    const float outAlpha = srcAlpha * weight + dstAlpha * (1.0f - weight);
    if (outAlpha <= 0.0f)
        return qRgba(0, 0, 0, 0);

    const int r = qBound(0, int((qRed(src) * srcAlpha * weight
                                  + qRed(dst) * dstAlpha * (1.0f - weight)) / outAlpha + 0.5f), 255);
    const int g = qBound(0, int((qGreen(src) * srcAlpha * weight
                                  + qGreen(dst) * dstAlpha * (1.0f - weight)) / outAlpha + 0.5f), 255);
    const int b = qBound(0, int((qBlue(src) * srcAlpha * weight
                                  + qBlue(dst) * dstAlpha * (1.0f - weight)) / outAlpha + 0.5f), 255);
    return qRgba(r, g, b, int(outAlpha * 255.0f + 0.5f));
}

} // namespace

class BlurToolPrivate
{
public:
    BlurToolPrivate()
    {
        primaryPen = QPen(QBrush(), 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        secondaryPen = QPen(QBrush(), 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    }
    QPoint lastPos;
    QPen primaryPen;
    QPen secondaryPen;
    int radius;
    int pressure;
    QImage origin;
};

BlurTool::BlurTool(QObject *parent)
    : Tool(parent)
    , d(new BlurToolPrivate){}

BlurTool::~BlurTool()
{
    delete d;
}

void BlurTool::setPrimaryColor(const QColor &color)
{
    d->primaryPen.setColor(color);
}

QColor BlurTool::primaryColor() const
{
    return d->primaryPen.color();
}

void BlurTool::setSecondaryColor(const QColor &color)
{
    d->secondaryPen.setColor(color);
}

QColor BlurTool::secondaryColor() const
{
    return d->secondaryPen.color();
}

void BlurTool::setRadius(int radius)
{
    d->radius = radius;
    emit cursorChanged(getCursor());
}

void BlurTool::setPressure(int pressure)
{
    d->pressure = pressure;
}

void BlurTool::setCapStyle(Qt::PenCapStyle capStyle)
{
    d->primaryPen.setCapStyle(capStyle);
    d->secondaryPen.setCapStyle(capStyle);
}

QCursor BlurTool::getCursor()
{
    int width = d->radius * m_scale;
    if(width < 5)
        width = 5;
    QPixmap pixmap(QSize(width,width));
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    QPen pen = QPen(QBrush(), 1, Qt::DashLine);
    pen.setColor(Qt::gray);
    painter.setPen(pen);

    painter.drawEllipse(pixmap.rect());
    pixmap.setDevicePixelRatio(qApp->devicePixelRatio());
    return QCursor(pixmap);
}

void BlurTool::onMousePress(const QPoint &pos, Qt::MouseButton button)
{
    Q_UNUSED(button);
    d->lastPos = pos;
    const QImage *image = dynamic_cast<QImage*>(m_paintDevice);
    d->origin = *image;
    onMouseMove(pos);
}

void BlurTool::onMouseMove(const QPoint &pos)
{
    QImage *image = dynamic_cast<QImage*>(m_paintDevice);
    if (!image)
        return;

    const int r = d->radius;
    const int half = r / 2;
    if (half <= 0)
        return;
    const int kernel = 2; // blur radius, as before
    const int destX = pos.x() - half;
    const int destY = pos.y() - half;

    // Work on copies in straight-alpha format. The previous implementation
    // drew falloff-opacity points onto a transparent pixmap, blurred that
    // (spreading transparent black into the colours) and composited the
    // result back over the canvas on every mouse move, which pumped the
    // alpha of semi-transparent pixels up and made light colours look
    // more saturated the more they were blurred.
    QImage patch = image->copy(destX, destY, r, r)
                       .convertToFormat(QImage::Format_ARGB32);
    const int patchX = qMax(0, destX);
    const int patchY = qMax(0, destY);

    // Source pixels including a kernel-sized margin around the patch.
    const QImage source = image->copy(destX - kernel, destY - kernel,
                                      r + 2 * kernel, r + 2 * kernel)
                              .convertToFormat(QImage::Format_ARGB32);
    const int sourceX = qMax(0, destX - kernel);
    const int sourceY = qMax(0, destY - kernel);

    // pressure 1-10 -> strength 0.05 - 0.50, as before
    const float strength = d->pressure / 20.0f;

    for (int y = 0; y < patch.height(); ++y) {
        for (int x = 0; x < patch.width(); ++x) {
            const int canvasX = patchX + x;
            const int canvasY = patchY + y;
            const int dx = canvasX - pos.x();
            const int dy = canvasY - pos.y();
            const int distSq = dx * dx + dy * dy;
            if (distSq > half * half)
                continue;

            // Premultiplied box average of the neighbourhood, so
            // transparent pixels dilute alpha without leaking black.
            float sumR = 0.0f, sumG = 0.0f, sumB = 0.0f, sumA = 0.0f;
            int count = 0;
            for (int ky = -kernel; ky <= kernel; ++ky) {
                for (int kx = -kernel; kx <= kernel; ++kx) {
                    const int sx = qBound(0, canvasX + kx - sourceX, source.width() - 1);
                    const int sy = qBound(0, canvasY + ky - sourceY, source.height() - 1);
                    const QRgb pixel = source.pixel(sx, sy);
                    const float a = qAlpha(pixel) / 255.0f;
                    sumR += qRed(pixel) * a;
                    sumG += qGreen(pixel) * a;
                    sumB += qBlue(pixel) * a;
                    sumA += qAlpha(pixel);
                    ++count;
                }
            }
            const float avgA = sumA / count;
            QRgb blurred = qRgba(0, 0, 0, 0);
            if (avgA > 0.0f) {
                blurred = qRgba(qBound(0, int(sumR / count * 255.0f / avgA + 0.5f), 255),
                                qBound(0, int(sumG / count * 255.0f / avgA + 0.5f), 255),
                                qBound(0, int(sumB / count * 255.0f / avgA + 0.5f), 255),
                                int(avgA + 0.5f));
            }

            const float falloff = 1.0f - float(distSq) / float(half * half);
            patch.setPixel(x, y, blendPremultiplied(blurred, patch.pixel(x, y),
                                                    strength * falloff));
        }
    }

    // The patch already holds the final pixel values; write it with
    // CompositionMode_Source instead of compositing over the canvas.
    QPainter painter(image);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.drawImage(patchX, patchY, patch);
    painter.end();

    emit painted(m_paintDevice, QRect(pos, pos).adjusted(-half - 1, -half - 1, half + 1, half + 1));
}
