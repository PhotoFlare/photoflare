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

// Worker class for the application to apply the filters. (Multi threaded using OpenMP)

#include "filterworkermp.h"
#include "FilterManager.h"
#include <cmath>
#include "omp.h"

#include <QCoreApplication>
#include <QDebug>
#include <QThread>

FilterWorkerMP::FilterWorkerMP(QObject *parent) : QObject(parent), m_parent(nullptr), currentDouble(0)
{
}

void FilterWorkerMP::setImage(QImage image)
{
    currentImage = image;
}

void FilterWorkerMP::setFilter(QString filter)
{
    currentFilter = filter;
}

void FilterWorkerMP::setDoubleVal(double v)
{
    currentDouble = v;
}

void FilterWorkerMP::process()
{
    // Same cleanup as FilterWorker: thread and worker have no QObject
    // parent and MainWindow never deletes them.
    QThread *workerThread = thread();
    if (workerThread && QCoreApplication::instance() &&
        workerThread != QCoreApplication::instance()->thread()) {
        connect(this, &FilterWorkerMP::filterProcessFinished,
                workerThread, &QThread::quit);
        connect(workerThread, &QThread::finished,
                this, &QObject::deleteLater);
        connect(workerThread, &QThread::finished,
                workerThread, &QObject::deleteLater);
    }

    QImage newImage = currentImage;
    bool errorReported = false;

    int maxThreads = omp_get_max_threads();
    int w = currentImage.width();
    int h = currentImage.height();

    if (currentImage.isNull() || w <= 0 || h <= 0) {
        emit filterProcessFinished(currentImage);
        return;
    }
    // No more slices than rows, and detach so parallel setPixel writes
    // below do not race on implicit-sharing detach.
    maxThreads = qBound(1, maxThreads, h);
    newImage.detach();

    #pragma omp parallel shared(currentImage, newImage, errorReported) firstprivate(maxThreads, w, h)
{
    #pragma omp for schedule(dynamic) nowait
    for(int thread=0;thread<maxThreads;thread++) {
        const int sliceHeight = (h + maxThreads - 1) / maxThreads;
        int top = sliceHeight * thread;
        if (top >= h)
            continue; // empty slice
        int bottom = std::min(h, top + sliceHeight) - 1;

//        qDebug() << "iteration: " << thread;
        QImage currentImageSlice = currentImage.copy(0,top,w,bottom-top+1);
//        qDebug() << "args: " << 0 << ", " << top << ", " << w << ", " << bottom;
        QImage newImageSlice(currentImageSlice);
//        qDebug() << "current image dims: " +currentImageSlice.height() << ", " << currentImageSlice.width();

        // Exceptions must be caught here, not left to escape the omp parallel
        // region (that terminates the whole process instead of being catchable).
        try {

        if(currentFilter == "gammacorrectminus")
        {
            newImageSlice = FilterManager::instance()->setGamma(currentImageSlice, 0.9);
        }
        else if(currentFilter == "gammacorrectplus")
        {
            newImageSlice = FilterManager::instance()->setGamma(currentImageSlice, 1.1);
        }
        else if(currentFilter == "saturationminus")
        {
            newImageSlice = FilterManager::instance()->setSaturation(currentImageSlice, -15);
        }
        else if(currentFilter == "saturationplus")
        {
            newImageSlice = FilterManager::instance()->setSaturation(currentImageSlice, +15);
        }
        else if(currentFilter == "contrastminus")
        {
            newImageSlice = FilterManager::instance()->setContrast(currentImageSlice, -10);
        }
        else if(currentFilter == "contrastplus")
        {
            newImageSlice = FilterManager::instance()->setContrast(currentImageSlice, 10);
        }
        else if(currentFilter == "brightminus")
        {
            newImageSlice = FilterManager::instance()->setBrightness(currentImageSlice, -5);
        }
        else if(currentFilter == "brightplus")
        {
            newImageSlice = FilterManager::instance()->setBrightness(currentImageSlice, 5);
        }
        else if(currentFilter == "flipHorz")
        {
            newImageSlice = FilterManager::instance()->flipHorz(currentImageSlice);
        }
        else if(currentFilter == "flipVert")
        {
            newImageSlice = FilterManager::instance()->flipVert(currentImageSlice);
        }
        else if(currentFilter == "rotateCCW")
        {
            newImageSlice = FilterManager::instance()->rotateCCW(currentImageSlice);
        }
        else if(currentFilter == "rotateCW")
        {
            newImageSlice = FilterManager::instance()->rotateCW(currentImageSlice);
        }
        else if(currentFilter == "trim")
        {
            newImageSlice = FilterManager::instance()->trim(currentImageSlice);
        }
        else if(currentFilter == "dropShadow")
        {
            newImageSlice = FilterManager::instance()->dropShadow(currentImageSlice, 5, 40, Qt::black,0,10);
        }
        else if(currentFilter == "autoLevels")
        {
            newImageSlice = FilterManager::instance()->autoLevels(currentImageSlice);
        }
        else if(currentFilter == "autoContrast")
        {
            newImageSlice = FilterManager::instance()->autoContrast(currentImageSlice);
        }
        else if(currentFilter == "negative")
        {
            newImageSlice = FilterManager::instance()->negative(currentImageSlice);
        }
        else if(currentFilter == "setOpacity")
        {
            newImageSlice = FilterManager::instance()->setOpacity(currentImageSlice,currentDouble);
        }
        else if(currentFilter == "soften")
        {
            newImageSlice = FilterManager::instance()->soften(currentImageSlice);
        }
        else if(currentFilter == "blur")
        {
            newImageSlice = FilterManager::instance()->blur(currentImageSlice);
        }
        else if(currentFilter == "sharpen")
        {
            newImageSlice = FilterManager::instance()->sharpen(currentImageSlice);
        }
        else if(currentFilter == "reinforce")
        {
            newImageSlice = FilterManager::instance()->reinforce(currentImageSlice);
        }
        else if(currentFilter == "dustreduction")
        {
            newImageSlice = FilterManager::instance()->dustreduction(currentImageSlice);
        }
        else if(currentFilter == "deSpeckle")
        {
            newImageSlice = FilterManager::instance()->deSpeckle(currentImageSlice);
        }
        else if(currentFilter == "gaussianNoise")
        {
            newImageSlice = FilterManager::instance()->gaussianNoise(currentImageSlice);
        }
        else if(currentFilter == "impulseNoise")
        {
            newImageSlice = FilterManager::instance()->impulseNoise(currentImageSlice);
        }
        else if(currentFilter == "laplacianNoise")
        {
            newImageSlice = FilterManager::instance()->laplacianNoise(currentImageSlice);
        }
        else if(currentFilter == "poissonNoise")
        {
            newImageSlice = FilterManager::instance()->poissonNoise(currentImageSlice);
        }
        else if(currentFilter == "grayscale")
        {
            newImageSlice = FilterManager::instance()->grayscale(currentImageSlice);
        }
        else if(currentFilter == "oldPhoto")
        {
            newImageSlice = FilterManager::instance()->oldPhoto(currentImageSlice);
        }
        else if(currentFilter == "sepia")
        {
            newImageSlice = FilterManager::instance()->sepia(currentImageSlice);
        }
        else if(currentFilter == "equalizeColours")
        {
            newImageSlice = FilterManager::instance()->equalizeColours(currentImageSlice);
        }
        else if(currentFilter == "normalize")
        {
            newImageSlice = FilterManager::instance()->normalize(currentImageSlice);
        }
        else if(currentFilter == "blackwhite")
        {
            newImageSlice = FilterManager::instance()->blackwhite(currentImageSlice);
        }
        else if(currentFilter == "oil")
        {
            newImageSlice = FilterManager::instance()->oilPaint(currentImageSlice);
        }
        else if(currentFilter == "charcoal")
        {
            newImageSlice = FilterManager::instance()->charcoal(currentImageSlice);
        }
        else if(currentFilter == "solarize")
        {
            newImageSlice = FilterManager::instance()->solarize(currentImageSlice);
        }
        else if(currentFilter == "pixelate")
        {
            newImageSlice = FilterManager::instance()->pixelate(currentImageSlice);
        }
        else if(currentFilter == "vignette")
        {
            newImageSlice = FilterManager::instance()->vignette(currentImageSlice);
        }
        else if(currentFilter == "posterize")
        {
            newImageSlice = FilterManager::instance()->posterize(currentImageSlice);
        }
        else if(currentFilter == "pixelScatter")
        {
            newImageSlice = FilterManager::instance()->pixelScatter(currentImageSlice);
        }
        else if(currentFilter == "sketch")
        {
            newImageSlice = FilterManager::instance()->sketch(currentImageSlice);
        }
        else if(currentFilter == "motionBlur")
        {
            newImageSlice = FilterManager::instance()->motionBlur(currentImageSlice);
        }
        else if(currentFilter == "swirl")
        {
            newImageSlice = FilterManager::instance()->swirl(currentImageSlice);
        }
        else if(currentFilter == "wave")
        {
            newImageSlice = FilterManager::instance()->wave(currentImageSlice);
        }
        else if(currentFilter == "implode")
        {
            newImageSlice = FilterManager::instance()->implode(currentImageSlice);
        }
        else if(currentFilter == "explode")
        {
            newImageSlice = FilterManager::instance()->explode(currentImageSlice);
        }
        else if(currentFilter == "cropToCenter")
        {
            newImageSlice = FilterManager::instance()->cropToCenter(currentImageSlice);
        }
        else if(currentFilter == "simpleFrame")
        {
            newImageSlice = FilterManager::instance()->simpleFrame(currentImageSlice);
        }
        else if(currentFilter == "advFrame")
        {
            newImageSlice = FilterManager::instance()->advFrame(currentImageSlice);
        }
        else if(currentFilter == "emboss")
        {
            newImageSlice = FilterManager::instance()->emboss(currentImageSlice);
        }
        else if(currentFilter == "monoChromeEdges")
        {
            newImageSlice = FilterManager::instance()->monoChromeEdges(currentImageSlice);
        }
        else if(currentFilter == "colourthreshold")
        {
            newImageSlice = FilterManager::instance()->colourthreshold(currentImageSlice);
        }
        else
        {
            // Unknown filter: leave the slice unmodified.
            newImageSlice = currentImageSlice;
        }

        } catch (const std::exception &e) {
            qWarning() << "Filter" << currentFilter << "failed on a slice, that slice left unmodified:" << e.what();
            newImageSlice = currentImageSlice;
            #pragma omp critical
            if (!errorReported) {
                errorReported = true;
                emit filterError(tr("Filter '%1' failed: %2").arg(currentFilter, QString::fromUtf8(e.what())));
            }
        } catch (...) {
            qWarning() << "Filter" << currentFilter << "failed on a slice with an unknown exception, that slice left unmodified.";
            newImageSlice = currentImageSlice;
            #pragma omp critical
            if (!errorReported) {
                errorReported = true;
                emit filterError(tr("Filter '%1' failed with an unknown error.").arg(currentFilter));
            }
        }

        // Setup new image by joining the slices together. The +1 keeps
        // the last row of each slice (dropping it left unfiltered
        // stripes); bounds checks cover filters that change slice size.
        for(int y=0; y<bottom-top+1 && y<newImageSlice.height();y++)
        {
            int outputY = y+top;
            for(int x=0;x<w && x<newImageSlice.width();x++)
            {
                newImage.setPixel(x,outputY,newImageSlice.pixel(x,y));
            }
        }
    }
}
    emit filterProcessFinished(newImage);
}
