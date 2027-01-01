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

// Paint widget class. Handles the drawing area.

//#include <QDebug>

#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QScrollBar>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsProxyWidget>
#include <QGraphicsEffect>
#include <QImageReader>
#include <QFileInfo>
#include <QTimer>
#include <QtMath>

#include <Magick++.h>

#include <functional>

#include <QGraphicsItem>
#include <QStyleOptionGraphicsItem>

#include "../Settings.h"
#include "PaintWidget.h"
#include "./Tool.h"
#include "RulerWidget.h"

// Scene coordinates are continuous; the pixel under a point is its floor,
// not its truncation toward zero (which maps -0.5 to pixel 0 instead of -1).
static QPoint scenePosToPixel(const QPointF &pos)
{
    return QPoint(qFloor(pos.x()), qFloor(pos.y()));
}

// The image is loaded with QImageReader::setAutoTransform(true), so the
// EXIF orientation is already baked into the pixels. Reset the tag in the
// preserved EXIF blob to 1 (normal); otherwise viewers would rotate the
// saved file a second time. Bounds-checked TIFF walk: any malformed blob
// is left untouched.
static void resetExifOrientation(QByteArray &blob)
{
    int tiffOffset = 0;
    if (blob.left(6) == QByteArray("Exif\0\0", 6))
        tiffOffset = 6;
    if (blob.size() < tiffOffset + 8)
        return;

    const auto byteAt = [&blob](int offset) -> int {
        return static_cast<unsigned char>(blob.at(offset));
    };
    bool littleEndian;
    if (byteAt(tiffOffset) == 'I' && byteAt(tiffOffset + 1) == 'I')
        littleEndian = true;
    else if (byteAt(tiffOffset) == 'M' && byteAt(tiffOffset + 1) == 'M')
        littleEndian = false;
    else
        return;

    const auto read16 = [&](int offset) -> quint32 {
        const quint32 b0 = static_cast<quint32>(byteAt(offset));
        const quint32 b1 = static_cast<quint32>(byteAt(offset + 1));
        return littleEndian ? (b0 | (b1 << 8)) : ((b0 << 8) | b1);
    };
    const auto read32 = [&](int offset) -> quint32 {
        quint32 value = 0;
        for (int i = 0; i < 4; ++i) {
            const int shift = littleEndian ? 8 * i : 8 * (3 - i);
            value |= static_cast<quint32>(byteAt(offset + i)) << shift;
        }
        return value;
    };
    const auto write16 = [&](int offset, quint32 value) {
        if (littleEndian) {
            blob.data()[offset] = static_cast<char>(value & 0xff);
            blob.data()[offset + 1] = static_cast<char>((value >> 8) & 0xff);
        } else {
            blob.data()[offset] = static_cast<char>((value >> 8) & 0xff);
            blob.data()[offset + 1] = static_cast<char>(value & 0xff);
        }
    };
    const auto write32 = [&](int offset, quint32 value) {
        if (littleEndian) {
            for (int i = 0; i < 4; ++i)
                blob.data()[offset + i] = static_cast<char>((value >> (8 * i)) & 0xff);
        } else {
            for (int i = 0; i < 4; ++i)
                blob.data()[offset + i] = static_cast<char>((value >> (8 * (3 - i))) & 0xff);
        }
    };

    if (read16(tiffOffset + 2) != 42)
        return;
    quint32 ifdOffset = read32(tiffOffset + 4);
    // IFD0, then the thumbnail IFD1 chain; cap iterations against cycles.
    for (int ifdIndex = 0; ifdIndex < 4 && ifdOffset != 0; ++ifdIndex) {
        const qint64 ifdPos = static_cast<qint64>(tiffOffset) + ifdOffset;
        if (ifdPos + 2 > blob.size())
            return;
        const quint32 entryCount = read16(static_cast<int>(ifdPos));
        const qint64 entriesPos = ifdPos + 2;
        const qint64 nextPos = entriesPos + static_cast<qint64>(entryCount) * 12;
        if (nextPos + 4 > blob.size())
            return;
        for (quint32 i = 0; i < entryCount; ++i) {
            const int entryPos = static_cast<int>(entriesPos + static_cast<qint64>(i) * 12);
            if (read16(entryPos) != 0x0112) // Orientation
                continue;
            const quint32 type = read16(entryPos + 2);
            const quint32 count = read32(entryPos + 4);
            if (count < 1)
                continue;
            if (type == 3)       // SHORT, stored in the first two value bytes
                write16(entryPos + 8, 1);
            else if (type == 4)  // LONG (non-standard for orientation)
                write32(entryPos + 8, 1);
        }
        ifdOffset = read32(static_cast<int>(nextPos));
    }
}

// ---------------------------------------------------------------------------
// ImageCanvasItem — custom QGraphicsItem that paints directly from a QImage*,
// compositing checkers only for the exposed (dirty) region.  Zero extra copies.
// ---------------------------------------------------------------------------
class ImageCanvasItem : public QGraphicsItem
{
public:
    // Pointers into PaintWidgetPrivate — never own these.
    const QImage *m_image        = nullptr;
    // Optional overlay (e.g. tool preview line).  Null size = no overlay.
    QImage        m_overlay;
    QPainter::CompositionMode m_overlayMode = QPainter::CompositionMode_SourceOver;
    bool          m_hasOverlay   = false;

