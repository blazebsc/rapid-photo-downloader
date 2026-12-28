#include "core/controller.h"

#include <QFileInfo>

#include "core/devicefactory.h"
#include "core/exiftoolprocess.h"
#include "core/history.h"
#include "core/metadata.h"
#include "core/preferences.h"

AppCore::AppCore()
    : AppCore(Options{})
{
}

AppCore::AppCore(const Options &options)
    : options_(options)
    , thumbnailer_(std::make_unique<Thumbnailer>(true, true, options.thumbnailCacheDir,
                                                 options.fdoBaseDir))
{
    if (options_.preferencesIni.isEmpty())
        prefs_ = std::make_unique<Preferences>();
    else
        prefs_ = std::make_unique<Preferences>(options_.preferencesIni);
}

AppCore::~AppCore()
{
    if (exifTool_)
        exifTool_->terminate();
}

ExifToolProcess *AppCore::exifTool()
{
    if (!options_.openExifTool)
        return nullptr;
    if (!exifTool_)
        exifTool_ = std::make_unique<ExifToolProcess>();
    if (!exifToolStarted_) {
        if (exifTool_->start())
            exifToolStarted_ = true;
        else
            return nullptr;
    }
    return exifToolStarted_ ? exifTool_.get() : nullptr;
}

DownloadedSQL *AppCore::history()
{
    if (!history_)
        history_ = std::make_unique<DownloadedSQL>(options_.historyDbPath);
    return history_.get();
}

QVector<DeviceInfo> AppCore::discoverDevices()
{
    QVector<DeviceInfo> all =
        ::discoverDevices(prefs_->value(QStringLiteral("only_external_mounts")).toBool());
    // Filter by preferences (blacklists/whitelist, device autodetection).
    const QStringList volumeWhitelist = prefs_->volumeWhitelist();
    const QStringList volumeBlacklist = prefs_->volumeBlacklist();
    const QStringList cameraBlacklist = prefs_->cameraBlacklist();
    const bool haveWhitelist = !(volumeWhitelist.size() == 1 && volumeWhitelist.first().isEmpty());
    const bool haveVolumeBlacklist =
        !(volumeBlacklist.size() == 1 && volumeBlacklist.first().isEmpty());
    const bool haveCameraBlacklist =
        !(cameraBlacklist.size() == 1 && cameraBlacklist.first().isEmpty());

    QVector<DeviceInfo> filtered;
    for (const DeviceInfo &d : all) {
        if (d.kind != DeviceKind::Volume) {
            if (!prefs_->deviceAutodetection())
                continue;
            if (haveCameraBlacklist && cameraBlacklist.contains(d.displayName))
                continue;
        } else {
            if (haveVolumeBlacklist && volumeBlacklist.contains(d.displayName))
                continue;
            if (haveWhitelist && !volumeWhitelist.contains(d.displayName))
                continue;
        }
        filtered.push_back(d);
    }
    return filtered;
}

ScanResult AppCore::scan(const QString &uriOrPath, bool readMetadata,
                         const std::atomic_bool &cancelled)
{
    ScanResult result;
    auto opened = openDevice(uriOrPath);
    if (!opened.ok()) {
        result.error = opened.error;
        return result;
    }
    Scanner scanner(history(), exifTool());
    ScanOptions scanOptions = Scanner::scanOptionsFromPreferences(*prefs_);
    scanOptions.ignoreOtherPhotoTypes = options_.ignoreOtherPhotoTypes;
    const int tzResolution =
        prefs_->ignoreTimeZoneChanges() ? prefs_->timeZoneOffsetResolution() : 0;
    return scanner.scanDevice(**opened.value, scanOptions, readMetadata, cancelled, tzResolution);
}

DownloadSettings AppCore::downloadSettings(const QString &jobCode) const
{
    DownloadSettings settings;
    settings.photoDestinationFolder = prefs_->photoDownloadFolder();
    settings.videoDestinationFolder = prefs_->videoDownloadFolder();
    settings.photoSubfolderPrefs = prefs_->photoSubfolder();
    settings.videoSubfolderPrefs = prefs_->videoSubfolder();
    settings.photoRenamePrefs = prefs_->photoRename();
    settings.videoRenamePrefs = prefs_->videoRename();
    settings.stripCharacters = prefs_->stripCharacters();
    settings.photoExtensionCase = prefs_->photoExtension();
    settings.videoExtensionCase = prefs_->videoExtension();
    const int cr = prefs_->conflictResolution();
    settings.conflictResolution = cr == static_cast<int>(ConflictResolution::AddIdentifier)
                                      ? ConflictResolution::AddIdentifier
                                      : ConflictResolution::Skip;
    settings.verifyMd5 = prefs_->verifyFile();
    settings.synchronizeRawJpeg = prefs_->mustSynchronizeRawJpg();
    settings.moveSourceFiles = prefs_->moveFiles();
    settings.warnFsMetadataError =
        prefs_->value(QStringLiteral("warn_fs_metadata_error")).toBool();
    settings.jobCode = jobCode.isEmpty() ? prefs_->mostRecentJobCode() : jobCode;
    settings.sessionSequenceBase = sessionSequenceBase_;
    settings.sequenceLetterBase = sequenceLetterBase_;
    settings.storedSequenceBase = prefs_->storedSequenceNo();
    settings.downloadsTodayBase = 0; // filled by download()
    return settings;
}

