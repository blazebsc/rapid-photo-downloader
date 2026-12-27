#pragma once

#include <QDateTime>
#include <QImage>
#include <QSize>
#include <QString>

#include "core/cache.h"
#include "core/filetypes.h"

class ExifToolProcess;

// Port of ThumbnailExtractor (raphodo/thumbnailextractor.py) and related helpers.
struct ThumbnailOptions {
    bool useThumbnailCache = true;
    bool writeFdoThumbnails = false;
    bool sendThumbnail = true;
    bool generateFdo256 = true;
    bool forceExifTool = false;
    QString cameraModel;
    ExifToolProcess *exifTool = nullptr;
    QSize thumbnailSize{160, 120};
    double videoOffsetSeconds = 1.0;
};

struct ThumbnailResult {
    bool success = false;
    bool fromCache = false;
    bool orientationUnknown = false;
    int orientation = 0;
    ThumbnailCacheDiskStatus diskStatus = ThumbnailCacheDiskStatus::NotFound;
    QString cachePath;
    QString fdo128Path;
    QString fdo256Path;
    QImage thumbnail;    // 160x120 UI thumbnail (rotated)
    QImage thumbnail256; // up to 256x256 preview (rotated)
    QString error;
};

class Thumbnailer
{
public:
    explicit Thumbnailer(bool useCacheDatabase = true,
                         bool writeFdoCaches = false,
                         const QString &thumbnailCacheDir = QString(),
                         const QString &fdoBaseDir = QString());

    // Generates or retrieves a thumbnail for a local file.
    ThumbnailResult generate(const QString &fullFileName, FileKind kind, qint64 size,
                             const QDateTime &modificationTime,
                             const ThumbnailOptions &options = {});

    // Exposed for thumbnail writing after download / tests.
    static QImage crop160x120(const QImage &thumbnail, int verticalSpace = 8);
    static QImage rotateForOrientation(const QImage &thumbnail, int orientation);
    static QImage addFilmstrip(QImage thumbnail);
    static QImage grabVideoFrame(const QString &fullFileName, double offsetSeconds = 1.0,
                                 int timeoutMs = 10000);
    static QImage loadHeif(const QString &fullFileName);
    static QImage loadWithLibRaw(const QString &fullFileName);

    ThumbnailCacheSql *thumbnailCache() { return &thumbnailCache_; }
    FdoCacheNormal *fdoNormalCache() { return &fdoNormal_; }
    FdoCacheLarge *fdoLargeCache() { return &fdoLarge_; }

private:
    QImage loadPhotoImage(const QString &fullFileName, const ThumbnailOptions &options,
                          ExifToolProcess *et);
    QImage loadExiv2Preview(const QString &fullFileName, ExifToolProcess *et);
    QImage loadExifToolPreview(const QString &fullFileName, ExifToolProcess *et);
    QImage loadDirectImage(const QString &fullFileName);

    ThumbnailCacheSql thumbnailCache_;
    FdoCacheNormal fdoNormal_;
    FdoCacheLarge fdoLarge_;
    bool useCacheDatabase_ = true;
    bool writeFdoCaches_ = false;
};
