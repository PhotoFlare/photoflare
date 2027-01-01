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

// Levels dialog class for the Photoflare application.
// Clean-room implementation: histogram, per-channel input/output levels
// and midtone gamma, rendered through FilterManager::applyLevels().

#include <cmath>
#include <cstring>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include "levelsdialog.h"

namespace {

// Fraction of pixels clipped from each tail by the Auto button.
const double kAutoClipFraction = 0.001; // 0.1%

bool paramsAreIdentity(const FilterManager::LevelsParams &p)
{
    return p.inputBlack == 0 && p.inputWhite == 255 && p.gamma == 1.0
        && p.outputBlack == 0 && p.outputWhite == 255;
}

} // namespace

LevelsHistogramWidget::LevelsHistogramWidget(QWidget *parent)
    : QWidget(parent)
{
    std::memset(m_bins, 0, sizeof(m_bins));
    setMinimumSize(320, 130);
}

void LevelsHistogramWidget::setBins(const double bins[4][256])
{
    std::memcpy(m_bins, bins, sizeof(m_bins));
    update();
}

void LevelsHistogramWidget::setChannel(int channel)
{
    m_channel = qBound(0, channel, 3);
    update();
}

void LevelsHistogramWidget::setShowChannels(bool show)
{
    m_showChannels = show;
    update();
}

void LevelsHistogramWidget::setMarkers(int inputBlack, double gamma, int inputWhite)
{
    m_inputBlack = inputBlack;
    m_gamma = gamma;
    m_inputWhite = inputWhite;
    update();
}

QSize LevelsHistogramWidget::sizeHint() const
{
    return QSize(360, 150);
}

QSize LevelsHistogramWidget::minimumSizeHint() const
{
    return QSize(320, 130);
}

void LevelsHistogramWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    const QRect area = rect().adjusted(0, 0, -1, -1);
    painter.fillRect(area, palette().base());
    painter.setPen(palette().mid().color());
    painter.drawRect(area);

    // Which bins to draw: luminance always, plus the per-channel bins
    // when requested (all three for RGB, just the selected one otherwise).
    bool drawBin[4] = {true, false, false, false};
    if (m_showChannels) {
        if (m_channel == 0) {
            drawBin[1] = drawBin[2] = drawBin[3] = true;
        } else {
            drawBin[m_channel] = true;
        }
    } else if (m_channel != 0) {
        drawBin[m_channel] = true;
    }

    double maxBin = 0.0;
    for (int c = 0; c < 4; ++c) {
        if (!drawBin[c])
            continue;
        for (int v = 0; v < 256; ++v)
            maxBin = qMax(maxBin, m_bins[c][v]);
    }
    if (maxBin <= 0.0)
        return;

    // Square-root scale so small bins stay visible next to a big peak.
    const double maxScale = std::sqrt(maxBin);
    const double barWidth = area.width() / 256.0;
    const QColor colours[4] = {
        QColor(128, 128, 128, 160), // luminance
        QColor(220, 40, 40, 110),   // red
        QColor(40, 180, 40, 110),   // green
        QColor(40, 80, 220, 110)    // blue
    };

    painter.setPen(Qt::NoPen);
    for (int c = 0; c < 4; ++c) {
        if (!drawBin[c])
            continue;
        painter.setBrush(colours[c]);
        for (int v = 0; v < 256; ++v) {
            if (m_bins[c][v] <= 0.0)
                continue;
            const double h = std::sqrt(m_bins[c][v]) / maxScale * (area.height() - 2);
            const double x = area.left() + v * barWidth;
            painter.drawRect(QRectF(x, area.bottom() - h, qMax(1.0, barWidth), h));
        }
    }

    // Input black / midtone / input white markers. The midtone marker
    // sits at the input value that maps to 50% output:
    // ((v - black) / (white - black)) ^ (1 / gamma) = 0.5.
    const double mid = m_inputBlack
        + (m_inputWhite - m_inputBlack) * std::pow(0.5, m_gamma);
    struct Marker { double value; QColor colour; };
    const Marker markers[3] = {
        {static_cast<double>(m_inputBlack), Qt::black},
        {mid, QColor(128, 128, 128)},
        {static_cast<double>(m_inputWhite), Qt::white}
    };
    for (const Marker &marker : markers) {
        const double x = area.left() + marker.value / 255.0 * area.width();
        painter.setPen(QPen(marker.colour, 1, Qt::DashLine));
        painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
    }
}

LevelsDialog::LevelsDialog(QWidget *parent, const QImage &image)
    : QDialog(parent)
{
    std::memset(m_bins, 0, sizeof(m_bins));
    setWindowTitle(tr("Levels"));
    setModal(true);

    computeHistogram(image);
    if (!image.isNull()) {
        m_previewSource = image.scaled(320, 240, Qt::KeepAspectRatio,
                                       Qt::SmoothTransformation);
    }

    buildUi();
    m_histogram->setBins(m_bins);
    refreshControls();
    updatePreview();
}

