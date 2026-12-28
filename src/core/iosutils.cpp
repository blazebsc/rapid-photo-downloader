#include "core/iosutils.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>

namespace {
QString findTool(const QString &name)
{
    const QString found = QStandardPaths::findExecutable(name);
    if (!found.isEmpty())
        return found;
    for (const QString &dir : {QStringLiteral("/usr/bin"), QStringLiteral("/usr/sbin"),
                               QStringLiteral("/bin"), QStringLiteral("/sbin")}) {
        const QString candidate = QDir(dir).filePath(name);
        if (QFileInfo(candidate).isExecutable())
            return candidate;
    }
    return {};
}

QString findFusermount()
{
    QString tool = findTool(QStringLiteral("fusermount3"));
    if (tool.isEmpty())
        tool = findTool(QStringLiteral("fusermount"));
    return tool;
}

struct ToolResult {
    bool ok = false;
    QByteArray out;
    QByteArray err;
    int exitCode = -1;
};

ToolResult runTool(const QString &program, const QStringList &args, int timeoutMs = 15000)
{
    ToolResult result;
    QProcess process;
    process.start(program, args);
    if (!process.waitForStarted(3000))
        return result;
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        return result;
    }
    result.out = process.readAllStandardOutput();
    result.err = process.readAllStandardError();
    result.exitCode = process.exitCode();
    result.ok = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    return result;
}

QString combinedOutput(const ToolResult &r)
{
    const QString err = QString::fromLocal8Bit(r.err).trimmed();
    const QString out = QString::fromLocal8Bit(r.out).trimmed();
    if (!err.isEmpty() && !out.isEmpty())
        return err + QLatin1Char('\n') + out;
    return err.isEmpty() ? out : err;
}

bool isMountPoint(const QString &path)
{
#if defined(Q_OS_LINUX)
    const QString clean = QDir::cleanPath(path);
    QFile mounts(QStringLiteral("/proc/mounts"));
    if (!mounts.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    while (!mounts.atEnd()) {
        const QString line = QString::fromLocal8Bit(mounts.readLine());
        const QStringList fields = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (fields.size() >= 2) {
            QString point = fields.at(1);
            point.replace(QStringLiteral("\\040"), QStringLiteral(" "));
            if (QDir::cleanPath(point) == clean)
                return true;
        }
    }
#else
    Q_UNUSED(path);
#endif
    return false;
}

QStringList &iossMountList()
{
    static QStringList mounts;
    return mounts;
}

void rememberMount(const QString &path)
{
    if (!iossMountList().contains(path))
        iossMountList().append(path);
}

void forgetMount(const QString &path)
{
    iossMountList().removeAll(path);
}

QStringList activeIosMounts()
{
    return iossMountList();
}
} // namespace

bool iosUtilitiesPresent(QStringList *missing)
{
    QStringList absent;
    if (findTool(QStringLiteral("ifuse")).isEmpty())
        absent.append(QStringLiteral("ifuse"));
    if (findTool(QStringLiteral("idevicepair")).isEmpty())
        absent.append(QStringLiteral("idevicepair"));
    if (findTool(QStringLiteral("idevicename")).isEmpty())
        absent.append(QStringLiteral("idevicename"));
    if (findTool(QStringLiteral("idevice_id")).isEmpty())
        absent.append(QStringLiteral("idevice_id"));
    if (findFusermount().isEmpty())
        absent.append(QStringLiteral("fusermount"));
    if (missing)
        *missing = absent;
    return absent.isEmpty();
}

QString iosSerialToUdid(const QString &serial)
{
    const QString s = serial.trimmed();
    if (s.size() == 24)
        return s.left(8) + QLatin1Char('-') + s.mid(8, 16);
    return s;
}

QString iosMountPointForUdid(const QString &udid)
{
    QString safe = udid;
    safe.replace(QLatin1Char('/'), QLatin1Char('_'));
    if (safe.isEmpty())
        safe = QStringLiteral("unknown");
    return QDir(QDir::tempPath()).filePath(QStringLiteral("rpd-tmp-") + safe);
}

QString iosMountPointFromProcMounts(const QString &procMounts, const QString &mountPoint)
{
    const QString clean = QDir::cleanPath(mountPoint);
    const QStringList lines = procMounts.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QStringList fields = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (fields.size() < 2)
            continue;
        if (QDir::cleanPath(fields.at(1)) == clean)
            return clean;
    }
    return {};
}

QVector<IosDeviceInfo> discoverIosDevices()
{
#if defined(Q_OS_LINUX)
    if (!iosUtilitiesPresent())
        return {};
    const QString ideviceId = findTool(QStringLiteral("idevice_id"));
    const ToolResult list = runTool(ideviceId, {QStringLiteral("-l")}, 4000);
    if (!list.ok)
        return {};
    QVector<IosDeviceInfo> devices;
    const QString nameTool = findTool(QStringLiteral("idevicename"));
    for (const QString &raw : QString::fromLocal8Bit(list.out).split(QLatin1Char('\n'),
                                                                      Qt::SkipEmptyParts)) {
        const QString udid = raw.trimmed();
        if (udid.isEmpty())
            continue;
        IosDeviceInfo info;
        info.udid = udid;
        info.name = udid;
        if (!nameTool.isEmpty()) {
            const ToolResult nameRes =
                runTool(nameTool, {QStringLiteral("-u"), udid}, 3000);
            if (nameRes.ok) {
                const QString name = QString::fromLocal8Bit(nameRes.out).trimmed();
                if (!name.isEmpty())
                    info.name = name;
            }
        }
        const QString mountPoint = iosMountPointForUdid(udid);
        if (isMountPoint(mountPoint))
            info.mountPoint = mountPoint;
        devices.push_back(info);
    }
    return devices;
#else
    return {};
#endif
}

