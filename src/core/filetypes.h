#pragma once

#include <optional>

#include <QString>

enum class FileKind { Photo, Video };

enum class ExtensionType { Raw, Jpeg, Heif, OtherPhoto, Video, Audio, Unknown };

enum class SidecarKind { None, Xmp, Audio, Thumbnail, Log };

// Lowercase extension without leading dot ("IMG_1.CR2" -> "cr2"), Python splitext semantics.
QString extractExtension(const QString &fileName);

ExtensionType extensionType(const QString &extLower);

// Returns Photo or Video for user-downloadable media; nullopt for sidecars and unknown files.
std::optional<FileKind> fileKindForExtension(const QString &extLower);

SidecarKind sidecarKindForExtension(const QString &extLower);

// Sorted extension lists (lowercase, without leading dot) matching fileformats.py.
QStringList rawPhotoExtensions();
QStringList jpegExtensionsList();
QStringList heifExtensionsList();
QStringList otherPhotoExtensionsList();
QStringList photoExtensionsList();
QStringList videoExtensionsList();