void LevelsDialog::buildUi()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    QHBoxLayout *channelLayout = new QHBoxLayout;
    channelLayout->addWidget(new QLabel(tr("Channel:"), this));
    m_channelCombo = new QComboBox(this);
    m_channelCombo->addItem(tr("RGB"));
    m_channelCombo->addItem(tr("Red"));
    m_channelCombo->addItem(tr("Green"));
    m_channelCombo->addItem(tr("Blue"));
    channelLayout->addWidget(m_channelCombo);
    m_showChannelsCheck = new QCheckBox(tr("Show RGB channels"), this);
    m_showChannelsCheck->setChecked(true);
    channelLayout->addWidget(m_showChannelsCheck);
    channelLayout->addStretch();
    mainLayout->addLayout(channelLayout);

    m_histogram = new LevelsHistogramWidget(this);
    mainLayout->addWidget(m_histogram);

    m_previewLabel = new QLabel(this);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setMinimumSize(320, 180);
    m_previewLabel->setFrameShape(QFrame::StyledPanel);
    mainLayout->addWidget(m_previewLabel);

    QGridLayout *grid = new QGridLayout;
    grid->setColumnStretch(1, 1);

    auto addIntRow = [this, grid](int row, const QString &label, int min, int max,
                                  QSlider **slider, QSpinBox **spin) {
        grid->addWidget(new QLabel(label, this), row, 0);
        *slider = new QSlider(Qt::Horizontal, this);
        (*slider)->setRange(min, max);
        grid->addWidget(*slider, row, 1);
        *spin = new QSpinBox(this);
        (*spin)->setRange(min, max);
        grid->addWidget(*spin, row, 2);
    };

    addIntRow(0, tr("Input black:"), 0, 254, &m_inputBlackSlider, &m_inputBlackSpin);

    grid->addWidget(new QLabel(tr("Midtone (gamma):"), this), 1, 0);
    m_gammaSlider = new QSlider(Qt::Horizontal, this);
    m_gammaSlider->setRange(10, 999); // gamma x 100: 0.10 - 9.99
    grid->addWidget(m_gammaSlider, 1, 1);
    m_gammaSpin = new QDoubleSpinBox(this);
    m_gammaSpin->setRange(0.10, 9.99);
    m_gammaSpin->setSingleStep(0.01);
    m_gammaSpin->setDecimals(2);
    grid->addWidget(m_gammaSpin, 1, 2);

    addIntRow(2, tr("Input white:"), 1, 255, &m_inputWhiteSlider, &m_inputWhiteSpin);
    addIntRow(3, tr("Output black:"), 0, 254, &m_outputBlackSlider, &m_outputBlackSpin);
    addIntRow(4, tr("Output white:"), 1, 255, &m_outputWhiteSlider, &m_outputWhiteSpin);
    mainLayout->addLayout(grid);

    QHBoxLayout *buttonLayout = new QHBoxLayout;
    QPushButton *autoButton = new QPushButton(tr("Auto"), this);
    QPushButton *resetButton = new QPushButton(tr("Reset"), this);
    buttonLayout->addWidget(autoButton);
    buttonLayout->addWidget(resetButton);
    buttonLayout->addStretch();
    QDialogButtonBox *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttonLayout->addWidget(buttonBox);
    mainLayout->addLayout(buttonLayout);

    connect(m_channelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &LevelsDialog::onChannelChanged);
    connect(m_showChannelsCheck, &QCheckBox::toggled,
            m_histogram, &LevelsHistogramWidget::setShowChannels);
    connect(m_inputBlackSlider, &QSlider::valueChanged,
            this, &LevelsDialog::onInputBlackChanged);
    connect(m_inputBlackSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &LevelsDialog::onInputBlackChanged);
    connect(m_inputWhiteSlider, &QSlider::valueChanged,
            this, &LevelsDialog::onInputWhiteChanged);
    connect(m_inputWhiteSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &LevelsDialog::onInputWhiteChanged);
    connect(m_gammaSlider, &QSlider::valueChanged,
            this, &LevelsDialog::onGammaChanged);
    connect(m_gammaSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &LevelsDialog::onGammaSpinChanged);
    connect(m_outputBlackSlider, &QSlider::valueChanged,
            this, &LevelsDialog::onOutputBlackChanged);
    connect(m_outputBlackSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &LevelsDialog::onOutputBlackChanged);
    connect(m_outputWhiteSlider, &QSlider::valueChanged,
            this, &LevelsDialog::onOutputWhiteChanged);
    connect(m_outputWhiteSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &LevelsDialog::onOutputWhiteChanged);
    connect(autoButton, &QPushButton::clicked, this, &LevelsDialog::onAutoClicked);
    connect(resetButton, &QPushButton::clicked, this, &LevelsDialog::onResetClicked);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void LevelsDialog::computeHistogram(const QImage &image)
{
    if (image.isNull())
        return;
    // Non-premultiplied so the bins see the real colours; each pixel is
    // weighted by its alpha (a / 255) and fully transparent pixels are
    // ignored, since their colour is undefined.
    const QImage img = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const int a = qAlpha(line[x]);
            if (a == 0)
                continue;
            const double weight = a / 255.0;
            const int r = qRed(line[x]);
            const int g = qGreen(line[x]);
            const int b = qBlue(line[x]);
            const int luminance = qRound(0.2126 * r + 0.7152 * g + 0.0722 * b);
            m_bins[0][qBound(0, luminance, 255)] += weight;
            m_bins[1][r] += weight;
            m_bins[2][g] += weight;
            m_bins[3][b] += weight;
        }
    }
}

