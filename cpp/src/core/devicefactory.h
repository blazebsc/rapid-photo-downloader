#pragma once

#include <memory>

#include <QVector>

#include "core/devicesource.h"

// Discovers mounted volumes (all OSes via QStorageInfo) plus native camera backends for the platform.
QVector<DeviceInfo> discoverDevices(bool onlyExternalMounts = true);

// Opens a device from a URI ("file://...", "gphoto2://...", "wpd://...", "icdevice://...")
// or an existing local folder path (for card-reader / folder scans).
Result<std::unique_ptr<DeviceSource>> openDevice(const QString &uriOrPath);