Result<QString> iosMountDevice(const QString &udid, QString *displayName)
{
#if defined(Q_OS_LINUX)
    QStringList missing;
    if (!iosUtilitiesPresent(&missing)) {
        return Result<QString>::failure(
            QStringLiteral("iOS device support requires these programs: %1")
                .arg(missing.join(QStringLiteral(", "))));
    }
    const QString mountPoint = iosMountPointForUdid(udid);
    if (isMountPoint(mountPoint)) {
        if (displayName) {
            const ToolResult nameRes =
                runTool(findTool(QStringLiteral("idevicename")),
                        {QStringLiteral("-u"), udid}, 3000);
            const QString name = QString::fromLocal8Bit(nameRes.out).trimmed();
            *displayName = name.isEmpty() ? udid : name;
        }
        rememberMount(mountPoint);
        return Result<QString>::success(mountPoint);
    }

    const QString pairTool = findTool(QStringLiteral("idevicepair"));
    ToolResult pairRes = runTool(pairTool, {QStringLiteral("-u"), udid, QStringLiteral("validate")});
    if (!pairRes.ok) {
        pairRes = runTool(pairTool, {QStringLiteral("-u"), udid, QStringLiteral("pair")}, 20000);
        if (!pairRes.ok) {
            return Result<QString>::failure(
                QStringLiteral("Unable to pair iOS device %1: %2")
                    .arg(udid, combinedOutput(pairRes)));
        }
        // Validate again after pairing so the mount starts from a known good state.
        const ToolResult validate =
            runTool(pairTool, {QStringLiteral("-u"), udid, QStringLiteral("validate")});
        if (!validate.ok) {
            return Result<QString>::failure(
                QStringLiteral("iOS device %1 is not paired: %2")
                    .arg(udid, combinedOutput(validate)));
        }
    }

    if (!QDir().mkpath(mountPoint)) {
        return Result<QString>::failure(
            QStringLiteral("Cannot create iOS mount point %1").arg(mountPoint));
    }
    const QString ifuse = findTool(QStringLiteral("ifuse"));
    const ToolResult mountRes =
        runTool(ifuse, {mountPoint, QStringLiteral("-u"), udid}, 20000);
    if (!mountRes.ok) {
        QString error = combinedOutput(mountRes);
        if (error.isEmpty() && isMountPoint(mountPoint))
            error = QString();
        if (!isMountPoint(mountPoint)) {
            return Result<QString>::failure(
                QStringLiteral("Unable to mount iOS device %1: %2")
                    .arg(udid, error.isEmpty() ? QStringLiteral("ifuse failed") : error));
        }
    }
    // Some ifuse versions daemonize after a short delay; wait briefly for the mount.
    for (int i = 0; i < 50 && !isMountPoint(mountPoint); ++i)
        QThread::msleep(100);
    if (!isMountPoint(mountPoint)) {
        return Result<QString>::failure(
            QStringLiteral("iOS device %1 did not mount at %2").arg(udid, mountPoint));
    }
    rememberMount(mountPoint);
    if (displayName) {
        const ToolResult nameRes =
            runTool(findTool(QStringLiteral("idevicename")),
                    {QStringLiteral("-u"), udid}, 3000);
        const QString name = QString::fromLocal8Bit(nameRes.out).trimmed();
        *displayName = name.isEmpty() ? udid : name;
    }
    return Result<QString>::success(mountPoint);
#else
    Q_UNUSED(udid);
    Q_UNUSED(displayName);
    return Result<QString>::failure(
        QStringLiteral("iOS device mounting via ifuse is only supported on Linux"));
#endif
}

Result<QString> iosUnmountDevice(const QString &udid)
{
#if defined(Q_OS_LINUX)
    const QString mountPoint = iosMountPointForUdid(udid);
    if (!isMountPoint(mountPoint))
        return Result<QString>::success(QStringLiteral("iOS device %1 is not mounted").arg(udid));
    QString error;
    const QString fusermount = findFusermount();
    bool unmounted = false;
    if (!fusermount.isEmpty()) {
        const ToolResult res =
            runTool(fusermount, {QStringLiteral("-u"), mountPoint}, 10000);
        unmounted = res.ok;
        if (!unmounted)
            error = combinedOutput(res);
    }
    if (!unmounted) {
        const QString umount = findTool(QStringLiteral("umount"));
        if (!umount.isEmpty()) {
            const ToolResult res = runTool(umount, {mountPoint}, 10000);
            unmounted = res.ok;
            if (!unmounted)
                error = combinedOutput(res);
        }
    }
    if (!unmounted) {
        return Result<QString>::failure(
            QStringLiteral("Unable to unmount iOS device %1: %2").arg(udid, error));
    }
    QDir().rmdir(mountPoint);
    forgetMount(mountPoint);
    return Result<QString>::success(QStringLiteral("Unmounted iOS device at %1").arg(mountPoint));
#else
    Q_UNUSED(udid);
    return Result<QString>::failure(
        QStringLiteral("iOS device unmounting is only supported on Linux"));
#endif
}

void iosUnmountAllDevices()
{
#if defined(Q_OS_LINUX)
    for (const QString &mountPoint : activeIosMounts()) {
        const QString udid = QFileInfo(mountPoint).fileName().mid(QStringLiteral("rpd-tmp-").size());
        iosUnmountDevice(udid);
    }
#endif
}
