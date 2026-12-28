#include "source/gphotosource.h"

#include <QDir>
#include <QProcess>
#include <QSet>
#include <QThread>
#include <QTimeZone>

#include <cstdlib>

#include <gphoto2/gphoto2-abilities-list.h>
#include <gphoto2/gphoto2-camera.h>
#include <gphoto2/gphoto2-context.h>
#include <gphoto2/gphoto2-filesys.h>
#include <gphoto2/gphoto2-list.h>
#include <gphoto2/gphoto2-port-info-list.h>
#include <gphoto2/gphoto2-port-log.h>
#include <gphoto2/gphoto2-port-result.h>

namespace {
int gphotoLogId = -1;

void onGPhotoLog(GPLogLevel level, const char *domain, const char *str, void *)
{
    if (!str)
        return;
    const char *levelName = "debug";
    switch (level) {
    case GP_LOG_ERROR: levelName = "error"; break;
    case GP_LOG_VERBOSE: levelName = "verbose"; break;
    case GP_LOG_DEBUG: levelName = "debug"; break;
    case GP_LOG_DATA: levelName = "data"; break;
    }
    qDebug("gphoto2[%s/%s] %s", levelName, domain ? domain : "", str);
}

QString joinCameraPath(const QString &parent, const QString &child)
{
    if (parent.endsWith(QLatin1Char('/')))
        return parent + child;
    return parent + QLatin1Char('/') + child;
}
} // namespace

GPhotoSource::~GPhotoSource()
{
    close();
}

void GPhotoSource::close()
{
    if (camera_) {
        if (initialized_) {
            gp_camera_exit(camera_, context_);
            initialized_ = false;
        }
        gp_camera_unref(camera_);
        camera_ = nullptr;
    }
    if (context_) {
        gp_context_unref(context_);
        context_ = nullptr;
    }
}

void GPhotoSource::onContextError(GPContext *, const char *text, void *data)
{
    auto *self = static_cast<GPhotoSource *>(data);
    if (self && text)
        self->lastError_ = QString::fromUtf8(text);
}

QString GPhotoSource::gpError(int code) const
{
    if (!lastError_.isEmpty())
        return lastError_;

    QString name;
    switch (code) {
    case GP_ERROR: name = QStringLiteral("GP_ERROR"); break;
    case GP_ERROR_BAD_PARAMETERS: name = QStringLiteral("GP_ERROR_BAD_PARAMETERS"); break;
    case GP_ERROR_NO_MEMORY: name = QStringLiteral("GP_ERROR_NO_MEMORY"); break;
    case GP_ERROR_LIBRARY: name = QStringLiteral("GP_ERROR_LIBRARY"); break;
    case GP_ERROR_UNKNOWN_PORT: name = QStringLiteral("GP_ERROR_UNKNOWN_PORT"); break;
    case GP_ERROR_NOT_SUPPORTED: name = QStringLiteral("GP_ERROR_NOT_SUPPORTED"); break;
    case GP_ERROR_IO: name = QStringLiteral("GP_ERROR_IO"); break;
    case GP_ERROR_TIMEOUT: name = QStringLiteral("GP_ERROR_TIMEOUT"); break;
    case GP_ERROR_IO_INIT: name = QStringLiteral("GP_ERROR_IO_INIT"); break;
    case GP_ERROR_IO_READ: name = QStringLiteral("GP_ERROR_IO_READ"); break;
    case GP_ERROR_IO_WRITE: name = QStringLiteral("GP_ERROR_IO_WRITE"); break;
    case GP_ERROR_IO_USB_FIND: name = QStringLiteral("GP_ERROR_IO_USB_FIND"); break;
    case GP_ERROR_IO_USB_CLAIM: name = QStringLiteral("GP_ERROR_IO_USB_CLAIM"); break;
    default: break;
    }
    return name.isEmpty() ? QStringLiteral("gphoto2 error %1").arg(code)
                          : QStringLiteral("%1 (%2)").arg(name).arg(code);
}

