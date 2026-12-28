#import <Foundation/Foundation.h>
#import <ImageCaptureCore/ImageCaptureCore.h>

#include <algorithm>
#include <cstring>

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QTimeZone>

#include "source/icdevicesource.h"

// All ImageCaptureCore calls and delegate callbacks are marshaled onto the main thread; the
// public DeviceSource methods remain synchronous for use from Qt thread-pool workers.

// Holds an async completion result safely across queues (ObjC properties are atomic).
@interface RpdAsyncFlag : NSObject
@property (atomic) BOOL done;
@property (strong, nullable) NSError *error;
@property (strong, nullable) NSData *data;
@end

@implementation RpdAsyncFlag
@end

@interface RpdBrowserDelegate : NSObject <ICDeviceBrowserDelegate>
@property (strong, nonatomic) NSMutableArray<ICDevice *> *devices;
@property (atomic) BOOL enumeratedLocal;
- (nullable ICCameraDevice *)cameraWithUUID:(NSString *)uuid;
@end

@implementation RpdBrowserDelegate
- (instancetype)init
{
    self = [super init];
    if (self)
        _devices = [NSMutableArray array];
    return self;
}

- (void)deviceBrowser:(ICDeviceBrowser *)browser
         didAddDevice:(ICDevice *)device
           moreComing:(BOOL)moreComing
{
    (void)browser;
    (void)moreComing;
    if (device && ![self.devices containsObject:device])
        [self.devices addObject:device];
}

- (void)deviceBrowser:(ICDeviceBrowser *)browser
      didRemoveDevice:(ICDevice *)device
            moreGoing:(BOOL)moreGoing
{
    (void)browser;
    (void)moreGoing;
    if (device)
        [self.devices removeObject:device];
}

- (void)deviceBrowserDidEnumerateLocalDevices:(ICDeviceBrowser *)browser
{
    (void)browser;
    self.enumeratedLocal = YES;
}

- (nullable ICCameraDevice *)cameraWithUUID:(NSString *)uuid
{
    for (ICDevice *device in self.devices) {
        if ([device isKindOfClass:[ICCameraDevice class]] && [device.UUIDString isEqualToString:uuid])
            return (ICCameraDevice *)device;
    }
    return nil;
}
@end

@interface RpdCameraDelegate : NSObject <ICCameraDeviceDelegate>
@property (atomic) BOOL contentReady;
@end

@implementation RpdCameraDelegate
- (void)device:(ICDevice *)device didOpenSessionWithError:(nullable NSError *)error
{
    (void)device;
    (void)error;
}

- (void)device:(ICDevice *)device didCloseSessionWithError:(nullable NSError *)error
{
    (void)device;
    (void)error;
}

- (void)didRemoveDevice:(ICDevice *)device
{
    (void)device;
}

- (void)deviceDidBecomeReady:(ICDevice *)device
{
    (void)device;
}

- (void)deviceDidBecomeReadyWithCompleteContentCatalog:(ICDevice *)device
{
    (void)device;
    self.contentReady = YES;
}

- (void)cameraDevice:(ICCameraDevice *)camera didAddItems:(NSArray<ICCameraItem *> *)items
{
    (void)camera;
    (void)items;
}

- (void)cameraDevice:(ICCameraDevice *)camera didRemoveItems:(NSArray<ICCameraItem *> *)items
{
    (void)camera;
    (void)items;
}

- (void)cameraDevice:(ICCameraDevice *)camera
    didReceiveThumbnail:(nullable CGImageRef)thumbnail
             forItem:(ICCameraItem *)item
               error:(nullable NSError *)error
{
    (void)camera;
    (void)item;
    (void)error;
    if (thumbnail)
        CGImageRelease(thumbnail);
}

- (void)cameraDevice:(ICCameraDevice *)camera
    didReceiveMetadata:(nullable NSDictionary *)metadata
               forItem:(ICCameraItem *)item
                 error:(nullable NSError *)error
{
    (void)camera;
    (void)metadata;
    (void)item;
    (void)error;
}

- (void)cameraDevice:(ICCameraDevice *)camera didRenameItems:(NSArray<ICCameraItem *> *)items
{
    (void)camera;
    (void)items;
}

- (void)cameraDeviceDidChangeCapability:(ICCameraDevice *)camera
{
    (void)camera;
}

- (void)cameraDeviceDidRemoveAccessRestriction:(ICDevice *)device
{
    (void)device;
}

