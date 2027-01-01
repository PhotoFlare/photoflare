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
#include <vector>
#include "omp.h"

#include <QDebug>
#include <QPainter>

FilterWorkerMP::FilterWorkerMP(QObject *parent) : QObject(parent)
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
    bool errorReported = false;

    const int w = currentImage.width();
    const int h = currentImage.height();
    // Horizontal slicing is only valid for pointwise filters, where each
    // output pixel depends solely on the corresponding input pixel.
    // Neighbourhood filters (blur, sharpen, oil, charcoal, ...) seam at
    // every slice boundary; global filters (autoLevels, normalize,
    // equalizeColours, colourthreshold, ...) compute per-slice
    // statistics; geometry/centre filters (flipVert, rotate, trim,
    // frames, vignette, swirl, ...) are defined by the full image.
    // Whitelist the pointwise filters and run everything else as a
    // single slice (whole image, still on this worker thread). The
    // noise filters are pointwise; slicing only changes the random
    // sequence, not the distribution.
    static const char *const sliceSafeFilters[] = {
        "gammacorrectminus", "gammacorrectplus",
        "saturationminus", "saturationplus",
        "contrastminus", "contrastplus",
        "brightminus", "brightplus",
        "negative",
        "gaussianNoise", "impulseNoise", "laplacianNoise", "poissonNoise",
    };
    bool sliceSafe = false;
    for (const char *name : sliceSafeFilters)
        if (currentFilter == QLatin1String(name))
            sliceSafe = true;

    const int sliceCount = sliceSafe ? qMax(1, qMin(omp_get_max_threads(), h)) : 1;
    const int overlap = 0;
    std::vector<QImage> results(sliceCount);

    // Create the singleton before the threads can race to do it.
    FilterManager::instance();

    #pragma omp parallel for schedule(dynamic)
    for(int slice=0;slice<sliceCount;slice++) {
        const int top = int(qint64(h) * slice / sliceCount);
        const int bottom = int(qint64(h) * (slice + 1) / sliceCount); // exclusive
        const int sourceTop = qMax(0, top - overlap);
        const int sourceBottom = qMin(h, bottom + overlap);

        QImage currentImageSlice = currentImage.copy(0,sourceTop,w,sourceBottom-sourceTop);
        QImage newImageSlice(currentImageSlice);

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
            newImageSlice = FilterManager::instance()->setContrast(currentImageSlice, 0.5);
        }
        else if(currentFilter == "contrastplus")
        {
            newImageSlice = FilterManager::instance()->setContrast(currentImageSlice, 1.0);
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

        results[slice] = newImageSlice.copy(0, top - sourceTop, w, bottom - top);
    }

    // Join on one thread; QImage is not safe to write to concurrently.
    QImage newImage = currentImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&newImage);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    for(int slice=0;slice<sliceCount;slice++)
        painter.drawImage(0, int(qint64(h) * slice / sliceCount), results[slice]);
    painter.end();

    emit filterProcessFinished(newImage);
}
