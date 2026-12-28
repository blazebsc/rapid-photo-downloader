#include "core/wslutils.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>

#if defined(Q_OS_LINUX)
#include <unistd.h>
#endif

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

QString decodeMountField(const QString &field)
{
    QString out = field;
    out.replace(QStringLiteral("\\040"), QStringLiteral(" "));
    out.replace(QStringLiteral("\\011"), QStringLiteral("\t"));
    out.replace(QStringLiteral("\\012"), QStringLiteral("\n"));
    out.replace(QStringLiteral("\\134"), QStringLiteral("\\"));
    return out;
}

bool runProcess(const QString &program, const QStringList &args, const QByteArray &stdinData,
                int timeoutMs, int *exitCode, QByteArray *stdOut, QByteArray *stdErr)
{
    QProcess process;
    process.start(program, args);
    if (!process.waitForStarted(3000))
        return false;
    if (!stdinData.isEmpty()) {
        process.write(stdinData);
        process.closeWriteChannel();
    }
    const bool finished = process.waitForFinished(timeoutMs);
    if (!finished) {
        process.kill();
        process.waitForFinished(1000);
    }
    if (exitCode)
        *exitCode = finished ? process.exitCode() : -1;
    if (stdOut)
        *stdOut = process.readAllStandardOutput();
    if (stdErr)
        *stdErr = process.readAllStandardError();
    return finished && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

bool runAsRoot(const QString &program, const QStringList &args, const QString &sudoPassword,
               QString *error)
{
#if defined(Q_OS_LINUX)
    if (::geteuid() == 0) {
        int code = -1;
        QByteArray out;
        QByteArray err;
        if (runProcess(program, args, {}, 30000, &code, &out, &err))
            return true;
        if (error)
            *error = QString::fromLocal8Bit(err + out).trimmed();
        return false;
    }
    const QString sudo = findTool(QStringLiteral("sudo"));
    if (sudo.isEmpty()) {
        if (error)
            *error = QStringLiteral("sudo is not installed");
        return false;
    }
    QStringList nonInteractive{QStringLiteral("-n"), program};
    nonInteractive += args;
    {
        int code = -1;
        QByteArray out;
        QByteArray err;
        if (runProcess(sudo, nonInteractive, {}, 15000, &code, &out, &err))
            return true;
        if (sudoPassword.isEmpty()) {
            if (error)
                *error = QString::fromLocal8Bit(err + out).trimmed();
            return false;
        }
    }
    QStringList interactive{QStringLiteral("-S"), QStringLiteral("-p"), QString(), program};
    interactive += args;
    QByteArray stdinData = sudoPassword.toLocal8Bit();
    stdinData += '\n';
    int code = -1;
    QByteArray out;
    QByteArray err;
    if (runProcess(sudo, interactive, stdinData, 30000, &code, &out, &err))
        return true;
    if (error)
        *error = QString::fromLocal8Bit(err + out).trimmed();
    return false;
#else
    Q_UNUSED(program);
    Q_UNUSED(args);
    Q_UNUSED(sudoPassword);
    if (error)
        *error = QStringLiteral("WSL drive mounting is only supported on Linux");
    return false;
#endif
}
} // namespace

namespace Wsl {

bool isWsl2()
{
    static const bool detected = [] {
        if (!qEnvironmentVariable("WSL_DISTRO_NAME").isEmpty()
            || !qEnvironmentVariable("WSL_INTEROP").isEmpty()) {
            return true;
        }
        QFile versionFile(QStringLiteral("/proc/version"));
        if (versionFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString text = QString::fromLocal8Bit(versionFile.readAll());
            if (text.contains(QStringLiteral("microsoft"), Qt::CaseInsensitive)
                || text.contains(QStringLiteral("WSL"), Qt::CaseInsensitive)) {
                return true;
            }
        }
        return QFileInfo::exists(QStringLiteral("/proc/sys/fs/binfmt_misc/WSLInterop"));
    }();
    return detected;
}

QString mountRoot()
{
    QString root = QStringLiteral("/mnt");
    QFile file(QStringLiteral("/etc/wsl.conf"));
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&file);
        bool inAutomount = false;
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'), Qt::CaseInsensitive)
                || line.startsWith(QLatin1Char(';'))) {
                continue;
            }
            if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
                inAutomount =
                    line.mid(1, line.size() - 2).trimmed().compare(QLatin1String("automount"),
                                                                   Qt::CaseInsensitive)
                    == 0;
                continue;
            }
            if (!inAutomount)
                continue;
            const qsizetype eq = line.indexOf(QLatin1Char('='));
            if (eq > 0 && line.left(eq).trimmed().compare(QLatin1String("root"),
                                                           Qt::CaseInsensitive)
                              == 0) {
                const QString value = line.mid(eq + 1).trimmed();
                if (!value.isEmpty() && QDir(value).exists())
                    root = value;
            }
        }
    }
    return QDir::cleanPath(root);
}