DownloadSummary AppCore::download(const QString &uriOrPath, const QVector<DeviceFile> &files,
                                  const QString &jobCode, const std::atomic_bool &cancelled,
                                  const DownloadProgressCallback &progress,
                                  const QHash<QString, QString> &fileJobCodes)
{
    DownloadSummary summary;
    if (files.isEmpty())
        return summary;

    auto opened = openDevice(uriOrPath);
    if (!opened.ok()) {
        summary.error = opened.error;
        return summary;
    }

    // Re-enumerate camera/phone devices before downloading: folder paths and object
    // handles can change after a session is reopened (port of rescan.py).
    DeviceSource &source = **opened.value;
    QVector<DeviceFile> downloadFiles = files;
    if (!source.isFilesystem()) {
        ScanOptions scanOptions = Scanner::scanOptionsFromPreferences(*prefs_);
        scanOptions.ignoreOtherPhotoTypes = options_.ignoreOtherPhotoTypes;
        auto relocated = source.relocateFiles(files, scanOptions, cancelled);
        if (relocated.ok()) {
            downloadFiles = std::move(*relocated.value);
        } else if (relocated.isCancelled || cancelled.load(std::memory_order_relaxed)) {
            summary.cancelled = true;
            return summary;
        }
    }

    // Synchronise Downloads Today / Stored No from preferences at download start.
    DownloadsTodayTracker tracker = prefs_->downloadsTodayTracker();
    const int downloadsTodayBase = tracker.getOrResetDownloadsToday();

    DownloadSettings settings = downloadSettings(jobCode);
    settings.downloadsTodayBase = downloadsTodayBase;
    settings.sessionSequenceBase = sessionSequenceBase_;
    settings.sequenceLetterBase = sequenceLetterBase_;
    settings.storedSequenceBase = prefs_->storedSequenceNo();
    settings.jobCodesBySourcePath = fileJobCodes;

    ExifToolProcess *et = exifTool();
    const bool forceExifTool = prefs_->value(QStringLiteral("force_exiftool")).toBool();
    const bool forceExifToolVideo =
        prefs_->value(QStringLiteral("force_exiftool_video")).toBool();
    Downloader downloader(settings,
                          [et, forceExifTool, forceExifToolVideo](const QString &tempPath,
                                                                 const DeviceFile &file) {
                              return readFileMetadata(tempPath, file.kind, et, forceExifTool,
                                                      forceExifToolVideo);
                          });
    downloader.setHistory(history());
    downloader.setPauseFlag(pauseFlag_);

    Downloader::BatchProgressFn batchProgress;
    if (progress) {
        batchProgress = [&progress](const DeviceFile &file, qint64 done, qint64 total) {
            progress(file.name, done, total);
        };
    }
    auto results = downloader.downloadFiles(source, downloadFiles, cancelled, batchProgress);
    summary.cancelled = cancelled.load(std::memory_order_relaxed);

    // Persist sequence state.
    sessionSequenceBase_ = downloader.sessionSequenceBase();
    sequenceLetterBase_ = downloader.sequenceLetterBase();
    prefs_->setStoredSequenceNo(downloader.storedSequenceBase());
    tracker.value = downloader.downloadsTodayCount();
    prefs_->saveDownloadsTodayTracker(tracker);
    prefs_->sync();

    // Optional backup of downloaded files.
    QVector<BackupDestination> backupDestinations;
    BackupSettings backupSettings;
    if (prefs_->backupFiles()) {
        backupSettings = BackupManager::settingsFromPreferences(*prefs_);
        backupDestinations = BackupManager::destinationsFromPreferences(*prefs_);
    }
    BackupManager backupManager(backupDestinations, backupSettings);

    for (const DownloadResult &download : results) {
        FileOutcome outcome;
        outcome.sourceUri = uriOrPath;
        outcome.download = download;

        if (download.success) {
            summary.downloaded++;
            if (download.warning)
                summary.warnings++;

            // Backup to each applicable destination.
            for (const BackupDestination &dest : backupDestinations) {
                const bool accepts = download.kind == FileKind::Video ? dest.videos : dest.photos;
                if (!accepts)
                    continue;
                const BackupResult br = backupManager.backupOne(download, dest);
                outcome.backups.push_back(br);
                if (br.success)
                    summary.backupsSucceeded++;
                else
                    summary.backupsFailed++;
            }

            // Post-download FDO thumbnails (thumbnaildaemon.py behaviour).
            if (options_.saveFdoThumbnailsOnDownload && prefs_->generateThumbnails()
                && prefs_->saveFdoThumbnails()) {
                ThumbnailOptions to;
                to.useThumbnailCache = false;
                to.writeFdoThumbnails = true;
                to.generateFdo256 = true;
                to.exifTool = et;
                to.forceExifTool = forceExifTool;
                const QFileInfo fi(download.finalPath);
                outcome.postDownloadThumbnail = thumbnailer_->generate(
                    download.finalPath, download.kind, fi.size(), fi.lastModified(), to);
                outcome.fdoThumbnailWritten = !outcome.postDownloadThumbnail.fdo128Path.isEmpty()
                                              || !outcome.postDownloadThumbnail.fdo256Path.isEmpty();
            }
        } else {
            summary.failed++;
        }
        summary.outcomes.push_back(std::move(outcome));
    }

    return summary;
}

DownloadSummary AppCore::scanAndDownload(const QString &uriOrPath,
                                         bool includePreviouslyDownloaded,
                                         const QString &jobCode,
                                         const std::atomic_bool &cancelled,
                                         const DownloadProgressCallback &progress)
{
    const ScanResult scanned = scan(uriOrPath, true, cancelled);
    DownloadSummary summary;
    if (!scanned.ok()) {
        summary.cancelled = scanned.cancelled;
        summary.error = scanned.error;
        return summary;
    }

    QVector<DeviceFile> selected;
    for (const ScannedFile &sf : scanned.files) {
        if (!includePreviouslyDownloaded && sf.previouslyDownloaded)
            continue;
        selected.push_back(sf.file);
    }
    return download(uriOrPath, selected, jobCode, cancelled, progress);
}
