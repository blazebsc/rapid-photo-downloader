#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVector>

#include "core/filetypes.h"
#include "core/result.h"

enum class DeviceKind { Volume, Camera, Phone };

struct DeviceInfo {
    QString uri;         // Stable identifier passed to openDevice()
    QString displayName; // Shown in UI and {device} filename tokens
    QString model;       // Camera model if known
    DeviceKind kind = DeviceKind::Volume;
    qint64 capacityBytes = -1;
    qint64 freeBytes = -1;
};

struct ScanOptions {
    // Camera folders searched first; if none are found anywhere, scans from device root.
    // Defaults mirror folders_to_scan in raphodo/prefs/preferences.py.
    QStringList foldersToScan = {QStringLiteral("DCIM"), QStringLiteral("PRIVATE"),
                                 QStringLiteral("MP_ROOT")};
    // Folder names skipped during scan (mirrors ignored_paths in preferences.py).
    QStringList ignoredPaths = {QStringLiteral(".Trash"), QStringLiteral(".thumbnails"),
                                QStringLiteral("THMBNL"), QStringLiteral("__MACOSX"),
                                QStringLiteral("Screenshots")};
    bool useRegexIgnoredPaths = false;
    bool ignoreOtherPhotoTypes = false; // --ignore-other-photo-file-types (TIF/MPO etc.)
    bool includeUnhandledFiles = false; // enumerate non-media files for warnings
    bool warnUnhandledFiles = true;
    QStringList ignoredUnhandledExtensions;
    bool forceExifTool = false;
    bool forceExifToolVideo = false;
};

struct ScanExtras {
    QStringList unhandledFiles;
    QStringList zeroLengthFiles;
};

// True when a folder/file name matches ignoredPaths (or regex ignored paths).
bool isIgnoredPath(const QString &subfolder, const QString &name, const ScanOptions &options);

struct RemoteFile {
    QString id;       // Opaque per-device handle understood by readChunk()/download()
    QString name;     // File name including extension, e.g. "IMG_1234.CR2"
    QString subfolder;// Folder relative to device root, no leading/trailing slash ("DCIM/100CANON")
    qint64 size = 0;  // Bytes (-1 if unknown until read)
    QDateTime mtime;  // File modification time; epoch roundtrips losslessly

    QString sourcePath() const
    {
        return subfolder.isEmpty() ? name : subfolder + QLatin1Char('/') + name;
    }
};

struct DeviceFile : RemoteFile {
    FileKind kind = FileKind::Photo;
    ExtensionType extType = ExtensionType::Unknown;

    // Associated files from the same folder with the same base name (scan.py rules).
    std::optional<RemoteFile> xmp;
    std::optional<RemoteFile> audio;
    std::optional<RemoteFile> thumb; // Video .THM files only
    std::optional<RemoteFile> log;
};

// Synchronous device seam. Implementations are called off the UI thread (e.g. QThreadPool).
// One DeviceSource instance must be used from one thread at a time (or externally locked):
// libgphoto2, WPD and ImageCaptureCore sessions are stateful USB/PTP sessions.
class DeviceSource
{
public:
    using ProgressFn = std::function<void(qint64 done, qint64 total)>;

    virtual ~DeviceSource() = default;

    virtual DeviceInfo info() const = 0;

    // False when the backend cannot read byte ranges (pre-download EXIF/thumbnails must fetch the file).
    virtual bool supportsPartialRead() const { return true; }

    // Absolute local path for a file when the device is a filesystem, else nullopt.
    virtual std::optional<QString> localPathFor(const RemoteFile &file) const
    {
        Q_UNUSED(file);
        return std::nullopt;
    }

    // True for mounted volumes/card readers/folders (not camera/phone protocols).
    virtual bool isFilesystem() const { return false; }

    // Optional camera/phone preview thumbnail (usually JPEG bytes) for a remote file.
    virtual Result<QByteArray> thumbnailData(const RemoteFile &file,
                                             const std::atomic_bool &cancelled) const
    {
        Q_UNUSED(file);
        Q_UNUSED(cancelled);
        return Result<QByteArray>::failure(QStringLiteral("Thumbnails not supported"));
    }

    // Deletes a source file after a successful download when "Move source files" is on.
    virtual Status removeFile(const RemoteFile &file)
    {
        Q_UNUSED(file);
        return Status::failure(QStringLiteral("Deleting files is not supported by this device"));
    }

    // Reads a byte range by looping readChunk(); returns fewer bytes at EOF.
    Result<QByteArray> readRange(const RemoteFile &file, qint64 offset, qint64 length,
                                 const std::atomic_bool &cancelled) const;

    // Non-virtual pipeline: enumerates via listFiles(), drops ignored folders and zero-byte
    // files, classifies photo/video, and attaches sidecars. Shared by every backend.
    Result<QVector<DeviceFile>> scan(const ScanOptions &options,
                                     const std::atomic_bool &cancelled,
                                     ScanExtras *extras = nullptr) const;

    // Re-enumerates the device and maps previously scanned files to current backend handles.
    // Camera protocols may change object IDs or folder paths between sessions (port of
    // rescan.py). Display/name fields and sourcePath() of the input files are preserved;
    // fresh IDs and sidecars replace the stale handles.
    Result<QVector<DeviceFile>> relocateFiles(QVector<DeviceFile> files,
                                              const ScanOptions &options,
                                              const std::atomic_bool &cancelled) const;

    // Streams chunks from readChunk() into an atomic QSaveFile, verifies byte count,
    // computes optional MD5 (hex digest returned, empty when verifyMd5 is false), and
    // preserves mtime on the destination. Safe on failure/cancel: no partial file remains.
    // Virtual so native download APIs (e.g. ImageCaptureCore) can override.
    virtual Result<QByteArray> download(const RemoteFile &file,
                                        const QString &destPath,
                                        const std::atomic_bool &cancelled,
                                        bool verifyMd5 = false,
                                        qint64 chunkSize = 1024 * 1024,
                                        ProgressFn onProgress = {},
                                        const std::atomic_bool *paused = nullptr) const;

protected:
    // Enumerates raw media and sidecar files below the device root. Non-media junk
    // (Thumbs.db, etc.) may be skipped early to avoid per-file USB metadata queries.
    virtual Result<QVector<RemoteFile>> listFiles(const ScanOptions &options,
                                                  const std::atomic_bool &cancelled) const = 0;

    // Reads up to maxBytes starting at offset into buffer; returns bytes read (0 at EOF).
    virtual Result<qint64> readChunk(const QString &fileId,
                                     qint64 offset,
                                     char *buffer,
                                     qint64 maxBytes) const = 0;
};
