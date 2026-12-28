#pragma once

#include <memory>

#include "core/devicesource.h"

// macOS native camera & iPhone backend via ImageCaptureCore (Objective-C++ implementation).
// Pure C++ header so callers never need to compile Objective-C++.
// Only compiled on macOS (links ImageCaptureCore.framework with ARC).
class IcDeviceSource : public DeviceSource
{
public:
    IcDeviceSource();
    ~IcDeviceSource() override;

    IcDeviceSource(const IcDeviceSource &) = delete;
    IcDeviceSource &operator=(const IcDeviceSource &) = delete;

    static QVector<DeviceInfo> discover();
    static Result<std::unique_ptr<IcDeviceSource>> createFromUri(const QString &uri);

    DeviceInfo info() const override { return info_; }

    // Byte-range reads are supported through ICCameraFile requestReadDataAtOffset:length:.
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
