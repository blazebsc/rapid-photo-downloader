#pragma once

#include <atomic>
#include <functional>


#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

#include "core/devicesource.h"
#include "core/namegenerator.h"
#include "core/syncrawjpeg.h"

class DownloadedSQL;

// Port of ConflictResolution in raphodo/constants.py.
enum class ConflictResolution { Skip = 1, AddIdentifier = 2 };

struct DownloadSettings {
    // Fallback destination when photoDestinationFolder / videoDestinationFolder are empty.
    QString destinationFolder;
    // Per-kind destinations matching Preferences.photo_download_folder / video_download_folder.
    QString photoDestinationFolder;
    QString videoDestinationFolder;

    QStringList photoSubfolderPrefs = NameGenerator::defaultSubfolderPrefs(FileKind::Photo);
    QStringList videoSubfolderPrefs = NameGenerator::defaultSubfolderPrefs(FileKind::Video);
    QStringList photoRenamePrefs = NameGenerator::defaultRenamePrefs(FileKind::Photo);
    QStringList videoRenamePrefs = NameGenerator::defaultRenamePrefs(FileKind::Video);

    bool stripCharacters = true;
    QString photoExtensionCase = NamePrefs::Lowercase;
    QString videoExtensionCase = NamePrefs::Lowercase;
    ConflictResolution conflictResolution = ConflictResolution::Skip;
    bool verifyMd5 = false;
    bool synchronizeRawJpeg = false;
    bool moveSourceFiles = false;
    bool warnFsMetadataError = false;
    qint64 chunkSize = 1024 * 1024;
    QString jobCode;
    // Optional per-file Job Codes keyed by DeviceFile::sourcePath().
    QHash<QString, QString> jobCodesBySourcePath;

    // Sequence bases mirror the persisted preferences (effective values are base + 1).
    int sessionSequenceBase = 0;
    int sequenceLetterBase = -1; // effective 0 -> 'a'
    int storedSequenceBase = 0;
    int downloadsTodayBase = 0; // downloads completed today before this run
};

struct DownloadResult {
    bool success = false;
    bool warning = false;
    bool addedIdentifier = false;
    FileKind kind = FileKind::Photo;
    QString identifier;
    QString sourceName;
    QString sourcePath; // subfolder/name on the source device
    QString downloadSubfolder;
    QString downloadName;
    QString finalPath;
    QStringList sidecars; // moved sidecar paths
    QString md5;
    qint64 size = 0;
    QStringList warnings;
    QString error;
};

// Port of the rename/move worker (raphodo/renameandmovefile.py) on top of DeviceSource.
// Usage: scan() a device, then downloadFiles(). Not thread-safe; use from one thread at a time.
class Downloader
{
public:
    // Optional metadata loader; called with the downloaded temporary file path.
    // Default returns empty metadata, so naming falls back to file modification times.
    using MetadataProvider =
        std::function<FileMetadata(const QString &tempFilePath, const DeviceFile &file)>;

    explicit Downloader(DownloadSettings settings, MetadataProvider metadataProvider = {});

    // Downloads one file and its sidecars, generates names/subfolder, and moves it into place.
    DownloadResult downloadFile(DeviceSource &source, const DeviceFile &file,
                                const std::atomic_bool &cancelled,
                                const DeviceSource::ProgressFn &onProgress = {});

    // Sorts files by modification time (copyfiles.py rule) and downloads each in order.
    // Stops early when cancelled; returns results for files processed so far.
    using BatchProgressFn = std::function<void(const DeviceFile &file, qint64 done, qint64 total)>;
    QVector<DownloadResult> downloadFiles(DeviceSource &source, const QVector<DeviceFile> &files,
                                          const std::atomic_bool &cancelled = std::atomic_bool{false},
                                          const BatchProgressFn &progress = {});

    const DownloadSettings &settings() const { return settings_; }
    int sessionSequenceBase() const { return sessionSequenceBase_; }
    int sequenceLetterBase() const { return sequenceLetterBase_; }
    int storedSequenceBase() const { return storedSequenceBase_; }
    int downloadsTodayCount() const { return downloadsTodayBase_; }

    // Optional downloaded-files history database; successful downloads are recorded here.
    void setHistory(DownloadedSQL *history) { history_ = history; }

    // Optional pause flag; while true, transfers wait without consuming progress.
    void setPauseFlag(const std::atomic_bool *flag) { pauseFlag_ = flag; }

private:
    void initialiseSequenceUsage();

    DownloadSettings settings_;
    MetadataProvider metadataProvider_;
    DownloadedSQL *history_ = nullptr;
    const std::atomic_bool *pauseFlag_ = nullptr;
    SyncRawJpeg syncRawJpeg_;
    bool usesSessionSequenceNo_ = false;
    bool usesSequenceLetter_ = false;
    bool usesStoredSequenceNo_ = false;

    int sessionSequenceBase_ = 0;
    int sequenceLetterBase_ = -1;
    int storedSequenceBase_ = 0;
    int downloadsTodayBase_ = 0;
};