namespace {
// GVFS (gvfs-gphoto2 / gvfsd-mtp) often claims PTP/MTP devices on Linux desktops,
// causing gp_camera_init() to fail with GP_ERROR_IO_USB_CLAIM. Unmount matching
// GVFS mounts via gio and retry, mirroring raphodo/devices.py's GIO unmount path.
void unmountGvfsForCamera(const QString &portPath, const QString &model)
{
    if (portPath.isEmpty())
        return;
    const QString encodedPort = QString::fromLatin1(portPath.toUtf8().toPercentEncoding());
    const QString encodedBrackets =
        QString::fromLatin1((QStringLiteral("[") + portPath + QStringLiteral("]")).toUtf8().toPercentEncoding());

    QStringList locations;
    QProcess list;
    list.start(QStringLiteral("gio"), {QStringLiteral("mount"), QStringLiteral("-l")});
    if (list.waitForStarted(2000) && list.waitForFinished(4000)) {
        const QString out = QString::fromLocal8Bit(list.readAllStandardOutput())
                            + QString::fromLocal8Bit(list.readAllStandardError());
        for (const QString &line : out.split(QLatin1Char('\n'))) {
            const int arrow = line.indexOf(QStringLiteral("->"));
            if (arrow < 0)
                continue;
            QString uri = line.mid(arrow + 2).trimmed();
            const int space = uri.indexOf(QLatin1Char(' '));
            if (space > 0)
                uri = uri.left(space);
            if (uri.isEmpty())
                continue;
            const bool matchesPort =
                uri.contains(portPath, Qt::CaseInsensitive)
                || uri.contains(encodedPort, Qt::CaseInsensitive)
                || uri.contains(encodedBrackets, Qt::CaseInsensitive);
            const bool matchesModel =
                !model.isEmpty() && line.contains(model, Qt::CaseInsensitive)
                && (uri.startsWith(QLatin1String("gphoto2:"))
                    || uri.startsWith(QLatin1String("mtp:")));
            if (matchesPort || matchesModel)
                locations.append(uri);
        }
    }

    const QString plainGPhoto = QStringLiteral("gphoto2://[%1]/").arg(portPath);
    const QString plainMtp = QStringLiteral("mtp://[%1]/").arg(portPath);
    for (const QString &candidate : {plainGPhoto, plainMtp}) {
        if (!locations.contains(candidate))
            locations.append(candidate);
    }

    for (const QString &uri : locations) {
        QProcess p;
        p.start(QStringLiteral("gio"),
                {QStringLiteral("mount"), QStringLiteral("-u"), QStringLiteral("-f"), uri});
        if (p.waitForStarted(2000))
            p.waitForFinished(5000);
    }
}
} // namespace

void GPhotoSource::enableLogging()
{
    if (gphotoLogId < 0)
        gphotoLogId = gp_log_add_func(GP_LOG_VERBOSE, &onGPhotoLog, nullptr);
}

QString GPhotoSource::makeUri(const QString &model, const QString &portPath)
{
    const QByteArray portEnc = portPath.toUtf8().toPercentEncoding();
    const QByteArray modelEnc = model.toUtf8().toPercentEncoding();
    return QStringLiteral("gphoto2://%1/%2")
        .arg(QString::fromLatin1(portEnc), QString::fromLatin1(modelEnc));
}

QVector<DeviceInfo> GPhotoSource::discover()
{
    QVector<DeviceInfo> devices;
    GPContext *ctx = gp_context_new();
    if (!ctx)
        return devices;

    CameraList *list = nullptr;
    if (gp_list_new(&list) < 0) {
        gp_context_unref(ctx);
        return devices;
    }

    if (gp_camera_autodetect(list, ctx) >= 0) {
        const int count = gp_list_count(list);
        for (int i = 0; i < count; ++i) {
            const char *model = nullptr;
            const char *port = nullptr;
            if (gp_list_get_name(list, i, &model) < 0 || gp_list_get_value(list, i, &port) < 0)
                continue;

            DeviceInfo info;
            info.model = QString::fromLocal8Bit(model ? model : "");
            info.displayName = info.model;
            info.kind = DeviceKind::Camera;
            info.uri = makeUri(info.model, QString::fromLocal8Bit(port ? port : ""));
            devices.push_back(std::move(info));
        }
    }

    gp_list_unref(list);
    gp_context_unref(ctx);
    return devices;
}

