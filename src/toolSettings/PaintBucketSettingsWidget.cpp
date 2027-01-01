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

// Widget for PaintBucketTool settings.

#include "PaintBucketSettingsWidget.h"
#include "ui_PaintBucketSettingsWidget.h"
#include "../Settings.h"

PaintBucketSettingsWidget::PaintBucketSettingsWidget(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::PaintBucketSettingsWidget)
{
    ui->setupUi(this);

    connect(ui->toleranceSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, &PaintBucketSettingsWidget::settingsChanged);
    connect(ui->opacitySpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, &PaintBucketSettingsWidget::settingsChanged);
}

PaintBucketSettingsWidget::~PaintBucketSettingsWidget()
{
    delete ui;
}

void PaintBucketSettingsWidget::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::LanguageChange)
        ui->retranslateUi(this);
}

int PaintBucketSettingsWidget::tolerance() const
{
    return ui->toleranceSpinBox->value();
}

int PaintBucketSettingsWidget::opacity() const
{
    return ui->opacitySpinBox->value();
}

void PaintBucketSettingsWidget::saveSettings() const
{
    SETTINGS->setValue("toolSettings/paintBucket/tolerance", tolerance());
    SETTINGS->setValue("toolSettings/paintBucket/opacity", opacity());
}

void PaintBucketSettingsWidget::loadSettings()
{
    ui->toleranceSpinBox->setValue(SETTINGS->value("toolSettings/paintBucket/tolerance", 0).toInt());
    ui->opacitySpinBox->setValue(SETTINGS->value("toolSettings/paintBucket/opacity", 100).toInt());
}
