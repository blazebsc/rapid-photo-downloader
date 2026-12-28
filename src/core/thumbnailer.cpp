#include "core/thumbnailer.h"

#include <cstring>
#include <memory>

#include <QDir>
#include <QEventLoop>
#include <QPainter>
#include <QFileInfo>
#include <QImageReader>
#include <QMediaPlayer>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>

#include "core/exiftoolprocess.h"
#include "core/metadata.h"

#ifdef RPD_HAS_EXIV2
#include <exiv2/exiv2.hpp>
#endif

#ifdef RPD_HAS_LIBHEIF
#include <libheif/heif.h>
#endif

#ifdef RPD_HAS_LIBRAW
#include <libraw/libraw.h>
#endif

namespace {
const QSet<QString> &rawExtensions()
{
    static const QSet<QString> exts = {
        QStringLiteral("3fr"), QStringLiteral("arw"), QStringLiteral("cr2"),
        QStringLiteral("cr3"), QStringLiteral("crw"), QStringLiteral("dcr"),
        QStringLiteral("dng"), QStringLiteral("fff"), QStringLiteral("iiq"),
        QStringLiteral("mef"), QStringLiteral("mos"), QStringLiteral("mrw"),
        QStringLiteral("nef"), QStringLiteral("nrw"), QStringLiteral("orf"),
        QStringLiteral("ori"), QStringLiteral("pef"), QStringLiteral("raf"),
        QStringLiteral("raw"), QStringLiteral("rw2"), QStringLiteral("sr2"),
        QStringLiteral("srw"), QStringLiteral("x3f"),
    };
    return exts;
}

const QSet<QString> &heifExtensions()
{
    static const QSet<QString> exts = {
        QStringLiteral("heif"), QStringLiteral("heic"), QStringLiteral("hif"),
    };
    return exts;
}

QImage scaleToFit(const QImage &image, const QSize &bounds)
{
    if (image.isNull())
        return {};
    if (image.width() <= bounds.width() && image.height() <= bounds.height())
        return image;
    return image.scaled(bounds, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}
} // namespace

QImage Thumbnailer::crop160x120(const QImage &thumbnail, int verticalSpace)
{
    if (thumbnail.width() == 160 && thumbnail.height() == 120)
        return thumbnail.copy(0, verticalSpace, 160, 120 - verticalSpace * 2);
    if (thumbnail.width() == 120 && thumbnail.height() == 160)
        return thumbnail.copy(verticalSpace, 0, 120 - verticalSpace * 2, 160);
    return thumbnail;
}

QImage Thumbnailer::addFilmstrip(QImage thumbnail)
{
    // Filmstrip overlay ported from raphodo/ui/filmstrip.py.
    static const char *const xpm[] = {
        "12 10 27 1",
        "   c #000000", ".  c #232323", "+  c #7A7A7A", "@  c #838383", "#  c #8C8C8C",
        "$  c #909090", "%  c #8E8E8E", "&  c #525252", "*  c #6E6E6E", "=  c #939393",
        "-  c #A3A3A3", ";  c #ABABAB", ">  c #A8A8A8", ",  c #9B9B9B", "'  c #727272",
        ")  c #A4A4A4", "!  c #BBBBBB", "~  c #C4C4C4", "{  c #C1C1C1", "]  c #AFAFAF",
        "^  c #3E3E3E", "/  c #A6A6A6", "(  c #BEBEBE", "_  c #C8C8C8", ":  c #070707",
        "<  c #090909", "[  c #0A0A0A", "            ", "            ", "            ",
        "    .+@#$%& ", "    *@=-;>, ", "    '%)!~{] ", "    ^$/(_~% ", "     :<[[[  ",
        "            ", "            ", nullptr,
    };
    static const QImage filmstrip(xpm);
    static const QImage filmstripRight = filmstrip.mirrored(true, false);
    if (thumbnail.isNull() || filmstrip.isNull())
        return thumbnail;
    const int fw = filmstrip.width();
    const int fh = filmstrip.height();
    const int rightCol = thumbnail.width() - fw;
    QPainter painter(&thumbnail);
    for (int i = 0; i < thumbnail.height() / fh; ++i) {
        painter.drawImage(0, i * fh, filmstrip);
        painter.drawImage(rightCol, i * fh, filmstripRight);
    }
    const int remaining = thumbnail.height() % fh;
    if (remaining) {
        painter.drawImage(0, thumbnail.height() - remaining,
                          filmstrip.copy(0, 0, fw, remaining));
        painter.drawImage(rightCol, thumbnail.height() - remaining,
                          filmstripRight.copy(0, 0, fw, remaining));
    }
    painter.end();
    return thumbnail;
}

QImage Thumbnailer::rotateForOrientation(const QImage &thumbnail, int orientation)
{
    if (thumbnail.isNull())
        return thumbnail;
    switch (orientation) {
    case 6:
        return thumbnail.transformed(QTransform().rotate(90));
    case 8:
        return thumbnail.transformed(QTransform().rotate(270));
    case 3:
        return thumbnail.transformed(QTransform().rotate(180));
    default:
        return thumbnail;
    }
}

QImage Thumbnailer::loadHeif(const QString &fullFileName)
{
#ifdef RPD_HAS_LIBHEIF
    heif_context *ctx = heif_context_alloc();
    if (!ctx)
        return {};
    QImage result;
    heif_image_handle *handle = nullptr;
    heif_image *image = nullptr;
    do {
        heif_error err = heif_context_read_from_file(ctx, fullFileName.toUtf8().constData(),
                                                     nullptr);
        if (err.code != heif_error_Ok)
            break;
        err = heif_context_get_primary_image_handle(ctx, &handle);
        if (err.code != heif_error_Ok || !handle)
            break;
        err = heif_decode_image(handle, &image, heif_colorspace_RGB,
                                heif_chroma_interleaved_RGBA, nullptr);
        if (err.code != heif_error_Ok || !image)
            break;

        const int width = heif_image_get_width(image, heif_channel_interleaved);
        const int height = heif_image_get_height(image, heif_channel_interleaved);
        int stride = 0;
        const uint8_t *data =
            heif_image_get_plane_readonly(image, heif_channel_interleaved, &stride);
        if (!data || width <= 0 || height <= 0)
            break;

        QImage rgba(width, height, QImage::Format_RGBA8888);
        for (int y = 0; y < height; ++y) {
            std::memcpy(rgba.scanLine(y), data + static_cast<qintptr>(y) * stride,
                        static_cast<size_t>(width) * 4);
        }
        result = rgba;
    } while (false);

    if (image)
        heif_image_release(image);
    if (handle)
        heif_image_handle_release(handle);
    heif_context_free(ctx);
    return result;
#else
    Q_UNUSED(fullFileName);
    return {};
#endif
}

QImage Thumbnailer::loadWithLibRaw(const QString &fullFileName)
{
#ifdef RPD_HAS_LIBRAW
    LibRaw raw;
    if (raw.open_file(fullFileName.toLocal8Bit().constData()) != 0)
        return {};
    if (raw.unpack_thumb() != 0)
        return {};
    int error = 0;
    libraw_processed_image_t *thumb = raw.dcraw_make_mem_thumb(&error);
    if (!thumb)
        return {};
    QImage result;
    if (thumb->type == LIBRAW_IMAGE_JPEG) {
        result = QImage::fromData(thumb->data, static_cast<int>(thumb->data_size));
    } else if (thumb->type == LIBRAW_IMAGE_BITMAP && thumb->bits == 8
               && thumb->colors >= 3) {
        result = QImage(QSize(thumb->width, thumb->height), QImage::Format_RGB888);
        if (!result.isNull()) {
            const int rowBytes = thumb->width * thumb->colors;
            for (int y = 0; y < thumb->height; ++y) {
                std::memcpy(result.scanLine(y), thumb->data + y * rowBytes,
                            static_cast<size_t>(rowBytes));
            }
        }
    }
    LibRaw::dcraw_clear_mem(thumb);
    return result;
#else
    Q_UNUSED(fullFileName);
    return {};
#endif
}

QImage Thumbnailer::loadExiv2Preview(const QString &fullFileName, ExifToolProcess *et)
{
    Q_UNUSED(et);
#ifdef RPD_HAS_EXIV2
    try {
        auto image = Exiv2::ImageFactory::open(fullFileName.toStdString());
        if (!image.get())
            return {};
        image->readMetadata();
        Exiv2::PreviewManager manager(*image);
        const Exiv2::PreviewPropertiesList props = manager.getPreviewProperties();
        // Sorted smallest to largest; try the largest first so the 256px FDO thumbnail is sharp.
        for (auto it = props.rbegin(); it != props.rend(); ++it) {
            const Exiv2::PreviewImage preview = manager.getPreviewImage(*it);
            if (preview.size() == 0 || !preview.pData())
                continue;
            QImage img = QImage::fromData(preview.pData(),
                                          static_cast<int>(preview.size()));
            if (!img.isNull())
                return img;
        }
    } catch (const Exiv2::Error &) {
    } catch (const std::exception &) {
    }
#endif
    return {};
}

QImage Thumbnailer::loadExifToolPreview(const QString &fullFileName, ExifToolProcess *et)
{
    if (!et || !et->isRunning())
        return {};
    static const QStringList tags = {
        QStringLiteral("JpgFromRaw"), QStringLiteral("PreviewImage"),
        QStringLiteral("OtherImage"), QStringLiteral("ThumbnailImage"),
    };
    for (const QString &tag : tags) {
        const QByteArray bytes = et->getBinary(tag, fullFileName);
        if (bytes.isEmpty())
            continue;
        const QImage img = QImage::fromData(bytes);
        if (!img.isNull())
            return img;
    }
    return {};
}

QImage Thumbnailer::loadDirectImage(const QString &fullFileName)
{
    const QString ext = extractExtension(fullFileName);
    if (heifExtensions().contains(ext)) {
        QImage img = loadHeif(fullFileName);
        if (!img.isNull())
            return img;
    }
    QImageReader reader(fullFileName);
    reader.setAutoTransform(false);
    QImage img = reader.read();
    if (!img.isNull())
        return img;
    if (rawExtensions().contains(ext))
        return loadWithLibRaw(fullFileName);
    return {};
}

QImage Thumbnailer::loadPhotoImage(const QString &fullFileName, const ThumbnailOptions &options,
                                   ExifToolProcess *et)
{
    const QString ext = extractExtension(fullFileName);
    QImage image;

    if (heifExtensions().contains(ext)) {
        image = loadHeif(fullFileName);
        if (image.isNull())
            image = loadDirectImage(fullFileName);
        if (image.isNull())
            image = loadExifToolPreview(fullFileName, et);
        return image;
    }

    if (rawExtensions().contains(ext)) {
        if (!options.forceExifTool)
            image = loadExiv2Preview(fullFileName, et);
        if (image.isNull())
            image = loadWithLibRaw(fullFileName);
        if (image.isNull())
            image = loadExifToolPreview(fullFileName, et);
        if (image.isNull())
            image = loadDirectImage(fullFileName);
        return image;
    }

    // JPEG / TIFF / PNG etc.: try embedded previews first (fast), then the full image.
    if (!options.forceExifTool)
        image = loadExiv2Preview(fullFileName, et);
    if (image.isNull())
        image = loadDirectImage(fullFileName);
    if (image.isNull())
        image = loadExifToolPreview(fullFileName, et);
    return image;
}

QImage Thumbnailer::grabVideoFrame(const QString &fullFileName, double offsetSeconds,
                                   int timeoutMs)
{
    QImage result;
    QMediaPlayer player;
    QVideoSink sink;
    player.setVideoOutput(&sink);

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.setInterval(timeoutMs);
    bool seekIssued = false;
    bool played = false;

    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&player, &QMediaPlayer::mediaStatusChanged, &loop,
                     [&](QMediaPlayer::MediaStatus status) {
                         if (status == QMediaPlayer::LoadedMedia
                             || status == QMediaPlayer::BufferedMedia) {
                             if (!seekIssued) {
                                 seekIssued = true;
                                 const qint64 duration = player.duration();
                                 qint64 target = static_cast<qint64>(offsetSeconds * 1000.0);
                                 if (duration > 0 && target > duration - 250)
                                     target = qMax<qint64>(0, duration / 5);
                                 player.setPosition(target);
                                 player.play();
                                 played = true;
                             }
                         } else if (status == QMediaPlayer::InvalidMedia) {
                             loop.quit();
                         }
                     });
    QObject::connect(&sink, &QVideoSink::videoFrameChanged, &loop,
                     [&](const QVideoFrame &frame) {
                         if (!frame.isValid() || !played)
                             return;
                         const QImage image = frame.toImage();
                         if (!image.isNull()) {
                             result = image;
                             loop.quit();
                         }
                     });

