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

#ifndef FILTERWORKERMP_H
#define FILTERWORKERMP_H

#include <QObject>
#include <QImage>
#include <QString>

class MainWindow;

class FilterWorkerMP : public QObject
{
    Q_OBJECT
public:
    //FilterWorker();
    explicit FilterWorkerMP(QObject *parent = 0);
    // Named setMainWindow, not setParent: the old name hid
    // QObject::setParent(QObject*) without setting a QObject parent,
    // so callers could believe ownership/affinity had been set when
    // only this (currently unread) back-pointer was stored.
    void setMainWindow(MainWindow* window){m_mainWindow = window;}
    void setImage(QImage image);
    void setFilter(QString filter);
    void setDoubleVal(double v);

public slots:
    void process();

signals:
    void filterProcessFinished(QImage image);
    void filterError(const QString &message);

private:
    MainWindow* m_mainWindow = nullptr;
    QImage currentImage;
    QString currentFilter;
    double currentDouble;
};

#endif // FILTERWORKERMP_H
