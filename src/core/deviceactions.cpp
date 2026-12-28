#include "core/deviceactions.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStorageInfo>
#include <QUrl>

#include "core/iosutils.h"
#include "core/wslutils.h"

namespace {
bool runCommand(const QString &program, const QStringList &args, QString *output)
{
    QProcess process;
    process.start(program, args);
    if (!process.waitForStarted(3000))
        return false;
    if (!process.waitForFinished(15000)) {
        process.kill();
        process.waitForFinished(1000);
        if (output)
            *output = QStringLiteral("timed out running %1").arg(program);
        return false;
    }
    if (output)
        *output = QString::fromLocal8Bit(process.readAllStandardError()).trimmed()
                  + QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}
} // namespace

Result<QString> unmountOrEjectDevice(const DeviceInfo &info)
{
    if (info.uri.startsWith(QLatin1String("ios://"))) {
#if defined(Q_OS_LINUX)
        const QString udid =
            QString::fromUtf8(QByteArray::fromPercentEncoding(info.uri.mid(6).toUtf8()));
        const Result<QString> result = iosUnmountDevice(udid);
        if (result.ok())
            return Result<QString>::success(QStringLiteral("Unmounted %1").arg(info.displayName));
        return result;
#else
        return Result<QString>::failure(
            QStringLiteral("iOS device unmounting is only supported on Linux"));
#endif
    }
    if (info.kind != DeviceKind::Volume)
        return Result<QString>::failure(
            QStringLiteral("Unmounting cameras and phones is not supported on this platform"));

    const QString path = QUrl(info.uri).toLocalFile();
    if (path.isEmpty())
        return Result<QString>::failure(QStringLiteral("Invalid device path: %1").arg(info.uri));

    QString error;
#if defined(Q_OS_LINUX)
    if (Wsl::isWsl2()) {
        const QString wslRoot = Wsl::mountRoot();
        if (path.startsWith(wslRoot + QLatin1Char('/'))) {
            if (Wsl::unmountMountPoint(path, QString(), &error))
                return Result<QString>::success(
                    QStringLiteral("Unmounted %1").arg(info.displayName));
            return Result<QString>::failure(
                QStringLiteral("Could not unmount %1: %2").arg(info.displayName, error));
        }
    }
    // 1. GVFS / udisks mounted volume via gio
    if (runCommand(QStringLiteral("gio"),
                   {QStringLiteral("mount"), QStringLiteral("-u"), info.uri}, &error))
        return Result<QString>::success(QStringLiteral("Unmounted %1").arg(info.displayName));

    // 2. udisksctl using backing block device
    const QStorageInfo storage(path);
    if (storage.isValid() && !storage.device().isEmpty()) {
        if (runCommand(QStringLiteral("udisksctl"),
                       {QStringLiteral("unmount"), QStringLiteral("-b"),
                        QString::fromLocal8Bit(storage.device())},
                       &error)) {
            return Result<QString>::success(QStringLiteral("Unmounted %1").arg(info.displayName));
        }
    }

    // 3. Plain umount fallback
    if (runCommand(QStringLiteral("umount"), {path}, &error))
        return Result<QString>::success(QStringLiteral("Unmounted %1").arg(info.displayName));

    return Result<QString>::failure(
        QStringLiteral("Could not unmount %1: %2").arg(info.displayName, error));
#elif defined(Q_OS_MACOS)
    if (runCommand(QStringLiteral("diskutil"), {QStringLiteral("unmount"), path}, &error))
        return Result<QString>::success(QStringLiteral("Unmounted %1").arg(info.displayName));
    return Result<QString>::failure(
        QStringLiteral("Could not unmount %1: %2").arg(info.displayName, error));
#elif defined(Q_OS_WIN)
    const QString drive = QDir::toNativeSeparators(path).left(2);
    const QString script = QStringLiteral(
        "(New-Object -comObject Shell.Application).NameSpace(17).ParseName('%1').InvokeVerb('Eject')")
                               .arg(drive);
    if (runCommand(QStringLiteral("powershell"),
                   {QStringLiteral("-NoProfile"), QStringLiteral("-Command"), script}, &error))
        return Result<QString>::success(QStringLiteral("Ejected %1").arg(info.displayName));
    return Result<QString>::failure(
        QStringLiteral("Could not eject %1: %2").arg(info.displayName, error));
#else
    Q_UNUSED(path);
    return Result<QString>::failure(QStringLiteral("Unmounting is not supported on this platform"));
#endif
}