    // Selection polygon to paint on top (may be empty).
    const QPolygon *m_selection          = nullptr;
    bool            m_selectionVisible   = false;
    bool            m_hotspotVisible     = false;

    // drawSelection callback — we call it via a std::function so we don't need
    // to duplicate the selection drawing logic.
    std::function<void(QPainter &)> drawSelectionFn;

    // Runs before drawing so a repaint that beats the update timer can't show
    // paint outside the selection.
    std::function<void()> beforePaintFn;

    QRectF boundingRect() const override
    {
        return m_image ? QRectF(m_image->rect()) : QRectF();
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *) override
    {
        if (!m_image) return;
        if (beforePaintFn) beforePaintFn();

        const QRect exposed = option->exposedRect.toAlignedRect().intersected(m_image->rect());
        if (exposed.isEmpty()) return;

        const bool opaque = (m_image->format() == QImage::Format_RGB32);

        if (opaque && !m_hasOverlay && (!m_selectionVisible || !m_selection || m_selection->isEmpty())) {
            // Fastest path: fully opaque, no overlay, no selection.
            painter->drawImage(exposed, *m_image, exposed);
            return;
        }

        // Composite into a small temporary surface covering only the exposed rect.
        QImage tile(exposed.size(), QImage::Format_ARGB32_Premultiplied);
        QPainter p(&tile);

        if (opaque) {
            // Base layer: image (no checkers needed).
            p.drawImage(QPoint(0, 0), *m_image, exposed);
        } else {
            // Base layer: checkers then image.
            QBrush brush;
            brush.setTextureImage(QImage(":/pixmaps/assets/pixmaps/checkers.png"));
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(tile.rect(), brush);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            p.drawImage(QPoint(0, 0), *m_image, exposed);
        }

        if (m_hasOverlay && !m_overlay.isNull()) {
            p.setCompositionMode(m_overlayMode);
            p.drawImage(QPoint(0, 0), m_overlay, exposed);
        }

        p.end();

        // Draw the composited tile, then paint selection on top (in image coords).
        painter->drawImage(exposed.topLeft(), tile);

        if (m_selectionVisible && m_selection && !m_selection->isEmpty() && drawSelectionFn) {
            drawSelectionFn(*painter);
        }
    }
};

#include "QProgressIndicator.h"

class PaintWidgetPrivate : public QGraphicsScene
{
public:
    PaintWidgetPrivate(PaintWidget *widget) :
        QGraphicsScene(widget)
    {
        currentTool = 0;
        scale = 1.0f;
        q = widget;
        q->setScene(this);

        isSelectionVisible = true;
        hotspotVisible = false;

        updateTimer = new QTimer(this);
        updateTimer->setSingleShot(true);
        updateTimer->setInterval(0);
        connect(updateTimer, &QTimer::timeout, [this]() { flushPendingUpdate(); });
    }
    ~PaintWidgetPrivate()
    {
    }

    void initialize(const QImage &image)
    {
        QImage img = image;
        if (img.hasAlphaChannel()) {
            // Convert to RGB32 if no pixel is actually transparent so that
            // format-based checks (e.g. eraser transparency) behave correctly.
            const QImage argb = img.convertToFormat(QImage::Format_ARGB32);
            bool actuallyTransparent = false;
            for (int y = 0; y < argb.height() && !actuallyTransparent; ++y) {
                const QRgb *line = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
                for (int x = 0; x < argb.width() && !actuallyTransparent; ++x) {
                    if (qAlpha(line[x]) < 255)
                        actuallyTransparent = true;
                }
            }
            if (!actuallyTransparent)
                img = img.convertToFormat(QImage::Format_RGB32);
        }
        this->image = img;
        q->setSceneRect(img.rect());

        canvas = new ImageCanvasItem();
        canvas->m_image = &this->image;
        canvas->m_selection = &this->selection;
        canvas->m_selectionVisible = this->isSelectionVisible;
        canvas->drawSelectionFn = [this](QPainter &painter){ drawSelection(painter); };
        canvas->beforePaintFn = [this](){ applySelectionMask(); };
        addItem(canvas);

        q->setStyleSheet("background-color: rgb(160, 160, 160);");
    }

