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

// PointerTool - Selection and cropping, filling Rectangle

#include "PointerTool.h"

#include <QApplication>
#include <QClipboard>
#include <QPainter>
#include <QMenu>
#include <QtMath>

#include "../Settings.h"

//#include <QDebug>

enum SelectionMode {SELECT, HAND, RESIZE, STROKE, FILL, MOVE};
enum Corner {TOP_LEFT, TOP_RIGHT, BOTTOM_RIGHT, BOTTOM_LEFT, TOP_EDGE, RIGHT_EDGE, BOTTOM_EDGE, LEFT_EDGE};
enum OverlayHandle { OV_NONE, OV_BODY, OV_CORNER_TL, OV_CORNER_TR, OV_CORNER_BR, OV_CORNER_BL, OV_ROTATE };

class PointerToolPrivate
{
public:
    PointerToolPrivate()
    {
        selectionMode = SELECT;
        fillColor = Qt::white;
    }
    QPoint firstPos;
    QPoint secondPos;
    QPoint dragAnchor;
    QPoint moveStartFirst;
    QPoint moveStartSecond;
    SelectionMode selectionMode;
    bool fillEnabled = false;
    bool strokeEnabled = false;
    int strokeWidth = 1;
    QImage image;
    QPoint imagePos;
    QRect topLeftCorner;
    QRect topRightCorner;
    QRect bottomRightCorner;
    QRect bottomLeftCorner;
    QRect topEdge;
    QRect rightEdge;
    QRect bottomEdge;
    QRect leftEdge;
    Corner corner;
    QColor fillColor;
    QColor strokeColor;
    PointerTool::SelectionShape selectionShape = PointerTool::RECT;
    QPolygon lassoPolygon;           // accumulated freehand points
    QPolygon lassoStartPolygon;      // copy at drag start for MOVE mode
    QRect    resizeStartRect;        // selection bounds at the start of a corner-drag resize
    QPolygon resizeStartLasso;       // lasso polygon at the start of a corner-drag resize
    QPoint   resizeGrabOffset;       // dragged edge minus cursor at grab time (no jump/overshoot)
    QRect    resizeCurrentRect;      // normalised selection bounds during a corner-drag resize
    // Paste overlay transform state
    int    overlayRotation = 0;      // degrees
    double overlayScale    = 1.0;
    OverlayHandle activeHandle = OV_NONE;
    QPointF dragStartImagePos;
    double  dragStartScale    = 1.0;
    int     dragStartRotation = 0;
    QPointF dragStartCanvasPos;
    bool overlayJustCommitted = false; // suppress selection clear on the paired MouseRelease
    // Last cursor emitted via cursorChanged(). PaintWidget's view-level mouse
    // move handler calls Tool::getCursor() as a fallback after each move —
    // caching here means that fallback reflects the current hover/resize
    // state instead of stomping it back to the default arrow cursor.
    QCursor currentCursor = Qt::ArrowCursor;
};

static void clearCornerRects(PointerToolPrivate *d)
{
    d->topLeftCorner     = QRect();
    d->topRightCorner    = QRect();
    d->bottomRightCorner = QRect();
    d->bottomLeftCorner  = QRect();
    d->topEdge           = QRect();
    d->rightEdge         = QRect();
    d->bottomEdge        = QRect();
    d->leftEdge          = QRect();
}

static QPolygon makeEllipsePolygon(const QPoint &topLeft, const QPoint &bottomRight, int steps = 64)
{
    QRect bounds = QRect(topLeft, bottomRight).normalized();
    QPolygon poly;
    poly.reserve(steps);
    // Exact centre/radius: bounds.center() truncates to int and
    // width()/2.0 adds half a pixel (width is right-left+1), which
    // shifted the ellipse by up to a pixel on one side.
    const double cx = (bounds.left() + bounds.right())  / 2.0;
    const double cy = (bounds.top()  + bounds.bottom()) / 2.0;
    const double rx = (bounds.right()  - bounds.left()) / 2.0;
    const double ry = (bounds.bottom() - bounds.top())  / 2.0;
    for (int i = 0; i < steps; ++i) {
        double angle = 2.0 * M_PI * i / steps;
        poly << QPoint(qRound(cx + rx * qCos(angle)),
                       qRound(cy + ry * qSin(angle)));
    }
    return poly;
}

// Corner hotspot size in canvas pixels for a constant on-screen size:
// target screen pixels divided by the zoom scale. The old three buckets
// (20/50/100 canvas px) made hotspots huge on screen at high zoom
// (20 canvas px at 8x = 160 screen px) and tiny at low zoom (100 canvas
// px at 0.125x = 12.5 screen px). 48 screen px preserves the previous
// nominal size at 100% zoom (was 50). computeCornerRects() additionally
// clamps this to at most half the selection so opposite corners never
// overlap. NOTE: PaintWidget still draws the hotspots with the old
// bucket sizes; it should adopt this same formula.
static int selectionCornerSize(float scale)
{
    if (!(scale > 0.0f))
        scale = 1.0f;
    return qMax(1, qRound(48.0f / qBound(0.01f, scale, 100.0f)));
}