QStringList filterDirectories()
{
    const QString root = mountRoot();
    return {QDir(root).filePath(QStringLiteral("wsl")),
            QDir(root).filePath(QStringLiteral("wslg"))};
}

bool isFilteredPath(const QString &path)
{
    if (!isWsl2() || path.isEmpty())
        return false;
    const QString clean = QDir::cleanPath(path);
    for (const QString &filtered : filterDirectories()) {
        if (clean == filtered || clean.startsWith(filtered + QLatin1Char('/')))
            return true;
    }
    return false;
}

QString convertWindowsPath(const QString &windowsPath, const QString &root,
                           const QString &home)
{
    QString path = windowsPath.trimmed();
    if (path.isEmpty())
        return {};
    if (path.startsWith(QStringLiteral("\\\\?\\")))
        path.remove(0, 4);
    if (!home.isEmpty()) {
        const QString windowsHome = QString(home).replace(QLatin1Char('/'), QLatin1Char('\\'));
        const QString envVar = QStringLiteral("%USERPROFILE%");
        qsizetype pos = 0;
        while ((pos = path.indexOf(envVar, pos, Qt::CaseInsensitive)) >= 0) {
            path.replace(pos, envVar.size(), windowsHome);
            pos += windowsHome.size();
        }
    }
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (path.startsWith(QLatin1Char('/')))
        return QDir::cleanPath(path);
    const QRegularExpression drive(QStringLiteral("^([A-Za-z]):/(.*)$"));
    const QRegularExpressionMatch match = drive.match(path);
    if (match.hasMatch()) {
        return QDir::cleanPath(QDir(root).filePath(
            match.captured(1).toLower() + QLatin1Char('/') + match.captured(2)));
    }
    return QDir::cleanPath(path);
}

QString parseUserShellFolder(const QString &registryOutput, const QString &valueName)
{
    const QRegularExpression re(
        QStringLiteral("^\\s*%1\\s+REG_(?:EXPAND_)?SZ\\s+(.+?)\\s*$")
            .arg(QRegularExpression::escape(valueName)),
        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = re.match(registryOutput);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

QString standardMountPoint(const QString &root, const QString &driveLetter)
{
    return QDir(root).filePath(driveLetter.left(1).toLower());
}

namespace {
QString runWindowsTool(const QString &program, const QStringList &args, int timeoutMs = 4000)
{
    QByteArray out;
    QByteArray err;
    int code = -1;
    if (!runProcess(program, args, {}, timeoutMs, &code, &out, &err))
        return {};
    return decodeWindowsOutput(out).trimmed();
}
} // namespace

QString windowsHome()
{
    static const QString home = [] {
#if defined(Q_OS_LINUX)
        if (!isWsl2())
            return QString();
        QString value = runWindowsTool(QStringLiteral("wslvar"), {QStringLiteral("USERPROFILE")});
        if (value.isEmpty()) {
            value = runWindowsTool(QStringLiteral("cmd.exe"),
                                   {QStringLiteral("/c"), QStringLiteral("echo"),
                                    QStringLiteral("%USERPROFILE%")});
        }
        return value;
#else
        return QString();
#endif
    }();
    return home;
}

QString windowsPicturesFolder()
{
    static const QString folder = [] {
#if defined(Q_OS_LINUX)
        if (!isWsl2())
            return QString();
        const QString home = windowsHome();
        const QString output = runWindowsTool(
            QStringLiteral("reg.exe"),
            {QStringLiteral("query"),
             QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion"
                            "\\Explorer\\User Shell Folders\\"),
             QStringLiteral("/v"), QStringLiteral("My Pictures")});
        QString raw = parseUserShellFolder(output, QStringLiteral("My Pictures"));
        if (raw.isEmpty() && !home.isEmpty())
            raw = home + QStringLiteral("\\Pictures");
        return convertWindowsPath(raw, mountRoot(), home);
#else
        return QString();
#endif
    }();
    return folder;
}

QString windowsVideosFolder()
{
    static const QString folder = [] {
#if defined(Q_OS_LINUX)
        if (!isWsl2())
            return QString();
        const QString home = windowsHome();
        const QString output = runWindowsTool(
            QStringLiteral("reg.exe"),
            {QStringLiteral("query"),
             QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion"
                            "\\Explorer\\User Shell Folders\\"),
             QStringLiteral("/v"), QStringLiteral("My Video")});
        QString raw = parseUserShellFolder(output, QStringLiteral("My Video"));
        if (raw.isEmpty() && !home.isEmpty())
            raw = home + QStringLiteral("\\Videos");
        return convertWindowsPath(raw, mountRoot(), home);
#else
        return QString();
#endif
    }();
    return folder;
}

