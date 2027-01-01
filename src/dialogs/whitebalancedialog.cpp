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

#include "whitebalancedialog.h"

#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

namespace {

QSlider *makeSlider(QWidget *parent)
{
    QSlider *slider = new QSlider(Qt::Horizontal, parent);
    slider->setRange(-100, 100);
    slider->setValue(0);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setTickInterval(25);
    return slider;
}

} // namespace

WhiteBalanceDialog::WhiteBalanceDialog(QWidget *parent, const QImage &image)
    : QDialog(parent)
    , m_temperatureSlider(makeSlider(this))
    , m_tintSlider(makeSlider(this))
    , m_temperatureValue(new QLabel(QStringLiteral("0"), this))
    , m_tintValue(new QLabel(QStringLiteral("0"), this))
    , m_autoLabel(new QLabel(this))
    , m_previewLabel(new QLabel(this))
    , m_source(image)
{
    setWindowTitle(tr("White Balance"));
    m_previewSource = image.scaled(256, 256, Qt::KeepAspectRatio,
                                   Qt::SmoothTransformation);

    m_previewLabel->setMinimumSize(128, 128);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_temperatureValue->setMinimumWidth(32);
    m_tintValue->setMinimumWidth(32);

    QPushButton *autoButton = new QPushButton(tr("Auto"), this);
    autoButton->setToolTip(
        tr("Estimate the correction from the image average (gray world)"));
    QPushButton *resetButton = new QPushButton(tr("Reset"), this);
    resetButton->setToolTip(tr("Clear the Auto correction and both sliders"));

    QDialogButtonBox *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);

    // Rows: label, low-end word, slider, high-end word, numeric value.
    QGridLayout *sliders = new QGridLayout;
    sliders->addWidget(new QLabel(tr("Temperature:"), this), 0, 0);
    sliders->addWidget(new QLabel(tr("Cool"), this), 0, 1);
    sliders->addWidget(m_temperatureSlider, 0, 2);
    sliders->addWidget(new QLabel(tr("Warm"), this), 0, 3);
    sliders->addWidget(m_temperatureValue, 0, 4);
    sliders->addWidget(new QLabel(tr("Tint:"), this), 1, 0);
    sliders->addWidget(new QLabel(tr("Green"), this), 1, 1);
    sliders->addWidget(m_tintSlider, 1, 2);
    sliders->addWidget(new QLabel(tr("Magenta"), this), 1, 3);
    sliders->addWidget(m_tintValue, 1, 4);
    sliders->setColumnStretch(2, 1);

    QHBoxLayout *buttonRow = new QHBoxLayout;
    buttonRow->addWidget(autoButton);
    buttonRow->addWidget(resetButton);
    buttonRow->addWidget(m_autoLabel);
    buttonRow->addStretch();

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_previewLabel);
    layout->addLayout(sliders);
    layout->addLayout(buttonRow);
    layout->addWidget(buttons);

    connect(m_temperatureSlider, &QSlider::valueChanged,
            this, &WhiteBalanceDialog::updatePreview);
    connect(m_tintSlider, &QSlider::valueChanged,
            this, &WhiteBalanceDialog::updatePreview);
    connect(autoButton, &QPushButton::clicked,
            this, &WhiteBalanceDialog::applyAuto);
    connect(resetButton, &QPushButton::clicked,
            this, &WhiteBalanceDialog::reset);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    updatePreview();
}

int WhiteBalanceDialog::temperature() const
{
    return m_temperatureSlider->value();
}

int WhiteBalanceDialog::tint() const
{
    return m_tintSlider->value();
}

FilterManager::WhiteBalanceGains WhiteBalanceDialog::gains() const
{
    const FilterManager::WhiteBalanceGains sliderGains =
        FilterManager::gainsForTemperatureTint(temperature(), tint());
    FilterManager::WhiteBalanceGains effective;
    effective.red = m_autoGains.red * sliderGains.red;
    effective.green = m_autoGains.green * sliderGains.green;
    effective.blue = m_autoGains.blue * sliderGains.blue;
    return effective;
}

void WhiteBalanceDialog::applyAuto()
{
    m_autoGains = FilterManager::autoWhiteBalanceGains(m_source);
    // The sliders become a fine adjustment on top of the Auto gains.
    m_temperatureSlider->setValue(0);
    m_tintSlider->setValue(0);
    m_autoLabel->setText(tr("Auto: R %1, G %2, B %3")
                             .arg(m_autoGains.red, 0, 'f', 2)
                             .arg(m_autoGains.green, 0, 'f', 2)
                             .arg(m_autoGains.blue, 0, 'f', 2));
    updatePreview();
}

void WhiteBalanceDialog::reset()
{
    m_autoGains = FilterManager::WhiteBalanceGains();
    m_temperatureSlider->setValue(0);
    m_tintSlider->setValue(0);
    m_autoLabel->clear();
    updatePreview();
}

void WhiteBalanceDialog::updatePreview()
{
    m_temperatureValue->setText(QString::number(temperature()));
    m_tintValue->setText(QString::number(tint()));
    if (m_previewSource.isNull())
        return;
    const QImage preview =
        FilterManager::instance()->applyWhiteBalance(m_previewSource, gains());
    m_previewLabel->setPixmap(QPixmap::fromImage(preview));
}
