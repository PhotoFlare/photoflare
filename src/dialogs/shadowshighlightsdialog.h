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

#ifndef SHADOWSHIGHLIGHTSDIALOG_H
#define SHADOWSHIGHLIGHTSDIALOG_H

#include <QDialog>
#include <QImage>

class QLabel;
class QSlider;
class QSpinBox;

// Self-contained Shadows/Highlights dialog (no .ui file): three
// slider/spinbox pairs, Reset, and a live preview thumbnail rendered
// through FilterManager::applyShadowsHighlights().
//
// Sign convention (both sliders are amounts, 0 = no change):
//   Shadows    0..100  higher lifts (brightens) dark areas more.
//   Highlights 0..100  higher recovers (darkens) bright areas more.
//   Radius     1..100  mask blur radius in image pixels. Larger values
//                      soften the transition between adjusted and
//                      unadjusted areas; very large values can show a
//                      mild halo next to strong edges.
class ShadowsHighlightsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ShadowsHighlightsDialog(QWidget *parent, const QImage &image);
    ~ShadowsHighlightsDialog() override = default;

    int shadows() const { return m_shadows; }
    int highlights() const { return m_highlights; }
    int radius() const { return m_radius; }
    // True when accepting the dialog would not change the image.
    bool isIdentity() const { return m_shadows == 0 && m_highlights == 0; }

private slots:
    void onShadowsChanged(int value);
    void onHighlightsChanged(int value);
    void onRadiusChanged(int value);
    void onResetClicked();

private:
    void buildUi();
    void refreshControls();
    void updatePreview();

    QImage m_previewSource;
    int m_originalWidth = 0;
    int m_shadows = 0;
    int m_highlights = 0;
    int m_radius = 30;
    bool m_updating = false;

    QLabel *m_previewLabel = nullptr;
    QSlider *m_shadowsSlider = nullptr;
    QSpinBox *m_shadowsSpin = nullptr;
    QSlider *m_highlightsSlider = nullptr;
    QSpinBox *m_highlightsSpin = nullptr;
    QSlider *m_radiusSlider = nullptr;
    QSpinBox *m_radiusSpin = nullptr;
};

#endif // SHADOWSHIGHLIGHTSDIALOG_H
