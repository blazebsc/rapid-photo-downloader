#include "core/devicefactory.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTextStream>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUrl>

#include "core/iosutils.h"
#include "core/wslutils.h"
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
#if defined(Q_OS_LINUX)
    const bool onWsl = Wsl::isWsl2();
    const QString wslRoot = Wsl::mountRoot();
#endif

#ifndef Q_OS_WIN
#ifndef Q_OS_MACOS
    QStringList validMountRoots = {QStringLiteral("/media/"), QStringLiteral("/run/media/")};
    if (onWsl)
        validMountRoots.append(wslRoot + QLatin1Char('/'));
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
        if (onWsl && root.startsWith(wslRoot + QLatin1Char('/'))
            && !Wsl::isFilteredPath(root)) {
            mediaMount = true;
        }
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
        DeviceInfo info = FilesystemSource::makeDeviceInfo(root);
#if defined(Q_OS_LINUX)
        if (onWsl && root.startsWith(wslRoot + QLatin1Char('/'))) {
            const QString letter = QFileInfo(root).fileName().toUpper();
            for (const WslDrive &drive : Wsl::windowsDrives()) {
                if (drive.driveLetter == letter) {
                    info.displayName = QStringLiteral("%1 (%2:)").arg(drive.label, letter);
                    info.model = drive.label;
                    break;
                }
            }
        }
#endif
        appendUnique(devices, seen, {info});
#endif
    }

#if defined(Q_OS_LINUX)
    if (onWsl) {
        for (const WslDrive &drive : Wsl::windowsDrives()) {
            if (drive.mountPoint.isEmpty() || !QDir(drive.mountPoint).exists())
                continue;
            DeviceInfo info = FilesystemSource::makeDeviceInfo(drive.mountPoint);
            info.displayName = QStringLiteral("%1 (%2:)").arg(drive.label, drive.driveLetter);
            info.model = drive.label;
            appendUnique(devices, seen, {info});
        }
    }
#endif

#if defined(Q_OS_LINUX)
    {
        QVector<DeviceInfo> iosDevices;
        for (const IosDeviceInfo &ios : discoverIosDevices()) {
            DeviceInfo info;
            info.uri = QStringLiteral("ios://")
                       + QString::fromLatin1(ios.udid.toUtf8().toPercentEncoding());
            info.displayName = ios.name.isEmpty() ? ios.udid : ios.name;
            info.model = info.displayName;
            info.kind = DeviceKind::Phone;
            iosDevices.push_back(info);
        }
        appendUnique(devices, seen, iosDevices);
    }
#endif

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

    if (uriOrPath.startsWith(QLatin1String("ios://"))) {
#if defined(Q_OS_LINUX)
        const QString udid =
            QString::fromUtf8(QByteArray::fromPercentEncoding(uriOrPath.mid(6).toUtf8()));
        if (udid.isEmpty())
            return Result<std::unique_ptr<DeviceSource>>::failure(
                QStringLiteral("Malformed iOS device URI: %1").arg(uriOrPath));
        QString displayName;
        auto mounted = iosMountDevice(udid, &displayName);
        if (!mounted.ok())
            return Result<std::unique_ptr<DeviceSource>>::failure(mounted.error);
        DeviceInfo info;
        info.uri = uriOrPath;
        info.displayName = displayName.isEmpty() ? udid : displayName;
        info.model = info.displayName;
        info.kind = DeviceKind::Phone;
        const QStorageInfo storage(*mounted.value);
        if (storage.isValid() && storage.isReady()) {
            info.capacityBytes = storage.bytesTotal();
            info.freeBytes = storage.bytesAvailable();
        }
        return upcast(FilesystemSource::create(*mounted.value, info));
#else
        return Result<std::unique_ptr<DeviceSource>>::failure(
            QStringLiteral("iOS ifuse devices are only supported on Linux"));
#endif
    }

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
