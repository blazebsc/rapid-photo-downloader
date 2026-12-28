#pragma once

#include <memory>
#include <optional>

#include <QFileInfo>
#include <QString>

#include "core/devicesource.h"

class QFile;

// Mounted volume, card reader, or local folder on any OS (replaces volume side of devices.py / storage.py).
class FilesystemSource : public DeviceSource
{
public:
    explicit FilesystemSource(const QString &rootPath, const DeviceInfo *overrideInfo = nullptr);

    static Result<std::unique_ptr<FilesystemSource>> create(const QString &rootPath);
    static Result<std::unique_ptr<FilesystemSource>> create(const QString &rootPath,
                                                            const DeviceInfo &overrideInfo);
    static DeviceInfo makeDeviceInfo(const QString &rootPath);

    DeviceInfo info() const override { return info_; }

    std::optional<QString> localPathFor(const RemoteFile &file) const override
    {
        return QFileInfo::exists(file.id) ? std::optional<QString>(file.id) : std::nullopt;
    }
    bool isFilesystem() const override { return true; }

    Status removeFile(const RemoteFile &file) override;

protected:
    Result<QVector<RemoteFile>> listFiles(const ScanOptions &options,
                                          const std::atomic_bool &cancelled) const override;

    Result<qint64> readChunk(const QString &fileId,
                             qint64 offset,
                             char *buffer,
                             qint64 maxBytes) const override;

private:
    QString rootPath_;
    DeviceInfo info_;

    // Cached open handle for sequential readChunk() calls on the same file.
    mutable std::unique_ptr<QFile> openFile_;
    mutable QString openId_;
};
