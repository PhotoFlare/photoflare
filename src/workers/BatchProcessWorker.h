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

#ifndef BATCHPROCESSWORKER_H
#define BATCHPROCESSWORKER_H

#include <QObject>
#include <QColor>
#include <QImage>
#include <QSize>
#include <QStringList>
#include <atomic>

#include "batchdialog.h"

class MainWindow;

class BatchProcessWorker : public QObject
{
    Q_OBJECT
public:
    explicit BatchProcessWorker(QObject *parent = nullptr);

    // Copies every value process() needs out of the dialog. Must be
    // called on the GUI thread (as MainWindow does, before moveToThread):
    // process() runs on a worker thread and must not read QWidget state
    // through batchDialog's getters, which query ui->... controls.
    void setParams(batchDialog* params);
    // Named setMainWindow, not setParent: the old name hid
    // QObject::setParent(QObject*) without setting a QObject parent.
    void setMainWindow(MainWindow* window){m_mainWindow = window;}

public slots:
    void process();
    void cancel();

signals:
    void fileProcessFinished(QString file, QImage image);
    void batchProgress(int idx, int total);

private:
    // Plain-value snapshot of the dialog settings, taken by setParams()
    // on the GUI thread. Defaults make process() a no-op if it is ever
    // started before setParams().
    struct Params {
        QStringList fileList;
        QStringList filterList;
        QString outDir;
        QString outputFormat;
        bool changeImageSize = false;
        bool changeCanvasSize = false;
        QSize imageSize;
        char imageSizeUnits = 0;
        QSize canvasSize;
        QColor backgroundColor = Qt::white;
        ImagePosition imagePosition = LeftTop;
        char rotate = 0;
        char flip = 0;
        int brightness = 0;
        int saturation = 0;
        int contrast = 0;
        double gamma = 1.0;
    };
    Params m_params;
    MainWindow* m_mainWindow = nullptr;
    std::atomic<bool> m_cancelled;
};

#endif // BATCHPROCESSWORKER_H
