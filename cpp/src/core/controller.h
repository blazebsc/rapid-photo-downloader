#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include <QHash>
#include <QString>
#include <QVector>

#include "core/backup.h"
#include "core/cache.h"
#include "core/downloader.h"
#include "core/scanner.h"
#include "core/thumbnailer.h"

class Preferences;
class ExifToolProcess;
class DownloadedSQL;

struct FileOutcome {
    QString sourceUri;
    DownloadResult download;
    QVector<BackupResult> backups;
    ThumbnailResult postDownloadThumbnail;
    bool fdoThumbnailWritten = false;
};

struct DownloadSummary {
    QVector<FileOutcome> outcomes;
    int downloaded = 0;
    int failed = 0;
    int warnings = 0;
    int backupsSucceeded = 0;
    int backupsFailed = 0;
    bool cancelled = false;
    QString error;

    bool ok() const { return error.isEmpty(); }
};

using DownloadProgressCallback = std::function<void(const QString &fileName, qint64 done,
                                                    qint64 total)>;

// Headless application core tying preferences, devices, scanning, metadata, downloads,
// history, backup and thumbnails together (port of the orchestration in rapid.py /
// copyfiles.py / renameandmovefile.py / backupfile.py / scan.py).
class AppCore
{
public:
    struct Options {
        QString preferencesIni;       // empty => system QSettings
        QString historyDbPath;        // empty => default database path
        QString thumbnailCacheDir;    // empty => default cache path
        QString fdoBaseDir;           // empty => default freedesktop cache path
        bool saveFdoThumbnailsOnDownload = true;
        bool openExifTool = true;
        bool ignoreOtherPhotoTypes = false;
    };

    AppCore();
    explicit AppCore(const Options &options);
    ~AppCore();

    Preferences &prefs() { return *prefs_; }
    ExifToolProcess *exifTool();
    DownloadedSQL *history();
    Thumbnailer &thumbnailer() { return *thumbnailer_; }

    void setPauseFlag(const std::atomic_bool *flag) { pauseFlag_ = flag; }

    QVector<DeviceInfo> discoverDevices();

    ScanResult scan(const QString &uriOrPath, bool readMetadata = true,
                    const std::atomic_bool &cancelled = std::atomic_bool{false});

    DownloadSettings downloadSettings(const QString &jobCode = QString()) const;

    DownloadSummary download(const QString &uriOrPath, const QVector<DeviceFile> &files,
                             const QString &jobCode = QString(),
                             const std::atomic_bool &cancelled = std::atomic_bool{false},
                             const DownloadProgressCallback &progress = {},
                             const QHash<QString, QString> &fileJobCodes = {});

    DownloadSummary scanAndDownload(const QString &uriOrPath,
                                    bool includePreviouslyDownloaded = false,
                                    const QString &jobCode = QString(),
                                    const std::atomic_bool &cancelled = std::atomic_bool{false},
                                    const DownloadProgressCallback &progress = {});

private:
    Options options_;
    std::unique_ptr<Preferences> prefs_;
    std::unique_ptr<ExifToolProcess> exifTool_;
    bool exifToolStarted_ = false;
    std::unique_ptr<DownloadedSQL> history_;
    std::unique_ptr<Thumbnailer> thumbnailer_;
    int sessionSequenceBase_ = 0;
    int sequenceLetterBase_ = -1;
    const std::atomic_bool *pauseFlag_ = nullptr;
};