    void drawSelection(QPainter &painter)
    {
        // Keep screen-visible line width at ~2px regardless of zoom and
        // device pixel ratio: image-space width = desired_screen_px / (scale * dpr).
        float dpr = q->devicePixelRatioF();
        float effectiveScale = scale * dpr;
        float scaledVal = qBound(1.0f, 2.0f / effectiveScale, 20.0f);
        int cornerSize = 50;

        if(effectiveScale < 0.5)
        {
            cornerSize = 100;
        }
        else if(effectiveScale > 1) {
            cornerSize = 20;
        }

        //Draw the selection hotspots. Uses the bounding box so this works for
        //rect, ellipse and lasso selections alike, matching PointerTool's
        //corner hit-test geometry. Edges are resized by dragging the
        //selection border itself (see PointerTool's edge hit-test strips),
        //so no separate edge handles are drawn here.
        QRect rect = selection.boundingRect();
        if(rect.width() > 0 && rect.height() > 0 && hotspotVisible)
        {
            QPoint topLeft = rect.topLeft();
            QPoint bottomRight = rect.bottomRight();

            QRect tl(topLeft.x(),                  topLeft.y(),                  cornerSize, cornerSize);
            QRect tr(bottomRight.x() - cornerSize, topLeft.y(),                  cornerSize, cornerSize);
            QRect br(bottomRight.x() - cornerSize, bottomRight.y() - cornerSize, cornerSize, cornerSize);
            QRect bl(topLeft.x(),                  bottomRight.y() - cornerSize, cornerSize, cornerSize);

            // Thin dotted outline of the bounding box itself — skipped for
            // plain rectangle selections (where it would exactly overlap the
            // selection outline and add nothing). For ellipse/lasso
            // selections it shows the resize boundary that the corner
            // handles and edge-drag strips operate on.
            const bool isRectSelection = (selection == QPolygon(rect));
            if (!isRectSelection)
            {
                const float boundWidth = qBound(0.5f, 1.0f / effectiveScale, 10.0f);
                QPen boundBg(Qt::white, boundWidth, Qt::DotLine);
                painter.setPen(boundBg);
                painter.setBrush(QBrush());
                painter.drawRect(rect);

                QPen boundFg(Qt::gray, boundWidth, Qt::DotLine);
                boundFg.setDashOffset(2);
                painter.setPen(boundFg);
                painter.drawRect(rect);
            }

            QPen penbg = QPen(QBrush(), scaledVal, Qt::SolidLine);
            penbg.setColor(Qt::white);
            painter.setPen(penbg);
            painter.setBrush(QBrush());
            painter.drawPolygon(tl);
            painter.drawPolygon(tr);
            painter.drawPolygon(br);
            painter.drawPolygon(bl);

            QPen cornerpen = QPen(QBrush(), scaledVal, Qt::DashLine);
            cornerpen.setColor(Qt::gray);
            painter.setPen(cornerpen);
            painter.setBrush(QBrush());
            painter.drawPolygon(tl);
            painter.drawPolygon(tr);
            painter.drawPolygon(br);
            painter.drawPolygon(bl);
        }
        //Grey and white dashed line for visibility no matter the background colours
        QPen penbg = QPen(QBrush(), scaledVal, Qt::SolidLine);
        penbg.setColor(Qt::white);
        painter.setPen(penbg);
        painter.setBrush(QBrush());
        painter.drawPolygon(selection, Qt::WindingFill);

        QPen pen = QPen(QBrush(), scaledVal, Qt::DashLine);
        pen.setColor(Qt::gray);
        painter.setPen(pen);
        painter.setBrush(QBrush());
        painter.drawPolygon(selection, Qt::WindingFill);
    }

    // Invalidate the canvas item for the given region (or fully if null).
    // The item's paint() will composite checkers/overlay/selection on demand,
    // touching only the pixels Qt actually needs to redraw.
    void updateImageCanvas(const QRect &region = QRect())
    {
        canvas->m_hasOverlay = false;
        canvas->m_selectionVisible = isSelectionVisible;
        if (region.isNull())
            canvas->update();
        else
            canvas->update(QRectF(region));
    }

    void updateImageCanvasWithOverlay(const QImage &overlayImage, QPainter::CompositionMode mode, const QRect &region = QRect())
    {
        canvas->m_overlay      = overlayImage;
        canvas->m_overlayMode  = mode;
        canvas->m_hasOverlay   = true;
        canvas->m_selectionVisible = isSelectionVisible;
        if (region.isNull())
            canvas->update();
        else
            canvas->update(QRectF(region));
    }

    void scheduleCanvasUpdate(const QRect &dirty = QRect())
    {
        pendingOverlayUpdate = false;
        pendingCanvasUpdate = true;
        // Accumulate dirty rects: null means full image
        if (dirty.isNull() || pendingDirtyRect.isNull())
            pendingDirtyRect = QRect();
        else
            pendingDirtyRect = pendingDirtyRect.united(dirty);
        if (!updateTimer->isActive())
            updateTimer->start();
    }

    void scheduleOverlayUpdate(const QImage &overlay, QPainter::CompositionMode mode, const QRect &dirty = QRect())
    {
        pendingOverlayImage = overlay;
        pendingOverlayMode = mode;
        pendingOverlayUpdate = true;
        if (dirty.isNull() || pendingDirtyRect.isNull())
            pendingDirtyRect = QRect();
        else
            pendingDirtyRect = pendingDirtyRect.united(dirty);
        if (!updateTimer->isActive())
            updateTimer->start();
    }

    // Only call once all tool QPainter scopes on d->image have unwound.
    void applySelectionMask()
    {
        if (pendingSelectionMask) {
            pendingSelectionMask = false;
            if (!selection.isEmpty() && !preStrokeSnapshot.isNull()) {
                QImage result = preStrokeSnapshot;
                QPainter p(&result);
                p.setCompositionMode(QPainter::CompositionMode_Source);
                p.setClipPath(PaintWidget::selectionClipPath(selection));
                p.drawImage(0, 0, image);
                image = result;
            }
        }
    }

    void flushPendingUpdate()
    {
        applySelectionMask();
        QRect dirty = pendingDirtyRect;
        pendingDirtyRect = QRect();
        if (pendingOverlayUpdate) {
            pendingOverlayUpdate = false;
            updateImageCanvasWithOverlay(pendingOverlayImage, pendingOverlayMode, dirty);
        } else if (pendingCanvasUpdate) {
            pendingCanvasUpdate = false;
            updateImageCanvas(dirty);
        }
    }

