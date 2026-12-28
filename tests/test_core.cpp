#include <atomic>
#include <cstdio>
#include <cstring>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrl>

#include "core/devicefactory.h"
#include "core/filetypes.h"
#include "source/filesystemsource.h"

// CHECK stays active in Release builds (unlike assert() under NDEBUG).
#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "CHECK failed at line %d: %s\n", __LINE__, #cond);    \
            return false;                                                             \
        }                                                                             \
    } while (0)

namespace {

bool writeFile(const QString &path, const QByteArray &data, qint64 mtimeSecs = -1)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        return false;
    f.flush(); // Flush buffered bytes before setting mtime, else close() writes bump mtime again
    if (mtimeSecs >= 0 && !f.setFileTime(QDateTime::fromSecsSinceEpoch(mtimeSecs, QTimeZone::utc()),
                                        QFileDevice::FileModificationTime))
        return false;
    f.close();
    return true;
}

RemoteFile makeRemote(const QString &id, const QString &name, qint64 size)
{
    RemoteFile r;
    r.id = id;
    r.name = name;
    r.size = size;
    r.mtime = QDateTime::fromSecsSinceEpoch(1700000000, QTimeZone::utc());
    return r;
}

bool testFileTypes()
{
    CHECK(extractExtension(QStringLiteral("IMG_1.CR2")) == QStringLiteral("cr2"));
    CHECK(extractExtension(QStringLiteral("/a/b/Video.MP4")) == QStringLiteral("mp4"));
    CHECK(extractExtension(QStringLiteral(".bashrc")).isEmpty());
    CHECK(extractExtension(QStringLiteral(".foo.bar")) == QStringLiteral("bar"));
    CHECK(extractExtension(QStringLiteral("noext")).isEmpty());
    CHECK(extractExtension(QStringLiteral("foo.")).isEmpty());

    CHECK(fileKindForExtension(QStringLiteral("cr3")) == FileKind::Photo);
    CHECK(fileKindForExtension(QStringLiteral("heic")) == FileKind::Photo);
    CHECK(fileKindForExtension(QStringLiteral("tiff")) == FileKind::Photo);
    CHECK(fileKindForExtension(QStringLiteral("braw")) == FileKind::Video);
    CHECK(fileKindForExtension(QStringLiteral("xmp")) == std::nullopt);
    CHECK(fileKindForExtension(QStringLiteral("wav")) == std::nullopt);
    CHECK(fileKindForExtension(QStringLiteral("thm")) == std::nullopt);

    CHECK(sidecarKindForExtension(QStringLiteral("WAV")) == SidecarKind::Audio);
    CHECK(sidecarKindForExtension(QStringLiteral("MP3")) == SidecarKind::Audio);
    CHECK(sidecarKindForExtension(QStringLiteral("THM")) == SidecarKind::Thumbnail);
    CHECK(sidecarKindForExtension(QStringLiteral("LOG")) == SidecarKind::Log);
    return true;
}

bool testScanAndDownload()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString root = tmp.path();

    QByteArray photoBytes(5000, Qt::Uninitialized);
    for (int i = 0; i < photoBytes.size(); ++i)
        photoBytes[i] = static_cast<char>((i * 37) & 0xff);
    QByteArray videoBytes(8192, '\x7f');

    const qint64 mtime = 1700000000;
    CHECK(writeFile(root + QStringLiteral("/DCIM/100CANON/IMG_0001.CR2"), photoBytes, mtime));
    CHECK(writeFile(root + QStringLiteral("/DCIM/100CANON/img_0001.XMP"), "<x:xmpmeta/>"));
    CHECK(writeFile(root + QStringLiteral("/DCIM/100CANON/IMG_0001.THM"), "photo-thm-ignored"));
    CHECK(writeFile(root + QStringLiteral("/DCIM/100CANON/VID_0002.MP4"), videoBytes, mtime));
    CHECK(writeFile(root + QStringLiteral("/DCIM/100CANON/VID_0002.THM"), "video-thumb"));
    CHECK(writeFile(root + QStringLiteral("/DCIM/100CANON/VID_0002.LOG"), "log"));
    CHECK(writeFile(root + QStringLiteral("/DCIM/100CANON/VID_0002.WAV"), "wav-audio"));
    CHECK(writeFile(root + QStringLiteral("/DCIM/100CANON/VID_0002.mp3"), "mp3-audio"));
    CHECK(writeFile(root + QStringLiteral("/.Trash/1000/BAD.JPG"), "ignored"));
    CHECK(writeFile(root + QStringLiteral("/__MACOSX/JUNK.JPG"), "ignored"));
    CHECK(writeFile(root + QStringLiteral("/DCIM/EMPTY.CR2"), QByteArray{}));
    CHECK(writeFile(root + QStringLiteral("/Thumbs.db"), "junk"));

    FilesystemSource src(root);
    std::atomic_bool cancelled{false};
    auto scanned = src.scan(ScanOptions{}, cancelled);
    CHECK(scanned.ok());
    CHECK(scanned.value->size() == 2);

    const DeviceFile *photo = nullptr;
    const DeviceFile *video = nullptr;
    for (const DeviceFile &f : *scanned.value) {
        if (f.name == QLatin1String("IMG_0001.CR2"))
            photo = &f;
        if (f.name == QLatin1String("VID_0002.MP4"))
            video = &f;
    }
    CHECK(photo != nullptr && video != nullptr);

    CHECK(photo->kind == FileKind::Photo);
    CHECK(photo->extType == ExtensionType::Raw);
    CHECK(photo->subfolder == QStringLiteral("DCIM/100CANON"));
    CHECK(photo->size == photoBytes.size());
    CHECK(photo->mtime.toSecsSinceEpoch() == mtime);
    CHECK(photo->xmp.has_value() && photo->xmp->name == QLatin1String("img_0001.XMP"));
    CHECK(!photo->thumb.has_value()); // .THM only attaches to videos

    CHECK(video->kind == FileKind::Video);
    CHECK(video->thumb.has_value() && video->thumb->name == QLatin1String("VID_0002.THM"));
    CHECK(video->log.has_value());
    CHECK(video->audio.has_value() && video->audio->name == QLatin1String("VID_0002.WAV")); // wav before mp3

    // Full chunked download with MD5 and mtime preservation.
    const QString dest = root + QStringLiteral("/out/copied.CR2");
    qint64 lastProgress = 0;
    bool progressTotalOk = true;
    std::atomic_bool downloadCancelled{false};
    auto dl = src.download(*photo, dest, downloadCancelled, true, 512,
                           [&](qint64 done, qint64 total) {
                               lastProgress = done;
                               progressTotalOk = (total == photoBytes.size());
                           });
    CHECK(dl.ok());
    CHECK(lastProgress == photoBytes.size());
    CHECK(progressTotalOk);
    const QByteArray expectedMd5 = QCryptographicHash::hash(photoBytes, QCryptographicHash::Md5).toHex();
    CHECK(*dl.value == expectedMd5);

    QFile copied(dest);
    CHECK(copied.open(QIODevice::ReadOnly));
    CHECK(copied.readAll() == photoBytes);
    CHECK(QFileInfo(dest).lastModified().toSecsSinceEpoch() == mtime);

    // Sidecar downloads through the same RemoteFile interface.
    const QString xmpDest = root + QStringLiteral("/out/copied.xmp");
    auto xmpDl = src.download(*photo->xmp, xmpDest, downloadCancelled);
    CHECK(xmpDl.ok());
    CHECK(QFileInfo(xmpDest).exists());
    return true;
}