Result<std::unique_ptr<GPhotoSource>> GPhotoSource::createFromUri(const QString &uri)
{
    const QString prefix = QStringLiteral("gphoto2://");
    if (!uri.startsWith(prefix))
        return Result<std::unique_ptr<GPhotoSource>>::failure(
            QStringLiteral("Not a gphoto2 URI: %1").arg(uri));

    const QString rest = uri.mid(prefix.size());
    const qsizetype slash = rest.indexOf(QLatin1Char('/'));
    if (slash <= 0)
        return Result<std::unique_ptr<GPhotoSource>>::failure(
            QStringLiteral("Malformed gphoto2 URI: %1").arg(uri));

    const QString port = QString::fromUtf8(QByteArray::fromPercentEncoding(rest.left(slash).toUtf8()));
    const QString model = QString::fromUtf8(QByteArray::fromPercentEncoding(rest.mid(slash + 1).toUtf8()));
    return openCamera(model, port);
}

Result<std::unique_ptr<GPhotoSource>> GPhotoSource::openCamera(const QString &model, const QString &portPath)
{
    auto self = std::unique_ptr<GPhotoSource>(new GPhotoSource);
    self->context_ = gp_context_new();
    if (!self->context_)
        return Result<std::unique_ptr<GPhotoSource>>::failure(QStringLiteral("gp_context_new failed"));
    gp_context_set_error_func(self->context_, &GPhotoSource::onContextError, self.get());

    if (gp_camera_new(&self->camera_) < 0 || !self->camera_) {
        self->close();
        return Result<std::unique_ptr<GPhotoSource>>::failure(QStringLiteral("gp_camera_new failed"));
    }

    // Bind port by matching the port path (e.g. "usb:001,005").
    GPPortInfoList *portList = nullptr;
    bool portSet = false;
    if (gp_port_info_list_new(&portList) >= 0 && portList) {
        if (gp_port_info_list_load(portList) >= 0) {
            const int n = gp_port_info_list_count(portList);
            const QByteArray wanted = portPath.toUtf8();
            for (int i = 0; i < n; ++i) {
                GPPortInfo info = nullptr;
                if (gp_port_info_list_get_info(portList, i, &info) < 0 || !info)
                    continue;
                char *path = nullptr;
                gp_port_info_get_path(info, &path);
                // libgphoto2 returns a pointer into GPPortInfo; caller must not free it.
                const bool match = path && wanted == QByteArray(path);
                if (match) {
                    gp_camera_set_port_info(self->camera_, info);
                    portSet = true;
                    break;
                }
            }
        }
        gp_port_info_list_free(portList);
    }
    if (!portSet) {
        const QString err = self->gpError(GP_ERROR_UNKNOWN_PORT);
        self->close();
        return Result<std::unique_ptr<GPhotoSource>>::failure(
            QStringLiteral("Camera port %1 not found (%2)").arg(portPath, err));
    }

    // Bind camera abilities by model.
    CameraAbilitiesList *al = nullptr;
    bool abilitiesSet = false;
    if (gp_abilities_list_new(&al) >= 0 && al) {
        if (gp_abilities_list_load(al, self->context_) >= 0) {
            const QByteArray modelUtf8 = model.toUtf8();
            const int idx = gp_abilities_list_lookup_model(al, modelUtf8.constData());
            if (idx >= 0) {
                CameraAbilities abilities{};
                if (gp_abilities_list_get_abilities(al, idx, &abilities) >= 0)
                    abilitiesSet = (gp_camera_set_abilities(self->camera_, abilities) >= 0);
            }
        }
        gp_abilities_list_free(al);
    }
    if (!abilitiesSet) {
        self->close();
        return Result<std::unique_ptr<GPhotoSource>>::failure(
            QStringLiteral("Camera model '%1' is not supported by libgphoto2 abilities").arg(model));
    }

    // Note: GP_ERROR_IO_USB_CLAIM means desktop GVFS/KIO has mounted the MTP device.
    // Unmount via GIO and retry once, then retry again after a short settle delay.
    self->lastError_.clear();
    int rc = gp_camera_init(self->camera_, self->context_);
    if (rc < 0) {
        const QString firstError = self->gpError(rc);
        unmountGvfsForCamera(portPath, model);
        QThread::msleep(800);
        self->lastError_.clear();
        rc = gp_camera_init(self->camera_, self->context_);
        if (rc < 0) {
            const QString err = self->gpError(rc);
            self->close();
            return Result<std::unique_ptr<GPhotoSource>>::failure(
                QStringLiteral("Failed to initialize camera '%1': %2%3")
                    .arg(model, firstError,
                         err.isEmpty() || err == firstError ? QString()
                                                           : QStringLiteral(" (after unmount: ") + err + QLatin1Char(')')));
        }
    }

    self->initialized_ = true;
    self->info_.uri = makeUri(model, portPath);
    self->info_.model = model;
    self->info_.displayName = model;
    self->info_.kind = DeviceKind::Camera;

    // Query camera storage capacity/free space for the device card storage bar.
    CameraStorageInformation *sifs = nullptr;
    int nrofs = 0;
    self->lastError_.clear();
    if (gp_camera_get_storageinfo(self->camera_, &sifs, &nrofs, self->context_) >= 0 && sifs) {
        qint64 total = 0;
        qint64 freeBytes = 0;
        bool haveTotal = false;
        bool haveFree = false;
        for (int i = 0; i < nrofs; ++i) {
            const CameraStorageInformation &si = sifs[i];
            if (si.fields & GP_STORAGEINFO_MAXCAPACITY) {
                total += static_cast<qint64>(si.capacitykbytes) * 1024;
                haveTotal = true;
            }
            if (si.fields & GP_STORAGEINFO_FREESPACEKBYTES) {
                freeBytes += static_cast<qint64>(si.freekbytes) * 1024;
                haveFree = true;
            }
        }
        if (haveTotal && total > 0) {
            self->info_.capacityBytes = total;
            self->info_.freeBytes = haveFree ? freeBytes : -1;
        }
        free(sifs);
    }

    return Result<std::unique_ptr<GPhotoSource>>::success(std::move(self));
}

