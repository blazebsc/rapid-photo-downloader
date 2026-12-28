#pragma once

#include <optional>

#include <QDateTime>
#include <QString>
#include <QStringList>

#include "core/filetypes.h"
#include "core/namegenerator.h"

class ExifToolProcess;

// Extra metadata beyond naming fields (used by thumbnailers and previews).
struct ExtractedMetadata {
    FileMetadata fields;
    int orientation = 0;          // EXIF orientation 1..8 (0 = unknown)
    int rotation = 0;             // video rotation in degrees
    QString fourcc;
    double durationSeconds = -1.0;
    bool loaded = false;
    bool usedExifTool = false;
    QString source;               // "exiv2", "exiftool", "mediainfo+exiftool", ...
    QStringList warnings;
};

// Parses EXIF/ExifTool date strings including timezone offsets and subseconds.
// Returns an invalid QDateTime when parsing fails.
QDateTime parseFlexibleDateTime(const QString &value);

// Extracts photo or video metadata. If exifTool is null or not running, a temporary batch
// process is started for this call when needed. Missing Exiv2/libmediainfo/ExifTool are
// handled gracefully with fallbacks.
ExtractedMetadata extractMetadata(const QString &filePath, FileKind kind,
                                  ExifToolProcess *exifTool = nullptr,
                                  bool forceExifTool = false,
                                  bool forceExifToolVideo = false);

// Convenience wrapper returning only the naming-related fields.
FileMetadata readFileMetadata(const QString &filePath, FileKind kind,
                              ExifToolProcess *exifTool = nullptr,
                              bool forceExifTool = false,
                              bool forceExifToolVideo = false);

// Photo formats where the Python app uses ExifTool rather than Exiv2 for metadata strings.
bool photoPrefersExifTool(const QString &extensionLower);
