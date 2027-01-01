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

#ifndef PAINTBUCKETSETTINGSWIDGET_H
#define PAINTBUCKETSETTINGSWIDGET_H

#include <QWidget>

namespace Ui {
class PaintBucketSettingsWidget;
}

class PaintBucketSettingsWidget : public QWidget
{
    Q_OBJECT

public:
    explicit PaintBucketSettingsWidget(QWidget *parent = nullptr);
    ~PaintBucketSettingsWidget();

    int tolerance() const;
    int opacity() const;
    void saveSettings() const;
    void loadSettings();

signals:
    void settingsChanged();

protected:
    void changeEvent(QEvent *e) override;

private:
    Ui::PaintBucketSettingsWidget *ui;
};

#endif // PAINTBUCKETSETTINGSWIDGET_H
