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

#ifndef CURVESDIALOG_H
#define CURVESDIALOG_H

#include <QDialog>
#include <QImage>
#include <QPointF>
#include <QVector>
#include <array>

class QComboBox;
class QLabel;

// Editable tone-curve widget. Points are kept in image coordinates
// (x = input 0..255, y = output 0..255), sorted by x. The two end
// points always sit at x = 0 and x = 255; only their y can move.
class CurveWidget : public QWidget
{
    Q_OBJECT
public:
    enum Channel { RgbChannel = 0, RedChannel, GreenChannel, BlueChannel };

    explicit CurveWidget(QWidget *parent = nullptr);

    void setChannel(int channel);
    int channel() const { return m_channel; }
    void resetChannel(int channel);
    // 256-entry lookup table for one channel, built from its points.
    std::array<quint8, 256> lut(int channel) const;

signals:
    void curveChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    QRectF plotRect() const;
    QPointF toPlot(const QPointF &value) const;   // value -> widget pixels
    QPointF toValue(const QPointF &pixel) const;  // widget pixels -> value
    int pointAt(const QPointF &pixel) const;      // index or -1
    void deletePoint(int index);

    std::array<QVector<QPointF>, 4> m_points;
    int m_channel = RgbChannel;
    int m_dragIndex = -1;
};

// Self-contained Curves dialog (no .ui file): channel selector, curve
// editor, live preview thumbnail, Reset / OK / Cancel.
class CurvesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit CurvesDialog(QWidget *parent, const QImage &preview);

    // Lookup tables in order: RGB (applied first), R, G, B.
    std::array<std::array<quint8, 256>, 4> luts() const;

private slots:
    void updatePreview();

private:
    CurveWidget *m_curve;
    QComboBox *m_channelBox;
    QLabel *m_previewLabel;
    QImage m_previewSource;
};

#endif // CURVESDIALOG_H