// Fills in the four corner hotspot squares (cornerSize x cornerSize) plus
// four edge hit-test strips that span the entire bounding-box edge between
// the corners (not just a small handle at the midpoint) so the selection
// border itself is draggable to resize a single dimension. Shape-agnostic:
// works for rect, ellipse and lasso selections since they all track a
// bounding box in firstPos/secondPos.
static void computeCornerRects(const QPoint &topLeft, const QPoint &bottomRight, int cornerSize,
                                QRect &tl, QRect &tr, QRect &br, QRect &bl,
                                QRect &top, QRect &right, QRect &bottom, QRect &left)
{
    // Never let opposite corner hotspots overlap (or swallow the whole
    // selection, leaving no MOVE area) on small selections.
    const int selWidth  = bottomRight.x() - topLeft.x() + 1;
    const int selHeight = bottomRight.y() - topLeft.y() + 1;
    cornerSize = qBound(1, cornerSize, qMax(1, qMin(selWidth, selHeight) / 2));
    tl = QRect(topLeft.x(),                  topLeft.y(),                  cornerSize, cornerSize);
    tr = QRect(bottomRight.x() - cornerSize, topLeft.y(),                  cornerSize, cornerSize);
    br = QRect(bottomRight.x() - cornerSize, bottomRight.y() - cornerSize, cornerSize, cornerSize);
    bl = QRect(topLeft.x(),                  bottomRight.y() - cornerSize, cornerSize, cornerSize);

    // Hit-test strips along each edge, excluding the corner zones, centred
    // on the border line so the visible selection outline itself is the
    // resize handle — no separate midpoint square is drawn.
    const int edgeThickness = qMax(1, cornerSize / 2); // min 1: 4 canvas px is huge on screen at high zoom
    const int innerLeft   = topLeft.x() + cornerSize;
    const int innerRight  = bottomRight.x() - cornerSize;
    const int innerTop    = topLeft.y() + cornerSize;
    const int innerBottom = bottomRight.y() - cornerSize;

    top    = QRect(innerLeft, topLeft.y() - edgeThickness / 2,     qMax(0, innerRight - innerLeft), edgeThickness);
    bottom = QRect(innerLeft, bottomRight.y() - edgeThickness / 2, qMax(0, innerRight - innerLeft), edgeThickness);
    left   = QRect(topLeft.x() - edgeThickness / 2,     innerTop, edgeThickness, qMax(0, innerBottom - innerTop));
    right  = QRect(bottomRight.x() - edgeThickness / 2, innerTop, edgeThickness, qMax(0, innerBottom - innerTop));
}

// Maps every point of poly from the fromRect coordinate space into the
// toRect coordinate space (independent X/Y scale + translate). Used to
// resize an arbitrary lasso polygon by dragging a bounding-box corner
// handle, the same way a rect or ellipse selection is resized.
static QPolygon mapPolygonToRect(const QPolygon &poly, const QRect &fromRect, const QRect &toRect)
{
    if (poly.isEmpty())
        return poly;
    const double fromW = fromRect.right()  - fromRect.left();
    const double fromH = fromRect.bottom() - fromRect.top();
    if (qFuzzyIsNull(fromW) || qFuzzyIsNull(fromH))
        return poly;
    const double sx = (toRect.right()  - toRect.left()) / fromW;
    const double sy = (toRect.bottom() - toRect.top())  / fromH;
    QPolygon result;
    result.reserve(poly.size());
    for (const QPoint &p : poly)
    {
        const double nx = toRect.left() + (p.x() - fromRect.left()) * sx;
        const double ny = toRect.top()  + (p.y() - fromRect.top())  * sy;
        result << QPoint(qRound(nx), qRound(ny));
    }
    return result;
}

// Returns the canvas-space centre of the pasted overlay (after scale, before rotation it's
// still the same — rotation is around this point).
static QPointF overlayCenter(const QPoint &imagePos, const QImage &image)
{
    return QPointF(imagePos.x() + image.width()  / 2.0,
                   imagePos.y() + image.height() / 2.0);
}

// Build the full transform that maps local image coords -> canvas coords.
static QTransform overlayTransform(const QPoint &imagePos, const QImage &image,
                                    int rotation, double scale)
{
    const QPointF c = overlayCenter(imagePos, image);
    QTransform t;
    t.translate(c.x(), c.y());
    t.rotate(rotation);
    t.scale(scale, scale);
    return t;
}

// Canvas-space positions of the four corners and the rotate handle.
struct OverlayHandles {
    QPointF tl, tr, br, bl, rot;
};

// handleRadius: half-size of handles in canvas pixels. Scale-dependent — caller computes:
//   (m_scale > 1.0f) ? 10 : (m_scale < 0.5f ? 40 : 20)
static OverlayHandles computeHandles(const QPoint &imagePos, const QImage &image,
                                      int rotation, double scale, int handleRadius)
{
    const double hw = image.width()  / 2.0;
    const double hh = image.height() / 2.0;
    // Rotate handle sits above the top edge; keep a comfortable gap regardless of overlayScale
    const double rotGap = qMax(24.0, handleRadius / qMax(scale, 0.01));
    const double rotOffset = hh + rotGap + handleRadius / qMax(scale, 0.01);

    QTransform t = overlayTransform(imagePos, image, rotation, scale);
    OverlayHandles h;
    h.tl  = t.map(QPointF(-hw, -hh));
    h.tr  = t.map(QPointF( hw, -hh));
    h.br  = t.map(QPointF( hw,  hh));
    h.bl  = t.map(QPointF(-hw,  hh));
    h.rot = t.map(QPointF(  0, -rotOffset));
    return h;
}

static bool hitHandle(const QPointF &pos, const QPointF &handle, int handleRadius)
{
    return (pos - handle).manhattanLength() < handleRadius * 1.5;
}

static OverlayHandle hitTestOverlay(const QPoint &pos, const QPoint &imagePos,
                                     const QImage &image, int rotation, double scale,
                                     int handleRadius)
{
    const OverlayHandles h = computeHandles(imagePos, image, rotation, scale, handleRadius);
    const QPointF p(pos);
    if (hitHandle(p, h.rot, handleRadius)) return OV_ROTATE;
    if (hitHandle(p, h.tl,  handleRadius)) return OV_CORNER_TL;
    if (hitHandle(p, h.tr,  handleRadius)) return OV_CORNER_TR;
    if (hitHandle(p, h.br,  handleRadius)) return OV_CORNER_BR;
    if (hitHandle(p, h.bl,  handleRadius)) return OV_CORNER_BL;
    // Check if inside image body using inverse transform
    QTransform t = overlayTransform(imagePos, image, rotation, scale);
    bool ok = false;
    QTransform inv = t.inverted(&ok);
    if (ok) {
        QPointF local = inv.map(p);
        const double hw = image.width()  / 2.0;
        const double hh = image.height() / 2.0;
        if (local.x() >= -hw && local.x() <= hw &&
            local.y() >= -hh && local.y() <= hh)
            return OV_BODY;
    }
    return OV_NONE;
}