Result<QStringList> GPhotoSource::listSubfolders(const QString &folder) const
{
    CameraList *list = nullptr;
    if (gp_list_new(&list) < 0 || !list)
        return Result<QStringList>::failure(QStringLiteral("Out of memory listing folders"));

    lastError_.clear();
    const QByteArray folderUtf8 = folder.toUtf8();
    const int rc = gp_camera_folder_list_folders(camera_, folderUtf8.constData(), list, context_);
    if (rc < 0) {
        const QString err = gpError(rc);
        gp_list_unref(list);
        return Result<QStringList>::failure(
            QStringLiteral("Cannot list folders in %1: %2").arg(folder, err));
    }

    QStringList folders;
    const int count = gp_list_count(list);
    for (int i = 0; i < count; ++i) {
        const char *name = nullptr;
        if (gp_list_get_name(list, i, &name) == 0 && name)
            folders.push_back(QString::fromLocal8Bit(name));
    }
    gp_list_unref(list);
    return Result<QStringList>::success(std::move(folders));
}

bool GPhotoSource::isIgnoredName(const QString &name, const ScanOptions &options) const
{
    return isIgnoredPath(QString(), name, options);
}

Status GPhotoSource::findTargets(const QString &current,
                                 int depth,
                                 const ScanOptions &options,
                                 QStringList &targets,
                                 const std::atomic_bool &cancelled) const
{
    if (cancelled.load(std::memory_order_relaxed))
        return Status::cancelled();
    if (depth > 4)
        return Status::success();

    auto subs = listSubfolders(current);
    if (!subs.ok())
        return Status::success(); // inaccessible/virtual MTP folder: skip, don't abort scan

    QSet<QString> wanted;
    for (const QString &f : options.foldersToScan)
        wanted.insert(f.toCaseFolded());

    for (const QString &name : *subs.value) {
        if (isIgnoredName(name, options))
            continue;
        const QString full = joinCameraPath(current, name);
        if (wanted.contains(name.toCaseFolded())) {
            if (!targets.contains(full))
                targets.push_back(full);
            continue;
        }
        Status st = findTargets(full, depth + 1, options, targets, cancelled);
        if (!st.ok())
            return st;
    }
    return Status::success();
}

