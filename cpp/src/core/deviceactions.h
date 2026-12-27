#pragma once

#include <QString>

#include "core/devicesource.h"
#include "core/result.h"

// Best-effort cross-platform unmount/eject for a mounted volume.
// Uses gio/udisksctl/umount on Linux, diskutil on macOS and PowerShell on Windows.
Result<QString> unmountOrEjectDevice(const DeviceInfo &info);
