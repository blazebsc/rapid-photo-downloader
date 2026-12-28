#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include "core/result.h"

// Port of raphodo/storage/storageidevice.py (Linux libimobiledevice + ifuse support).
struct IosDeviceInfo {
    QString udid;
    QString name;
    QString mountPoint;
};

bool iosUtilitiesPresent(QStringList *missing = nullptr);
QString iosSerialToUdid(const QString &serial);
QString iosMountPointForUdid(const QString &udid);
QString iosMountPointFromProcMounts(const QString &procMounts, const QString &mountPoint);

QVector<IosDeviceInfo> discoverIosDevices();
Result<QString> iosMountDevice(const QString &udid, QString *displayName = nullptr);
Result<QString> iosUnmountDevice(const QString &udid);
void iosUnmountAllDevices();
