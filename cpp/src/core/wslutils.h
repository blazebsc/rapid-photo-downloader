#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// Port of raphodo/wsl/wslutils.py and the non-GUI drive management in
// raphodo/wsl/wsl.py (WSL2 Windows drive discovery, mount and unmount).
struct WslDrive {
    QString driveLetter; // uppercase single letter, e.g. "C"
    QString label;
    int driveType = 0; // 2 removable, 3 local disk, 4 network
    QString mountPoint;
    bool systemMounted = false;
    bool autoMount = false;
    bool autoUnmount = false;
};

namespace Wsl {

bool isWsl2();
QString mountRoot();
QStringList filterDirectories();
bool isFilteredPath(const QString &path);

// Windows user folders exposed through WSL interop (port of wslutils.py helpers).
QString convertWindowsPath(const QString &windowsPath, const QString &mountRoot,
                           const QString &windowsHome = {});
QString parseUserShellFolder(const QString &registryOutput, const QString &valueName);
QString windowsHome();
QString windowsPicturesFolder();
QString windowsVideosFolder();

QString standardMountPoint(const QString &root, const QString &driveLetter);
QString mountPointFromProcMounts(const QString &procMounts, const QString &driveLetter);
QString mountPointForLetter(const QString &driveLetter);
bool isMountPoint(const QString &path);
bool hasFstabEntry(const QString &driveLetter, const QString &mountPoint);

QString decodeWindowsOutput(const QByteArray &data);
QVector<WslDrive> parseWmicDrives(const QString &output);
QVector<WslDrive> parsePowerShellDrives(const QString &output);
QVector<WslDrive> windowsDrives(); // cached briefly; empty when not running under WSL2
void clearDriveCache();
bool driveValid(const QString &driveLetter);

QStringList mountArguments(const QString &driveLetter, const QString &mountPoint, bool fstabEntry,
                           int uid, int gid);
bool mountDrive(const WslDrive &drive, const QString &mountRoot, const QString &sudoPassword,
                QString *error = nullptr);
bool unmountDrive(const WslDrive &drive, const QString &sudoPassword, QString *error = nullptr);
bool unmountMountPoint(const QString &mountPoint, const QString &sudoPassword,
                       QString *error = nullptr);

} // namespace Wsl
