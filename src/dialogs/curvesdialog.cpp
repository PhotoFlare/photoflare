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

#include "curvesdialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtMath>

#include "../managers/FilterManager.h"

namespace {

// Build a 256-entry LUT from control points sorted by x, with the first
// point at x = 0 and the last at x = 255. A Catmull-Rom spline is used,
// with tangents limited Fritsch-Carlson style so a monotone set of
// points cannot overshoot into a non-monotone curve.
std::array<quint8, 256> buildLut(const QVector<QPointF> &points)
{
    std::array<quint8, 256> lut;
    const int n = points.size();
    if (n < 2) {
        for (int i = 0; i < 256; ++i)
            lut[i] = static_cast<quint8>(i);
        return lut;
    }

    // Segment slopes and Catmull-Rom tangents (dy/dx at each point).
    QVector<double> slope(n - 1);
    for (int i = 0; i < n - 1; ++i)
        slope[i] = (points[i + 1].y() - points[i].y())
                 / (points[i + 1].x() - points[i].x());
    QVector<double> tangent(n);
    tangent[0] = slope[0];
    tangent[n - 1] = slope[n - 2];
    for (int i = 1; i < n - 1; ++i)
        tangent[i] = 0.5 * (slope[i - 1] + slope[i]);

    // Limit tangents: zero where the slope changes sign, and cap the
    // magnitude at three times the neighbouring segment slopes.
    for (int i = 1; i < n - 1; ++i) {
        if (slope[i - 1] * slope[i] <= 0.0)
            tangent[i] = 0.0;
    }
    for (int i = 0; i < n - 1; ++i) {
        if (qFuzzyIsNull(slope[i])) {
            tangent[i] = 0.0;
            tangent[i + 1] = 0.0;
        } else {
            const double a = tangent[i] / slope[i];
            const double b = tangent[i + 1] / slope[i];
            const double s = a * a + b * b;
            if (s > 9.0) {
                const double tau = 3.0 / qSqrt(s);
                tangent[i] = tau * a * slope[i];
                tangent[i + 1] = tau * b * slope[i];
            }
        }
    }

    int seg = 0;
    for (int x = 0; x < 256; ++x) {
        while (seg < n - 2 && x > points[seg + 1].x())
            ++seg;
        const double x0 = points[seg].x();
        const double x1 = points[seg + 1].x();
        const double y0 = points[seg].y();
        const double y1 = points[seg + 1].y();
        const double h = x1 - x0;
        const double t = (x - x0) / h;
        const double t2 = t * t;
        const double t3 = t2 * t;
        // Cubic Hermite basis.
        const double y = (2.0 * t3 - 3.0 * t2 + 1.0) * y0
                       + (t3 - 2.0 * t2 + t) * h * tangent[seg]
                       + (-2.0 * t3 + 3.0 * t2) * y1
                       + (t3 - t2) * h * tangent[seg + 1];
        lut[x] = static_cast<quint8>(qBound(0, qRound(y), 255));
    }
    // Endpoints are exact by construction; pin them against rounding.
    lut[0] = static_cast<quint8>(qBound(0, qRound(points.first().y()), 255));
    lut[255] = static_cast<quint8>(qBound(0, qRound(points.last().y()), 255));
    return lut;
}

} // namespace

CurveWidget::CurveWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(256, 256);
    setMouseTracking(false);
    for (int i = 0; i < 4; ++i)
        resetChannel(i);
}

void CurveWidget::setChannel(int channel)
{
    if (channel < 0 || channel > 3 || channel == m_channel)
        return;
    m_channel = channel;
    m_dragIndex = -1;
    update();
}

void CurveWidget::resetChannel(int channel)
{
    m_points[channel] = {QPointF(0.0, 0.0), QPointF(255.0, 255.0)};
    if (channel == m_channel) {
        update();
        emit curveChanged();
    }
}

std::array<quint8, 256> CurveWidget::lut(int channel) const
{
    return buildLut(m_points[channel]);
}

QRectF CurveWidget::plotRect() const
{
    return QRectF(rect()).adjusted(8.0, 8.0, -8.0, -8.0);
}

QPointF CurveWidget::toPlot(const QPointF &value) const
{
    const QRectF r = plotRect();
    return QPointF(r.left() + value.x() / 255.0 * r.width(),
                   r.bottom() - value.y() / 255.0 * r.height());
}

QPointF CurveWidget::toValue(const QPointF &pixel) const
{
    const QRectF r = plotRect();
    return QPointF(qBound(0.0, (pixel.x() - r.left()) / r.width() * 255.0, 255.0),
                   qBound(0.0, (r.bottom() - pixel.y()) / r.height() * 255.0, 255.0));
}

int CurveWidget::pointAt(const QPointF &pixel) const
{
    const QVector<QPointF> &points = m_points[m_channel];
    for (int i = 0; i < points.size(); ++i) {
        if (QLineF(pixel, toPlot(points[i])).length() <= 8.0)
            return i;
    }
    return -1;
}

void CurveWidget::deletePoint(int index)
{
    QVector<QPointF> &points = m_points[m_channel];
    if (index <= 0 || index >= points.size() - 1)
        return; // endpoints cannot be deleted
    points.remove(index);
    m_dragIndex = -1;
    update();
    emit curveChanged();
}

void CurveWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = plotRect();

    painter.fillRect(rect(), palette().base());
    painter.setPen(QPen(palette().mid().color(), 1));
    for (int i = 0; i <= 4; ++i) {
        const double fx = r.left() + r.width() * i / 4.0;
        const double fy = r.top() + r.height() * i / 4.0;
        painter.drawLine(QPointF(fx, r.top()), QPointF(fx, r.bottom()));
        painter.drawLine(QPointF(r.left(), fy), QPointF(r.right(), fy));
    }
    // Identity diagonal.
    painter.setPen(QPen(palette().mid().color(), 1, Qt::DashLine));
    painter.drawLine(r.bottomLeft(), r.topRight());

    static const QColor channelColours[4] = {
        QColor(0x33, 0x33, 0x33), QColor(0xc0, 0x39, 0x2b),
        QColor(0x27, 0xae, 0x60), QColor(0x29, 0x80, 0xb9)};
    const std::array<quint8, 256> table = lut(m_channel);
    QPolygonF curve;
    for (int x = 0; x < 256; ++x)
        curve << toPlot(QPointF(x, table[x]));
    painter.setPen(QPen(channelColours[m_channel], 2));
    painter.drawPolyline(curve);

    painter.setBrush(palette().base());
    for (const QPointF &point : m_points[m_channel]) {
        painter.setPen(QPen(channelColours[m_channel], 2));
        painter.drawEllipse(toPlot(point), 4.0, 4.0);
    }
}

void CurveWidget::mousePressEvent(QMouseEvent *event)
{
    const QPointF pixel = event->position();
    const int index = pointAt(pixel);
    if (event->button() == Qt::RightButton) {
        if (index > 0)
            deletePoint(index);
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    if (index >= 0) {
        m_dragIndex = index;
        return;
    }
    // Click on empty plot area adds a point and starts dragging it.
    const QPointF value = toValue(pixel);
    QVector<QPointF> &points = m_points[m_channel];
    int insertAt = 1;
    while (insertAt < points.size() - 1 && points[insertAt].x() < value.x())
        ++insertAt;
    // Keep at least one input level between neighbouring points.
    if (value.x() <= points[insertAt - 1].x() + 0.5
        || value.x() >= points[insertAt].x() - 0.5)
        return;
    points.insert(insertAt, value);
    m_dragIndex = insertAt;
    update();
    emit curveChanged();
}

void CurveWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragIndex < 0)
        return;
    QVector<QPointF> &points = m_points[m_channel];
    const QPointF value = toValue(event->position());
    QPointF &point = points[m_dragIndex];
    point.setY(value.y());
    if (m_dragIndex > 0 && m_dragIndex < points.size() - 1) {
        // Interior points move freely but may not cross neighbours.
        const double minX = points[m_dragIndex - 1].x() + 1.0;
        const double maxX = points[m_dragIndex + 1].x() - 1.0;
        point.setX(qBound(minX, value.x(), maxX));
    }
    // Endpoint x stays fixed at 0 / 255; only y moves.
    update();
    emit curveChanged();
}

void CurveWidget::mouseReleaseEvent(QMouseEvent *event)
{
    Q_UNUSED(event);
    m_dragIndex = -1;
}

void CurveWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    const int index = pointAt(event->position());
    if (index > 0)
        deletePoint(index);
}

CurvesDialog::CurvesDialog(QWidget *parent, const QImage &preview)
    : QDialog(parent)
    , m_curve(new CurveWidget(this))
    , m_channelBox(new QComboBox(this))
    , m_previewLabel(new QLabel(this))
{
    setWindowTitle(tr("Curves"));
    m_previewSource = preview.scaled(256, 256, Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation);

    m_channelBox->addItems({tr("RGB"), tr("Red"), tr("Green"), tr("Blue")});
    m_previewLabel->setMinimumSize(128, 128);
    m_previewLabel->setAlignment(Qt::AlignCenter);

    QPushButton *resetButton = new QPushButton(tr("Reset"), this);
    resetButton->setToolTip(tr("Reset the current channel's curve"));

    QDialogButtonBox *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);

    QHBoxLayout *topRow = new QHBoxLayout;
    topRow->addWidget(new QLabel(tr("Channel:"), this));
    topRow->addWidget(m_channelBox);
    topRow->addStretch();
    topRow->addWidget(resetButton);

    QHBoxLayout *middleRow = new QHBoxLayout;
    middleRow->addWidget(m_curve, 1);
    middleRow->addWidget(m_previewLabel, 1);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(topRow);
    layout->addLayout(middleRow);
    layout->addWidget(new QLabel(
        tr("Click to add a point, drag to move it, right-click or "
           "double-click a point to delete it."), this));
    layout->addWidget(buttons);

    connect(m_channelBox, &QComboBox::currentIndexChanged,
            m_curve, &CurveWidget::setChannel);
    connect(resetButton, &QPushButton::clicked, this, [this]() {
        m_curve->resetChannel(m_curve->channel());
    });
    connect(m_curve, &CurveWidget::curveChanged,
            this, &CurvesDialog::updatePreview);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    updatePreview();
}

std::array<std::array<quint8, 256>, 4> CurvesDialog::luts() const
{
    std::array<std::array<quint8, 256>, 4> tables;
    for (int i = 0; i < 4; ++i)
        tables[i] = m_curve->lut(i);
    return tables;
}

void CurvesDialog::updatePreview()
{
    if (m_previewSource.isNull())
        return;
    const QImage preview = FilterManager::instance()->applyCurves(
        m_previewSource, luts());
    m_previewLabel->setPixmap(QPixmap::fromImage(preview));
}
