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

// StampTool - Clone an area of an image and paint it over the image.

#include "StampTool.h"
#include "PaintWidget.h"

#include <QPainter>
#include <QtMath>
#include <QMessageBox>

class StampToolPrivate
{
public:
    StampToolPrivate()
    {
        primaryPen = QPen(QBrush(), 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        secondaryPen = QPen(QBrush(), 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        mouseButton = Qt::NoButton;
        radius = 10;
        pressure = 10;
        step = 1;
        fixed = false;
        precise = false;
        diffuse = false;
        selectMode = false;
        pressSelectMode = false;
        selectPos = QPoint(0,0);
        offset = QPoint(0,0);
        firstRun = true;
        opacity = 1.0f;
    }
    QPoint lastPos;
    QPen primaryPen;
    QPen secondaryPen;
    Qt::MouseButton mouseButton;
    int radius;
    int pressure;
    int step;
    bool fixed;
    bool precise;
    bool diffuse;
    bool selectMode;
    bool pressSelectMode;
    bool firstRun;
    QPoint selectPos;
    QPoint offset;
    float opacity;
    QImage origin;
};

StampTool::StampTool(QObject *parent)
    : Tool(parent)
    , d(new StampToolPrivate){}

StampTool::~StampTool()
{
    delete d;
}

void StampTool::setPrimaryColor(const QColor &color)
{
    d->primaryPen.setColor(color);
}

QColor StampTool::primaryColor() const
{
    return d->primaryPen.color();
}

void StampTool::setSecondaryColor(const QColor &color)
{
    d->secondaryPen.setColor(color);
}

QColor StampTool::secondaryColor() const
{
    return d->secondaryPen.color();
}

void StampTool::setRadius(int radius)
{
    d->radius = radius;
    emit cursorChanged(getCursor());
}

void StampTool::setPressure(int pressure)
{
    d->pressure = pressure;
}

void StampTool::setStep(int step)
{
    d->step = step;
}

void StampTool::setFixed(bool fixed)
{
    d->fixed = fixed;
}

void StampTool::setPrecise(bool precise)
{
    d->precise = precise;
}

void StampTool::setDiffuse(bool diffuse)
{
    d->diffuse = diffuse;
}

void StampTool::setCapStyle(Qt::PenCapStyle capStyle)
{
    d->primaryPen.setCapStyle(capStyle);
    d->secondaryPen.setCapStyle(capStyle);
}

void StampTool::reset()
{
    d->selectMode = false;
    d->selectPos = QPoint(0, 0);
    d->offset = QPoint(0, 0);
    d->firstRun = true;
    d->origin = QImage();
}

QCursor StampTool::getCursor()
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

void StampTool::onMousePress(const QPoint &pos, Qt::MouseButton button)
{
    d->pressSelectMode = d->selectMode;
    if(d->firstRun == true)
    {
        QMessageBox msgBox;
        msgBox.setWindowTitle("CloneStamp Tool");
        msgBox.setText("Use [CTRL+left click] to select clone area.");
        msgBox.exec();
    }
    if(d->firstRun == false)
    {
        Q_UNUSED(button);
        d->lastPos = pos;
        d->mouseButton = button;
        d->opacity = d->pressure / 10.0f;

        if(d->selectMode)
        {
            d->selectPos = pos;
        }
        else
        {
            if(d->selectPos.x() >= 0 || d->fixed)
                d->offset = pos - d->selectPos;
            else
                d->selectPos = pos - d->offset;

            if (m_paintDevice) {
                const QImage *image = dynamic_cast<QImage*>(m_paintDevice);
                d->origin = *image;
                onMouseMove(pos);
            }
        }
    }
}

void StampTool::onMouseMove(const QPoint &pos)
{
    if (d->selectMode || d->mouseButton == Qt::NoButton || d->origin.isNull())
        return;
    if (m_paintDevice)
    {
        const QImage *image = dynamic_cast<QImage*>(m_paintDevice);
        QImage surface = QImage(image->size(), QImage::Format_ARGB32_Premultiplied);
        QPainter cursor(&surface);
        cursor.setCompositionMode(QPainter::CompositionMode_Source);
        cursor.fillRect(surface.rect(), Qt::transparent);

        QPen pen = QPen(QBrush(), 1, Qt::DashLine);
        pen.setColor(Qt::gray);
        cursor.setPen(pen);
        cursor.drawEllipse(pos - d->offset, 5, 5);

        if(d->fixed)
        {
            QPoint diff = d->lastPos-pos;
            float len = qSqrt(diff.x()*diff.x() + diff.y()*diff.y());
            if(len >= d->step || len == 0)
            {
                d->lastPos = pos;
            }
            else
            {
                return;
            }
        }

        QPainter painter(m_paintDevice);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setOpacity(d->opacity);

        QPixmap pixmap(QSize(d->radius,d->radius));
        pixmap.fill(Qt::transparent);
        QPainter painterPix(&pixmap);
        painterPix.setRenderHint(QPainter::Antialiasing);

        QPoint base;
        if(d->fixed)
        {
            base = d->selectPos;
        }
        else
        {
            base = pos - d->offset;
        }

        for(int i=-d->radius/2; i < d->radius/2;i++)
        {
            for(int j=-d->radius/2; j < d->radius/2;j++)
            {
                if(d->diffuse && (float)rand()/(float)RAND_MAX > 0.5f)
                    continue;

                if(base.x() + i < 0 || base.y() + j < 0)
                    continue;

                if(base.x() + i >= d->origin.width() || base.y() + j >= d->origin.height())
                    continue;

                if(i*i + j*j > d->radius*d->radius/4)
                    continue;
                pen.setColor(d->origin.pixel(base.x() + i,base.y() + j));
                painterPix.setPen(pen);

                if(!d->precise)
                {
                    // Continuous falloff: 1 at the centre, 0 at the rim.
                    float falloff = 1.0f - (float)(i*i + j*j) / (float)qMax(1, d->radius*d->radius/4);
                    painterPix.setOpacity(qMax(0.0f, falloff));
                }
                else
                {
                    painterPix.setOpacity(1.f);
                }
                painterPix.drawPoint(i+d->radius/2, j+d->radius/2);
            }
        }
        painter.drawPixmap(pos.x()-d->radius/2, pos.y()-d->radius/2, pixmap);

        {
            int half = d->radius / 2 + 1;
            QRect dirty = QRect(pos, pos).adjusted(-half, -half, half, half);
            emit painted(m_paintDevice, dirty);
            emit overlaid(m_paintDevice, surface, QPainter::CompositionMode_SourceOver, dirty);
        }
    }
}

void StampTool::onMouseRelease(const QPoint &pos)
{
    Q_UNUSED(pos);
    d->mouseButton = Qt::NoButton;
    if(!d->pressSelectMode && !d->fixed)
        d->selectPos.setX(-1);

    emit painted(m_paintDevice);
}

void StampTool::onKeyPressed(QKeyEvent * keyEvent)
{
    if(keyEvent->key() == Qt::Key_Control)
    {
        d->selectMode = true;
        d->firstRun = false;
        emit cursorChanged(Qt::ArrowCursor);
    }
}

void StampTool::onKeyReleased(QKeyEvent * keyEvent)
{
    if(keyEvent->key() == Qt::Key_Control)
    {
        d->selectMode = false;
        emit cursorChanged(getCursor());
    }
}
