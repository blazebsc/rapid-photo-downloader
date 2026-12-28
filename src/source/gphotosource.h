#pragma once

#include <memory>

#include "core/devicesource.h"

typedef struct _Camera Camera;
typedef struct _GPContext GPContext;

// Linux PTP camera backend using libgphoto2's native C API (port of camera.py).
// Only compiled where libgphoto2 is available (RPD_HAS_GPHOTO2).
class GPhotoSource : public DeviceSource
{
public:
    ~GPhotoSource() override;

    static QVector<DeviceInfo> discover();
    static Result<std::unique_ptr<GPhotoSource>> createFromUri(const QString &uri);
    static Result<std::unique_ptr<GPhotoSource>> openCamera(const QString &model, const QString &portPath);

    static QString makeUri(const QString &model, const QString &portPath);
    static void enableLogging();

    DeviceInfo info() const override { return info_; }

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
    GPhotoSource() = default;

    Status findTargets(const QString &current,
                       int depth,
                       const ScanOptions &options,
                       QStringList &targets,
                       const std::atomic_bool &cancelled) const;

    Status walkCameraFolder(const QString &startFolder,
                            const ScanOptions &options,
                            QVector<RemoteFile> &out,
                            const std::atomic_bool &cancelled) const;

    Result<QStringList> listSubfolders(const QString &folder) const;
    bool isIgnoredName(const QString &name, const ScanOptions &options) const;
    QString gpError(int code) const;

    static void onContextError(GPContext *context, const char *text, void *data);
    void close();

    Camera *camera_ = nullptr;
    GPContext *context_ = nullptr;
    bool initialized_ = false;
    DeviceInfo info_;
    mutable QString lastError_;
};
