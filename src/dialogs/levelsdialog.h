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

#ifndef LEVELSDIALOG_H
#define LEVELSDIALOG_H

#include <QDialog>
#include <QImage>
#include <QWidget>

#include "../managers/FilterManager.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSlider;
class QSpinBox;

// Histogram for the Levels dialog. Bin 0 is luminance, bins 1-3 are the
// red, green and blue channels. Bins are alpha-weighted sums (see
// LevelsDialog), so they are doubles rather than pixel counts.
class LevelsHistogramWidget : public QWidget
{
public:
    explicit LevelsHistogramWidget(QWidget *parent = nullptr);

    void setBins(const double bins[4][256]);
    // channel: 0 = RGB (luminance), 1 = red, 2 = green, 3 = blue.
    void setChannel(int channel);
    void setShowChannels(bool show);
    void setMarkers(int inputBlack, double gamma, int inputWhite);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    double m_bins[4][256];
    int m_channel = 0;
    bool m_showChannels = true;
    int m_inputBlack = 0;
    int m_inputWhite = 255;
    double m_gamma = 1.0;
};

// Self-contained Levels dialog (no .ui file): histogram, per-channel
// input black/white, midtone gamma and output black/white, with Auto,
// Reset and a live preview thumbnail rendered through FilterManager.
//
// Parameter indices match FilterManager::applyLevels(): 0 = RGB master
// (applied first), 1 = red, 2 = green, 3 = blue.
class LevelsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LevelsDialog(QWidget *parent, const QImage &image);
    ~LevelsDialog() override = default;

    // Fills params[4] with the current settings (0 = RGB, 1 = R, 2 = G, 3 = B).
    void levelsParams(FilterManager::LevelsParams params[4]) const;
    bool isIdentity() const;

private slots:
    void onChannelChanged(int index);
    void onInputBlackChanged(int value);
    void onInputWhiteChanged(int value);
    void onGammaChanged(int sliderValue);
    void onGammaSpinChanged(double value);
    void onOutputBlackChanged(int value);
    void onOutputWhiteChanged(int value);
    void onAutoClicked();
    void onResetClicked();

private:
    void buildUi();
    void computeHistogram(const QImage &image);
    void refreshControls();
    void updatePreview();
    FilterManager::LevelsParams &currentParams();

    QImage m_previewSource;
    double m_bins[4][256];
    FilterManager::LevelsParams m_params[4];
    int m_channel = 0;
    bool m_updating = false;

    QComboBox *m_channelCombo = nullptr;
    QCheckBox *m_showChannelsCheck = nullptr;
    LevelsHistogramWidget *m_histogram = nullptr;
    QLabel *m_previewLabel = nullptr;
    QSlider *m_inputBlackSlider = nullptr;
    QSpinBox *m_inputBlackSpin = nullptr;
    QSlider *m_gammaSlider = nullptr;
    QDoubleSpinBox *m_gammaSpin = nullptr;
    QSlider *m_inputWhiteSlider = nullptr;
    QSpinBox *m_inputWhiteSpin = nullptr;
    QSlider *m_outputBlackSlider = nullptr;
    QSpinBox *m_outputBlackSpin = nullptr;
    QSlider *m_outputWhiteSlider = nullptr;
    QSpinBox *m_outputWhiteSpin = nullptr;
};

#endif // LEVELSDIALOG_H