// In-memory DeviceSource to exercise failure/cancel paths without hardware.
class FakeSource : public DeviceSource
{
public:
    FakeSource(QByteArray data, qint64 reportedSize) : data_(std::move(data)), reportedSize_(reportedSize) {}

    DeviceInfo info() const override { return DeviceInfo{}; }

protected:
    Result<QVector<RemoteFile>> listFiles(const ScanOptions &, const std::atomic_bool &) const override
    {
        RemoteFile f;
        f.id = QStringLiteral("mem:1");
        f.name = QStringLiteral("MEM_1.CR2");
        f.size = reportedSize_;
        f.mtime = QDateTime::fromSecsSinceEpoch(1700000000, QTimeZone::utc());
        return Result<QVector<RemoteFile>>::success({f});
    }

    Result<qint64> readChunk(const QString &, qint64 offset, char *buffer, qint64 maxBytes) const override
    {
        if (offset >= data_.size())
            return Result<qint64>::success(0);
        const qint64 n = qMin<qint64>(maxBytes, data_.size() - offset);
        memcpy(buffer, data_.constData() + offset, static_cast<size_t>(n));
        return Result<qint64>::success(n);
    }

public:
    QByteArray data_;
    qint64 reportedSize_;
};

bool testDownloadGuards()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());

    // 1. Source reports more bytes than it can deliver -> must fail and leave no file.
    FakeSource shortSource(QByteArray(4096, 'a'), 8192);
    std::atomic_bool cancelled{false};
    const QString shortDest = tmp.path() + QStringLiteral("/short.CR2");
    auto shortResult = shortSource.download(makeRemote(QStringLiteral("mem:1"), QStringLiteral("MEM_1.CR2"), 8192),
                                            shortDest, cancelled, false, 1024);
    CHECK(!shortResult.ok());
    CHECK(!shortResult.isCancelled);
    CHECK(!QFileInfo::exists(shortDest));

    // 2. Cancellation mid-download -> isCancelled and no partial destination file.
    FakeSource bigSource(QByteArray(4 * 1024 * 1024, 'b'), 4 * 1024 * 1024);
    std::atomic_bool cancelNow{false};
    const QString cancelDest = tmp.path() + QStringLiteral("/cancelled.CR2");
    auto cancelResult = bigSource.download(makeRemote(QStringLiteral("mem:1"), QStringLiteral("MEM_1.CR2"), 4 * 1024 * 1024),
                                           cancelDest, cancelNow, false, 1024 * 1024,
                                           [&](qint64 done, qint64) {
                                               if (done > 0)
                                                   cancelNow.store(true);
                                           });
    CHECK(!cancelResult.ok());
    CHECK(cancelResult.isCancelled);
    CHECK(!QFileInfo::exists(cancelDest));

    // 3. Successful openDevice() roundtrip via file:// URI from discoverDevices/openDevice factory.
    auto opened = openDevice(tmp.path());
    CHECK(opened.ok());
    auto viaUri = openDevice(QUrl::fromLocalFile(tmp.path()).toString());
    CHECK(viaUri.ok());
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    const struct {
        const char *name;
        bool (*fn)();
    } tests[] = {
        {"filetypes", testFileTypes},
        {"scan_and_download", testScanAndDownload},
        {"download_guards", testDownloadGuards},
    };

    for (const auto &t : tests) {
        if (!t.fn()) {
            std::fprintf(stderr, "FAIL: %s\n", t.name);
            return 1;
        }
        std::printf("PASS: %s\n", t.name);
    }
    return 0;
}
