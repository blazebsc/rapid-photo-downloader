#pragma once

#include <atomic>

#include <QDateTime>
#include <QString>
#include <QVector>

#include "core/devicesource.h"
#include "core/metadata.h"

class DownloadedSQL;
class ExifToolProcess;
class Preferences;

// A DeviceFile enriched with metadata and previous-download state (port of scan.py).
struct ScannedFile {
    DeviceFile file;
    FileMetadata metadata;
    ExtractedMetadata extracted;
    QDateTime dateTime; // metadata capture date, else file modification time
    double metadataTimeSeconds = 0.0;
    bool previouslyDownloaded = false;
    QString previousDownloadName;
    QString jobCode; // per-file Job Code assigned in the UI before download
};

struct ScanResult {
    QString deviceUri;
    QString deviceDisplayName;
    DeviceKind deviceKind = DeviceKind::Volume;
    QVector<ScannedFile> files;
    int photoCount = 0;
    int videoCount = 0;
    int previouslyDownloadedCount = 0;
    qint64 photoSize = 0;
    qint64 videoSize = 0;
    qint64 capacityBytes = -1;
    qint64 freeBytes = -1;
    QStringList unhandledFiles;
    QStringList zeroLengthFiles;
    bool cancelled = false;
    QString error;

    bool ok() const { return error.isEmpty() && !cancelled; }
};

// Scans a DeviceSource, extracting metadata (locally or via bounded remote header reads)
// and checking the downloaded-files history.
class Scanner
{
public:
    Scanner(DownloadedSQL *history = nullptr, ExifToolProcess *exifTool = nullptr);

    ScanResult scanDevice(DeviceSource &source, const ScanOptions &options,
                          bool readMetadata = true,
                          const std::atomic_bool &cancelled = std::atomic_bool{false},
                          int timeZoneOffsetResolutionMinutes = 0) const;

    static ScanOptions scanOptionsFromPreferences(const Preferences &prefs);

private:
    DownloadedSQL *history_ = nullptr;
    ExifToolProcess *exifTool_ = nullptr;
};
