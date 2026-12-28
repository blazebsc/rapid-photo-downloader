#include "core/downloader.h"

#include <algorithm>
#include <limits>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>

#include "core/history.h"

namespace {
bool prefListUsesL1(const QStringList &prefs, const QString &l1)
{
    for (qsizetype i = 0; i + 1 < prefs.size(); i += 3) {
        if (prefs.at(i + 1) == l1)
            return true;
    }
    return false;
}

QString extensionWithDot(const QString &fileName)
{
    const qsizetype slash = qMax(fileName.lastIndexOf(QLatin1Char('/')),
                                 fileName.lastIndexOf(QLatin1Char('\\')));
    const QString base = fileName.mid(slash + 1);
    const qsizetype dot = base.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? base.mid(dot) : QString{};
}

void splitExtension(const QString &fileName, QString &base, QString &ext)
{
    ext = extensionWithDot(fileName);
    base = ext.isEmpty() ? fileName : fileName.left(fileName.size() - ext.size());
}

QString tempPathFor(const QTemporaryDir &dir, const QString &originalName)
{
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return dir.filePath(QStringLiteral("rpd-%1%2").arg(id, extensionWithDot(originalName)));
}

struct SidecarTransfer {
    const RemoteFile *remote = nullptr;
    QString tempPath;
    QString originalName;
};

void appendSidecar(DeviceSource &source, const QTemporaryDir &tempDir,
                   const std::optional<RemoteFile> &sidecar, const std::atomic_bool &cancelled,
                   QVector<SidecarTransfer> &transfers, QStringList &warnings)
{
    if (!sidecar.has_value())
        return;
    const QString tempPath = tempPathFor(tempDir, sidecar->name);
    auto result = source.download(*sidecar, tempPath, cancelled);
    if (!result.ok()) {
        warnings.append(QStringLiteral("Failed to download sidecar %1: %2")
                            .arg(sidecar->sourcePath(), result.error));
        return;
    }
    transfers.push_back({&*sidecar, tempPath, sidecar->name});
}
} // namespace

Downloader::Downloader(DownloadSettings settings, MetadataProvider metadataProvider)
    : settings_(std::move(settings))
    , metadataProvider_(std::move(metadataProvider))
    , sessionSequenceBase_(settings_.sessionSequenceBase)
    , sequenceLetterBase_(settings_.sequenceLetterBase)
    , storedSequenceBase_(settings_.storedSequenceBase)
    , downloadsTodayBase_(settings_.downloadsTodayBase)
{
    initialiseSequenceUsage();
}

void Downloader::initialiseSequenceUsage()
{
    const QStringList allNamePrefs = settings_.photoRenamePrefs + settings_.videoRenamePrefs;
    usesSessionSequenceNo_ = prefListUsesL1(allNamePrefs, NamePrefs::SessionSeqNumber);
    usesSequenceLetter_ = prefListUsesL1(allNamePrefs, NamePrefs::SequenceLetter);
    usesStoredSequenceNo_ = prefListUsesL1(allNamePrefs, NamePrefs::StoredSeqNumber);
}