- (void)cameraDeviceDidEnableAccessRestriction:(ICDevice *)device
{
    (void)device;
}

- (void)cameraDevice:(ICCameraDevice *)camera didReceivePTPEvent:(NSData *)eventData
{
    (void)camera;
    (void)eventData;
}
@end

static void runOnMainSync(dispatch_block_t block)
{
    if ([NSThread isMainThread]) {
        block();
    } else {
        dispatch_sync(dispatch_get_main_queue(), block);
    }
}

// Must be called on the main thread. Pumps the main run loop so main-queue callbacks fire
// while completion blocks on other queues can also set the condition atomically.
static void pumpMainRunLoopUntil(BOOL (^done)(void), NSTimeInterval timeoutSeconds)
{
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:timeoutSeconds];
    while (!done() && [[NSDate date] compare:deadline] == NSOrderedAscending) {
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode
                             beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
}

static ICDeviceTypeMask deviceTypeMask()
{
    return static_cast<ICDeviceTypeMask>(static_cast<NSUInteger>(ICDeviceTypeMaskCamera)
                                         | static_cast<NSUInteger>(ICDeviceLocationTypeMaskLocal));
}

static QString makeUri(NSString *uuid)
{
    const QByteArray encoded = QString::fromNSString(uuid).toUtf8().toPercentEncoding();
    return QStringLiteral("icdevice://") + QString::fromLatin1(encoded);
}

static QString decodeUuid(const QString &uri)
{
    return QString::fromUtf8(QByteArray::fromPercentEncoding(uri.mid(12).toUtf8()));
}

static QString nsToQString(NSString *value)
{
    return value ? QString::fromNSString(value) : QString{};
}

static bool isIgnoredFolder(const QString &name, const ScanOptions &options)
{
    return isIgnoredPath(QString(), name, options);
}

// Returns false when cancelled.
static bool collectItems(NSArray<ICCameraItem *> *items,
                  const QString &subfolder,
                  const ScanOptions &options,
                  NSMutableDictionary<NSString *, ICCameraFile *> *filesById,
                  QVector<RemoteFile> *out,
                  const std::atomic_bool *cancelled)
{
    for (ICCameraItem *item in items) {
        if (cancelled->load(std::memory_order_relaxed))
            return false;

        if ([item isKindOfClass:[ICCameraFolder class]]) {
            ICCameraFolder *folder = (ICCameraFolder *)item;
            const QString name = nsToQString(folder.name);
            if (name.isEmpty() || isIgnoredFolder(name, options))
                continue;
            const QString childSub =
                subfolder.isEmpty() ? name : subfolder + QLatin1Char('/') + name;
            if (!collectItems(folder.contents, childSub, options, filesById, out, cancelled))
                return false;
            continue;
        }

        if (![item isKindOfClass:[ICCameraFile class]])
            continue;

        ICCameraFile *file = (ICCameraFile *)item;
        const QString name = nsToQString(file.originalFilename.length ? file.originalFilename
                                                                      : file.name);
        if (name.isEmpty())
            continue;

        // Filter junk early (same rules as scan()).
        const QString ext = extractExtension(name);
        if (!fileKindForExtension(ext).has_value()
            && sidecarKindForExtension(ext) == SidecarKind::None) {
            if (options.includeUnhandledFiles) {
                RemoteFile entry;
                entry.id = name;
                entry.name = name;
                entry.subfolder = subfolder;
                entry.size = -1;
                out->push_back(std::move(entry));
            }
            continue;
        }

        NSString *key = [NSString stringWithFormat:@"%p", file];
        if (filesById[key] == nil)
            filesById[key] = file;

        RemoteFile entry;
        entry.id = nsToQString(key);
        entry.name = name;
        entry.subfolder = subfolder;
        entry.size = static_cast<qint64>(file.fileSize);

        NSDate *date = file.modificationDate ?: file.fileModificationDate ?: file.creationDate;
        if (date) {
            const qint64 ms = static_cast<qint64>([date timeIntervalSince1970] * 1000.0);
            entry.mtime = QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::utc());
        }
        out->push_back(std::move(entry));

        // Add any native sidecar files (e.g. AAE/XMP) that may not appear in folder contents.
        for (ICCameraItem *sidecar in file.sidecarFiles) {
            if (![sidecar isKindOfClass:[ICCameraFile class]])
                continue;
            ICCameraFile *sidecarFile = (ICCameraFile *)sidecar;
            const QString sidecarName =
                nsToQString(sidecarFile.originalFilename.length ? sidecarFile.originalFilename
                                                                : sidecarFile.name);
            if (sidecarName.isEmpty())
                continue;
            NSString *sidecarKey = [NSString stringWithFormat:@"%p", sidecarFile];
            if (filesById[sidecarKey] == nil)
                filesById[sidecarKey] = sidecarFile;
            RemoteFile sidecarEntry;
            sidecarEntry.id = nsToQString(sidecarKey);
            sidecarEntry.name = sidecarName;
            sidecarEntry.subfolder = subfolder;
            sidecarEntry.size = static_cast<qint64>(sidecarFile.fileSize);
            NSDate *sidecarDate = sidecarFile.modificationDate ?: sidecarFile.creationDate;
            if (sidecarDate) {
                const qint64 ms =
                    static_cast<qint64>([sidecarDate timeIntervalSince1970] * 1000.0);
                sidecarEntry.mtime = QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::utc());
            }
            out->push_back(std::move(sidecarEntry));
        }
    }
    return true;
}

