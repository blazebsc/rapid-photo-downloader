#include "source/filesystemsource.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QUrl>

FilesystemSource::FilesystemSource(const QString &rootPath, const DeviceInfo *overrideInfo)
    : rootPath_(QDir(rootPath).absolutePath())
    , info_(overrideInfo ? *overrideInfo : makeDeviceInfo(rootPath_))
{
}

Result<std::unique_ptr<FilesystemSource>> FilesystemSource::create(const QString &rootPath)
{
    if (!QDir(rootPath).exists())
        return Result<std::unique_ptr<FilesystemSource>>::failure(
            QStringLiteral("Folder does not exist: %1").arg(rootPath));
    return Result<std::unique_ptr<FilesystemSource>>::success(
        std::make_unique<FilesystemSource>(rootPath));
}

Result<std::unique_ptr<FilesystemSource>> FilesystemSource::create(const QString &rootPath,
                                                                    const DeviceInfo &overrideInfo)
{
    if (!QDir(rootPath).exists())
        return Result<std::unique_ptr<FilesystemSource>>::failure(
            QStringLiteral("Folder does not exist: %1").arg(rootPath));
    return Result<std::unique_ptr<FilesystemSource>>::success(
        std::make_unique<FilesystemSource>(rootPath, &overrideInfo));
}

Status FilesystemSource::removeFile(const RemoteFile &file)
{
    // Release any cached read handle; Windows cannot delete an open file.
    openFile_.reset();
    openId_.clear();
    if (!QFileInfo::exists(file.id))
        return Status::failure(QStringLiteral("Source file does not exist: %1").arg(file.id));
    if (!QFile::remove(file.id))
        return Status::failure(QStringLiteral("Could not delete source file: %1").arg(file.id));
    return Status::success();
}

DeviceInfo FilesystemSource::makeDeviceInfo(const QString &rootPath)
{
    const QString absPath = QDir(rootPath).absolutePath();
    DeviceInfo info;
    info.uri = QUrl::fromLocalFile(absPath).toString();
    info.displayName = QFileInfo(absPath).fileName();
    if (info.displayName.isEmpty())
        info.displayName = absPath;
    info.kind = DeviceKind::Volume;

    const QStorageInfo storage(absPath);
    if (storage.isValid() && storage.isReady()) {
        info.capacityBytes = storage.bytesTotal();
        info.freeBytes = storage.bytesAvailable();
    }
    return info;
}

Result<QVector<RemoteFile>> FilesystemSource::listFiles(const ScanOptions &options,
                                                        const std::atomic_bool &cancelled) const
{
    QVector<RemoteFile> out;
    QVector<QPair<QString, QString>> stack;
    stack.push_back({rootPath_, QString{}});

    while (!stack.isEmpty()) {
        if (cancelled.load(std::memory_order_relaxed))
            return Result<QVector<RemoteFile>>::cancelled();

        const auto [absDir, subfolder] = stack.takeLast();
        if (!subfolder.isEmpty() && QFileInfo::exists(QDir(absDir).filePath(QStringLiteral(".nomedia"))))
            continue;
        const QFileInfoList entries = QDir(absDir).entryInfoList(
            QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);

        for (const QFileInfo &fi : entries) {
            const QString name = fi.fileName();
            if (fi.isDir()) {
                if (!isIgnoredPath(subfolder, name, options)) {
                    stack.push_back({fi.absoluteFilePath(),
                                     subfolder.isEmpty() ? name : subfolder + QLatin1Char('/') + name});
                }
                continue;
            }

            const QString ext = extractExtension(name);
            if (!fileKindForExtension(ext).has_value()
                && sidecarKindForExtension(ext) == SidecarKind::None
                && !options.includeUnhandledFiles)
                continue;

            RemoteFile entry;
            entry.id = fi.absoluteFilePath();
            entry.name = name;
            entry.subfolder = subfolder;
            entry.size = fi.size();
            entry.mtime = fi.lastModified();
            out.push_back(std::move(entry));
        }
    }
    return Result<QVector<RemoteFile>>::success(std::move(out));
}

Result<qint64> FilesystemSource::readChunk(const QString &fileId,
                                           qint64 offset,
                                           char *buffer,
                                           qint64 maxBytes) const
{
    if (openId_ != fileId || !openFile_ || !openFile_->isOpen()) {
        openFile_ = std::make_unique<QFile>(fileId);
        openId_ = fileId;
        if (!openFile_->open(QIODevice::ReadOnly)) {
            return Result<qint64>::failure(
                QStringLiteral("Cannot open %1: %2").arg(fileId, openFile_->errorString()));
        }
    }

    if (!openFile_->seek(offset))
        return Result<qint64>::failure(QStringLiteral("Cannot seek %1: %2").arg(fileId, openFile_->errorString()));

    const qint64 n = openFile_->read(buffer, maxBytes);
    if (n < 0)
        return Result<qint64>::failure(QStringLiteral("Cannot read %1: %2").arg(fileId, openFile_->errorString()));
    return Result<qint64>::success(n);
}