    void resetPendingUpdates()
    {
        updateTimer->stop();
        pendingCanvasUpdate = false;
        pendingOverlayUpdate = false;
        pendingSelectionMask = false;
        pendingDirtyRect = QRect();
    }

    // Returns true when a size change invalidated (and cleared) the
    // selection, whose coordinates no longer refer to the same pixels.
    bool setImage(const QImage &image)
    {
        resetPendingUpdates();
        bool sizeChanged = (this->image.size() != image.size());
        const bool selectionCleared = sizeChanged && !selection.isEmpty();
        if (selectionCleared)
            selection.clear();
        if(sizeChanged)
        {
            q->setSceneRect(image.rect());
        }
        this->image = image;
        this->updateImageCanvas();
        // Adjust the grid if the image size changed and the grid is currently enabled
        if(sizeChanged && showGridEnabled)
        {
            for (int i = 0; i < lines.length(); i++)
            {
                q->scene()->removeItem(lines[i]);
            }
            lines.clear();
            QPen pen(Qt::gray);
            pen.setCosmetic(true);
            for (int x = 0; x <= image.width(); x += gridWidth)
            {
                xline = q->scene()->addLine(x, 0, x, image.height(), pen);
                lines.append(xline);
            }
            for (int y = 0; y <= image.height(); y += gridWidth)
            {
                yline = q->scene()->addLine(0, y, image.width(), y, pen);
                lines.append(yline);
            }
        }
        return selectionCleared;
    }

    void disconnectLastTool()
    {
        QObject::disconnect(lastConnection);
        QObject::disconnect(lastOverlayConnection);
        QObject::disconnect(cursorConnection);
        QObject::disconnect(selectionConnection);
        lastConnection = {};
        lastOverlayConnection = {};
        cursorConnection = {};
        selectionConnection = {};
    }

    void mousePressEvent(QGraphicsSceneMouseEvent *event)
    {
        hotspotVisible = false;
        if (currentTool)
        {
            // Set current image to the tool when we start painting.
            currentTool->setPaintDevice(&image);
            imageChanged = false;
            // Snapshot the image before the stroke so we can mask tool painting
            // to the active selection on every subsequent paint event.
            if (!selection.isEmpty())
                preStrokeSnapshot = image;
            else
                preStrokeSnapshot = QImage();
            currentTool->onMousePress(scenePosToPixel(event->scenePos()), event->button());
        }
    }