    player.setSource(QUrl::fromLocalFile(fullFileName));
    timeout.start();
    if (player.mediaStatus() == QMediaPlayer::LoadedMedia && !seekIssued) {
        seekIssued = true;
        player.setPosition(static_cast<qint64>(offsetSeconds * 1000.0));
        player.play();
        played = true;
    }
    loop.exec();
    player.stop();
    return result;
}

Thumbnailer::Thumbnailer(bool useCacheDatabase, bool writeFdoCaches,
                         const QString &thumbnailCacheDir, const QString &fdoBaseDir)
    : thumbnailCache_(useCacheDatabase, thumbnailCacheDir)
    , fdoNormal_(fdoBaseDir.isEmpty()
                     ? QDir(FdoCache::defaultFdoCacheBaseDirectory()).filePath(QStringLiteral("normal"))
                     : QDir(fdoBaseDir).filePath(QStringLiteral("normal")))
    , fdoLarge_(fdoBaseDir.isEmpty()
                    ? QDir(FdoCache::defaultFdoCacheBaseDirectory()).filePath(QStringLiteral("large"))
                    : QDir(fdoBaseDir).filePath(QStringLiteral("large")))
    , useCacheDatabase_(useCacheDatabase)
    , writeFdoCaches_(writeFdoCaches)
{
}

