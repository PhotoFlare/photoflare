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

#include <QDebug>
#include <QPainter>
#include <QVector>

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
    if (currentImage.isNull()) {
        emit filterProcessFinished(currentImage);
        return;
    }

    // Horizontal slicing is only valid for pointwise filters, where each
    // output pixel depends solely on the corresponding input pixel.
    // Slicing anything else changes the result, not just its speed:
    //   - neighbourhood filters (oil, dustreduction/reduceNoise, blur,
    //     sharpen, emboss, charcoal, ...) seam at every slice boundary,
    //     and dustreduction's frame detection reads the whole image;
    //   - global filters (autoLevels, autoContrast, normalize,
    //     equalizeColours, colourthreshold) compute per-slice statistics;
    //   - geometry/centre filters (flipVert, rotate, trim, frames,
    //     cropToCenter, vignette, pixelate, swirl, wave, implode,
    //     explode, dropShadow, ...) are defined by the full image and
    //     several change its size, which the old join loop then read
    //     out of bounds via QImage::pixel().
    // MainWindow currently routes oil and dustreduction here on
    // non-Windows, so those were visibly sliced. Rather than trusting
    // every present and future caller to route correctly, whitelist the
    // pointwise filters here and run everything else as a single slice
    // (whole image, still on this worker thread -- the same work the
    // Windows path does in FilterWorker). The noise filters are
    // pointwise; slicing only changes the random sequence, not the
    // distribution. Gamma/saturation/contrast are per-pixel mappings in
    // ImageMagick (gamma/modulate/contrast), as are brightness/negative.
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

    const int w = currentImage.width();
    const int h = currentImage.height();
    const int sliceCount = sliceSafe ? qBound(1, omp_get_max_threads(), h) : 1;
    bool errorReported = false;

    // Initialise the FilterManager singleton before the parallel region
    // so slice threads never race its first construction.
    (void)FilterManager::instance();

    // Each slice writes only its own slot; assembly happens after the
    // parallel region. The old code called QImage::setPixel() on one
    // shared image from every thread, which is not a documented
    // thread-safe use of QImage even for disjoint rows (implicit-sharing
    // detach alone races), and its slice arithmetic
    // (bottom = ... - 1, height = bottom - top) left the last row of
    // every slice -- and of the image -- unfiltered.
    QVector<QImage> slices(sliceCount);
    QVector<int> sliceTops(sliceCount);

    #pragma omp parallel shared(currentImage, slices, sliceTops, errorReported) firstprivate(sliceCount, w, h)
{
    #pragma omp for schedule(dynamic) nowait
    for(int thread=0;thread<sliceCount;thread++) {
        // Partition [0, h) into sliceCount contiguous, non-empty ranges
        // that together cover every row exactly once.
        const int top = h * thread / sliceCount;
        const int bottom = h * (thread + 1) / sliceCount;
        sliceTops[thread] = top;

        QImage currentImageSlice = currentImage.copy(0,top,w,bottom-top);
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

        slices[thread] = newImageSlice;
    }
}

    QImage newImage;
    if (sliceCount == 1) {
        // Whole-image result as-is, including any size change (rotate,
        // trim, frames, dropShadow padding, ...).
        newImage = slices[0];
    } else {
        // Pointwise filters preserve size; assemble the slices verbatim
        // (Source composition, no alpha blending) in the slices' own
        // format where QPainter supports it.
        QImage::Format format = slices[0].format();
        if (format == QImage::Format_Indexed8 || format == QImage::Format_Mono
                || format == QImage::Format_MonoLSB || format == QImage::Format_Invalid)
            format = QImage::Format_ARGB32_Premultiplied;
        newImage = QImage(w, h, format);
        QPainter painter(&newImage);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        for (int i = 0; i < sliceCount; ++i)
            painter.drawImage(0, sliceTops[i], slices[i]);
        painter.end();
    }
    emit filterProcessFinished(newImage);
}