static ICCameraFile *findCameraFileInItems(NSArray<ICCameraItem *> *items, NSString *name)
{
    for (ICCameraItem *item in items) {
        if ([item isKindOfClass:[ICCameraFile class]]) {
            ICCameraFile *file = (ICCameraFile *)item;
            NSString *candidate = file.originalFilename.length ? file.originalFilename : file.name;
            if (candidate && [candidate isEqualToString:name])
                return file;
        } else if ([item isKindOfClass:[ICCameraFolder class]]) {
            ICCameraFolder *folder = (ICCameraFolder *)item;
            ICCameraFile *found = findCameraFileInItems(folder.contents, name);
            if (found)
                return found;
        }
    }
    return nil;
}

struct IcDeviceSource::Impl {
    ICDeviceBrowser *browser = nil;
    RpdBrowserDelegate *browserDelegate = nil;
    RpdCameraDelegate *cameraDelegate = nil;
    ICCameraDevice *camera = nil;
    NSMutableDictionary<NSString *, ICCameraFile *> *filesById = nil;
    bool sessionOpen = false;

    Impl()
    {
        browserDelegate = [[RpdBrowserDelegate alloc] init];
        cameraDelegate = [[RpdCameraDelegate alloc] init];
        filesById = [NSMutableDictionary dictionary];
    }
};

IcDeviceSource::IcDeviceSource()
    : impl_(std::make_unique<Impl>())
{
}

IcDeviceSource::~IcDeviceSource()
{
    if (!impl_)
        return;

    ICDeviceBrowser *browser = impl_->browser;
    ICCameraDevice *camera = impl_->camera;
    const bool wasOpen = impl_->sessionOpen;
    impl_->browser = nil;
    impl_->camera = nil;
    impl_->sessionOpen = false;

    // When destroyed off the main thread, dispatch asynchronously so a main thread blocked
    // waiting on a worker cannot deadlock. The block retains the captured ObjC objects.
    void (^closeBlock)(void) = ^{
        if (camera) {
            camera.delegate = nil;
            if (wasOpen) {
                RpdAsyncFlag *flag = [[RpdAsyncFlag alloc] init];
                [camera requestCloseSessionWithOptions:nil
                                            completion:^(NSError *_Nullable error) {
                                                (void)error;
                                                flag.done = YES;
                                            }];
                pumpMainRunLoopUntil(^BOOL {
                    return flag.done;
                }, 5.0);
            }
        }
        if (browser) {
            [browser stop];
            browser.delegate = nil;
        }
    };

    if ([NSThread isMainThread]) {
        closeBlock();
    } else {
        dispatch_async(dispatch_get_main_queue(), closeBlock);
    }
}