DownloadResult Downloader::downloadFile(DeviceSource &source, const DeviceFile &file,
                                        const std::atomic_bool &cancelled,
                                        const DeviceSource::ProgressFn &onProgress)
{
    DownloadResult result;
    result.sourceName = file.name;
    result.sourcePath = file.sourcePath();
    result.kind = file.kind;
    result.size = file.size;
    result.downloadSubfolder = QString{};

    const bool isVideo = file.kind == FileKind::Video;
    const QString destRoot =
        isVideo ? (settings_.videoDestinationFolder.isEmpty() ? settings_.destinationFolder
                                                              : settings_.videoDestinationFolder)
                : (settings_.photoDestinationFolder.isEmpty() ? settings_.destinationFolder
                                                              : settings_.photoDestinationFolder);

    if (destRoot.trimmed().isEmpty()) {
        result.error = QStringLiteral("Destination folder is not set");
        return result;
    }
    if (!QDir().mkpath(destRoot)) {
        result.error = QStringLiteral("Cannot create destination folder: %1").arg(destRoot);
        return result;
    }

    QTemporaryDir tempDir(QDir(destRoot).filePath(QStringLiteral("rpd-tmp-XXXXXX")));
    if (!tempDir.isValid()) {
        result.error = QStringLiteral("Cannot create temporary folder in %1").arg(destRoot);
        return result;
    }

    // 1. Download the media file into the temporary directory.
    const QString tempMainPath = tempPathFor(tempDir, file.name);
    auto downloaded = source.download(file, tempMainPath, cancelled, settings_.verifyMd5,
                                      settings_.chunkSize, onProgress, pauseFlag_);
    if (!downloaded.ok()) {
        result.error = downloaded.isCancelled
                           ? QStringLiteral("Cancelled")
                           : QStringLiteral("Download failed for %1: %2")
                                 .arg(file.sourcePath(), downloaded.error);
        return result;
    }
    if (settings_.verifyMd5 && downloaded.value)
        result.md5 = *downloaded.value;

    // 2. Download sidecars into the temporary directory.
    QVector<SidecarTransfer> sidecars;
    appendSidecar(source, tempDir, file.thumb, cancelled, sidecars, result.warnings);
    appendSidecar(source, tempDir, file.audio, cancelled, sidecars, result.warnings);
    appendSidecar(source, tempDir, file.xmp, cancelled, sidecars, result.warnings);
    appendSidecar(source, tempDir, file.log, cancelled, sidecars, result.warnings);
    if (!result.warnings.isEmpty())
        result.warning = true;

    if (cancelled.load(std::memory_order_relaxed)) {
        result.error = QStringLiteral("Cancelled");
        return result;
    }

    // 3. Generate subfolder and file name.
    const bool stripCharacters = settings_.stripCharacters;
    const QString extensionCase =
        isVideo ? settings_.videoExtensionCase : settings_.photoExtensionCase;
    const QStringList &subfolderPrefs =
        isVideo ? settings_.videoSubfolderPrefs : settings_.photoSubfolderPrefs;
    const QStringList &renamePrefs =
        isVideo ? settings_.videoRenamePrefs : settings_.photoRenamePrefs;

    const FileMetadata metadata =
        metadataProvider_ ? metadataProvider_(tempMainPath, file) : FileMetadata{};

    NameGenerator::Input input;
    input.originalName = file.name;
    input.metadata = metadata;
    input.modificationTime = file.mtime.isValid() ? file.mtime.toLocalTime()
                                                  : QDateTime::currentDateTime();
    input.creationTime = input.modificationTime;
    input.downloadStartTime = QDateTime::currentDateTime();
    input.sequences.sessionSequenceNo = sessionSequenceBase_ + 1;
    input.sequences.sequenceLetter = sequenceLetterBase_ + 1;
    input.sequences.downloadsToday = downloadsTodayBase_ + 1;
    input.sequences.storedSequenceNo = storedSequenceBase_ + 1;
    const QString fileJobCode = settings_.jobCodesBySourcePath.value(file.sourcePath());
    input.jobCode = fileJobCode.isEmpty() ? settings_.jobCode : fileJobCode;

    // RAW + JPEG synchronisation (SyncRawJpeg in renameandmovefile.py).
    const bool synchronizeThisFile =
        settings_.synchronizeRawJpeg && !isVideo;
    QString syncName;
    QString syncExt;
    QDateTime syncDateTime;
    std::optional<SequenceValues> syncMatchedSequence;
    bool hasSyncSequenceToUse = false;
    bool namedWithMatchedSequence = false;

    if (synchronizeThisFile) {
        syncExt = extensionWithDot(file.name);
        syncName = syncExt.isEmpty() ? file.name : file.name.left(file.name.size() - syncExt.size());
        if (!metadata.dateTime.has_value() || !metadata.dateTime->isValid()) {
            result.error = QStringLiteral(
                "Cannot synchronize RAW and JPEG for %1: missing date/time metadata")
                               .arg(file.name);
            return result;
        }
        syncDateTime = *metadata.dateTime;
        const SyncRawJpegMatch match = syncRawJpeg_.matchingPair(syncName, syncExt, syncDateTime);
        if (match.status == SyncRawJpegStatus::errorAlreadyDownloaded) {
            if (settings_.conflictResolution != ConflictResolution::AddIdentifier) {
                result.error = QStringLiteral(
                    "Duplicate file when synchronizing RAW and JPEG: %1").arg(file.name);
                return result;
            }
            hasSyncSequenceToUse = match.sequenceNumber.has_value();
            if (hasSyncSequenceToUse)
                syncMatchedSequence = match.sequenceNumber;
        } else {
            hasSyncSequenceToUse = match.sequenceNumber.has_value();
            if (match.status == SyncRawJpegStatus::matchingPair) {
                namedWithMatchedSequence = true;
                syncMatchedSequence = match.sequenceNumber;
            }
            if (match.status == SyncRawJpegStatus::errorDatetimeMismatch) {
                result.warning = true;
                result.warnings.append(QStringLiteral(
                    "Files share a name but have different EXIF date/times: %1")
                                           .arg(file.name));
            }
        }
        if (namedWithMatchedSequence && syncMatchedSequence.has_value()) {
            input.sequences = *syncMatchedSequence;
        }
    }
    input.extensionCase = extensionCase;
    input.stripCharacters = stripCharacters;

    const NameTarget subfolderTarget =
        isVideo ? NameTarget::VideoSubfolder : NameTarget::PhotoSubfolder;
    const NameTarget nameTarget = isVideo ? NameTarget::VideoFile : NameTarget::PhotoFile;

    GenerationProblem subfolderProblem;
    NameGenerator subfolderGenerator(subfolderPrefs, subfolderTarget);
    const QString subfolder = subfolderGenerator.generate(input, &subfolderProblem);

    GenerationProblem nameProblem;
    NameGenerator nameGenerator(renamePrefs, nameTarget);
    const QString downloadName = nameGenerator.generate(input, &nameProblem);

    if (subfolder.isEmpty() || downloadName.isEmpty()) {
        result.error = QStringLiteral("Could not generate %1 for %2")
                           .arg(subfolder.isEmpty() && downloadName.isEmpty()
                                    ? QStringLiteral("subfolder and filename")
                                    : (subfolder.isEmpty() ? QStringLiteral("subfolder")
                                                           : QStringLiteral("filename")),
                                file.name);
        return result;
    }

    result.downloadSubfolder = subfolder;
    result.downloadName = downloadName;

    if (subfolderProblem.hasError || nameProblem.hasError) {
        result.warning = true;
        for (const QString &missing : subfolderProblem.missingMetadata)
            result.warnings.append(QStringLiteral("Missing metadata for subfolder component: %1").arg(missing));
        for (const QString &missing : nameProblem.missingMetadata)
            result.warnings.append(QStringLiteral("Missing metadata for filename component: %1").arg(missing));
        if (!subfolderProblem.componentProblem.isEmpty())
            result.warnings.append(QStringLiteral("Subfolder component problem: %1").arg(subfolderProblem.componentProblem));
        if (!nameProblem.componentProblem.isEmpty())
            result.warnings.append(QStringLiteral("Filename component problem: %1").arg(nameProblem.componentProblem));
    }

    // 4. Create destination subfolder and move the file into place.
    const QString downloadPath = QDir::cleanPath(QDir(destRoot).filePath(subfolder));
    if (!QDir().mkpath(downloadPath)) {
        result.error = QStringLiteral("Cannot create download subfolder: %1").arg(downloadPath);
        return result;
    }

    QString finalPath = QDir(downloadPath).filePath(downloadName);
    if (QFileInfo::exists(finalPath)) {
        if (settings_.conflictResolution != ConflictResolution::AddIdentifier) {
            result.error = QStringLiteral("File already exists: %1").arg(finalPath);
            return result;
        }

        // Add an incrementing identifier such as _1, _2 ... until a free name is found.
        QString base;
        QString ext;
        splitExtension(downloadName, base, ext);
        int counter = 1;
        QString candidate;
        do {
            result.identifier = QStringLiteral("_%1").arg(counter++);
            candidate = QDir(downloadPath).filePath(base + result.identifier + ext);
        } while (QFileInfo::exists(candidate));

        finalPath = candidate;
        result.downloadName = base + result.identifier + ext;
        result.addedIdentifier = true;
        result.warning = true;
        result.warnings.append(QStringLiteral("File existed; added unique identifier %1")
                                   .arg(result.identifier));
    }

    if (!QFile::rename(tempMainPath, finalPath)) {
        result.error = QStringLiteral("Failed to move %1 to %2").arg(file.name, finalPath);
        return result;
    }
    result.finalPath = finalPath;
    result.success = true;

    // Verify/preserve modification time on the moved file; warn if the filesystem refuses.
    if (file.mtime.isValid()) {
        QFile finalFile(finalPath);
        if (finalFile.open(QIODevice::ReadOnly)) {
            const qint64 expected = file.mtime.toMSecsSinceEpoch();
            const qint64 actual =
                finalFile.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch();
            if (qAbs(actual - expected) > 2000) {
                if (!finalFile.setFileTime(file.mtime,
                                           QFileDevice::FileModificationTime)
                    || qAbs(finalFile.fileTime(QFileDevice::FileModificationTime)
                                .toMSecsSinceEpoch()
                            - expected)
                           > 2000) {
                    if (settings_.warnFsMetadataError) {
                        result.warning = true;
                        result.warnings.append(
                            QStringLiteral("An error occurred setting a file's filesystem "
                                           "metadata on the filesystem: %1")
                                .arg(finalPath));
                    }
                }
            }
        }
    }

    // 5. Move sidecars using the same base name and extension case preference.
    QString finalBase;
    QString finalExt;
    splitExtension(finalPath, finalBase, finalExt);
    for (const SidecarTransfer &sc : sidecars) {
        const QString ext = NameGenerator::caseExtension(extensionWithDot(sc.originalName),
                                                         extensionCase);
        const QString dest = finalBase + ext;
        if (QFileInfo::exists(dest))
            QFile::remove(dest);
        if (!QFile::rename(sc.tempPath, dest)) {
            result.warning = true;
            result.warnings.append(QStringLiteral("Failed to move sidecar %1 to %2")
                                       .arg(sc.originalName, dest));
            continue;
        }
        result.sidecars.append(dest);
    }

    // 6. Move source files: delete from the source device only after the downloaded
    // copy (and its sidecars) were moved into the destination successfully.
    if (settings_.moveSourceFiles) {
        QVector<const RemoteFile *> toRemove;
        toRemove.append(&file);
        if (file.thumb)
            toRemove.append(&*file.thumb);
        if (file.audio)
            toRemove.append(&*file.audio);
        if (file.xmp)
            toRemove.append(&*file.xmp);
        if (file.log)
            toRemove.append(&*file.log);
        for (const RemoteFile *remote : toRemove) {
            if (!remote)
                continue;
            const Status st = source.removeFile(*remote);
            if (!st.ok()) {
                result.warning = true;
                result.warnings.append(
                    QStringLiteral("Downloaded but could not remove source file %1: %2")
                        .arg(remote->sourcePath(), st.error));
            }
        }
    }

    // 7. Record history and advance sequence values only after a successful move.
    if (history_) {
        history_->addDownloadedFile(file.name, file.size,
                                    file.mtime.isValid()
                                        ? file.mtime.toMSecsSinceEpoch() / 1000.0
                                        : 0.0,
                                    finalPath);
    }

    if (synchronizeThisFile) {
        SequenceValues sequenceUsed;
        if (hasSyncSequenceToUse && syncMatchedSequence.has_value()) {
            sequenceUsed = *syncMatchedSequence;
        } else {
            sequenceUsed.sessionSequenceNo = sessionSequenceBase_ + 1;
            sequenceUsed.sequenceLetter = sequenceLetterBase_ + 1;
            sequenceUsed.downloadsToday = downloadsTodayBase_ + 1;
            sequenceUsed.storedSequenceNo = storedSequenceBase_ + 1;
        }
        syncRawJpeg_.addDownload(syncName, syncExt, syncDateTime, sequenceUsed);
    }

    // Python increments values only when not synchronising RAW/JPEG, or when the pair
    // did not reuse an existing sequence.
    if (!synchronizeThisFile || !hasSyncSequenceToUse) {
        if (usesSessionSequenceNo_ || usesSequenceLetter_) {
            if (usesSessionSequenceNo_)
                ++sessionSequenceBase_;
            if (usesSequenceLetter_)
                ++sequenceLetterBase_;
        }
        if (usesStoredSequenceNo_) {
            if (storedSequenceBase_ == std::numeric_limits<int>::max())
                storedSequenceBase_ = 0;
            else
                ++storedSequenceBase_;
        }
        ++downloadsTodayBase_;
    }

    return result;
}

QVector<DownloadResult> Downloader::downloadFiles(DeviceSource &source,
                                                  const QVector<DeviceFile> &files,
                                                  const std::atomic_bool &cancelled,
                                                  const BatchProgressFn &progress)
{
    QVector<DeviceFile> sorted = files;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const DeviceFile &a, const DeviceFile &b) {
                         return a.mtime.toMSecsSinceEpoch() < b.mtime.toMSecsSinceEpoch();
                     });

    QVector<DownloadResult> results;
    results.reserve(sorted.size());
    for (const DeviceFile &file : sorted) {
        while (pauseFlag_ && pauseFlag_->load(std::memory_order_relaxed)) {
            if (cancelled.load(std::memory_order_relaxed))
                break;
            QThread::msleep(50);
        }
        if (cancelled.load(std::memory_order_relaxed))
            break;
        DeviceSource::ProgressFn fileProgress;
        if (progress) {
            fileProgress = [&progress, &file](qint64 done, qint64 total) {
                progress(file, done, total);
            };
        }
        results.push_back(downloadFile(source, file, cancelled, fileProgress));
    }
    return results;
}
