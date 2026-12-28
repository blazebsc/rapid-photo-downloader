#pragma once

#include <memory>

#include "core/devicesource.h"

// Windows native MTP / iOS backend via Windows Portable Devices COM API.
// Only compiled on Windows (see CMakeLists.txt, links ole32 and uuid).
class WpdSource : public DeviceSource
{
public:
    WpdSource();
    ~WpdSource() override;

    WpdSource(const WpdSource &) = delete;
    WpdSource &operator=(const WpdSource &) = delete;

    static QVector<DeviceInfo> discover();
    static Result<std::unique_ptr<WpdSource>> createFromUri(const QString &uri);

    DeviceInfo info() const override { return info_; }

    // WPD supports byte-range streams, so the base chunked downloader is used as-is.
    bool supportsPartialRead() const override { return true; }

    Result<QByteArray> thumbnailData(const RemoteFile &file,
                                     const std::atomic_bool &cancelled) const override;
    Status removeFile(const RemoteFile &file) override;

protected:
    Result<QVector<RemoteFile>> listFiles(const ScanOptions &options,
                                          const std::atomic_bool &cancelled) const override;

    Result<qint64> readChunk(const QString &fileId,
                             qint64 offset,
                             char *buffer,
                             qint64 maxBytes) const override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    DeviceInfo info_;
};