QVector<DeviceInfo> IcDeviceSource::discover()
{
    QVector<DeviceInfo> found;
    QVector<DeviceInfo> *foundPtr = &found;
    runOnMainSync(^{
        ICDeviceBrowser *browser = [[ICDeviceBrowser alloc] init];
        RpdBrowserDelegate *delegate = [[RpdBrowserDelegate alloc] init];
        browser.delegate = delegate;
        browser.browsedDeviceTypeMask = deviceTypeMask();
        [browser start];
        pumpMainRunLoopUntil(^BOOL {
            return delegate.enumeratedLocal;
        }, 3.0);

        for (ICDevice *device in delegate.devices) {
            if (![device isKindOfClass:[ICCameraDevice class]])
                continue;
            NSString *uuid = device.UUIDString;
            if (!uuid.length)
                continue;
            DeviceInfo info;
            info.uri = makeUri(uuid);
            info.displayName = device.name.length ? nsToQString(device.name) : nsToQString(uuid);
            info.model = info.displayName;
            info.kind = DeviceKind::Camera;
            foundPtr->push_back(std::move(info));
        }

        [browser stop];
        browser.delegate = nil;
    });
    return found;
}

Result<std::unique_ptr<IcDeviceSource>> IcDeviceSource::createFromUri(const QString &uri)
{
    const QString prefix = QStringLiteral("icdevice://");
    if (!uri.startsWith(prefix))
        return Result<std::unique_ptr<IcDeviceSource>>::failure(
            QStringLiteral("Not an ImageCaptureCore URI: %1").arg(uri));

    const QString uuidString = decodeUuid(uri);
    if (uuidString.isEmpty())
        return Result<std::unique_ptr<IcDeviceSource>>::failure(
            QStringLiteral("Malformed ImageCaptureCore URI: %1").arg(uri));

    auto self = std::unique_ptr<IcDeviceSource>(new IcDeviceSource());
    IcDeviceSource *selfPtr = self.get();
    const QString qUuid = uuidString;
    Result<QString> openError = Result<QString>::success(QString{});
    Result<QString> *openErrorPtr = &openError;

    runOnMainSync(^{
        ICDeviceBrowser *browser = [[ICDeviceBrowser alloc] init];
        RpdBrowserDelegate *delegate = [[RpdBrowserDelegate alloc] init];
        browser.delegate = delegate;
        browser.browsedDeviceTypeMask = deviceTypeMask();
        [browser start];

        NSString *wantedUuid = qUuid.toNSString();
        pumpMainRunLoopUntil(^BOOL {
            return [delegate cameraWithUUID:wantedUuid] != nil || delegate.enumeratedLocal;
        }, 5.0);

        ICCameraDevice *camera = [delegate cameraWithUUID:wantedUuid];
        if (!camera) {
            [browser stop];
            browser.delegate = nil;
            *openErrorPtr = Result<QString>::failure(
                QStringLiteral("ImageCaptureCore device not found: %1").arg(qUuid));
            return;
        }

        selfPtr->impl_->browser = browser;
        selfPtr->impl_->browserDelegate = delegate;
        selfPtr->impl_->camera = camera;
        camera.delegate = selfPtr->impl_->cameraDelegate;

        RpdAsyncFlag *flag = [[RpdAsyncFlag alloc] init];
        [camera requestOpenSessionWithOptions:nil
                                   completion:^(NSError *_Nullable error) {
                                       flag.error = error;
                                       flag.done = YES;
                                   }];
        pumpMainRunLoopUntil(^BOOL {
            return flag.done;
        }, 30.0);

        if (!flag.done) {
            *openErrorPtr = Result<QString>::failure(
                QStringLiteral("Timed out opening session on %1").arg(qUuid));
            return;
        }
        if (flag.error) {
            *openErrorPtr = Result<QString>::failure(
                QStringLiteral("Failed to open session on %1: %2")
                    .arg(qUuid, QString::fromNSString(flag.error.localizedDescription)));
            return;
        }

        selfPtr->impl_->sessionOpen = true;
        selfPtr->info_.uri = makeUri(wantedUuid);
        selfPtr->info_.displayName = camera.name.length ? nsToQString(camera.name) : qUuid;
        selfPtr->info_.model = selfPtr->info_.displayName;
        selfPtr->info_.kind = DeviceKind::Camera;
    });

    if (!openError.ok())
        return Result<std::unique_ptr<IcDeviceSource>>::failure(openError.error);
    return Result<std::unique_ptr<IcDeviceSource>>::success(std::move(self));
}

