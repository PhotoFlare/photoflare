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

// Generic Tool class. All Tools will extend this class.

#include "Tool.h"
#include <QPainter>
#include <QPixmap>

Tool::Tool(QObject *parent)
    : QObject(parent)
    , m_paintDevice(nullptr){}

Tool::~Tool()
{
}

void Tool::setPaintDevice(QPaintDevice *paintDevice)
{
    m_paintDevice = paintDevice;
    emit cursorChanged(getCursor());
}

QPaintDevice *Tool::paintDevice() const
{
    return m_paintDevice;
}

void Tool::setScale(float scale)
{
    m_scale = scale;
    emit cursorChanged(getCursor());
}

void Tool::disconnect()
{
}

void Tool::onMousePress(const QPoint &pos, Qt::MouseButton button)
{
    Q_UNUSED(pos);
    Q_UNUSED(button);
}

void Tool::onMouseMove(const QPoint &pos)
{
    Q_UNUSED(pos);
}

void Tool::onMouseRelease(const QPoint &pos)
{
    Q_UNUSED(pos);
}

void Tool::onKeyPressed(QKeyEvent * keyEvent)
{
    Q_UNUSED(keyEvent);
}

void Tool::onKeyReleased(QKeyEvent * keyEvent)
{
    Q_UNUSED(keyEvent);
}

QCursor Tool::getCursor()
{
    return Qt::ArrowCursor;
}

QCursor Tool::brushCursor(int logicalDiameter, bool square)
{
    const int logical = qMax(1, logicalDiameter);
    const qreal dpr = qApp->devicePixelRatio();
    // The pixmap must hold logical*dpr physical pixels and then be tagged
    // with that dpr, so its logical size -- the size the cursor is shown
    // at -- equals the requested diameter. The previous per-tool code
    // created a logical-sized pixmap and then tagged it with the dpr,
    // which halved the displayed cursor on a Retina (dpr 2) display.
    const int physical = qMax(1, qRound(logical * dpr));
    QPixmap pixmap(QSize(physical, physical));
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    QPen pen = QPen(QBrush(), (square ? 1.5 : 1.0) * dpr, Qt::DashLine);
    pen.setColor(Qt::gray);
    painter.setPen(pen);
    if (square)
        painter.drawRect(QRectF(0, 0, physical, physical));
    else
        painter.drawEllipse(QRectF(0, 0, physical, physical));
    painter.end();
    pixmap.setDevicePixelRatio(dpr);
    return QCursor(pixmap);
}