static QImage buildOverlaySurface(const QImage &src, const QPoint &imagePos,
                                   int rotation, double scale,
                                   const QSize &canvasSize, float dashWidth,
                                   int handleRadius)
{
    QImage surface(canvasSize, QImage::Format_ARGB32_Premultiplied);
    QPainter p(&surface);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(surface.rect(), Qt::transparent);

    // Draw image with transform
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QTransform t = overlayTransform(imagePos, src, rotation, scale);
    p.setTransform(t);
    // QPointF with /2.0: integer division shifted odd-sized images by
    // half a pixel against the border/handles (which use exact halves).
    p.drawImage(QPointF(-src.width() / 2.0, -src.height() / 2.0), src);
    p.restore();

    // Draw dashed border
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setTransform(t);
    QPen borderPen(QBrush(), dashWidth, Qt::DashLine);
    borderPen.setColor(QColor(0x00, 0xad, 0xee));
    p.setPen(borderPen);
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(-src.width() / 2.0, -src.height() / 2.0, src.width(), src.height()));
    p.restore();

    // Draw handles in canvas space (after computing their canvas positions)
    const OverlayHandles h = computeHandles(imagePos, src, rotation, scale, handleRadius);
    p.setRenderHint(QPainter::Antialiasing);
    const int r = handleRadius;

    // Draw line from top-centre to rotate handle
    const QPointF topCentre = overlayTransform(imagePos, src, rotation, scale).map(QPointF(0, -src.height() / 2.0));
    p.setPen(QPen(QColor(0x00, 0xad, 0xee), 1));
    p.drawLine(topCentre, h.rot);

    // Corner scale handles — white solid then gray dashed, matching selection hotspots
    const QPointF corners[4] = { h.tl, h.tr, h.br, h.bl };
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 1.5, Qt::SolidLine));
    for (const QPointF &c : corners)
        p.drawRect(QRectF(c.x() - r, c.y() - r, r * 2, r * 2));
    p.setPen(QPen(Qt::gray, 1.5, Qt::DashLine));
    for (const QPointF &c : corners)
        p.drawRect(QRectF(c.x() - r, c.y() - r, r * 2, r * 2));

    // Rotate handle (circle)
    p.setBrush(QColor(0x00, 0xad, 0xee));
    p.drawEllipse(h.rot, r, r);

    p.end();
    return surface;
}

PointerTool::PointerTool(QObject *parent)
    : Tool(parent)
    , d(new PointerToolPrivate)
{
    this->setObjectName("PointerTool");
    setupRightClickMenu(false);
}

PointerTool::~PointerTool()
{
    delete d;
}

QCursor PointerTool::getCursor()
{
    return d->currentCursor;
}

// Emits cursorChanged() and also caches the cursor on d->currentCursor.
// PaintWidget's view-level mouse-move handler calls Tool::getCursor() as a
// fallback after every move; because PointerTool is a singleton shared by
// every tab, PaintWidget::setPaintTool() disconnects *all* receivers of
// cursorChanged() (via disconnect(tool, &Tool::cursorChanged, nullptr,
// nullptr)) whenever a tab is (re)activated. A signal-based cache would be
// wiped out by that disconnect, so the cache is updated here via a plain
// function call instead.
void PointerTool::updateCursor(const QCursor &cursor)
{
    d->currentCursor = cursor;
    emit cursorChanged(cursor);
}

void PointerTool::onCrop()
{
    QRect rect;
    QPolygon maskPoly;
    if (d->selectionShape == PointerTool::LASSO) {
        maskPoly = d->lassoPolygon;
        rect = maskPoly.boundingRect();
    } else {
        rect = QRect(d->firstPos, d->secondPos).normalized();
        maskPoly = (d->selectionShape == PointerTool::ELLIPSE)
            ? makeEllipsePolygon(d->firstPos, d->secondPos)
            : QPolygon();
    }
    d->secondPos = d->firstPos;
    d->lassoPolygon.clear();
    clearCornerRects(d);
    emit selectionChanged(QPolygon());
    emit crop(rect, maskPoly);
}

void PointerTool::onStrokeRect()
{
    QRect rect;
    QPolygon maskPoly;
    if (d->selectionShape == PointerTool::LASSO) {
        maskPoly = d->lassoPolygon;
        rect = maskPoly.boundingRect();
    } else {
        rect = QRect(d->firstPos, d->secondPos).normalized();
        maskPoly = (d->selectionShape == PointerTool::ELLIPSE)
            ? makeEllipsePolygon(d->firstPos, d->secondPos)
            : QPolygon();
    }
    const QColor strokeColor = d->fillColor;
    const int strokeWidth = d->strokeWidth;
    d->secondPos = d->firstPos;
    d->lassoPolygon.clear();
    clearCornerRects(d);
    emit selectionChanged(QPolygon());
    emit strokeRect(rect, strokeColor, strokeWidth, maskPoly);
}

void PointerTool::onFillRect()
{
    QRect rect;
    QPolygon maskPoly;
    if (d->selectionShape == PointerTool::LASSO) {
        maskPoly = d->lassoPolygon;
        rect = maskPoly.boundingRect();
    } else {
        rect = QRect(d->firstPos, d->secondPos).normalized();
        maskPoly = (d->selectionShape == PointerTool::ELLIPSE)
            ? makeEllipsePolygon(d->firstPos, d->secondPos)
            : QPolygon();
    }
    const QColor fillColor = d->fillColor;
    d->secondPos = d->firstPos;
    d->lassoPolygon.clear();
    clearCornerRects(d);
    emit selectionChanged(QPolygon());
    emit fillRect(rect, fillColor, maskPoly);
}

void PointerTool::setFillColor(const QColor &color)
{
    d->fillColor=color;
}

