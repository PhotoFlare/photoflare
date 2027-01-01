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

#ifndef ERASERTOOL_H
#define ERASERTOOL_H

#include "Tool.h"

class EraserToolPrivate;

class EraserTool : public Tool
{
public:
    EraserTool(QObject *parent = nullptr);
    ~EraserTool() override;

    void setWidth(int width);
    int width() const;
    void setCapStyle(Qt::PenCapStyle capStyle);
    Qt::PenCapStyle capStyle() const;
    void onMousePress(const QPoint &pos, Qt::MouseButton button) override;
    void onMouseMove(const QPoint &pos) override;
    void onMouseRelease(const QPoint &pos) override;
    QCursor getCursor() override;

public slots:
    void setSecondaryColor(const QColor &color);

private:
    EraserToolPrivate *d;
};

#endif // ERASERTOOL_H
