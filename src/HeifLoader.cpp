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

#include "HeifLoader.h"

#include <QFile>
#include <QFileInfo>

#ifdef PHOTOFLARE_HEIF
#include <libheif/heif.h>

#include <QColorSpace>
#include <QtEndian>

#include <memory>
#endif

namespace
{
#ifdef PHOTOFLARE_HEIF
// Converts a HEIF Exif metadata block into a JPEG-style EXIF profile. libheif
// has already rotated the pixels, so the orientation tag must say "normal".
QByteArray toExifProfile(const QByteArray &block)
{
    if (block.size() < 4)
        return QByteArray();

    const quint32 offset = qFromBigEndian<quint32>(block.constData());
    if (offset > static_cast<quint32>(block.size() - 4))
        return QByteArray();

    QByteArray tiff = block.mid(4 + static_cast<int>(offset));
    const bool little = tiff.startsWith("II");
    if (tiff.size() < 8 || (!little && !tiff.startsWith("MM")))
        return QByteArray();

    uchar *data = reinterpret_cast<uchar *>(tiff.data());
    const auto read16 = [&](qsizetype pos) {
        return little ? qFromLittleEndian<quint16>(data + pos) : qFromBigEndian<quint16>(data + pos);
    };
    const qsizetype ifd = little ? qFromLittleEndian<quint32>(data + 4) : qFromBigEndian<quint32>(data + 4);

    if (ifd >= 8 && ifd + 2 <= tiff.size()) {
        const int entries = read16(ifd);
        for (int i = 0; i < entries; ++i) {
            const qsizetype entry = ifd + 2 + i * 12;
            if (entry + 12 > tiff.size())
                break;
            if (read16(entry) == 0x0112) {
                if (little)
                    qToLittleEndian<quint16>(1, data + entry + 8);
                else
                    qToBigEndian<quint16>(1, data + entry + 8);
                break;
            }
        }
    }

    return QByteArray("Exif\0\0", 6) + tiff;
}

QByteArray readExif(const heif_image_handle *handle)
{
    heif_item_id id;
    if (heif_image_handle_get_list_of_metadata_block_IDs(handle, "Exif", &id, 1) != 1)
        return QByteArray();

    QByteArray block(static_cast<int>(heif_image_handle_get_metadata_size(handle, id)), '\0');
    if (block.isEmpty() || heif_image_handle_get_metadata(handle, id, block.data()).code != heif_error_Ok)
        return QByteArray();

    return toExifProfile(block);
}

// iPhones record Display P3; the editor works in sRGB.
void convertToSrgb(QImage &image, const heif_image_handle *handle)
{
    const size_t size = heif_image_handle_get_raw_color_profile_size(handle);
    if (size == 0)
        return;

    QByteArray icc(static_cast<int>(size), '\0');
    if (heif_image_handle_get_raw_color_profile(handle, icc.data()).code != heif_error_Ok)
        return;

    const QColorSpace colorSpace = QColorSpace::fromIccProfile(icc);
    if (!colorSpace.isValid())
        return;

    image.setColorSpace(colorSpace);
    image.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
}
#endif
}

bool HeifLoader::isHeif(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    const QByteArray header = file.read(12);
    if (header.size() < 12 || header.mid(4, 4) != "ftyp")
        return false;

    static const char *const brands[] = { "heic", "heix", "heim", "heis", "hevc", "hevx", "mif1", "msf1" };
    const QByteArray brand = header.mid(8, 4);
    for (const char *candidate : brands) {
        if (brand == candidate)
            return true;
    }
    return false;
}

bool HeifLoader::hasHeifSuffix(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    return suffix == QLatin1String("heic") || suffix == QLatin1String("heif") || suffix == QLatin1String("hif");
}

QImage HeifLoader::load(const QString &fileName, QByteArray *exif, QString *error)
{
    const auto fail = [error](const QString &reason) {
        if (error)
            *error = reason;
        return QImage();
    };

#ifdef PHOTOFLARE_HEIF
    // Read through QFile: libheif's own file API cannot open non-ASCII paths on Windows.
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly))
        return fail(file.errorString());
    const QByteArray data = file.readAll();

#if LIBHEIF_HAVE_VERSION(1, 13, 0)
    static const bool initialised = heif_init(nullptr).code == heif_error_Ok;
    Q_UNUSED(initialised);
#endif

    const std::unique_ptr<heif_context, decltype(&heif_context_free)>
        context(heif_context_alloc(), heif_context_free);
    heif_error result = heif_context_read_from_memory_without_copy(context.get(), data.constData(),
                                                                   static_cast<size_t>(data.size()), nullptr);
    if (result.code != heif_error_Ok)
        return fail(QString::fromUtf8(result.message));

    heif_image_handle *rawHandle = nullptr;
    result = heif_context_get_primary_image_handle(context.get(), &rawHandle);
    if (result.code != heif_error_Ok)
        return fail(QString::fromUtf8(result.message));
    const std::unique_ptr<heif_image_handle, decltype(&heif_image_handle_release)>
        handle(rawHandle, heif_image_handle_release);

    const std::unique_ptr<heif_decoding_options, decltype(&heif_decoding_options_free)>
        options(heif_decoding_options_alloc(), heif_decoding_options_free);
    options->convert_hdr_to_8bit = 1;

    heif_image *rawImage = nullptr;
    result = heif_decode_image(handle.get(), &rawImage, heif_colorspace_RGB,
                               heif_chroma_interleaved_RGBA, options.get());
    if (result.code != heif_error_Ok)
        return fail(QString::fromUtf8(result.message));
    const std::unique_ptr<heif_image, decltype(&heif_image_release)> decoded(rawImage, heif_image_release);

    int stride = 0;
    const uint8_t *pixels = heif_image_get_plane_readonly(decoded.get(), heif_channel_interleaved, &stride);
    const int width = heif_image_get_width(decoded.get(), heif_channel_interleaved);
    const int height = heif_image_get_height(decoded.get(), heif_channel_interleaved);
    if (!pixels || width <= 0 || height <= 0)
        return fail(QStringLiteral("The image contains no pixel data."));

    QImage image = QImage(pixels, width, height, stride, QImage::Format_RGBA8888)
                       .convertToFormat(heif_image_handle_has_alpha_channel(handle.get())
                                            ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    if (image.isNull())
        return fail(QStringLiteral("Not enough memory to load the image."));

    convertToSrgb(image, handle.get());

    if (exif)
        *exif = readExif(handle.get());

    return image;
#else
    Q_UNUSED(fileName);
    Q_UNUSED(exif);
    return fail(QStringLiteral("This build of PhotoFlare has no HEIC/HEIF support."));
#endif
}