Status GPhotoSource::walkCameraFolder(const QString &startFolder,
                                      const ScanOptions &options,
                                      QVector<RemoteFile> &out,
                                      const std::atomic_bool &cancelled) const
{
    QStringList stack{startFolder};

    while (!stack.isEmpty()) {
        if (cancelled.load(std::memory_order_relaxed))
            return Status::cancelled();

        const QString folder = stack.takeLast();
        const QByteArray folderUtf8 = folder.toUtf8();

        CameraList *files = nullptr;
        if (gp_list_new(&files) < 0 || !files)
            return Status::failure(QStringLiteral("Out of memory listing camera files"));

        lastError_.clear();
        int rc = gp_camera_folder_list_files(camera_, folderUtf8.constData(), files, context_);
        if (rc < 0) {
            gp_list_unref(files);
            continue; // skip unreadable/virtual folder rather than failing the whole scan
        }

        const QString sub = folder == QLatin1String("/") ? QString{} : folder.mid(1);
        const int count = gp_list_count(files);
        bool hasNoMedia = false;
        for (int i = 0; i < count; ++i) {
            const char *checkName = nullptr;
            if (gp_list_get_name(files, i, &checkName) == 0 && checkName
                && qstrcmp(checkName, ".nomedia") == 0) {
                hasNoMedia = true;
                break;
            }
        }
        if (hasNoMedia) {
            gp_list_unref(files);
            continue;
        }
        for (int i = 0; i < count; ++i) {
            if (cancelled.load(std::memory_order_relaxed)) {
                gp_list_unref(files);
                return Status::cancelled();
            }

            const char *rawName = nullptr;
            if (gp_list_get_name(files, i, &rawName) < 0 || !rawName)
                continue;
            const QString name = QString::fromLocal8Bit(rawName);
            const QString ext = extractExtension(name);

            // Skip non-media junk (Thumbs.db, etc.) before spending a USB roundtrip on get_info.
            if (!fileKindForExtension(ext).has_value()
                && sidecarKindForExtension(ext) == SidecarKind::None) {
                if (options.includeUnhandledFiles) {
                    RemoteFile entry;
                    entry.id = joinCameraPath(folder, name);
                    entry.name = name;
                    entry.subfolder = sub;
                    entry.size = -1;
                    out.push_back(std::move(entry));
                }
                continue;
            }

            CameraFileInfo info{};
            lastError_.clear();
            const QByteArray nameUtf8 = name.toUtf8();
            rc = gp_camera_file_get_info(camera_, folderUtf8.constData(),
                                         nameUtf8.constData(), &info, context_);
            if (rc < 0)
                continue; // Unreadable file entry; skipped rather than aborting whole scan

            RemoteFile entry;
            entry.id = joinCameraPath(folder, name);
            entry.name = name;
            entry.subfolder = sub;
            entry.size = (info.file.fields & GP_FILE_INFO_SIZE) ? static_cast<qint64>(info.file.size) : -1;
            if ((info.file.fields & GP_FILE_INFO_MTIME) && info.file.mtime > 0)
                entry.mtime = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(info.file.mtime), QTimeZone::utc());
            out.push_back(std::move(entry));
        }
        gp_list_unref(files);

        auto subs = listSubfolders(folder);
        if (!subs.ok())
            continue;
        for (const QString &subName : *subs.value) {
            if (!isIgnoredName(subName, options))
                stack.push_back(joinCameraPath(folder, subName));
        }
    }
    return Status::success();
}

Result<QVector<RemoteFile>> GPhotoSource::listFiles(const ScanOptions &options,
                                                    const std::atomic_bool &cancelled) const
{
    QVector<RemoteFile> out;
    if (options.foldersToScan.isEmpty()) {
        Status st = walkCameraFolder(QStringLiteral("/"), options, out, cancelled);
        if (!st.ok())
            return st.isCancelled ? Result<QVector<RemoteFile>>::cancelled()
                                  : Result<QVector<RemoteFile>>::failure(st.error);
        return Result<QVector<RemoteFile>>::success(std::move(out));
    }

    QStringList targets;
    Status st = findTargets(QStringLiteral("/"), 0, options, targets, cancelled);
    if (!st.ok())
        return st.isCancelled ? Result<QVector<RemoteFile>>::cancelled()
                              : Result<QVector<RemoteFile>>::failure(st.error);

    // Fallback: never silently miss photos on cameras with unusual directory layouts.
    if (targets.isEmpty())
        targets.push_back(QStringLiteral("/"));

    for (const QString &target : targets) {
        // Skip targets nested inside another target already being walked.
        bool nested = false;
        for (const QString &other : targets) {
            if (other != target && target.startsWith(other + QLatin1Char('/'))) {
                nested = true;
                break;
            }
        }
        if (nested)
            continue;

        st = walkCameraFolder(target, options, out, cancelled);
        if (!st.ok())
            return st.isCancelled ? Result<QVector<RemoteFile>>::cancelled()
                                  : Result<QVector<RemoteFile>>::failure(st.error);
    }

    return Result<QVector<RemoteFile>>::success(std::move(out));
}