Result<QVector<RemoteFile>> IcDeviceSource::listFiles(const ScanOptions &options,
                                                      const std::atomic_bool &cancelled) const
{
    if (!impl_->sessionOpen || !impl_->camera) {
        return Result<QVector<RemoteFile>>::failure(
            QStringLiteral("ImageCaptureCore device is not open"));
    }

    auto result = Result<QVector<RemoteFile>>::success(QVector<RemoteFile>{});
    Result<QVector<RemoteFile>> *resultPtr = &result;
    const IcDeviceSource *selfPtr = this;
    ScanOptions localOptions = options;
    const std::atomic_bool *cancelPtr = &cancelled;

    runOnMainSync(^{
        ICCameraDevice *camera = selfPtr->impl_->camera;

        // Wait for the content catalog to finish loading (or timeout and use what is available).
        pumpMainRunLoopUntil(^BOOL {
            return selfPtr->impl_->cameraDelegate.contentReady
                   || camera.contentCatalogPercentCompleted >= 100
                   || cancelPtr->load(std::memory_order_relaxed);
        }, 15.0);

        if (cancelPtr->load(std::memory_order_relaxed)) {
            *resultPtr = Result<QVector<RemoteFile>>::cancelled();
            return;
        }

        [selfPtr->impl_->filesById removeAllObjects];
        QVector<RemoteFile> out;

        bool completed = true;
        if (camera.contents.count > 0)
            completed = collectItems(camera.contents, QString(), localOptions,
                                     selfPtr->impl_->filesById, &out, cancelPtr);

        // Fallback for devices that only expose a flat media list.
        if (completed && out.isEmpty() && camera.mediaFiles.count > 0) {
            completed = collectItems(camera.mediaFiles, QString(), localOptions,
                                     selfPtr->impl_->filesById, &out, cancelPtr);
        }

        if (!completed) {
            *resultPtr = Result<QVector<RemoteFile>>::cancelled();
            return;
        }
        *resultPtr = Result<QVector<RemoteFile>>::success(std::move(out));
    });
    return result;
}

Result<qint64> IcDeviceSource::readChunk(const QString &fileId,
                                         qint64 offset,
                                         char *buffer,
                                         qint64 maxBytes) const
{
    if (offset < 0 || maxBytes <= 0)
        return Result<qint64>::failure(QStringLiteral("Invalid read offset/size"));

    auto result = Result<qint64>::success(0);
    Result<qint64> *resultPtr = &result;
    const IcDeviceSource *selfPtr = this;
    QString localId = fileId;
    char *outBuffer = buffer;
    const qint64 maxLen = maxBytes;

    runOnMainSync(^{
        ICCameraFile *file = selfPtr->impl_->filesById[localId.toNSString()];
        if (!file) {
            *resultPtr = Result<qint64>::failure(
                QStringLiteral("Unknown ImageCaptureCore file id: %1").arg(localId));
            return;
        }

        RpdAsyncFlag *flag = [[RpdAsyncFlag alloc] init];
        [file requestReadDataAtOffset:(off_t)offset
                               length:(off_t)maxLen
                           completion:^(NSData *_Nullable data, NSError *_Nullable error) {
                               flag.data = data;
                               flag.error = error;
                               flag.done = YES;
                           }];
        pumpMainRunLoopUntil(^BOOL {
            return flag.done;
        }, 30.0);

        if (!flag.done) {
            *resultPtr = Result<qint64>::failure(
                QStringLiteral("Timed out reading %1 from device").arg(localId));
            return;
        }
        if (flag.error) {
            *resultPtr = Result<qint64>::failure(
                QStringLiteral("Read failed for %1: %2")
                    .arg(localId, QString::fromNSString(flag.error.localizedDescription)));
            return;
        }

        NSData *data = flag.data;
        if (!data || data.length == 0) {
            *resultPtr = Result<qint64>::success(0);
            return;
        }
        const NSUInteger toCopy =
            std::min<NSUInteger>(data.length, static_cast<NSUInteger>(maxLen));
        std::memcpy(outBuffer, data.bytes, toCopy);
        *resultPtr = Result<qint64>::success(static_cast<qint64>(toCopy));
    });

    return result;
}