ThumbnailResult Thumbnailer::generate(const QString &fullFileName, FileKind kind, qint64 size,
                                      const QDateTime &modificationTime,
                                      const ThumbnailOptions &options)
{
    ThumbnailResult result;
    const double mtime = modificationTime.isValid()
                             ? modificationTime.toMSecsSinceEpoch() / 1000.0
                             : 0.0;

    if (options.useThumbnailCache && useCacheDatabase_ && thumbnailCache_.valid()) {
        const GetThumbnailPath cached = thumbnailCache_.getThumbnailPath(
            fullFileName, mtime, size, options.cameraModel);
        if (cached.diskStatus == ThumbnailCacheDiskStatus::Found) {
            const QImage img(cached.path);
            if (!img.isNull()) {
                result.success = true;
                result.fromCache = true;
                result.diskStatus = ThumbnailCacheDiskStatus::Found;
                result.cachePath = cached.path;
                result.thumbnail = img;
                if (options.generateFdo256) {
                    const QString md5Name = QFileInfo(cached.path).fileName();
                    // Reconstruct the 256 thumbnail when needed by scaling the cached thumb.
                    if (qMax(img.width(), img.height()) >= 128)
                        result.thumbnail256 = img.scaled(QSize(256, 256), Qt::KeepAspectRatio,
                                                         Qt::SmoothTransformation);
                }
                result.orientationUnknown = cached.orientationUnknown;
                return result;
            }
        } else if (cached.diskStatus == ThumbnailCacheDiskStatus::Failure) {
            result.diskStatus = ThumbnailCacheDiskStatus::Failure;
            result.error = QStringLiteral("Thumbnail generation previously failed");
            return result;
        }
    }

    std::unique_ptr<ExifToolProcess> localEt;
    ExifToolProcess *et = options.exifTool;
    if (!et) {
        localEt = std::make_unique<ExifToolProcess>();
        if (localEt->start())
            et = localEt.get();
        else
            localEt.reset();
    } else if (!et->isRunning()) {
        et->start();
        if (!et->isRunning())
            et = nullptr;
    }

    ExtractedMetadata metadata;
    QImage preview;
    int orientation = 0;
    double metadataTime = 0.0;
    bool video = kind == FileKind::Video;

    if (video) {
        metadata = extractMetadata(fullFileName, kind, et);
        if (metadata.fields.dateTime)
            metadataTime = metadata.fields.dateTime->toSecsSinceEpoch();
        preview = grabVideoFrame(fullFileName, options.videoOffsetSeconds);
        if (!preview.isNull()) {
            orientation = metadata.rotation;
            if (orientation != 90 && orientation != 180 && orientation != 270)
                orientation = 0;
            // Video frames are decoded at display orientation by most backends; apply
            // rotation only when the rotation metadata is non-zero.
        }
    } else {
        metadata = extractMetadata(fullFileName, kind, et);
        if (metadata.fields.dateTime)
            metadataTime = metadata.fields.dateTime->toSecsSinceEpoch();
        orientation = metadata.orientation;
        preview = loadPhotoImage(fullFileName, options, et);
        if (!preview.isNull() && preview.width() < preview.height()
            && (orientation == 6 || orientation == 8)) {
            // Thumbnail has already been rotated by the camera/embedded preview.
            orientation = 1;
        }
    }

    if (preview.isNull()) {
        result.diskStatus = ThumbnailCacheDiskStatus::Failure;
        result.error = QStringLiteral("Unable to generate thumbnail for %1").arg(fullFileName);
        if (options.useThumbnailCache && useCacheDatabase_ && thumbnailCache_.valid()) {
            thumbnailCache_.saveThumbnail(fullFileName, size, mtime, metadataTime, true,
                                          false, nullptr, options.cameraModel);
        }
        return result;
    }

    const bool largeEnough256 =
        options.generateFdo256 && qMax(preview.width(), preview.height()) > 256;
    QImage thumb256;
    if (largeEnough256) {
        thumb256 = preview.scaled(QSize(256, 256), Qt::KeepAspectRatio,
                                  Qt::SmoothTransformation);
    }
    QImage thumb = scaleToFit(preview, options.thumbnailSize);
    if (!video && (extractExtension(fullFileName) != QLatin1String("jpg")
                   && extractExtension(fullFileName) != QLatin1String("jpeg"))) {
        // Embedded camera previews often have small black bars top and bottom.
        if (thumb.width() == 160 && thumb.height() == 120)
            thumb = crop160x120(thumb);
    }

    if (orientation != 0 && orientation != 1) {
        thumb = rotateForOrientation(thumb, orientation);
        if (!thumb256.isNull())
            thumb256 = rotateForOrientation(thumb256, orientation);
    }
    if (video) {
        thumb = addFilmstrip(thumb);
        if (!thumb256.isNull())
            thumb256 = addFilmstrip(thumb256);
    }

    result.success = true;
    result.orientation = orientation;
    result.orientationUnknown = !video && metadata.orientation == 0;
    result.thumbnail = options.sendThumbnail ? thumb : QImage();
    result.thumbnail256 = thumb256;
    result.diskStatus = ThumbnailCacheDiskStatus::Found;

    if (options.useThumbnailCache && useCacheDatabase_ && thumbnailCache_.valid()) {
        result.cachePath = thumbnailCache_.saveThumbnail(
            fullFileName, size, mtime, metadataTime, false, result.orientationUnknown,
            &thumb, options.cameraModel);
    }

    if (options.writeFdoThumbnails && writeFdoCaches_) {
        const QString fdoSource = fullFileName;
        if (!thumb256.isNull()) {
            const QString largeName = fdoLarge_.saveThumbnail(
                fdoSource, size, mtime, false, thumb256, QString(), false);
            if (!largeName.isEmpty())
                result.fdo256Path = QDir(fdoLarge_.cacheDir()).filePath(largeName);
        }
        const QImage thumb128 = (!thumb256.isNull() ? thumb256 : thumb)
                                    .scaled(QSize(128, 128), Qt::KeepAspectRatio,
                                            Qt::SmoothTransformation);
        const QString normalName = fdoNormal_.saveThumbnail(fdoSource, size, mtime, false,
                                                            thumb128, QString(), false);
        if (!normalName.isEmpty())
            result.fdo128Path = QDir(fdoNormal_.cacheDir()).filePath(normalName);
    }

    return result;
}
