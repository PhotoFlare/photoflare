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

#ifndef PAINTWIDGET_H
#define PAINTWIDGET_H

#include <QGraphicsView>

#include "RulerWidget.h"

class PaintWidgetPrivate;
class QPainterPath;
class QProgressIndicator;
class Tool;

class PaintWidget : public QGraphicsView
{
    friend class PaintWidgetPrivate;
    Q_OBJECT

public:
    /*!
     * Constructs the widget that contains an image loaded from imagePath
     */
    PaintWidget(const QString &imagePath, QWidget *parent = nullptr);
    /*!
     * Constructs the widget from an image the caller has already decoded from imagePath
     */
    PaintWidget(const QString &imagePath, const QImage &image, const QByteArray &exif, QWidget *parent = nullptr);
    /*!
     * Constructs the widget that contains an empty image with passed size
     */
    PaintWidget(const QSize &imageSize, const QColor &bgcolor, QWidget *parent = nullptr);
    ~PaintWidget();

    void setPaintTool(Tool *tool);
    void setImageOriginal(const QImage &image);
    void setImage(const QImage &image);
    QImage image() const;
    void onCursorChanged(QCursor cursor);
    void onSelectionChanged(QPolygon poly);
    void setImagePath(QString path);
    QString imagePath() const;
    QByteArray exifBlob() const;
    QString exifString() const;
    void autoScale();
    void setScale(const QString &scale);
    float getScale();
    void undo();
    void redo();
    void revert();
    int undoCount();
    bool isUndoEnabled();
    bool isRedoEnabled();
    void clearUndoHistory();
    void setSelectionVisible(bool visible);
    QPolygon selection();
    // True when the polygon is exactly the four corners of its bounding
    // rect (any starting corner / closing point), i.e. a plain rectangle
    // selection rather than a lasso/ellipse/wand shape.
    static bool isRectSelection(const QPolygon &selection);
    // Clip path covering the selected pixels. Selection vertices are pixel
    // coordinates, so a path through the vertices alone would cut off the
    // right column and bottom row; rectangles use x+w/y+h bounds and other
    // shapes are expanded 0.5px outward.
    static QPainterPath selectionClipPath(const QPolygon &selection);
    // Bumped whenever the image content changes; async workers capture it
    // and discard their result if the canvas moved on meanwhile.
    quint64 imageGeneration() const;
    bool isSelectionVisible();
    void setHotspotVisble(bool visible);
    void clearStrokeSnapshot();
    void selectAll();
    void showProgressIndicator(bool visible);
    void showGrid(int width);
    bool isGridEnabled();
    int gridWidth() const;
    void showRulers(bool visible);
    bool isRulersVisible() const;
    void setRulerUnit(RulerWidget::Unit unit);
signals:
    // Temporary signal to inform UI that user painted something.
    void contentChanged();

    void zoomChanged(float scale);
    void selectionChanged(bool visible);

protected:
    void wheelEvent(QWheelEvent *event);
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void drawForeground(QPainter *painter, const QRectF &rect) override;
    void leaveEvent(QEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    PaintWidgetPrivate *d;
    quint64 m_imageGeneration = 0;
    QList<QImage> historyList;
    int historyIndex;
    QProgressIndicator *progressIndicator;
    RulerWidget *m_hRuler  = nullptr;
    RulerWidget *m_vRuler  = nullptr;
    QWidget     *m_rulerCorner = nullptr;

    void updateRulers();

private slots:
    void onContentChanged();
    void init();
};

#endif // PAINTWIDGET_H
