#include "core/scanner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryDir>
#include <QUuid>

#include "core/history.h"
#include "core/preferences.h"

namespace {
constexpr qint64 kRemoteMetadataHeaderBytes = 2 * 1024 * 1024;

ExtractedMetadata readRemoteHeaderMetadata(DeviceSource &source, const DeviceFile &file,
                                           ExifToolProcess *et, const std::atomic_bool &cancelled,
                                           bool forceExifTool, bool forceExifToolVideo)
{
    ExtractedMetadata result;
    if (!source.supportsPartialRead() || file.size == 0)
        return result;

    const qint64 toRead = file.size > 0 ? qMin(file.size, kRemoteMetadataHeaderBytes)
                                        : kRemoteMetadataHeaderBytes;
    auto bytes = source.readRange(file, 0, toRead, cancelled);
    if (!bytes.ok() || bytes.value->isEmpty())
        return result;

    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return result;
    const QString ext = extractExtension(file.name);
    const QString tempPath =
        tempDir.filePath(QStringLiteral("scan-")
                         + QUuid::createUuid().toString(QUuid::WithoutBraces)
                         + (ext.isEmpty() ? QString() : QLatin1Char('.') + ext));
    QFile tempFile(tempPath);
    if (!tempFile.open(QIODevice::WriteOnly) || tempFile.write(*bytes.value) != bytes.value->size())
        return result;
    tempFile.close();
    result = extractMetadata(tempPath, file.kind, et, forceExifTool, forceExifToolVideo);
    return result;
}
} // namespace

Scanner::Scanner(DownloadedSQL *history, ExifToolProcess *exifTool)
    : history_(history)
    , exifTool_(exifTool)
{
}

ScanOptions Scanner::scanOptionsFromPreferences(const Preferences &prefs)
{
    ScanOptions options;
    if (prefs.scanSpecificFolders())
        options.foldersToScan = prefs.foldersToScan();
    else
        options.foldersToScan.clear();
    options.ignoredPaths = prefs.ignoredPaths();
    options.useRegexIgnoredPaths = prefs.value(QStringLiteral("use_re_ignored_paths")).toBool();
    options.warnUnhandledFiles = prefs.value(QStringLiteral("warn_unhandled_files")).toBool();
    options.ignoredUnhandledExtensions =
        prefs.value(QStringLiteral("ignore_unhandled_file_exts")).toStringList();
    options.includeUnhandledFiles = options.warnUnhandledFiles;
    options.forceExifTool = prefs.value(QStringLiteral("force_exiftool")).toBool();
    options.forceExifToolVideo = prefs.value(QStringLiteral("force_exiftool_video")).toBool();
    return options;
}

ScanResult Scanner::scanDevice(DeviceSource &source, const ScanOptions &options,
                               bool readMetadata, const std::atomic_bool &cancelled,
                               int timeZoneOffsetResolutionMinutes) const
{
    ScanResult scan;
    const DeviceInfo info = source.info();
    scan.deviceUri = info.uri;
    scan.deviceDisplayName = info.displayName;
    scan.deviceKind = info.kind;
    scan.capacityBytes = info.capacityBytes;
    scan.freeBytes = info.freeBytes;

    ScanExtras extras;
    auto raw = source.scan(options, cancelled, &extras);
    if (!raw.ok()) {
        scan.cancelled = raw.isCancelled;
        if (!raw.isCancelled)
            scan.error = raw.error;
        return scan;
    }
    // Unhandled file warnings respect warn_unhandled_files and the extension exception list.
    scan.zeroLengthFiles = extras.zeroLengthFiles;
    if (options.warnUnhandledFiles) {
        QStringList ignoredExts;
        for (const QString &ext : options.ignoredUnhandledExtensions) {
            const QString e = ext.trimmed().toUpper();
            if (!e.isEmpty())
                ignoredExts.append(e);
        }
        for (const QString &path : extras.unhandledFiles) {
            const QString ext = extractExtension(path).toUpper();
            if (!ignoredExts.contains(ext))
                scan.unhandledFiles.append(path);
        }
    }

    scan.files.reserve(raw.value->size());
    for (const DeviceFile &file : *raw.value) {
        if (cancelled.load(std::memory_order_relaxed)) {
            scan.cancelled = true;
            return scan;
        }

        ScannedFile sf;
        sf.file = file;

        if (readMetadata) {
            const std::optional<QString> localPath = source.localPathFor(file);
            if (localPath.has_value()) {
                sf.extracted = extractMetadata(*localPath, file.kind, exifTool_,
                                               options.forceExifTool,
                                               options.forceExifToolVideo);
            } else {
                sf.extracted = readRemoteHeaderMetadata(source, file, exifTool_, cancelled,
                                                        options.forceExifTool,
                                                        options.forceExifToolVideo);
            }
            sf.metadata = sf.extracted.fields;
        }

        if (sf.metadata.dateTime.has_value() && sf.metadata.dateTime->isValid()) {
            sf.dateTime = *sf.metadata.dateTime;
            sf.metadataTimeSeconds = sf.metadata.dateTime->toMSecsSinceEpoch() / 1000.0;
        } else if (file.mtime.isValid()) {
            sf.dateTime = file.mtime.toLocalTime();
            sf.metadataTimeSeconds = 0.0;
        } else {
            sf.dateTime = QDateTime::currentDateTime();
            sf.metadataTimeSeconds = 0.0;
        }

        if (history_ && history_->isOpen() && file.mtime.isValid()) {
            const double mtime = file.mtime.toMSecsSinceEpoch() / 1000.0;
            const HistoryRecord record = history_->fileDownloaded(
                file.name, file.size, mtime, timeZoneOffsetResolutionMinutes);
            if (record.found) {
                sf.previouslyDownloaded = true;
                sf.previousDownloadName = record.downloadName;
                scan.previouslyDownloadedCount++;
            }
        }

        if (file.kind == FileKind::Photo) {
            scan.photoCount++;
            scan.photoSize += qMax<qint64>(0, file.size);
        } else {
            scan.videoCount++;
            scan.videoSize += qMax<qint64>(0, file.size);
        }
        scan.files.push_back(std::move(sf));
    }

    return scan;
}
