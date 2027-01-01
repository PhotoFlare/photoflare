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

#ifndef HEIFLOADER_H
#define HEIFLOADER_H

#include <QByteArray>
#include <QImage>
#include <QString>

// Read-only HEIC/HEIF (iPhone photo) support through libheif.
namespace HeifLoader
{
    // True if the file content is HEIC/HEIF, whatever its extension.
    bool isHeif(const QString &fileName);

    bool hasHeifSuffix(const QString &fileName);

    // Returns a null image on failure, with the reason in error. Rotation is
    // already applied and colours are converted to sRGB. exif receives an
    // "Exif\0\0"-prefixed profile with its orientation reset to match.
    QImage load(const QString &fileName, QByteArray *exif = nullptr, QString *error = nullptr);
}

#endif // HEIFLOADER_H
