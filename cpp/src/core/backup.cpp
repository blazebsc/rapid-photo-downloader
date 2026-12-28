#include "core/backup.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QSaveFile>
#include <QStorageInfo>

#include "core/preferences.h"

namespace {
QString suffixForKind(const BackupSettings &settings, FileKind kind)
{
    if (!settings.deviceAutodetection)
        return {};
    return kind == FileKind::Video ? settings.videoBackupIdentifier
                                   : settings.photoBackupIdentifier;
}

bool destinationAccepts(const BackupDestination &dest, FileKind kind)
{
    return kind == FileKind::Video ? dest.videos : dest.photos;
}

bool isWritableDir(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() && info.isDir() && info.isWritable();
}
} // namespace

BackupManager::BackupManager(QVector<BackupDestination> destinations, BackupSettings settings)
    : destinations_(std::move(destinations))
    , settings_(std::move(settings))
{
}

BackupSettings BackupManager::settingsFromPreferences(const Preferences &prefs)
{
    BackupSettings settings;
    settings.backupFiles = prefs.backupFiles();
    settings.deviceAutodetection = prefs.backupDeviceAutodetection();
    settings.photoBackupLocation = prefs.backupPhotoLocation();
    settings.videoBackupLocation = prefs.backupVideoLocation();
    settings.photoBackupIdentifier = prefs.photoBackupIdentifier();
    settings.videoBackupIdentifier = prefs.videoBackupIdentifier();
    settings.overwriteDuplicates = prefs.backupDuplicateOverwrite();
    settings.verifyFile = prefs.verifyFile();
    settings.warnFsMetadataError =
        prefs.value(QStringLiteral("warn_fs_metadata_error")).toBool();
    return settings;
}

QVector<BackupDestination> BackupManager::destinationsFromPreferences(const Preferences &prefs)
{
    QVector<BackupDestination> out;
    if (!prefs.backupFiles())
        return out;

    if (prefs.backupDeviceAutodetection()) {
        for (const QStorageInfo &volume : QStorageInfo::mountedVolumes()) {
            if (!volume.isValid() || !volume.isReady())
                continue;
            const QString root = volume.rootPath();
            const bool p = isWritableDir(
                QDir(root).filePath(prefs.photoBackupIdentifier()));
            const bool v = isWritableDir(
                QDir(root).filePath(prefs.videoBackupIdentifier()));
            if (p || v)
                out.push_back({root, p, v});
        }
        return out;
    }

    const QString photoPath = prefs.backupPhotoLocation();
    const QString videoPath = prefs.backupVideoLocation();
    if (!photoPath.isEmpty() && isWritableDir(photoPath))
        out.push_back({photoPath, true, photoPath == videoPath && isWritableDir(videoPath)});
    if (!videoPath.isEmpty() && videoPath != photoPath && isWritableDir(videoPath))
        out.push_back({videoPath, false, true});
    return out;
}

bool BackupManager::copyFileWithMetadata(const QString &source, const QString &destination,
                                         QString *error, bool verifyMd5,
                                         const QString &expectedMd5)
{
    const QFileInfo srcInfo(source);
    if (!srcInfo.exists() || !srcInfo.isFile()) {
        if (error)
            *error = QStringLiteral("Source file does not exist: %1").arg(source);
        return false;
    }
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())) {
        if (error)
            *error = QStringLiteral("Cannot create backup folder for %1").arg(destination);
        return false;
    }

    QFile in(source);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Cannot open source %1: %2").arg(source, in.errorString());
        return false;
    }

    QSaveFile out(destination);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("Cannot open backup destination %1: %2")
                         .arg(destination, out.errorString());
        return false;
    }

    QCryptographicHash hash(QCryptographicHash::Md5);
    constexpr qint64 kChunk = 1024 * 1024;
    QByteArray buffer;
    while (!in.atEnd()) {
        buffer = in.read(kChunk);
        if (buffer.isEmpty() && in.error() != QFileDevice::NoError) {
            const QString err = in.errorString();
            out.cancelWriting();
            if (error)
                *error = QStringLiteral("Read error on %1: %2").arg(source, err);
            return false;
        }
        if (out.write(buffer) != buffer.size()) {
            const QString err = out.errorString();
            out.cancelWriting();
            if (error)
                *error = QStringLiteral("Write error on %1: %2").arg(destination, err);
            return false;
        }
        if (verifyMd5)
            hash.addData(buffer);
    }

    if (!out.commit()) {
        if (error)
            *error = QStringLiteral("Cannot finalize backup %1: %2")
                         .arg(destination, out.errorString());
        return false;
    }

    if (verifyMd5 && !expectedMd5.isEmpty()) {
        const QString actual = QString::fromLatin1(hash.result().toHex());
        if (actual.compare(expectedMd5, Qt::CaseInsensitive) != 0) {
            if (error)
                *error = QStringLiteral("MD5 mismatch backing up %1").arg(destination);
            return false;
        }
    }

    // Preserve modification time; best-effort like copy_file_metadata in copyfiles.py.
    QFile dst(destination);
    if (dst.open(QIODevice::ReadWrite))
        dst.setFileTime(srcInfo.lastModified(), QFileDevice::FileModificationTime);

    return true;
}

