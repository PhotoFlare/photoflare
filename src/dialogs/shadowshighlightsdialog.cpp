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

// Shadows/Highlights dialog class for the Photoflare application.
// Clean-room implementation rendered through
// FilterManager::applyShadowsHighlights().

#include <QDialogButtonBox>
#include <QFrame>
#include <QPixmap>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include "shadowshighlightsdialog.h"
#include "../managers/FilterManager.h"

namespace {
const int kDefaultRadius = 30;
} // namespace

ShadowsHighlightsDialog::ShadowsHighlightsDialog(QWidget *parent,
                                                 const QImage &image)
    : QDialog(parent)
    , m_originalWidth(image.width())
    , m_radius(kDefaultRadius)
{
    setWindowTitle(tr("Shadows/Highlights"));
    setModal(true);

    if (!image.isNull()) {
        m_previewSource = image.scaled(320, 240, Qt::KeepAspectRatio,
                                       Qt::SmoothTransformation);
    }

    buildUi();
    refreshControls();
    updatePreview();
}

void ShadowsHighlightsDialog::buildUi()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    m_previewLabel = new QLabel(this);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setMinimumSize(320, 180);
    m_previewLabel->setFrameShape(QFrame::StyledPanel);
    mainLayout->addWidget(m_previewLabel);

    QGridLayout *grid = new QGridLayout;
    grid->setColumnStretch(1, 1);

    auto addRow = [this, grid](int row, const QString &label, int min, int max,
                               const QString &suffix, QSlider **slider,
                               QSpinBox **spin) {
        grid->addWidget(new QLabel(label, this), row, 0);
        *slider = new QSlider(Qt::Horizontal, this);
        (*slider)->setRange(min, max);
        grid->addWidget(*slider, row, 1);
        *spin = new QSpinBox(this);
        (*spin)->setRange(min, max);
        if (!suffix.isEmpty())
            (*spin)->setSuffix(suffix);
        grid->addWidget(*spin, row, 2);
    };

    addRow(0, tr("Shadows:"), 0, 100, QString(),
           &m_shadowsSlider, &m_shadowsSpin);
    addRow(1, tr("Highlights:"), 0, 100, QString(),
           &m_highlightsSlider, &m_highlightsSpin);
    addRow(2, tr("Radius:"), 1, 100, tr(" px"),
           &m_radiusSlider, &m_radiusSpin);
    mainLayout->addLayout(grid);

    QHBoxLayout *buttonLayout = new QHBoxLayout;
    QPushButton *resetButton = new QPushButton(tr("Reset"), this);
    buttonLayout->addWidget(resetButton);
    buttonLayout->addStretch();
    QDialogButtonBox *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttonLayout->addWidget(buttonBox);
    mainLayout->addLayout(buttonLayout);

    connect(m_shadowsSlider, &QSlider::valueChanged,
            this, &ShadowsHighlightsDialog::onShadowsChanged);
    connect(m_shadowsSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &ShadowsHighlightsDialog::onShadowsChanged);
    connect(m_highlightsSlider, &QSlider::valueChanged,
            this, &ShadowsHighlightsDialog::onHighlightsChanged);
    connect(m_highlightsSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &ShadowsHighlightsDialog::onHighlightsChanged);
    connect(m_radiusSlider, &QSlider::valueChanged,
            this, &ShadowsHighlightsDialog::onRadiusChanged);
    connect(m_radiusSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &ShadowsHighlightsDialog::onRadiusChanged);
    connect(resetButton, &QPushButton::clicked,
            this, &ShadowsHighlightsDialog::onResetClicked);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void ShadowsHighlightsDialog::refreshControls()
{
    m_updating = true;
    m_shadowsSlider->setValue(m_shadows);
    m_shadowsSpin->setValue(m_shadows);
    m_highlightsSlider->setValue(m_highlights);
    m_highlightsSpin->setValue(m_highlights);
    m_radiusSlider->setValue(m_radius);
    m_radiusSpin->setValue(m_radius);
    m_updating = false;
}

void ShadowsHighlightsDialog::updatePreview()
{
    if (m_previewSource.isNull())
        return;
    // The radius is in full-image pixels; scale it down for the
    // thumbnail so the preview shows roughly the same transition
    // width as the applied result.
    int previewRadius = m_radius;
    if (m_originalWidth > 0 && m_previewSource.width() < m_originalWidth) {
        previewRadius = qMax(1, qRound(m_radius
                                       * static_cast<double>(m_previewSource.width())
                                       / m_originalWidth));
    }
    const QImage preview = FilterManager::instance()->applyShadowsHighlights(
        m_previewSource, m_shadows, m_highlights, previewRadius);
    m_previewLabel->setPixmap(QPixmap::fromImage(preview));
}

void ShadowsHighlightsDialog::onShadowsChanged(int value)
{
    if (m_updating)
        return;
    m_shadows = qBound(0, value, 100);
    refreshControls();
    updatePreview();
}

void ShadowsHighlightsDialog::onHighlightsChanged(int value)
{
    if (m_updating)
        return;
    m_highlights = qBound(0, value, 100);
    refreshControls();
    updatePreview();
}

void ShadowsHighlightsDialog::onRadiusChanged(int value)
{
    if (m_updating)
        return;
    m_radius = qBound(1, value, 100);
    refreshControls();
    updatePreview();
}

void ShadowsHighlightsDialog::onResetClicked()
{
    m_shadows = 0;
    m_highlights = 0;
    m_radius = kDefaultRadius;
    refreshControls();
    updatePreview();
}