Result<QByteArray> IcDeviceSource::thumbnailData(const RemoteFile &file,
                                                 const std::atomic_bool &cancelled) const
{
    if (cancelled.load(std::memory_order_relaxed))
        return Result<QByteArray>::cancelled();
    if (!impl_->sessionOpen || !impl_->camera) {
        return Result<QByteArray>::failure(
            QStringLiteral("ImageCaptureCore device is not open"));
    }

    auto result = Result<QByteArray>::failure(QStringLiteral("No thumbnail available"));
    Result<QByteArray> *resultPtr = &result;
    const IcDeviceSource *selfPtr = this;
    const QString localId = file.id;
    const QString localName = file.name;

    runOnMainSync(^{
        ICCameraDevice *camera = selfPtr->impl_->camera;
        ICCameraFile *cameraFile = selfPtr->impl_->filesById[localId.toNSString()];
        if (!cameraFile) {
            NSString *wanted = localName.toNSString();
            if (camera.contents.count > 0)
                cameraFile = findCameraFileInItems(camera.contents, wanted);
            if (!cameraFile && camera.mediaFiles.count > 0)
                cameraFile = findCameraFileInItems(camera.mediaFiles, wanted);
            if (cameraFile)
                selfPtr->impl_->filesById[localId.toNSString()] = cameraFile;
        }
        if (!cameraFile) {
            *resultPtr = Result<QByteArray>::failure(
                QStringLiteral("Unknown ImageCaptureCore file: %1").arg(localName));
            return;
        }

        RpdAsyncFlag *flag = [[RpdAsyncFlag alloc] init];
        [cameraFile requestThumbnailDataWithOptions:nil
                                         completion:^(NSData *_Nullable data,
                                                      NSError *_Nullable error) {
                                             flag.data = data;
                                             flag.error = error;
                                             flag.done = YES;
                                         }];
        pumpMainRunLoopUntil(^BOOL {
            return flag.done;
        }, 15.0);

        if (!flag.done) {
            *resultPtr = Result<QByteArray>::failure(
                QStringLiteral("Timed out requesting thumbnail for %1").arg(localName));
            return;
        }
        if (flag.error) {
            *resultPtr = Result<QByteArray>::failure(
                QStringLiteral("Thumbnail request failed for %1: %2")
                    .arg(localName, QString::fromNSString(flag.error.localizedDescription)));
            return;
        }
        NSData *data = flag.data;
        if (!data || data.length == 0) {
            *resultPtr = Result<QByteArray>::failure(
                QStringLiteral("Empty thumbnail for %1").arg(localName));
            return;
        }
        QByteArray bytes(static_cast<const char *>(data.bytes),
                         static_cast<qsizetype>(data.length));
        *resultPtr = Result<QByteArray>::success(std::move(bytes));
    });
    return result;
}

Status IcDeviceSource::removeFile(const RemoteFile &file)
{
    if (!impl_->sessionOpen || !impl_->camera)
        return Status::failure(QStringLiteral("ImageCaptureCore device is not open"));

    Status status = Status::failure(QStringLiteral("Unknown ImageCaptureCore file: %1").arg(file.name));
    Status *statusPtr = &status;
    const IcDeviceSource *selfPtr = this;
    const QString localId = file.id;
    const QString localName = file.name;

    runOnMainSync(^{
        ICCameraDevice *camera = selfPtr->impl_->camera;
        ICCameraFile *cameraFile = selfPtr->impl_->filesById[localId.toNSString()];
        if (!cameraFile) {
            NSString *wanted = localName.toNSString();
            if (camera.contents.count > 0)
                cameraFile = findCameraFileInItems(camera.contents, wanted);
            if (!cameraFile && camera.mediaFiles.count > 0)
                cameraFile = findCameraFileInItems(camera.mediaFiles, wanted);
        }
        if (!cameraFile) {
            *statusPtr = Status::failure(
                QStringLiteral("Unknown ImageCaptureCore file: %1").arg(localName));
            return;
        }

        RpdAsyncFlag *flag = [[RpdAsyncFlag alloc] init];
        [camera requestDeleteFiles:@[ cameraFile ]
                      deleteFailed:^(NSDictionary<ICDeleteError, ICCameraItem *> *_Nonnull failed) {
                          (void)failed;
                      }
                        completion:^(NSDictionary<ICDeleteResult, NSArray<ICCameraItem *> *> *_Nonnull result,
                                     NSError *_Nullable error) {
                            (void)result;
                            flag.error = error;
                            flag.done = YES;
                        }];
        pumpMainRunLoopUntil(^BOOL {
            return flag.done;
        }, 15.0);
        if (!flag.done) {
            *statusPtr = Status::failure(
                QStringLiteral("Timed out deleting %1 from camera").arg(localName));
        } else if (flag.error) {
            *statusPtr = Status::failure(
                QStringLiteral("Delete failed for %1: %2")
                    .arg(localName, QString::fromNSString(flag.error.localizedDescription)));
        } else {
            *statusPtr = Status::success();
        }
    });
    return status;
}