QString mountPointFromProcMounts(const QString &procMounts, const QString &driveLetter)
{
    const QString letter = QRegularExpression::escape(driveLetter.left(1));
    const QString letterLower = QRegularExpression::escape(driveLetter.left(1).toLower());
    const QRegularExpression re1(
        QStringLiteral(R"(^drvfs\s+(.+?)\s+9p\s+.+?path=%1:\\?;)").arg(letter),
        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m1 = re1.match(procMounts);
    if (m1.hasMatch())
        return decodeMountField(m1.captured(1).trimmed());
    const QRegularExpression re2(
        QStringLiteral(R"(^%1:\\\d{1,4}\s+(\S+/%2)\s+9p\s+.+?aname=drvfs)")
            .arg(letter, letterLower),
        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m2 = re2.match(procMounts);
    if (m2.hasMatch())
        return decodeMountField(m2.captured(1).trimmed());
    return {};
}

QString mountPointForLetter(const QString &driveLetter)
{
    QFile mounts(QStringLiteral("/proc/mounts"));
    if (!mounts.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return mountPointFromProcMounts(QString::fromLocal8Bit(mounts.readAll()), driveLetter);
}

bool isMountPoint(const QString &path)
{
    const QString clean = QDir::cleanPath(path);
#if defined(Q_OS_LINUX)
    QFile mounts(QStringLiteral("/proc/mounts"));
    if (!mounts.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    while (!mounts.atEnd()) {
        const QString line = QString::fromLocal8Bit(mounts.readLine());
        const QStringList fields = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (fields.size() >= 2) {
            const QString point = decodeMountField(fields.at(1));
            if (QDir::cleanPath(point) == clean)
                return true;
        }
    }
    return false;
#else
    Q_UNUSED(clean);
    return false;
#endif
}

bool hasFstabEntry(const QString &driveLetter, const QString &mountPoint)
{
    QFile fstab(QStringLiteral("/etc/fstab"));
    if (!fstab.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    const QString contents = QString::fromLocal8Bit(fstab.readAll());
    const QString letter = QRegularExpression::escape(driveLetter.left(1));
    QString point = QDir::cleanPath(mountPoint);
    if (point != QLatin1String("/") && point.endsWith(QLatin1Char('/')))
        point.chop(1);
    const QRegularExpression re(
        QStringLiteral(R"(^%1:\\?\s+%2/?\s+drvfs)").arg(letter, QRegularExpression::escape(point)),
        QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    return re.match(contents).hasMatch();
}

QString decodeWindowsOutput(const QByteArray &data)
{
    if (data.isEmpty())
        return {};
    if (data.contains('\0')) {
        return QString::fromUtf16(reinterpret_cast<const char16_t *>(data.constData()),
                                  data.size() / 2)
            .remove(QChar(0xFEFF));
    }
    return QString::fromLocal8Bit(data);
}

QVector<WslDrive> parseWmicDrives(const QString &output)
{
    QVector<WslDrive> drives;
    const QStringList lines = output.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                           Qt::SkipEmptyParts);
    bool first = true;
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;
        if (first) {
            first = false;
            if (line.contains(QStringLiteral("DeviceID"), Qt::CaseInsensitive))
                continue;
        }
        const QStringList components = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                                   Qt::SkipEmptyParts);
        if (components.size() < 2)
            continue;
        QString letter = components.at(0);
        if (letter.size() < 2 || letter.at(1) != QLatin1Char(':'))
            continue;
        bool ok = false;
        int driveType = components.at(1).toInt(&ok);
        QString label;
        if (ok) {
            if (components.size() >= 3)
                label = components.mid(2).join(QLatin1Char(' '));
        } else if (components.size() >= 3) {
            driveType = components.at(2).toInt(&ok);
            label = components.at(1);
        }
        if (!ok || driveType < 2 || driveType > 4)
            continue;
        WslDrive drive;
        drive.driveLetter = components.first().left(1).toUpper();
        drive.label = label.trimmed();
        drive.driveType = driveType;
        if (drive.label.isEmpty())
            drive.label = driveType == 2 ? QStringLiteral("Removable Drive")
                                         : (driveType == 3 ? QStringLiteral("Local Drive")
                                                           : QStringLiteral("Network Drive"));
        drives.push_back(std::move(drive));
    }
    return drives;
}

QVector<WslDrive> parsePowerShellDrives(const QString &output)
{
    QVector<WslDrive> drives;
    const QStringList lines = output.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                           Qt::SkipEmptyParts);
    for (const QString &raw : lines) {
        const QStringList parts = raw.trimmed().split(QLatin1Char('|'));
        if (parts.size() < 2)
            continue;
        const QString deviceId = parts.at(0).trimmed();
        if (deviceId.size() < 2 || deviceId.at(1) != QLatin1Char(':'))
            continue;
        bool ok = false;
        const int driveType = parts.at(1).trimmed().toInt(&ok);
        if (!ok || driveType < 2 || driveType > 4)
            continue;
        WslDrive drive;
        drive.driveLetter = deviceId.left(1).toUpper();
        drive.driveType = driveType;
        drive.label = parts.size() >= 3 ? parts.at(2).trimmed() : QString();
        if (drive.label.isEmpty() || drive.label.compare(QLatin1String("$null"),
                                                         Qt::CaseInsensitive) == 0) {
            drive.label = driveType == 2 ? QStringLiteral("Removable Drive")
                                         : (driveType == 3 ? QStringLiteral("Local Drive")
                                                           : QStringLiteral("Network Drive"));
        }
        drives.push_back(std::move(drive));
    }
    return drives;
}

bool driveValid(const QString &driveLetter)
{
    if (!isWsl2())
        return false;
    const QString cmd = findTool(QStringLiteral("cmd.exe"));
    if (cmd.isEmpty())
        return true; // cannot validate; let mount report errors
    int code = -1;
    QByteArray out;
    QByteArray err;
    return runProcess(cmd,
                      {QStringLiteral("/c"), QStringLiteral("vol"),
                       driveLetter.left(1).toUpper() + QLatin1Char(':')},
                      {}, 4000, &code, &out, &err);
}

namespace {
QDateTime wslDrivesCachedAt;
QVector<WslDrive> wslDrivesCached;
}

void clearDriveCache()
{
    wslDrivesCachedAt = QDateTime();
    wslDrivesCached.clear();
}

QVector<WslDrive> windowsDrives()
{
    if (!isWsl2())
        return {};
    if (wslDrivesCachedAt.isValid()
        && wslDrivesCachedAt.msecsTo(QDateTime::currentDateTime()) < 10000)
        return wslDrivesCached;

    QVector<WslDrive> drives;
    const QString wmic = findTool(QStringLiteral("wmic.exe"));
    if (!wmic.isEmpty()) {
        int code = -1;
        QByteArray out;
        QByteArray err;
        if (runProcess(wmic,
                       {QStringLiteral("logicaldisk"), QStringLiteral("get"),
                        QStringLiteral("deviceid,volumename,drivetype")},
                       {}, 5000, &code, &out, &err)) {
            drives = parseWmicDrives(decodeWindowsOutput(out));
        }
    }
    if (drives.isEmpty()) {
        const QString ps = findTool(QStringLiteral("powershell.exe"));
        if (!ps.isEmpty()) {
            int code = -1;
            QByteArray out;
            QByteArray err;
            const QString script =
                QStringLiteral("Get-CimInstance Win32_LogicalDisk | Where-Object "
                               "{$_.DriveType -ge 2 -and $_.DriveType -le 4} | "
                               "ForEach-Object { \"$($_.DeviceID)|$($_.DriveType)|"
                               "$($_.VolumeName)\" }");
            if (runProcess(ps,
                           {QStringLiteral("-NoProfile"), QStringLiteral("-Command"), script},
                           {}, 12000, &code, &out, &err)) {
                drives = parsePowerShellDrives(decodeWindowsOutput(out));
            }
        }
    }

    QVector<WslDrive> validDrives;
    for (WslDrive drive : drives) {
        if (!driveValid(drive.driveLetter))
            continue;
        drive.mountPoint = mountPointForLetter(drive.driveLetter);
        drive.systemMounted = drive.driveType == 3 && !drive.mountPoint.isEmpty();
        validDrives.push_back(std::move(drive));
    }
    wslDrivesCached = validDrives;
    wslDrivesCachedAt = QDateTime::currentDateTime();
    return validDrives;
}

QStringList mountArguments(const QString &driveLetter, const QString &mountPoint, bool fstabEntry,
                           int uid, int gid)
{
    if (fstabEntry)
        return {mountPoint};
    return {QStringLiteral("-t"), QStringLiteral("drvfs"), QStringLiteral("-o"),
            QStringLiteral("uid=%1,gid=%2,noatime").arg(uid).arg(gid),
            driveLetter.left(1).toUpper() + QStringLiteral(":\\"), mountPoint};
}

bool mountDrive(const WslDrive &drive, const QString &mountRootPath,
                const QString &sudoPassword, QString *error)
{
    if (!isWsl2()) {
        if (error)
            *error = QStringLiteral("Not running under WSL2");
        return false;
    }
    const QString mountPoint = standardMountPoint(mountRootPath, drive.driveLetter);
    if (isMountPoint(mountPoint))
        return true;
    if (!QDir().mkpath(mountPoint)) {
        QString dirErr;
        if (!runAsRoot(QStringLiteral("mkdir"), {QStringLiteral("-p"), mountPoint},
                       sudoPassword, &dirErr)) {
            if (error)
                *error = dirErr;
            return false;
        }
    }
    const QString mount = findTool(QStringLiteral("mount"));
    if (mount.isEmpty()) {
        if (error)
            *error = QStringLiteral("mount executable not found");
        return false;
    }
#if defined(Q_OS_LINUX)
    const int uid = static_cast<int>(::getuid());
    const int gid = static_cast<int>(::getgid());
#else
    const int uid = 1000;
    const int gid = 1000;
#endif
    const bool fstab = hasFstabEntry(drive.driveLetter, mountPoint);
    QString err;
    if (!runAsRoot(mount, mountArguments(drive.driveLetter, mountPoint, fstab, uid, gid),
                   sudoPassword, &err)) {
        if (error)
            *error = err;
        return false;
    }
    return isMountPoint(mountPoint);
}

bool unmountMountPoint(const QString &mountPoint, const QString &sudoPassword, QString *error)
{
    if (!isMountPoint(mountPoint))
        return true;
    const QString umount = findTool(QStringLiteral("umount"));
    if (umount.isEmpty()) {
        if (error)
            *error = QStringLiteral("umount executable not found");
        return false;
    }
    QString err;
    if (!runAsRoot(umount, {mountPoint}, sudoPassword, &err)) {
        if (error)
            *error = err;
        return false;
    }
    return true;
}

bool unmountDrive(const WslDrive &drive, const QString &sudoPassword, QString *error)
{
    const QString mountPoint = drive.mountPoint.isEmpty()
                                   ? mountPointForLetter(drive.driveLetter)
                                   : drive.mountPoint;
    if (mountPoint.isEmpty())
        return true;
    return unmountMountPoint(mountPoint, sudoPassword, error);
}

} // namespace Wsl
