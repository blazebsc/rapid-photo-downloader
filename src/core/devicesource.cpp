#include "core/devicesource.h"

#include <optional>

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>

bool isIgnoredPath(const QString &subfolder, const QString &name, const ScanOptions &options)
{
    const QString path = subfolder.isEmpty() ? name : subfolder + QLatin1Char('/') + name;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (part.startsWith(QLatin1String(".Trash"), Qt::CaseInsensitive))
            return true;
    }
    if (options.ignoredPaths.isEmpty()
        || (options.ignoredPaths.size() == 1 && options.ignoredPaths.first().isEmpty())) {
        return false;
    }
    if (options.useRegexIgnoredPaths) {
        for (const QString &pattern : options.ignoredPaths) {
            if (pattern.isEmpty())
                continue;
            QRegularExpression re(pattern);
            if (!re.isValid())
                continue;
            if (re.match(QLatin1Char('/') + path).hasMatch()
                || re.match(name).hasMatch())
                return true;
        }
        return false;
    }
    const QString withSlash = QLatin1Char('/') + path;
    for (const QString &ignored : options.ignoredPaths) {
        if (ignored.isEmpty())
            continue;
        QString needle = ignored;
        if (!needle.startsWith(QLatin1Char('/')))
            needle.prepend(QLatin1Char('/'));
        if (withSlash.endsWith(needle, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

namespace {
bool isIgnoredFolder(const QString &subfolder, const ScanOptions &options)
{
    return isIgnoredPath(QString(), subfolder, options);
}

QString baseNameOf(const QString &fileName)
{
    const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? fileName.left(dot) : fileName;
}

std::optional<RemoteFile> pickSidecar(const QVector<RemoteFile> &entries,
                                      const QStringList &preferredLowerExts)
{
    for (const QString &ext : preferredLowerExts) {
        for (const RemoteFile &entry : entries) {
            if (extractExtension(entry.name) == ext)
                return entry;
        }
    }
    return std::nullopt;
}

const QVector<RemoteFile> *sidecarList(const QHash<SidecarKind, QVector<RemoteFile>> &group,
                                       SidecarKind kind)
{
    const auto it = group.constFind(kind);
    return it == group.constEnd() ? nullptr : &it.value();
}
} // namespace

Result<QVector<DeviceFile>> DeviceSource::scan(const ScanOptions &options,
                                               const std::atomic_bool &cancelled,
                                               ScanExtras *extras) const
{
    auto listed = listFiles(options, cancelled);
    if (!listed.ok()) {
        if (listed.isCancelled)
            return Result<QVector<DeviceFile>>::cancelled();
        return Result<QVector<DeviceFile>>::failure(listed.error);
    }

    using SidecarGroup = QHash<SidecarKind, QVector<RemoteFile>>;
    QHash<QString, SidecarGroup> sidecars;
    QVector<RemoteFile> media;

    for (const RemoteFile &entry : *listed.value) {
        if (!entry.subfolder.isEmpty() && isIgnoredFolder(entry.subfolder, options))
            continue;
        const QString ext = extractExtension(entry.name);
        const auto kindForExt = fileKindForExtension(ext);
        if (kindForExt.has_value()) {
            if (options.ignoreOtherPhotoTypes && extensionType(ext) == ExtensionType::OtherPhoto)
                continue;
            media.push_back(entry);
        } else if (const SidecarKind sidecarKind = sidecarKindForExtension(ext);
                   sidecarKind != SidecarKind::None) {
            const QString key = entry.subfolder + QLatin1Char('\n') + baseNameOf(entry.name).toCaseFolded();
            sidecars[key][sidecarKind].push_back(entry);
        } else if (extras) {
            extras->unhandledFiles.append(entry.sourcePath());
        }
    }

    QVector<DeviceFile> files;
    files.reserve(media.size());
    for (const RemoteFile &entry : media) {
        if (entry.size <= 0) {
            if (extras)
                extras->zeroLengthFiles.append(entry.sourcePath());
            continue; // Zero-length files are never downloaded (scan.py rule)
        }

        if (cancelled.load(std::memory_order_relaxed))
            return Result<QVector<DeviceFile>>::cancelled();

        DeviceFile file;
        static_cast<RemoteFile &>(file) = entry;
        const QString ext = extractExtension(entry.name);
        file.kind = *fileKindForExtension(ext);
        file.extType = extensionType(ext);

        const QString key = entry.subfolder + QLatin1Char('\n') + baseNameOf(entry.name).toCaseFolded();
        const auto groupIt = sidecars.constFind(key);
        if (groupIt != sidecars.constEnd()) {
            if (const auto *list = sidecarList(*groupIt, SidecarKind::Xmp))
                file.xmp = pickSidecar(*list, {QStringLiteral("xmp")});
            if (const auto *list = sidecarList(*groupIt, SidecarKind::Audio))
                file.audio = pickSidecar(*list, {QStringLiteral("wav"), QStringLiteral("mp3")});
            if (const auto *list = sidecarList(*groupIt, SidecarKind::Log))
                file.log = pickSidecar(*list, {QStringLiteral("log")});
            if (file.kind == FileKind::Video) {
                if (const auto *list = sidecarList(*groupIt, SidecarKind::Thumbnail))
                    file.thumb = pickSidecar(*list, {QStringLiteral("thm")});
            }
        }
        files.push_back(std::move(file));
    }
    return Result<QVector<DeviceFile>>::success(std::move(files));
}

Result<QByteArray> DeviceSource::readRange(const RemoteFile &file, qint64 offset, qint64 length,
                                           const std::atomic_bool &cancelled) const
{
    if (offset < 0 || length <= 0)
        return Result<QByteArray>::failure(QStringLiteral("Invalid read range"));

    QByteArray out;
    out.reserve(static_cast<qsizetype>(qMin<qint64>(length, 4 * 1024 * 1024)));
    QByteArray buffer(static_cast<qsizetype>(qMin<qint64>(length, 256 * 1024)), Qt::Uninitialized);
    qint64 done = 0;
    while (done < length) {
        if (cancelled.load(std::memory_order_relaxed))
            return Result<QByteArray>::cancelled();
        const qint64 want = qMin<qint64>(buffer.size(), length - done);
        auto chunk = readChunk(file.id, offset + done, buffer.data(), want);
        if (!chunk.ok()) {
            if (chunk.isCancelled)
                return Result<QByteArray>::cancelled();
            return Result<QByteArray>::failure(chunk.error);
        }
        const qint64 got = *chunk.value;
        if (got <= 0)
            break;
        out.append(buffer.constData(), static_cast<qsizetype>(got));
        done += got;
    }
    return Result<QByteArray>::success(std::move(out));
}

Result<QVector<DeviceFile>> DeviceSource::relocateFiles(QVector<DeviceFile> files,
                                                       const ScanOptions &options,
                                                       const std::atomic_bool &cancelled) const
{
    if (files.isEmpty())
        return Result<QVector<DeviceFile>>::success(std::move(files));

    auto freshResult = scan(options, cancelled);
    if (!freshResult.ok())
        return freshResult;

    QVector<DeviceFile> fresh = std::move(*freshResult.value);
    QVector<bool> used(fresh.size(), false);
    QVector<int> matched(files.size(), -1);

    auto timeCompatible = [](const RemoteFile &a, const RemoteFile &b) {
        if (!a.mtime.isValid() || !b.mtime.isValid())
            return true;
        return qAbs(a.mtime.toSecsSinceEpoch() - b.mtime.toSecsSinceEpoch()) <= 2;
    };
    auto sizeCompatible = [](const RemoteFile &a, const RemoteFile &b) {
        return a.size <= 0 || b.size <= 0 || a.size == b.size;
    };

    // Pass 1: same subfolder/name (folder paths generally stay stable for MTP/PTP).
    for (qsizetype i = 0; i < files.size(); ++i) {
        for (qsizetype j = 0; j < fresh.size(); ++j) {
            if (used[j])
                continue;
            if (fresh[j].sourcePath() == files[i].sourcePath()
                && sizeCompatible(files[i], fresh[j]) && timeCompatible(files[i], fresh[j])) {
                matched[i] = static_cast<int>(j);
                used[j] = true;
                break;
            }
        }
    }
    // Pass 2: filename match when folder paths changed (libgphoto2/iOS rescan behaviour).
    for (qsizetype i = 0; i < files.size(); ++i) {
        if (matched[i] >= 0)
            continue;
        int best = -1;
        int bestScore = 0;
        bool ambiguous = false;
        for (qsizetype j = 0; j < fresh.size(); ++j) {
            if (used[j])
                continue;
            if (fresh[j].name.compare(files[i].name, Qt::CaseInsensitive) != 0)
                continue;
            if (!sizeCompatible(files[i], fresh[j]) || !timeCompatible(files[i], fresh[j]))
                continue;
            int score = 1;
            if (files[i].size > 0 && fresh[j].size == files[i].size)
                score += 2;
            if (files[i].mtime.isValid() && fresh[j].mtime.isValid())
                score += 2;
            if (fresh[j].kind == files[i].kind)
                score += 1;
            if (score > bestScore) {
                best = static_cast<int>(j);
                bestScore = score;
                ambiguous = false;
            } else if (score == bestScore) {
                ambiguous = true;
            }
        }
        if (best >= 0 && (!ambiguous || bestScore >= 4)) {
            matched[i] = best;
            used[best] = true;
        }
    }

    for (qsizetype i = 0; i < files.size(); ++i) {
        const int j = matched[i];
        if (j < 0)
            continue;
        const DeviceFile &current = fresh[j];
        files[i].id = current.id;
        files[i].xmp = current.xmp;
        files[i].audio = current.audio;
        files[i].thumb = current.thumb;
        files[i].log = current.log;
    }
    return Result<QVector<DeviceFile>>::success(std::move(files));
}

Result<QByteArray> DeviceSource::download(const RemoteFile &file,
                                          const QString &destPath,
                                          const std::atomic_bool &cancelled,
                                          bool verifyMd5,
                                          qint64 chunkSize,
                                          ProgressFn onProgress,
                                          const std::atomic_bool *paused) const
{
    if (chunkSize <= 0)
        chunkSize = 1024 * 1024;

    if (!QDir().mkpath(QFileInfo(destPath).absolutePath()))
        return Result<QByteArray>::failure(
            QStringLiteral("Cannot create destination folder for %1").arg(destPath));

    QSaveFile out(destPath);
    if (!out.open(QIODevice::WriteOnly))
        return Result<QByteArray>::failure(QStringLiteral("Cannot open destination %1: %2")
                                               .arg(destPath, out.errorString()));

    QByteArray buffer(static_cast<qsizetype>(qMin<qint64>(chunkSize, 8 * 1024 * 1024)), Qt::Uninitialized);
    QCryptographicHash hash(QCryptographicHash::Md5);

    qint64 totalRead = 0;
    while (file.size < 0 || totalRead < file.size) {
        while (paused && paused->load(std::memory_order_relaxed)) {
            if (cancelled.load(std::memory_order_relaxed)) {
                out.cancelWriting();
                return Result<QByteArray>::cancelled();
            }
            QThread::msleep(50);
        }
        if (cancelled.load(std::memory_order_relaxed)) {
            out.cancelWriting();
            return Result<QByteArray>::cancelled();
        }

        const qint64 want = file.size < 0 ? buffer.size()
                                          : qMin<qint64>(buffer.size(), file.size - totalRead);
        auto chunk = readChunk(file.id, totalRead, buffer.data(), want);
        if (!chunk.ok()) {
            out.cancelWriting();
            if (chunk.isCancelled)
                return Result<QByteArray>::cancelled();
            return Result<QByteArray>::failure(QStringLiteral("Read failed for %1 at byte %2: %3")
                                                   .arg(file.sourcePath())
                                                   .arg(totalRead)
                                                   .arg(chunk.error));
        }

        const qint64 got = *chunk.value;
        if (got <= 0)
            break; // EOF

        if (out.write(buffer.constData(), got) != got) {
            const QString err = out.errorString();
            out.cancelWriting();
            return Result<QByteArray>::failure(QStringLiteral("Write failed for %1: %2").arg(destPath, err));
        }

        if (verifyMd5)
            hash.addData(QByteArrayView(buffer.constData(), got));

        totalRead += got;
        if (onProgress)
            onProgress(totalRead, file.size);
    }

    if (file.size >= 0 && totalRead != file.size) {
        out.cancelWriting();
        return Result<QByteArray>::failure(QStringLiteral("Size mismatch for %1: got %2 of %3 bytes")
                                               .arg(file.sourcePath())
                                               .arg(totalRead)
                                               .arg(file.size));
    }

    if (!out.commit())
        return Result<QByteArray>::failure(QStringLiteral("Failed to finalize %1: %2")
                                               .arg(destPath, out.errorString()));

    // Preserve device modification time (best-effort, like copy_camera_file_metadata in copyfiles.py).
    if (file.mtime.isValid()) {
        QFile dst(destPath);
        if (dst.open(QIODevice::ReadWrite))
            dst.setFileTime(file.mtime, QFileDevice::FileModificationTime);
    }

    return Result<QByteArray>::success(verifyMd5 ? hash.result().toHex() : QByteArray{});
}
