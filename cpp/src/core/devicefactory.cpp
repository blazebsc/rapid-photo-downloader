#include "core/devicefactory.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QTextStream>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUrl>

#include "source/filesystemsource.h"

#ifdef RPD_HAS_GPHOTO2
#include "source/gphotosource.h"
#endif

#ifdef Q_OS_WIN
#include "source/wpdsource.h"
#endif

#ifdef Q_OS_MACOS
#include "source/icdevicesource.h"
#endif

namespace {
template <typename T>
Result<std::unique_ptr<DeviceSource>> upcast(Result<std::unique_ptr<T>> r)
{
    if (!r.ok())
        return {std::nullopt, r.error, r.isCancelled};
    return Result<std::unique_ptr<DeviceSource>>::success(std::move(*r.value));
}

void appendUnique(QVector<DeviceInfo> &out, QSet<QString> &seen, const QVector<DeviceInfo> &more)
{
    for (const DeviceInfo &info : more) {
        if (!seen.contains(info.uri)) {
            seen.insert(info.uri);
            out.push_back(info);
        }
    }
}
} // namespace

QVector<DeviceInfo> discoverDevices(bool onlyExternalMounts)
{
    QVector<DeviceInfo> devices;
    QSet<QString> seen;

#ifndef Q_OS_WIN
#ifndef Q_OS_MACOS
    QStringList validMountRoots = {QStringLiteral("/media/"), QStringLiteral("/run/media/")};
    if (!onlyExternalMounts) {
        validMountRoots.append(QDir::homePath() + QLatin1Char('/'));
        QFile fstab(QStringLiteral("/etc/fstab"));
        if (fstab.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream in(&fstab);
            while (!in.atEnd()) {
                const QString line = in.readLine().trimmed();
                if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                    continue;
                const QStringList parts = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                                     Qt::SkipEmptyParts);
                if (parts.size() >= 2) {
                    const QString point = parts.at(1);
                    if (!point.isEmpty() && point != QLatin1String("/")
                        && point != QLatin1String("/home") && point != QLatin1String("none")
                        && !point.startsWith(QLatin1String("#"))) {
                        validMountRoots.append(point);
                    }
                }
            }
        }
    }
#endif
#endif

    for (const QStorageInfo &vol : QStorageInfo::mountedVolumes()) {
        if (!vol.isValid() || !vol.isReady() || vol.bytesTotal() <= 0)
            continue;
#ifdef Q_OS_WIN
        // Windows mountedVolumes() reports real drive letters.
        appendUnique(devices, seen, {FilesystemSource::makeDeviceInfo(vol.rootPath())});
#else
        // Unix: media mount locations used by udisks and macOS (custom folders can always
        // be opened directly via openDevice). Skips tmpfs, OS subvolumes, and bind mounts.
        const QString root = vol.rootPath();
#ifdef Q_OS_MACOS
        const bool mediaMount = root.startsWith(QLatin1String("/Volumes/"));
#else
        bool mediaMount = root.startsWith(QLatin1String("/media/"))
                          || root.startsWith(QLatin1String("/run/media/"));
        if (!onlyExternalMounts) {
            mediaMount = false;
            for (const QString &validRoot : validMountRoots) {
                const QString withSlash = validRoot.endsWith(QLatin1Char('/'))
                                              ? validRoot
                                              : validRoot + QLatin1Char('/');
                if (root.startsWith(withSlash) || root == validRoot) {
                    mediaMount = true;
                    break;
                }
            }
        }
#endif
        if (!mediaMount)
            continue;
        appendUnique(devices, seen, {FilesystemSource::makeDeviceInfo(root)});
#endif
    }

#ifdef RPD_HAS_GPHOTO2
    appendUnique(devices, seen, GPhotoSource::discover());
#endif

#ifdef Q_OS_WIN
    appendUnique(devices, seen, WpdSource::discover());
#endif

#ifdef Q_OS_MACOS
    appendUnique(devices, seen, IcDeviceSource::discover());
#endif

    return devices;
}

Result<std::unique_ptr<DeviceSource>> openDevice(const QString &uriOrPath)
{
    if (uriOrPath.startsWith(QLatin1String("file:")))
        return upcast(FilesystemSource::create(QUrl(uriOrPath).toLocalFile()));

#ifdef RPD_HAS_GPHOTO2
    if (uriOrPath.startsWith(QLatin1String("gphoto2://")))
        return upcast(GPhotoSource::createFromUri(uriOrPath));
#else
    if (uriOrPath.startsWith(QLatin1String("gphoto2://")))
        return Result<std::unique_ptr<DeviceSource>>::failure(
            QStringLiteral("This build does not include libgphoto2 support"));
#endif

    if (uriOrPath.startsWith(QLatin1String("wpd://"))) {
#ifdef Q_OS_WIN
        return upcast(WpdSource::createFromUri(uriOrPath));
#else
        return Result<std::unique_ptr<DeviceSource>>::failure(
            QStringLiteral("WPD devices are only supported on Windows"));
#endif
    }

    if (uriOrPath.startsWith(QLatin1String("icdevice://"))) {
#ifdef Q_OS_MACOS
        return upcast(IcDeviceSource::createFromUri(uriOrPath));
#else
        return Result<std::unique_ptr<DeviceSource>>::failure(
            QStringLiteral("ImageCaptureCore devices are only supported on macOS"));
#endif
    }

    if (QDir(uriOrPath).exists())
        return upcast(FilesystemSource::create(uriOrPath));

    return Result<std::unique_ptr<DeviceSource>>::failure(
        QStringLiteral("Unrecognized or non-existent device URI / path: %1").arg(uriOrPath));
}