    void mouseMoveEvent(QGraphicsSceneMouseEvent *event)
    {
        if (currentTool)
        {
            const QPoint pos = scenePosToPixel(event->scenePos());
            if(event->buttons() != Qt::LeftButton && event->buttons() != Qt::RightButton)
            {
                currentTool->onHover(pos);
                return;
            }
            currentTool->onMouseMove(pos);
        }
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
    {
        if (currentTool)
        {
            currentTool->onMouseRelease(scenePosToPixel(event->scenePos()));
            // The history entry must hold the masked result, so don't wait for
            // the update timer.
            applySelectionMask();
            // Masking detaches the image even if it reverted every change (e.g.
            // painting entirely outside the selection).
            if (!preStrokeSnapshot.isNull() && image == preStrokeSnapshot)
                image = preStrokeSnapshot;
            // Guard against tools that emit painted() without actually modifying
            // pixels (e.g. PointerTool selection/resize/move operations).
            // QImage::cacheKey() is O(1): it changes only when the image data is
            // detached, which happens when a QPainter begins on it. Pure signal
            // emissions without an open QPainter leave the key unchanged.
            const bool pixelsActuallyChanged = q->historyList.isEmpty() ||
                (image.cacheKey() != q->historyList.at(q->historyIndex).cacheKey());
            if(imageChanged && pixelsActuallyChanged)
            {
                q->onContentChanged();
                q->contentChanged();
            }
        }
    }

    void keyPressEvent(QKeyEvent * keyEvent)
    {
        if (currentTool)
            currentTool->onKeyPressed(keyEvent);
    }

    void keyReleaseEvent(QKeyEvent * keyEvent)
    {
        if (currentTool)
            currentTool->onKeyReleased(keyEvent);
    }

    void showGrid(int width)
    {
        if(showGridEnabled)
        {
            for (int i=0; i<lines.length(); i++)
            {
                q->scene()->removeItem(lines[i]);
            }
            lines.clear();
            showGridEnabled = false;
        }
        else if(width > 0)
        {
            gridWidth = width;
            // Costmetic pen ensures the line width stays consistent regardless of zoom level and device pixel ratio
            QPen pen(Qt::gray);
            pen.setCosmetic(true);
            for (int x=0; x<=image.width(); x+=width)
            {
                xline = q->scene()->addLine(x,0,x,image.height(), pen);
                lines.append(xline);
            }

            for (int y=0; y<=image.height(); y+=width)
            {
                yline = q->scene()->addLine(0,y,image.width(),y, pen);
                lines.append(yline);
            }
            showGridEnabled = true;
        }
    }

    QString imagePath;
    QByteArray exifBlob;    // raw EXIF profile bytes preserved for save
    QString exifString;     // parsed EXIF key=value pairs for display
    QLabel *imageLabel;
    QImage image;
    Tool *currentTool;
    QMetaObject::Connection lastConnection;
    QMetaObject::Connection lastOverlayConnection;
    QMetaObject::Connection cursorConnection;
    QMetaObject::Connection selectionConnection;
    ImageCanvasItem *canvas;
    float scale;
    bool imageChanged;
    QPolygon selection;
    bool isSelectionVisible;
    bool hotspotVisible;
    bool showGridEnabled = false;
    int gridWidth = 1;
    QGraphicsLineItem *xline;
    QGraphicsLineItem *yline;
    QVector<QGraphicsLineItem*> lines;
    QTimer *updateTimer;
    bool pendingCanvasUpdate = false;
    bool pendingOverlayUpdate = false;
    bool pendingSelectionMask = false;
    QImage pendingOverlayImage;
    QPainter::CompositionMode pendingOverlayMode = QPainter::CompositionMode_SourceOver;
    QRect pendingDirtyRect;
    // Snapshot taken at the start of each stroke when a selection is active.
    // Used to confine tool changes to the selected region.
    QImage preStrokeSnapshot;

    // Middle-mouse-button pan state
    bool isPanning = false;
    QPoint panLastPos;

    PaintWidget *q;
};

PaintWidget::PaintWidget(const QString &imagePath, QWidget *parent)
    : QGraphicsView(parent)
    , d(new PaintWidgetPrivate(this))
    , progressIndicator(nullptr)
{
    QString fileNameNoExt = QFileInfo(imagePath).suffix();

     QString rawExtensions[] = {
         "ARW",
         "BAY",
         "CR2",
         "DCS",
         "MOS",
         "NEF",
         "RAW"
    };
    bool exists = std::find(std::begin(rawExtensions), std::end(rawExtensions), fileNameNoExt.toUpper()) != std::end(rawExtensions);

    // Bake EXIF orientation into the pixels; the preserved EXIF blob is
    // patched below so saving does not rotate the image a second time.
    bool loadedViaReader = false;
    if(exists)
    {
        QImageReader reader(imagePath);
        reader.setAutoTransform(true);
        QSize size = reader.size();
        int w = size.width() -1;
        int h = size.height() -1;
        QSize newSize = QSize(w,h);
        reader.setScaledSize(newSize);
        QImage raw = reader.read();
        loadedViaReader = !raw.isNull();
        d->initialize(raw);
    }
    else
    {
        QImageReader reader(imagePath);
        reader.setAutoTransform(true);
        QImage image = reader.read();
        loadedViaReader = !image.isNull();
        if (image.isNull())
            image = QImage(imagePath);
        d->initialize(image);
    }
    d->imagePath = imagePath;

    // Read and store EXIF data from the original file so it can be preserved on save.
    try {
        Magick::Image gmImage(imagePath.toStdString());
        Magick::Blob exifProfile = gmImage.profile("EXIF");
        if (exifProfile.length() > 0) {
            d->exifBlob = QByteArray(static_cast<const char *>(exifProfile.data()),
                                     static_cast<int>(exifProfile.length()));
            // Only when autoTransform actually ran: if loading fell back to
            // an untransformed image, the original tag must stay as-is.
            if (loadedViaReader)
                resetExifOrientation(d->exifBlob);
        }
        std::string exifAttr = gmImage.attribute("EXIF:*");
        if (!exifAttr.empty()) {
            d->exifString = QString::fromStdString(exifAttr);
        }
    } catch (Magick::Exception &) {
        // File format may not support EXIF — silently ignore
    }

    this->init();
}

PaintWidget::PaintWidget(const QString &imagePath, const QImage &image, const QByteArray &exif, QWidget *parent)
    : QGraphicsView(parent)
    , d(new PaintWidgetPrivate(this))
    , progressIndicator(nullptr)
{
    d->initialize(image);
    d->imagePath = imagePath;
    d->exifBlob = exif;

    if (!exif.isEmpty()) {
        try {
            // GraphicsMagick may not read the source format, so list the tags from a placeholder.
            Magick::Image probe(Magick::Geometry(1, 1), Magick::Color("white"));
            probe.profile("EXIF", Magick::Blob(exif.constData(), static_cast<size_t>(exif.size())));
            d->exifString = QString::fromStdString(probe.attribute("EXIF:*"));
        } catch (Magick::Exception &) {
            // Unparseable EXIF is still preserved on save
        }
    }

    this->init();
}

PaintWidget::PaintWidget(const QSize &imageSize, const QColor &bgcolor, QWidget *parent)
    : QGraphicsView(parent)
    , d(new PaintWidgetPrivate(this))
    , progressIndicator(nullptr)
{
    QImage image(imageSize, bgcolor.alpha() < 255 ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    image.fill(bgcolor);

    d->initialize(image);
    this->init();
}

void PaintWidget::init()
{
    historyIndex = 0;
    historyList.clear();
    historyList.append(d->image);
    viewport()->setMouseTracking(true);

    // Create ruler widgets and corner square
    m_rulerCorner = new QWidget(this);
    m_rulerCorner->setStyleSheet("background-color: rgb(210,210,210);");

    m_hRuler = new RulerWidget(RulerWidget::Orientation::Horizontal, this);
    m_vRuler = new RulerWidget(RulerWidget::Orientation::Vertical, this);

    // Sync unit changes between the two rulers
    connect(m_hRuler, &RulerWidget::unitChanged, m_vRuler, &RulerWidget::setUnit);
    connect(m_vRuler, &RulerWidget::unitChanged, m_hRuler, &RulerWidget::setUnit);

    // Update DPI from image metadata (dotsPerMeterX/Y → DPI)
    float dpiX = d->image.dotsPerMeterX() * 0.0254f;
    float dpiY = d->image.dotsPerMeterY() * 0.0254f;
    if (dpiX > 0.0f) m_hRuler->setDpi(dpiX);
    if (dpiY > 0.0f) m_vRuler->setDpi(dpiY);

    setViewportMargins(RulerWidget::THICKNESS, RulerWidget::THICKNESS, 0, 0);
    updateRulers();
}

PaintWidget::~PaintWidget()
{
    if (d->currentTool)
        d->disconnectLastTool();
    delete d;
}

void PaintWidget::drawForeground(QPainter *painter, const QRectF &rect)
{
    // Lightweight method to draw a border around the image to visually separate it from the workspace
    Q_UNUSED(rect)
    QGraphicsView::drawForeground(painter, rect);
    painter->save();
    painter->resetTransform();
    QRect borderRect = mapFromScene(sceneRect()).boundingRect().adjusted(-1, -1, 0, 0);
    painter->setPen(QPen(QColor(80, 80, 80, 160), 1));
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(borderRect);
    painter->restore();
}

void PaintWidget::setPaintTool(Tool *tool)
{
    if (d->currentTool)
    {
        // If we have a pending change we apply it before changing tools
        d->currentTool->onDeactivated();
        d->disconnectLastTool();
    }

    d->currentTool = tool;

    if (d->currentTool)
    {
        // Tools are singletons shared across all tabs. Disconnect these widget-facing signals
        // from whichever widget they were previously connected to before wiring up this one.
        disconnect(d->currentTool, &Tool::painted,          nullptr, nullptr);
        disconnect(d->currentTool, &Tool::overlaid,         nullptr, nullptr);
        disconnect(d->currentTool, &Tool::cursorChanged,    nullptr, nullptr);
        disconnect(d->currentTool, &Tool::selectionChanged, nullptr, nullptr);

        d->lastConnection = connect(d->currentTool, &Tool::painted, [this] (QPaintDevice *paintDevice, QRect dirtyRect) {
            if (&d->image == paintDevice)
            {
                // Mark that selection masking is needed.  The actual image
                // modification happens in flushPendingUpdate() (timer callback)
                // so that no tool QPainter is still open on d->image when we
                // do the assignment — modifying an image under an active
                // QPainter is undefined behaviour and causes crashes.
                if (!d->selection.isEmpty() && !d->preStrokeSnapshot.isNull())
                    d->pendingSelectionMask = true;
                d->scheduleCanvasUpdate(dirtyRect);
                d->imageChanged = true;
            }
        });
        d->lastOverlayConnection = connect(d->currentTool, &Tool::overlaid, [this] (QPaintDevice *paintDevice, const QImage &overlayImage, QPainter::CompositionMode mode, QRect dirtyRect) {
            if (&d->image == paintDevice)
            {
                d->scheduleOverlayUpdate(overlayImage, mode, dirtyRect);
            }
        });

        d->cursorConnection = connect(d->currentTool, &Tool::cursorChanged, this, &PaintWidget::onCursorChanged);
        d->selectionConnection = connect(d->currentTool, &Tool::selectionChanged, this, &PaintWidget::onSelectionChanged);

        d->currentTool->setScale(d->scale);
        d->currentTool->setPaintDevice(&d->image);
        d->updateImageCanvas();
    }
}

void PaintWidget::setImage(const QImage &image)
{
    if (image.isNull())
        return;
    const bool selectionCleared = d->setImage(image);
    updateRulers();
    onContentChanged(); // also bumps the image generation
    if (selectionCleared)
        emit selectionChanged(false);
    this->contentChanged();
}

void PaintWidget::setImageOriginal(const QImage &image)
{
    if (image.isNull())
        return;
    // Replace the image without creating any undo steps
    const bool selectionCleared = d->setImage(image);
    ++m_imageGeneration;
    updateRulers();
    if (selectionCleared)
        emit selectionChanged(false);
}

quint64 PaintWidget::imageGeneration() const
{
    return m_imageGeneration;
}

bool PaintWidget::isRectSelection(const QPolygon &selection)
{
    if (selection.size() < 4)
        return false;
    const QRect bounds = selection.boundingRect();
    if (bounds.isEmpty())
        return false;
    // Every point on the bounding-rect perimeter and all four corners
    // present: a rectangle, whatever order the corners were recorded in
    // (rotation changes the starting corner). A triangle/diamond lasso or
    // an ellipse fails this even when it has four points.
    bool corners[4] = {false, false, false, false};
    for (const QPoint &pt : selection) {
        const bool onPerimeter = pt.x() == bounds.left() || pt.x() == bounds.right()
                              || pt.y() == bounds.top() || pt.y() == bounds.bottom();
        if (!onPerimeter || !bounds.contains(pt))
            return false;
        if (pt == bounds.topLeft())     corners[0] = true;
        if (pt == bounds.topRight())    corners[1] = true;
        if (pt == bounds.bottomRight()) corners[2] = true;
        if (pt == bounds.bottomLeft())  corners[3] = true;
    }
    return corners[0] && corners[1] && corners[2] && corners[3];
}

QPainterPath PaintWidget::selectionClipPath(const QPolygon &selection)
{
    QPainterPath path;
    if (selection.isEmpty())
        return path;
    if (isRectSelection(selection)) {
        // boundingRect() width is right-left+1, so this rect spans
        // [left, left+width) and includes the right/bottom pixel.
        path.addRect(QRectF(selection.boundingRect()));
        return path;
    }
    // Non-rectangle: vertices are pixel coordinates, expand each 0.5px
    // away from the centroid so boundary pixels on the right/bottom are
    // not clipped in half. Ignore a duplicated closing point.
    int count = selection.size();
    if (count > 1 && selection.first() == selection.last())
        --count;
    QPointF centroid(0, 0);
    for (int i = 0; i < count; ++i)
        centroid += QPointF(selection.at(i));
    centroid /= count;
    QPolygonF expanded;
    expanded.reserve(count);
    for (int i = 0; i < count; ++i) {
        const QPointF pt(selection.at(i));
        QPointF offset = pt - centroid;
        const double length = qSqrt(offset.x() * offset.x() + offset.y() * offset.y());
        if (length > 0)
            offset *= 0.5 / length;
        expanded << (pt + offset);
    }
    path.addPolygon(expanded);
    path.closeSubpath();
    return path;
}

QImage PaintWidget::image() const
{
    return d->image;
}

void PaintWidget::onCursorChanged(QCursor cursor)
{
    viewport()->setCursor(cursor);
}

void PaintWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton) {
        d->isPanning = true;
        d->panLastPos = event->pos();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void PaintWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton && d->isPanning) {
        d->isPanning = false;
        if (d->currentTool)
            viewport()->setCursor(d->currentTool->getCursor());
        else
            viewport()->unsetCursor();
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void PaintWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (d->isPanning) {
        const QPoint delta = event->pos() - d->panLastPos;
        d->panLastPos = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
    if (d->currentTool) {
        if (sceneRect().contains(mapToScene(event->pos())))
            viewport()->setCursor(d->currentTool->getCursor());
        else
            viewport()->unsetCursor();
    }
    if (m_hRuler && m_hRuler->isVisible())
        m_hRuler->setMousePos(event->pos().x());
    if (m_vRuler && m_vRuler->isVisible())
        m_vRuler->setMousePos(event->pos().y());
}

void PaintWidget::leaveEvent(QEvent *event)
{
    QGraphicsView::leaveEvent(event);
    viewport()->unsetCursor();
    if (m_hRuler) m_hRuler->clearMousePos();
    if (m_vRuler) m_vRuler->clearMousePos();
}

void PaintWidget::enterEvent(QEnterEvent *event)
{
    QGraphicsView::enterEvent(event);
    if (d->currentTool)
        viewport()->setCursor(d->currentTool->getCursor());
}

void PaintWidget::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    updateRulers();
}

void PaintWidget::scrollContentsBy(int dx, int dy)
{
    QGraphicsView::scrollContentsBy(dx, dy);
    updateRulers();
}

void PaintWidget::updateRulers()
{
    if (!m_hRuler || !m_vRuler || !m_rulerCorner)
        return;

    const int t = RulerWidget::THICKNESS;
    // Position corner square, horizontal ruler, and vertical ruler inside
    // the QAbstractScrollArea frame (outside the viewport).
    m_rulerCorner->setGeometry(0, 0, t, t);
    m_hRuler->setGeometry(t, 0, qMax(0, width() - t), t);
    m_vRuler->setGeometry(0, t, t, qMax(0, height() - t));

    // Compute the scene coordinate visible at screen position 0
    QPointF topLeft = mapToScene(QPoint(0, 0));
    m_hRuler->setOrigin(static_cast<float>(topLeft.x()));
    m_vRuler->setOrigin(static_cast<float>(topLeft.y()));
    m_hRuler->setScale(d->scale);
    m_vRuler->setScale(d->scale);
}

void PaintWidget::showRulers(bool visible)
{
    if (m_hRuler)     m_hRuler->setVisible(visible);
    if (m_vRuler)     m_vRuler->setVisible(visible);
    if (m_rulerCorner) m_rulerCorner->setVisible(visible);
    setViewportMargins(visible ? RulerWidget::THICKNESS : 0,
                       visible ? RulerWidget::THICKNESS : 0, 0, 0);
    updateRulers();
}

bool PaintWidget::isRulersVisible() const
{
    return m_hRuler && m_hRuler->isVisible();
}

void PaintWidget::setRulerUnit(RulerWidget::Unit unit)
{
    if (m_hRuler) m_hRuler->setUnit(unit);
    if (m_vRuler) m_vRuler->setUnit(unit);
}

void PaintWidget::onSelectionChanged(QPolygon poly)
{
    d->selection = poly;
    if(!d->selection.isEmpty())
    {
        setSelectionVisible(true);
    }
}

void PaintWidget::setImagePath(QString path)
{
    d->imagePath = path;
}

QString PaintWidget::imagePath() const
{
    return d->imagePath;
}

QByteArray PaintWidget::exifBlob() const
{
    return d->exifBlob;
}

QString PaintWidget::exifString() const
{
    return d->exifString;
}

void PaintWidget::autoScale()
{
    //Scale paint area to fit window
    float scaleX = (float)this->geometry().width() / (float)image().width();
    float scaleY = (float)this->geometry().height() / (float)image().height();
    float scaleFactor = scaleX < scaleY ? scaleX : scaleY;

    if(scaleFactor < 1)
    {
        d->scale = scaleFactor;
        resetTransform();
        scale(d->scale, d->scale);
    }

    emit zoomChanged(d->scale);

    if(d->currentTool)
        d->currentTool->setScale(d->scale);

    updateRulers();
}

void PaintWidget::setScale(const QString &rate)
{
    resetTransform();
    d->scale = (rate.mid(0,rate.lastIndexOf("%"))).toFloat() / 100.0f;
    scale(d->scale, d->scale);

    if(d->currentTool)
        d->currentTool->setScale(d->scale);

    updateRulers();
}

float PaintWidget::getScale()
{
    return d->scale;
}

void PaintWidget::showProgressIndicator(bool visible)
{
    if(visible)
    {
        progressIndicator = new QProgressIndicator;
        progressIndicator->setSize(QSize(d->image.width()/4,d->image.height()/4));
        progressIndicator->setVisible(true);
        progressIndicator->startAnimation();
        QGraphicsProxyWidget *progressIndicatorProxy = scene()->addWidget(progressIndicator);
        progressIndicatorProxy->setPos(3*d->image.width()/8, 3*d->image.height()/8);
    }
    else
    {
        if(progressIndicator)
        {
            progressIndicator->stopAnimation();
            progressIndicator->setVisible(false);
        }
    }
}

void PaintWidget::wheelEvent(QWheelEvent *event)
{
    const QPointF p0scene = mapToScene(QPoint(event->position().x(), event->position().y()));
    float scaleFactor = 1.1f;
    bool zoomDirection;

    // Zoom in or out depending on user preference
    if(SETTINGS->getZoomDirection()=="0")
    {
        zoomDirection = event->angleDelta().y() > 0;
    }
    else
    {
        zoomDirection = event->angleDelta().y() < 0;
    }

    if(zoomDirection)
    {
       d->scale = d->scale / scaleFactor;
       d->scale = (d->scale < 0.1f) ? 0.1f : d->scale;
    }
    else
    {
       d->scale = d->scale * scaleFactor;
       d->scale = (d->scale > 8) ? 8 : d->scale;
    }

    resetTransform();
    scale(d->scale, d->scale);
    emit zoomChanged(d->scale);

    if(d->currentTool)
        d->currentTool->setScale(d->scale);

    const QPointF p1mouse = mapFromScene(p0scene);
    const QPointF move = p1mouse - event->position();
    horizontalScrollBar()->setValue(move.x() + horizontalScrollBar()->value());
    verticalScrollBar()->setValue(move.y() + verticalScrollBar()->value());
    updateRulers();
}

void PaintWidget::onContentChanged()
{
    ++m_imageGeneration;
    for(int i=historyList.size() - 1; i > historyIndex; i--)
    {
        historyList.removeAt(i);
    }

    historyList.append(d->image);
    historyIndex++;

    const int historyLimit = qMax(1, SETTINGS->getHistoryLimit().toInt());
    if(historyIndex > historyLimit)
    {
        historyList.removeFirst();
        historyIndex--;
    }
}

void PaintWidget::revert()
{
    historyIndex = 0;
    const bool selectionCleared = d->setImage(historyList.at(historyIndex));
    ++m_imageGeneration;
    updateRulers();
    if (selectionCleared)
        emit selectionChanged(false);
    this->contentChanged();
}

void PaintWidget::undo()
{
    if(isUndoEnabled())
    {
        historyIndex--;
        const bool selectionCleared = d->setImage(historyList.at(historyIndex));
        ++m_imageGeneration;
        updateRulers();
        if (selectionCleared)
            emit selectionChanged(false);
        this->contentChanged();
    }
}

void PaintWidget::redo()
{
    if(isRedoEnabled())
    {
        historyIndex++;
        const bool selectionCleared = d->setImage(historyList.at(historyIndex));
        ++m_imageGeneration;
        updateRulers();
        if (selectionCleared)
            emit selectionChanged(false);
        this->contentChanged();
    }
}

bool PaintWidget::isUndoEnabled()
{
    return (historyIndex > 0);
}

bool PaintWidget::isRedoEnabled()
{
    return (historyIndex < historyList.size() - 1);
}

int PaintWidget::undoCount()
{
    return historyIndex;
}

void PaintWidget::clearUndoHistory()
{
    historyIndex = 0;
    historyList.clear();
    historyList.append(d->image);
}

void PaintWidget::setSelectionVisible(bool visible)
{
    d->isSelectionVisible = visible;
    d->updateImageCanvas();
    emit selectionChanged(visible);
}

QPolygon PaintWidget::selection()
{
    return d->selection;
}

bool PaintWidget::isSelectionVisible()
{
    return d->isSelectionVisible;
}

void PaintWidget::setHotspotVisble(bool visible)
{
    d->hotspotVisible = visible;
}

void PaintWidget::clearStrokeSnapshot()
{
    d->preStrokeSnapshot = QImage();
}

void PaintWidget::selectAll()
{
    d->selection = d->image.rect();
    d->updateImageCanvas();
    emit selectionChanged(true);
}



void PaintWidget::showGrid(int width)
{
    d->showGrid(width);
}

bool PaintWidget::isGridEnabled()
{
    return d->showGridEnabled;
}

int PaintWidget::gridWidth() const
{
    return d->gridWidth;
}