void PointerTool::restoreSelection(const QPolygon &poly)
{
    const int cornerSize = selectionCornerSize(m_scale);
    d->lassoPolygon.clear();
    if (poly.isEmpty()) {
        d->firstPos  = QPoint();
        d->secondPos = QPoint();
        clearCornerRects(d);
    } else {
        // Bounding box drives the corner-drag hotspots for every shape —
        // rect, ellipse and lasso selections can all be resized this way.
        const QRect bb = poly.boundingRect();
        d->firstPos  = bb.topLeft();
        d->secondPos = bb.bottomRight();
        computeCornerRects(bb.topLeft(), bb.bottomRight(), cornerSize,
                            d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                            d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
        if (d->selectionShape == PointerTool::LASSO && poly.size() >= 3)
            d->lassoPolygon = poly;
    }
    // Restoring a selection (e.g. clicking the pointer tool button)
    // must not cancel an active paste overlay.
    if (d->selectionMode != HAND)
        d->selectionMode = SELECT;
}

void PointerTool::onSave()
{
    emit save();
}

void PointerTool::onSaveAs()
{
    emit saveAs();
}

void PointerTool::onClose()
{
    emit close();
}

void PointerTool::onImageSize()
{
    emit imageSize();
}

void PointerTool::onCanvasSize()
{
    emit canvasSize();
}

void PointerTool::onCopy()
{
    emit copy();
}

void PointerTool::onPaste()
{
    emit paste();
}

void PointerTool::onPasteAsNewImage()
{
    emit pasteAsNewImage();
}

void PointerTool::onUndo()
{
    emit undo();
}

void PointerTool::onRedo()
{
    emit redo();
}

void PointerTool::setOverlayImage(const QImage& image)
{
    d->selectionMode = HAND;
    d->image = image;
    d->imagePos = QPoint(0, 0);
    d->overlayRotation = 0;
    d->overlayScale    = 1.0;
    d->activeHandle    = OV_NONE;
    // Hide any existing selection marquee while the paste overlay is
    // active, and drop its hotzones/state so a click on the overlay
    // cannot be hijacked into a selection resize/move (onMousePress
    // also skips the hotzones entirely in HAND mode).
    clearCornerRects(d);
    d->firstPos  = QPoint();
    d->secondPos = QPoint();
    d->lassoPolygon.clear();
    emit selectionChanged(QPolygon());
    updateCursor(Qt::DragCopyCursor);
    const QImage *paintImage = dynamic_cast<QImage*>(m_paintDevice);
    if (paintImage) {
        float dashW    = (m_scale < 0.5f) ? 5.0f : (m_scale > 1.0f) ? 1.0f : 2.0f;
        int   handleR  = (m_scale > 1.0f) ? 10 : (m_scale < 0.5f ? 40 : 20);
        QImage surface = buildOverlaySurface(d->image, d->imagePos,
                                              d->overlayRotation, d->overlayScale,
                                              paintImage->size(), dashW, handleR);
        emit overlaid(m_paintDevice, surface, QPainter::CompositionMode_SourceOver);
    } else {
        emit overlaid(m_paintDevice, d->image, QPainter::CompositionMode_SourceOver);
    }
}

void PointerTool::onDeactivated()
{
    if (d->selectionMode == HAND && m_paintDevice && !d->image.isNull())
    {
        const QPointF c = overlayCenter(d->imagePos, d->image);
        QPainter painter(m_paintDevice);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.translate(c.x(), c.y());
        if (d->overlayRotation != 0) painter.rotate(d->overlayRotation);
        if (d->overlayScale != 1.0)  painter.scale(d->overlayScale, d->overlayScale);
        painter.drawImage(QPointF(-d->image.width() / 2.0, -d->image.height() / 2.0), d->image);
        painter.end();
        d->image = QImage();
        d->selectionMode = SELECT;
        d->firstPos  = QPoint();
        d->secondPos = QPoint();
        clearCornerRects(d);
        emit painted(m_paintDevice);
    }
}

void PointerTool::onMousePress(const QPoint &pos, Qt::MouseButton button)
{
    switch(button) {
        case Qt::LeftButton:
        {
            // While a paste overlay is active (HAND), selection hotzones
            // must not hijack the click; the overlay hit-test below is
            // the only handler. (setOverlayImage() clears the corner
            // rects too, but a selection restored afterwards must not
            // re-arm them.)
            const bool overlayActive = (d->selectionMode == HAND);
            QRect selectionRect;
            if (!overlayActive)
            {
                // Rebuild corner hit-test rects from the current selection
                // bounds before firstPos/secondPos are overwritten. This
                // keeps them in sync regardless of how the selection was
                // last set. No selection (firstPos == secondPos) clears
                // any stale hotzones instead of rebuilding a 1px one.
                selectionRect = QRect(d->firstPos, d->secondPos).normalized();
                if (d->firstPos != d->secondPos) {
                    computeCornerRects(selectionRect.topLeft(), selectionRect.bottomRight(),
                                        selectionCornerSize(m_scale),
                                        d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                                        d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
                } else {
                    clearCornerRects(d);
                }
                d->firstPos = pos;
                d->secondPos = pos;
            }

            // Corner and edge handles resize the selection's bounding box
            // regardless of shape — rect, ellipse and lasso selections are
            // all rebuilt from their original geometry mapped into the new
            // bounds.
            if (!overlayActive)
            {
                if(d->topLeftCorner.contains(pos))
                {
                    d->corner = TOP_LEFT;
                    d->selectionMode = RESIZE;
                    updateCursor(Qt::SizeFDiagCursor);
                }
                else if(d->topRightCorner.contains(pos))
                {
                    d->corner = TOP_RIGHT;
                    d->selectionMode = RESIZE;
                    updateCursor(Qt::SizeBDiagCursor);
                }
                else if(d->bottomLeftCorner.contains(pos))
                {
                    d->corner = BOTTOM_LEFT;
                    d->selectionMode = RESIZE;
                    updateCursor(Qt::SizeBDiagCursor);
                }
                else if(d->bottomRightCorner.contains(pos))
                {
                    d->corner = BOTTOM_RIGHT;
                    d->selectionMode = RESIZE;
                    updateCursor(Qt::SizeFDiagCursor);
                }
                else if(d->topEdge.contains(pos))
                {
                    d->corner = TOP_EDGE;
                    d->selectionMode = RESIZE;
                    updateCursor(Qt::SizeVerCursor);
                }
                else if(d->bottomEdge.contains(pos))
                {
                    d->corner = BOTTOM_EDGE;
                    d->selectionMode = RESIZE;
                    updateCursor(Qt::SizeVerCursor);
                }
                else if(d->leftEdge.contains(pos))
                {
                    d->corner = LEFT_EDGE;
                    d->selectionMode = RESIZE;
                    updateCursor(Qt::SizeHorCursor);
                }
                else if(d->rightEdge.contains(pos))
                {
                    d->corner = RIGHT_EDGE;
                    d->selectionMode = RESIZE;
                    updateCursor(Qt::SizeHorCursor);
                }

                if (d->selectionMode == RESIZE)
                {
                    d->resizeStartRect   = selectionRect;
                    d->resizeStartLasso  = d->lassoPolygon;
                    d->resizeCurrentRect = selectionRect;
                    // Record where inside the hotspot the grab happened:
                    // during the drag the edge is cursor + this offset,
                    // so the selection neither jumps on grab nor
                    // overshoots the cursor by cornerSize-1 on the
                    // right/bottom (the old moveTo(cursor) behaviour).
                    QPoint edge = pos; // axes this handle does not drag keep offset 0
                    switch (d->corner) {
                        case TOP_LEFT:     edge = selectionRect.topLeft();     break;
                        case TOP_RIGHT:    edge = selectionRect.topRight();    break;
                        case BOTTOM_RIGHT: edge = selectionRect.bottomRight(); break;
                        case BOTTOM_LEFT:  edge = selectionRect.bottomLeft();  break;
                        case TOP_EDGE:     edge.setY(selectionRect.top());     break;
                        case BOTTOM_EDGE:  edge.setY(selectionRect.bottom());  break;
                        case LEFT_EDGE:    edge.setX(selectionRect.left());    break;
                        case RIGHT_EDGE:   edge.setX(selectionRect.right());   break;
                    }
                    d->resizeGrabOffset = edge - pos;
                }
            }

            if(d->selectionMode == SELECT && !selectionRect.isEmpty() && selectionRect.contains(pos))
            {
                // For lasso, require the click to actually be inside the polygon
                const bool insideSelection = (d->selectionShape == PointerTool::LASSO && !d->lassoPolygon.isEmpty())
                    ? d->lassoPolygon.containsPoint(pos, Qt::OddEvenFill)
                    : selectionRect.contains(pos);

                if (insideSelection) {
                    d->selectionMode = MOVE;
                    d->moveStartFirst = selectionRect.topLeft();
                    d->moveStartSecond = selectionRect.bottomRight();
                    d->lassoStartPolygon = d->lassoPolygon;
                    d->dragAnchor = pos;
                    d->firstPos = d->moveStartFirst;
                    d->secondPos = d->moveStartSecond;
                    updateCursor(Qt::SizeAllCursor);
                }
            }

            if(d->selectionMode == SELECT && d->selectionShape == PointerTool::LASSO)
            {
                // Start accumulating a new freehand polygon
                d->lassoPolygon.clear();
                d->lassoPolygon << pos;
            }

            if(d->selectionMode == SELECT)
            {
                // Nothing is painted here; the canvas will repaint via
                // selectionChanged → setSelectionVisible → updateImageCanvas.
                // Emitting painted() would set imageChanged=true and create
                // a spurious undo step even though no pixels were modified.
            }
            else if(d->selectionMode == HAND)
            {
                const int handleR = (m_scale > 1.0f) ? 10 : (m_scale < 0.5f ? 40 : 20);
                const OverlayHandle hit = hitTestOverlay(pos, d->imagePos, d->image,
                                                          d->overlayRotation, d->overlayScale,
                                                          handleR);
                if (hit == OV_NONE)
                {
                    // Click outside overlay — commit it
                    d->selectionMode = SELECT;
                    d->overlayJustCommitted = true;
                    // Clear selection so no stale corner rects remain.
                    d->firstPos  = pos;
                    d->secondPos = pos;
                    clearCornerRects(d);
                    emit selectionChanged(QPolygon());
                    if (m_paintDevice)
                    {
                        // Clear the selection stroke snapshot BEFORE drawing so that
                        // PaintWidget's selection mask does not revert the paste.
                        emit overlayCommitted();
                        const QPointF c = overlayCenter(d->imagePos, d->image);
                        QPainter painter(m_paintDevice);
                        painter.setRenderHint(QPainter::SmoothPixmapTransform);
                        painter.translate(c.x(), c.y());
                        if (d->overlayRotation != 0) painter.rotate(d->overlayRotation);
                        if (d->overlayScale != 1.0)  painter.scale(d->overlayScale, d->overlayScale);
                        painter.drawImage(QPointF(-d->image.width() / 2.0, -d->image.height() / 2.0), d->image);
                        painter.end();
                        emit painted(m_paintDevice);
                    }
                }
                else
                {
                    d->activeHandle        = hit;
                    d->dragStartImagePos   = QPointF(d->imagePos);
                    d->dragStartScale      = d->overlayScale;
                    d->dragStartRotation   = d->overlayRotation;
                    d->dragStartCanvasPos  = QPointF(pos);
                    if (hit == OV_BODY)
                        updateCursor(Qt::OpenHandCursor);
                    else if (hit == OV_ROTATE)
                        updateCursor(Qt::CrossCursor);
                    else
                        updateCursor(Qt::SizeFDiagCursor);
                }
            }
        }
        break;
        case Qt::RightButton:
        {
            setupRightClickMenu(true);
        }
        break;
        default:
        break;
    }
}

void PointerTool::onMouseMove(const QPoint &pos)
{
    // Not in HAND mode: secondPos is selection state, and recording the
    // overlay drag there left a phantom selection after committing.
    if (d->selectionMode != HAND)
        d->secondPos = pos;

    if (m_paintDevice)
    {
        if(d->selectionMode == HAND)
        {
            if (d->activeHandle == OV_NONE)
            {
                // No button held — just hovering, nothing to update
            }
            else if (d->activeHandle == OV_BODY)
            {
                // Move
                const QPointF delta = QPointF(pos) - d->dragStartCanvasPos;
                d->imagePos = QPoint(qRound(d->dragStartImagePos.x() + delta.x()),
                                     qRound(d->dragStartImagePos.y() + delta.y()));
                updateCursor(Qt::ClosedHandCursor);
            }
            else if (d->activeHandle == OV_ROTATE)
            {
                // Rotate: angle from image centre to current mouse position
                const QPointF c = overlayCenter(QPoint(qRound(d->dragStartImagePos.x()),
                                                        qRound(d->dragStartImagePos.y())),
                                                 d->image);
                const double angle = qAtan2(pos.y() - c.y(), pos.x() - c.x()) * 180.0 / M_PI + 90.0;
                d->overlayRotation = qRound(angle);
                updateCursor(Qt::CrossCursor);
            }
            else
            {
                // Scale corner: distance from image centre determines scale
                const QPointF c = overlayCenter(QPoint(qRound(d->dragStartImagePos.x()),
                                                        qRound(d->dragStartImagePos.y())),
                                                 d->image);
                // Euclidean distance: Manhattan length made the scale
                // depend on drag direction (diagonal vs axis-aligned).
                const QPointF origVec = d->dragStartCanvasPos - c;
                const QPointF currVec = QPointF(pos) - c;
                const double origDist = qSqrt(QPointF::dotProduct(origVec, origVec));
                const double currDist = qSqrt(QPointF::dotProduct(currVec, currVec));
                if (origDist > 1.0)
                    d->overlayScale = qMax(0.05, d->dragStartScale * (currDist / origDist));
                updateCursor(Qt::SizeFDiagCursor);
            }

            const QImage *paintImage = dynamic_cast<QImage*>(m_paintDevice);
            if (paintImage) {
                float dashW   = (m_scale < 0.5f) ? 5.0f : (m_scale > 1.0f) ? 1.0f : 2.0f;
                int   handleR = (m_scale > 1.0f) ? 10 : (m_scale < 0.5f ? 40 : 20);
                QImage surface = buildOverlaySurface(d->image, d->imagePos,
                                                      d->overlayRotation, d->overlayScale,
                                                      paintImage->size(), dashW, handleR);
                emit overlaid(m_paintDevice, surface, QPainter::CompositionMode_SourceOver);
            }
        }
        else if(d->selectionMode == SELECT)
        {
            QPoint topLeft(d->firstPos);
            QPoint bottomRight(d->secondPos);

            if (d->selectionShape == PointerTool::LASSO) {
                d->lassoPolygon << pos;
                emit selectionChanged(d->lassoPolygon);
            } else if (d->selectionShape == PointerTool::ELLIPSE)
                emit selectionChanged(makeEllipsePolygon(topLeft, bottomRight));
            else
                emit selectionChanged(QRect(topLeft, bottomRight));
            emit painted(m_paintDevice);
        }
        else if(d->selectionMode == RESIZE)
        {
            // Recompute from the bounds at grab time (not incrementally
            // from the corner rects): the dragged edge follows
            // cursor + grab offset exactly, and dragging past the
            // opposite edge flips the selection via normalized()
            // instead of producing an inverted/negative-size rect.
            // Recomputing from the start bounds also means dragging
            // back across the opposite edge un-flips cleanly.
            QRect newRect = d->resizeStartRect;
            const QPoint edge = pos + d->resizeGrabOffset;
            switch (d->corner) {
                case TOP_LEFT:     newRect.setTopLeft(edge);     break;
                case TOP_RIGHT:    newRect.setTopRight(edge);    break;
                case BOTTOM_RIGHT: newRect.setBottomRight(edge); break;
                case BOTTOM_LEFT:  newRect.setBottomLeft(edge);  break;
                case TOP_EDGE:     newRect.setTop(edge.y());     break;
                case BOTTOM_EDGE:  newRect.setBottom(edge.y());  break;
                case LEFT_EDGE:    newRect.setLeft(edge.x());    break;
                case RIGHT_EDGE:   newRect.setRight(edge.x());   break;
            }
            d->resizeCurrentRect = newRect.normalized();
            computeCornerRects(d->resizeCurrentRect.topLeft(), d->resizeCurrentRect.bottomRight(),
                                selectionCornerSize(m_scale),
                                d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                                d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);

            QPolygon selection;
            if (d->selectionShape == PointerTool::ELLIPSE)
                selection = makeEllipsePolygon(d->resizeCurrentRect.topLeft(), d->resizeCurrentRect.bottomRight());
            else if (d->selectionShape == PointerTool::LASSO)
                selection = mapPolygonToRect(d->resizeStartLasso, d->resizeStartRect, d->resizeCurrentRect);
            else
                selection = QPolygon(d->resizeCurrentRect);
            emit selectionChanged(selection);
            emit painted(m_paintDevice);
        }
        else if(d->selectionMode == STROKE)
        {
           // paint using PaintWidget
            QPoint topLeft(d->firstPos);
            QPoint bottomRight(d->secondPos);
            emit selectionChanged(QRect(topLeft,bottomRight));
        }
        else if(d->selectionMode == MOVE)
        {
            const QPoint delta = pos - d->dragAnchor;
            if (d->selectionShape == PointerTool::LASSO && !d->lassoStartPolygon.isEmpty()) {
                QPolygon translated = d->lassoStartPolygon.translated(delta);
                emit selectionChanged(translated);
            } else if (d->selectionShape == PointerTool::ELLIPSE)
                emit selectionChanged(makeEllipsePolygon(d->moveStartFirst + delta, d->moveStartSecond + delta));
            else
                emit selectionChanged(QRect(d->moveStartFirst + delta, d->moveStartSecond + delta));
            emit painted(m_paintDevice);
        }
    }
}

void PointerTool::onMouseRelease(const QPoint &pos)
{
    updateCursor(Qt::ArrowCursor);
    emit showhotspots();

    if(d->selectionMode == HAND)
    {
        if (d->activeHandle == OV_BODY) {
            // imagePos was already updated live in onMouseMove, nothing more to do
        }
        d->activeHandle = OV_NONE;

        // Refresh cursor based on where mouse ended up
        const int handleR = (m_scale > 1.0f) ? 10 : (m_scale < 0.5f ? 40 : 20);
        const OverlayHandle hit = hitTestOverlay(pos, d->imagePos, d->image,
                                                  d->overlayRotation, d->overlayScale, handleR);
        if (hit == OV_BODY)        updateCursor(Qt::OpenHandCursor);
        else if (hit == OV_ROTATE) updateCursor(Qt::CrossCursor);
        else if (hit != OV_NONE)   updateCursor(Qt::SizeFDiagCursor);
        else                       updateCursor(Qt::DragCopyCursor);
    }
    else if(d->selectionMode == SELECT)
    {
        if (d->overlayJustCommitted) {
            // The overlay was just committed on the paired MousePress — don't
            // treat this release as a zero-size selection click that would
            // wipe the pre-existing selection marquee.
            d->overlayJustCommitted = false;
            // firstPos was set at the commit press and secondPos tracked
            // the drag since; reset both so no phantom selection remains.
            d->firstPos  = pos;
            d->secondPos = pos;
            clearCornerRects(d);
            return;
        }
        if(d->firstPos == d->secondPos && d->lassoPolygon.size() < 3)
        {
            emit selectionChanged(QPolygon());
        }
        else
        {
            QPoint topLeft(d->firstPos);
            QPoint bottomRight(d->secondPos);
            int temp;
            if(topLeft.x() > bottomRight.x()) {temp = topLeft.x();topLeft.setX(bottomRight.x());bottomRight.setX(temp);}
            if(topLeft.y() > bottomRight.y()) {temp = topLeft.y();topLeft.setY(bottomRight.y());bottomRight.setY(temp);}

            const int cornerSize = selectionCornerSize(m_scale);
            QPolygon selection;
            if (d->selectionShape == PointerTool::LASSO) {
                // Close the freehand polygon
                if (!d->lassoPolygon.isEmpty())
                    d->lassoPolygon << d->lassoPolygon.first();
                selection = d->lassoPolygon;
                const QRect bb = selection.boundingRect();
                d->firstPos  = bb.topLeft();
                d->secondPos = bb.bottomRight();
                computeCornerRects(bb.topLeft(), bb.bottomRight(), cornerSize,
                                    d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                                    d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
            } else if (d->selectionShape == PointerTool::ELLIPSE) {
                selection = makeEllipsePolygon(topLeft, bottomRight);
                computeCornerRects(topLeft, bottomRight, cornerSize,
                                    d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                                    d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
            } else {
                selection = QPolygon(QRect(topLeft, bottomRight));
                computeCornerRects(topLeft, bottomRight, cornerSize,
                                    d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                                    d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
            }
            emit selectionChanged(selection);

            // onFillRect() clears firstPos/secondPos/lassoPolygon, so
            // save the selection first and restore it before stroking;
            // otherwise Fill+Stroke together stroked a degenerate
            // zero-size rect/polygon. Fill first, stroke on top.
            const QPoint   savedFirstPos  = d->firstPos;
            const QPoint   savedSecondPos = d->secondPos;
            const QPolygon savedLasso     = d->lassoPolygon;
            if(d->fillEnabled) {
                onFillRect();
            }
            if(d->strokeEnabled) {
                if(d->fillEnabled) {
                    d->firstPos     = savedFirstPos;
                    d->secondPos    = savedSecondPos;
                    d->lassoPolygon = savedLasso;
                }
                onStrokeRect();
            }
        }
        emit painted(m_paintDevice);
    }
    else if(d->selectionMode == RESIZE)
    {
        // resizeCurrentRect is already normalised (dragging past the
        // opposite edge flips rather than inverts) and, unlike the old
        // corner-rect-derived bounds, a press-release with no drag
        // leaves the selection exactly as it was (the old bounds were
        // one pixel short on the right/bottom).
        const QRect newRect = d->resizeCurrentRect.normalized();
        if (d->selectionShape == PointerTool::LASSO)
            d->lassoPolygon = mapPolygonToRect(d->resizeStartLasso, d->resizeStartRect, newRect);
        d->firstPos = newRect.topLeft();
        d->secondPos = newRect.bottomRight();
        const int cornerSize = selectionCornerSize(m_scale);
        computeCornerRects(d->firstPos, d->secondPos, cornerSize,
                            d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                            d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
        d->selectionMode = SELECT;
        emit painted(m_paintDevice);
    }
    else if(d->selectionMode == MOVE)
    {
        const QPoint delta = d->secondPos - d->dragAnchor;
        d->firstPos = d->moveStartFirst + delta;
        d->secondPos = d->moveStartSecond + delta;
        const int cornerSize = selectionCornerSize(m_scale);
        QPolygon selection;
        if (d->selectionShape == PointerTool::LASSO && !d->lassoStartPolygon.isEmpty()) {
            d->lassoPolygon = d->lassoStartPolygon.translated(delta);
            selection = d->lassoPolygon;
            const QRect bb = selection.boundingRect();
            d->firstPos  = bb.topLeft();
            d->secondPos = bb.bottomRight();
            computeCornerRects(bb.topLeft(), bb.bottomRight(), cornerSize,
                                d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                                d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
        } else if (d->selectionShape == PointerTool::ELLIPSE) {
            selection = makeEllipsePolygon(d->firstPos, d->secondPos);
            computeCornerRects(d->firstPos, d->secondPos, cornerSize,
                                d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                                d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
        } else {
            selection = QPolygon(QRect(d->firstPos, d->secondPos).normalized());
            const QRect normSel = QRect(d->firstPos, d->secondPos).normalized();
            computeCornerRects(normSel.topLeft(), normSel.bottomRight(), cornerSize,
                                d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                                d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
        }
        emit selectionChanged(selection);
        d->selectionMode = SELECT;
        emit painted(m_paintDevice);
    }
}

void PointerTool::onHover(const QPoint &pos)
{
    if (d->selectionMode == HAND)
    {
        const int handleR = (m_scale > 1.0f) ? 10 : (m_scale < 0.5f ? 40 : 20);
        const OverlayHandle hit = hitTestOverlay(pos, d->imagePos, d->image,
                                                  d->overlayRotation, d->overlayScale, handleR);
        if      (hit == OV_BODY)   updateCursor(Qt::OpenHandCursor);
        else if (hit == OV_ROTATE) updateCursor(Qt::CrossCursor);
        else if (hit != OV_NONE)   updateCursor(Qt::SizeFDiagCursor);
        else                       updateCursor(Qt::DragCopyCursor);
        return;
    }
    if (d->selectionMode != SELECT)
    {
        updateCursor(Qt::ArrowCursor);
        return;
    }
    const QRect selRect = QRect(d->firstPos, d->secondPos).normalized();
    if (!d->topLeftCorner.isNull())
    {
        if (d->topLeftCorner.contains(pos))
            { updateCursor(Qt::SizeFDiagCursor); return; }
        if (d->topRightCorner.contains(pos))
            { updateCursor(Qt::SizeBDiagCursor); return; }
        if (d->bottomRightCorner.contains(pos))
            { updateCursor(Qt::SizeFDiagCursor); return; }
        if (d->bottomLeftCorner.contains(pos))
            { updateCursor(Qt::SizeBDiagCursor); return; }
        if (d->topEdge.contains(pos) || d->bottomEdge.contains(pos))
            { updateCursor(Qt::SizeVerCursor); return; }
        if (d->leftEdge.contains(pos) || d->rightEdge.contains(pos))
            { updateCursor(Qt::SizeHorCursor); return; }
    }
    if (!selRect.isEmpty() && selRect.contains(pos)) {
        if (d->selectionShape == PointerTool::LASSO && !d->lassoPolygon.isEmpty()) {
            if (d->lassoPolygon.containsPoint(pos, Qt::OddEvenFill))
                updateCursor(Qt::SizeAllCursor);
            else
                updateCursor(Qt::ArrowCursor);
        } else {
            updateCursor(Qt::SizeAllCursor);
        }
    } else
        updateCursor(Qt::ArrowCursor);
}

void PointerTool::onKeyPressed(QKeyEvent *keyEvent)
{
    if (d->selectionMode == HAND)
        return;
    if (d->firstPos == d->secondPos && d->lassoPolygon.isEmpty())
        return;

    QPoint delta;
    switch (keyEvent->key()) {
        case Qt::Key_Left:  delta = QPoint(-1, 0); break;
        case Qt::Key_Right: delta = QPoint( 1, 0); break;
        case Qt::Key_Up:    delta = QPoint( 0,-1); break;
        case Qt::Key_Down:  delta = QPoint( 0, 1); break;
        default: return;
    }

    d->firstPos  += delta;
    d->secondPos += delta;

    QPolygon selection;
    if (d->selectionShape == PointerTool::LASSO && !d->lassoPolygon.isEmpty()) {
        d->lassoPolygon.translate(delta);
        selection = d->lassoPolygon;
        const QRect bb = selection.boundingRect();
        d->firstPos  = bb.topLeft();
        d->secondPos = bb.bottomRight();
    } else if (d->selectionShape == PointerTool::ELLIPSE) {
        selection = makeEllipsePolygon(d->firstPos, d->secondPos);
    } else {
        selection = QPolygon(QRect(d->firstPos, d->secondPos).normalized());
    }
    // Refresh all hotzones (corners + edges) for every shape; the old
    // code cleared the corners for ellipse/lasso and left stale edge
    // strips behind for rect.
    const QRect bounds = QRect(d->firstPos, d->secondPos).normalized();
    computeCornerRects(bounds.topLeft(), bounds.bottomRight(), selectionCornerSize(m_scale),
                        d->topLeftCorner, d->topRightCorner, d->bottomRightCorner, d->bottomLeftCorner,
                        d->topEdge, d->rightEdge, d->bottomEdge, d->leftEdge);
    emit selectionChanged(selection);
    emit painted(m_paintDevice);
}

void PointerTool::setStroke(bool enabled)
{
    d->strokeEnabled = enabled;
}

void PointerTool::setStrokeWidth(int width)
{
    d->strokeWidth = width;
}

void PointerTool::setFill(bool enabled)
{
    d->fillEnabled = enabled;
}

void PointerTool::setSelectionShape(PointerTool::SelectionShape shape)
{
    d->selectionShape = shape;
    d->lassoPolygon.clear();
    d->lassoStartPolygon.clear();
}

void PointerTool::showContextMenu()
{
    setupRightClickMenu(true);
}

void PointerTool::setupRightClickMenu(bool execute)
{
    QClipboard *clipboard = QApplication::clipboard();

    QMenu contextMenu("default");
    QAction crop(tr("Crop"), this);
    contextMenu.addAction(&crop);
    crop.setDisabled(true);
    if(d->firstPos != d->secondPos)
    {
        crop.setDisabled(false);
    }
    QAction sep0(this);
    sep0.setSeparator(true);
    QAction save(tr("Save"), this);
    QAction saveAs(tr("Save as"), this);
    QAction close(tr("Close"), this);
    QAction sep1(this);
    sep1.setSeparator(true);
    QAction copy(tr("Copy"), this);
    QAction paste(tr("Paste"), this);
    paste.setDisabled(true);
    QAction pasteAsNew(tr("Paste as new image"), this);
    pasteAsNew.setDisabled(true);
    if(!clipboard->image().isNull())
    {
        paste.setDisabled(false);
        pasteAsNew.setDisabled(false);
    }
    QAction sep2(this);
    sep2.setSeparator(true);
    QAction imageSize(tr("Image size"), this);
    QAction canvasSize(tr("Canvas size"), this);
    QAction sep3(this);
    sep3.setSeparator(true);
    QAction undo(tr("Undo"), this);
    QAction redo(tr("Redo"), this);

    contextMenu.addAction(&save);
    contextMenu.addAction(&saveAs);
    contextMenu.addAction(&close);
    contextMenu.addAction(&sep1);
    contextMenu.addAction(&imageSize);
    contextMenu.addAction(&canvasSize);
    contextMenu.addAction(&sep2);
    contextMenu.addAction(&copy);
    contextMenu.addAction(&paste);
    contextMenu.addAction(&pasteAsNew);
    contextMenu.addAction(&sep3);
    contextMenu.addAction(&undo);
    contextMenu.addAction(&redo);

    connect(&crop, SIGNAL(triggered()), this, SLOT(onCrop()));
    connect(&save, SIGNAL(triggered()), this, SLOT(onSave()));
    connect(&saveAs, SIGNAL(triggered()), this, SLOT(onSaveAs()));
    connect(&close, SIGNAL(triggered()), this, SLOT(onClose()));
    connect(&imageSize, SIGNAL(triggered()), this, SLOT(onImageSize()));
    connect(&canvasSize, SIGNAL(triggered()), this, SLOT(onCanvasSize()));
    connect(&copy, SIGNAL(triggered()), this, SLOT(onCopy()));
    connect(&paste, SIGNAL(triggered()), this, SLOT(onPaste()));
    connect(&pasteAsNew, SIGNAL(triggered()), this, SLOT(onPasteAsNewImage()));
    connect(&undo, SIGNAL(triggered()), this, SLOT(onUndo()));
    connect(&redo, SIGNAL(triggered()), this, SLOT(onRedo()));

    if(execute)
    {
        contextMenu.exec(QCursor::pos());
    }
}
