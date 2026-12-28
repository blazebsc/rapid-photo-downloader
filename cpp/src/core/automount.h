#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

// Linux removable-volume auto-mount support based on lsblk + udisksctl.
struct UnmountedVolume {
    QString name;
    QString path;
    QString label;
    QString fstype;
};

QVector<UnmountedVolume> parseLsblkJson(const QByteArray &json);
QVector<UnmountedVolume> discoverUnmountedRemovableVolumes();
QString parseUdisksMountOutput(const QString &output);
bool autoMountVolume(const UnmountedVolume &volume, QString *mountPoint = nullptr,
                     QString *error = nullptr);
