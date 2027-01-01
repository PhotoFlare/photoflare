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

#ifndef WHITEBALANCEDIALOG_H
#define WHITEBALANCEDIALOG_H

#include <QDialog>
#include <QImage>

#include "../managers/FilterManager.h"

class QLabel;
class QSlider;

// Self-contained White Balance dialog (no .ui file): Temperature and
// Tint sliders (-100..100), an Auto (gray-world) button, Reset, a live
// preview thumbnail and OK / Cancel.
//
// Auto does not move the sliders: it stores gray-world gains as a base
// correction and resets the sliders to 0, so Temperature/Tint then act
// as a fine adjustment multiplied on top of the Auto gains. Reset
// clears both the Auto gains and the sliders.
class WhiteBalanceDialog : public QDialog
{
    Q_OBJECT
public:
    explicit WhiteBalanceDialog(QWidget *parent, const QImage &image);

    int temperature() const;
    int tint() const;
    // Effective per-channel gains: Auto base gains (identity unless
    // Auto was pressed) multiplied by the slider gains.
    FilterManager::WhiteBalanceGains gains() const;

private slots:
    void updatePreview();
    void applyAuto();
    void reset();

private:
    QSlider *m_temperatureSlider;
    QSlider *m_tintSlider;
    QLabel *m_temperatureValue;
    QLabel *m_tintValue;
    QLabel *m_autoLabel;
    QLabel *m_previewLabel;
    QImage m_source;         // full image, for the Auto calculation
    QImage m_previewSource;  // downscaled copy, for the preview
    FilterManager::WhiteBalanceGains m_autoGains;
};

#endif // WHITEBALANCEDIALOG_H