FilterManager::LevelsParams &LevelsDialog::currentParams()
{
    return m_params[m_channel];
}

void LevelsDialog::levelsParams(FilterManager::LevelsParams params[4]) const
{
    for (int i = 0; i < 4; ++i)
        params[i] = m_params[i];
}

bool LevelsDialog::isIdentity() const
{
    for (int i = 0; i < 4; ++i) {
        if (!paramsAreIdentity(m_params[i]))
            return false;
    }
    return true;
}

void LevelsDialog::refreshControls()
{
    m_updating = true;
    const FilterManager::LevelsParams &p = m_params[m_channel];
    m_inputBlackSlider->setValue(p.inputBlack);
    m_inputBlackSpin->setValue(p.inputBlack);
    m_gammaSlider->setValue(qRound(p.gamma * 100.0));
    m_gammaSpin->setValue(p.gamma);
    m_inputWhiteSlider->setValue(p.inputWhite);
    m_inputWhiteSpin->setValue(p.inputWhite);
    m_outputBlackSlider->setValue(p.outputBlack);
    m_outputBlackSpin->setValue(p.outputBlack);
    m_outputWhiteSlider->setValue(p.outputWhite);
    m_outputWhiteSpin->setValue(p.outputWhite);
    m_histogram->setChannel(m_channel);
    m_histogram->setMarkers(p.inputBlack, p.gamma, p.inputWhite);
    m_updating = false;
}

void LevelsDialog::updatePreview()
{
    if (m_previewSource.isNull())
        return;
    const QImage preview = FilterManager::instance()->applyLevels(m_previewSource, m_params);
    m_previewLabel->setPixmap(QPixmap::fromImage(preview));
}

void LevelsDialog::onChannelChanged(int index)
{
    m_channel = qBound(0, index, 3);
    refreshControls();
}

void LevelsDialog::onInputBlackChanged(int value)
{
    if (m_updating)
        return;
    FilterManager::LevelsParams &p = currentParams();
    p.inputBlack = qBound(0, qMin(value, p.inputWhite - 1), 254);
    refreshControls();
    updatePreview();
}

void LevelsDialog::onInputWhiteChanged(int value)
{
    if (m_updating)
        return;
    FilterManager::LevelsParams &p = currentParams();
    p.inputWhite = qBound(p.inputBlack + 1, value, 255);
    refreshControls();
    updatePreview();
}

void LevelsDialog::onGammaChanged(int sliderValue)
{
    if (m_updating)
        return;
    currentParams().gamma = qBound(0.10, sliderValue / 100.0, 9.99);
    refreshControls();
    updatePreview();
}

void LevelsDialog::onGammaSpinChanged(double value)
{
    if (m_updating)
        return;
    currentParams().gamma = qBound(0.10, value, 9.99);
    refreshControls();
    updatePreview();
}

void LevelsDialog::onOutputBlackChanged(int value)
{
    if (m_updating)
        return;
    FilterManager::LevelsParams &p = currentParams();
    p.outputBlack = qBound(0, qMin(value, p.outputWhite - 1), 254);
    refreshControls();
    updatePreview();
}

void LevelsDialog::onOutputWhiteChanged(int value)
{
    if (m_updating)
        return;
    FilterManager::LevelsParams &p = currentParams();
    p.outputWhite = qBound(p.outputBlack + 1, value, 255);
    refreshControls();
    updatePreview();
}

void LevelsDialog::onAutoClicked()
{
    // Clip 0.1% from each tail of the selected channel's histogram
    // (luminance for RGB, the channel itself for R/G/B) and use the
    // resulting values as the input black/white points.
    const double *bins = m_bins[m_channel];
    double total = 0.0;
    for (int v = 0; v < 256; ++v)
        total += bins[v];
    if (total <= 0.0)
        return;

    const double clip = total * kAutoClipFraction;
    int low = 0;
    double cumulative = 0.0;
    while (low < 255 && cumulative + bins[low] <= clip) {
        cumulative += bins[low];
        ++low;
    }
    int high = 255;
    cumulative = 0.0;
    while (high > 0 && cumulative + bins[high] <= clip) {
        cumulative += bins[high];
        --high;
    }
    if (low >= high)
        return; // Flat histogram: nothing sensible to stretch.

    FilterManager::LevelsParams &p = currentParams();
    p.inputBlack = qBound(0, low, 254);
    p.inputWhite = qBound(p.inputBlack + 1, high, 255);
    refreshControls();
    updatePreview();
}

void LevelsDialog::onResetClicked()
{
    for (int i = 0; i < 4; ++i)
        m_params[i] = FilterManager::LevelsParams();
    refreshControls();
    updatePreview();
}