Result<QByteArray> GPhotoSource::thumbnailData(const RemoteFile &file,
                                              const std::atomic_bool &cancelled) const
{
    if (cancelled.load(std::memory_order_relaxed))
        return Result<QByteArray>::cancelled();
    if (!camera_)
        return Result<QByteArray>::failure(QStringLiteral("Camera is not open"));

    const qsizetype slash = file.id.lastIndexOf(QLatin1Char('/'));
    if (slash < 0)
        return Result<QByteArray>::failure(QStringLiteral("Invalid gphoto2 file id: %1").arg(file.id));
    const QString folder = slash == 0 ? QStringLiteral("/") : file.id.left(slash);
    const QString name = file.id.mid(slash + 1);

    CameraFile *cameraFile = nullptr;
    if (gp_file_new(&cameraFile) < 0 || !cameraFile)
        return Result<QByteArray>::failure(QStringLiteral("Cannot allocate camera file"));

    lastError_.clear();
    const QByteArray folderUtf8 = folder.toUtf8();
    const QByteArray nameUtf8 = name.toUtf8();
    const int rc = gp_camera_file_get(camera_, folderUtf8.constData(), nameUtf8.constData(),
                                      GP_FILE_TYPE_PREVIEW, cameraFile, context_);
    if (rc < 0) {
        const QString err = gpError(rc);
        gp_file_unref(cameraFile);
        return Result<QByteArray>::failure(
            QStringLiteral("Cannot read preview for %1: %2").arg(file.id, err));
    }

    const char *data = nullptr;
    unsigned long size = 0;
    gp_file_get_data_and_size(cameraFile, &data, &size);
    QByteArray out;
    if (data && size > 0)
        out = QByteArray(data, static_cast<qsizetype>(size));
    gp_file_unref(cameraFile);
    if (out.isEmpty())
        return Result<QByteArray>::failure(QStringLiteral("Empty preview for %1").arg(file.id));
    return Result<QByteArray>::success(std::move(out));
}

Status GPhotoSource::removeFile(const RemoteFile &file)
{
    if (!camera_ || !initialized_)
        return Status::failure(QStringLiteral("Camera is not open"));
    const qsizetype slash = file.id.lastIndexOf(QLatin1Char('/'));
    if (slash < 0)
        return Status::failure(QStringLiteral("Invalid gphoto2 file id: %1").arg(file.id));
    const QString folder = slash == 0 ? QStringLiteral("/") : file.id.left(slash);
    const QString name = file.id.mid(slash + 1);
    lastError_.clear();
    const int rc = gp_camera_file_delete(camera_, folder.toUtf8().constData(),
                                         name.toUtf8().constData(), context_);
    if (rc < 0)
        return Status::failure(QStringLiteral("Cannot delete %1 from camera: %2")
                                   .arg(file.id, gpError(rc)));
    return Status::success();
}

Result<qint64> GPhotoSource::readChunk(const QString &fileId,
                                       qint64 offset,
                                       char *buffer,
                                       qint64 maxBytes) const
{
    if (offset < 0 || maxBytes <= 0)
        return Result<qint64>::failure(QStringLiteral("Invalid read offset/size"));

    const qsizetype slash = fileId.lastIndexOf(QLatin1Char('/'));
    if (slash < 0)
        return Result<qint64>::failure(QStringLiteral("Invalid gphoto2 file id: %1").arg(fileId));

    const QString folder = slash == 0 ? QStringLiteral("/") : fileId.left(slash);
    const QString name = fileId.mid(slash + 1);

    uint64_t size = static_cast<uint64_t>(maxBytes);
    lastError_.clear();
    const int rc = gp_camera_file_read(camera_,
                                       folder.toUtf8().constData(),
                                       name.toUtf8().constData(),
                                       GP_FILE_TYPE_NORMAL,
                                       static_cast<uint64_t>(offset),
                                       buffer,
                                       &size,
                                       context_);
    if (rc < 0)
        return Result<qint64>::failure(QStringLiteral("gphoto2 read %1 failed: %2").arg(fileId, gpError(rc)));

    return Result<qint64>::success(static_cast<qint64>(size));
}