BackupResult BackupManager::backupOne(const DownloadResult &download,
                                      const BackupDestination &destination) const
{
    BackupResult result;
    result.sourceName = download.sourceName;
    result.destinationPath = destination.path;

    if (!download.success) {
        result.error = QStringLiteral("Download did not succeed; not backing up");
        return result;
    }
    if (!destinationAccepts(destination, download.kind)) {
        result.skipped = true;
        return result;
    }

    const QString suffix = suffixForKind(settings_, download.kind);
    const QString destBase =
        suffix.isEmpty() ? destination.path : QDir(destination.path).filePath(suffix);
    const QString destDir =
        download.downloadSubfolder.isEmpty()
            ? destBase
            : QDir(destBase).filePath(download.downloadSubfolder);
    if (!QDir().mkpath(destDir)) {
        result.error = QStringLiteral("Cannot create backup subfolder: %1").arg(destDir);
        return result;
    }

    const QString backupFull = QDir(destDir).filePath(download.downloadName);
    const bool exists = QFileInfo::exists(backupFull);
    if (exists && !settings_.overwriteDuplicates) {
        result.skipped = true;
        result.error = QStringLiteral("Backup file already exists: %1").arg(backupFull);
        return result;
    }
    if (exists) {
        result.overwritten = true;
        result.warnings.append(QStringLiteral("Overwriting existing backup file %1")
                                   .arg(backupFull));
    }

    QString error;
    if (!copyFileWithMetadata(download.finalPath, backupFull, &error, settings_.verifyFile,
                              download.md5)) {
        result.error = error;
        return result;
    }
    result.backupPath = backupFull;

    // Back up sidecars alongside the main file (failures are warnings, not fatal).
    for (const QString &sidecar : download.sidecars) {
        const QString sidecarName = QFileInfo(sidecar).fileName();
        const QString sidecarDest = QDir(destDir).filePath(sidecarName);
        QString sidecarError;
        if (!copyFileWithMetadata(sidecar, sidecarDest, &sidecarError)) {
            result.warnings.append(QStringLiteral("Failed to back up sidecar %1: %2")
                                       .arg(sidecarName, sidecarError));
            continue;
        }
        result.sidecarPaths.append(sidecarDest);
    }

    result.success = true;
    if (settings_.warnFsMetadataError) {
        const QFileInfo srcInfo(download.finalPath);
        QFile backupFile(backupFull);
        if (backupFile.open(QIODevice::ReadOnly)) {
            const qint64 expected = srcInfo.lastModified().toMSecsSinceEpoch();
            const qint64 actual =
                backupFile.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch();
            if (qAbs(actual - expected) > 2000) {
                backupFile.setFileTime(srcInfo.lastModified(),
                                       QFileDevice::FileModificationTime);
                if (qAbs(backupFile.fileTime(QFileDevice::FileModificationTime)
                             .toMSecsSinceEpoch()
                         - expected)
                    > 2000) {
                    result.warnings.append(
                        QStringLiteral("An error occurred setting a file's filesystem "
                                       "metadata on the backup filesystem: %1")
                            .arg(backupFull));
                }
            }
        }
    }
    return result;
}

QVector<BackupResult> BackupManager::backupDownloads(
    const QVector<DownloadResult> &downloads) const
{
    QVector<BackupResult> results;
    if (!settings_.backupFiles)
        return results;

    for (const DownloadResult &download : downloads) {
        if (!download.success)
            continue;
        for (const BackupDestination &dest : destinations_) {
            if (!destinationAccepts(dest, download.kind))
                continue;
            results.push_back(backupOne(download, dest));
        }
    }
    return results;
}
