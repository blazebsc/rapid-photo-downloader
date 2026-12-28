#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimeZone>

#include "core/automount.h"
#include "core/backup.h"
#include "core/cache.h"
#include "core/iosutils.h"
#include "core/wslutils.h"
#include "core/controller.h"
#include "core/devicefactory.h"
#include "core/downloader.h"
#include "core/exiftoolprocess.h"
#include "core/folderspreview.h"
#include "core/history.h"
#include "core/proximity.h"
#include "core/metadata.h"
#include "core/preferences.h"
#include "core/syncrawjpeg.h"
#include "core/thumbnailer.h"

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "CHECK failed at line %d: %s\n", __LINE__, #cond);  \
            return false;                                                           \
        }                                                                           \
    } while (0)

namespace {

bool writeFile(const QString &path, const QByteArray &data, qint64 mtimeSecs = 1700000000)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        return false;
    f.flush();
    if (!f.setFileTime(QDateTime::fromSecsSinceEpoch(mtimeSecs, QTimeZone::utc()),
                       QFileDevice::FileModificationTime))
        return false;
    f.close();
    return true;
}

bool runTool(const QString &program, const QStringList &args)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForStarted(3000) || !p.waitForFinished(30000)) {
        p.kill();
        return false;
    }
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

FileMetadata sampleMetadata(const QDateTime &dateTime = QDateTime(QDate(2024, 6, 7), QTime(10, 20, 30)))
{
    FileMetadata md;
    md.dateTime = dateTime;
    md.aperture = 2.8;
    md.iso = QStringLiteral("100");
    md.exposureTime = {1, 4000, true};
    md.focalLength = 135.0;
    md.cameraMake = QStringLiteral("Canon");
    md.cameraModel = QStringLiteral("Canon EOS 5D Mark II");
    return md;
}

class RelocatingSource : public DeviceSource
{
public:
    struct Entry {
        QString folder;
        QString name;
        QByteArray data;
        qint64 mtime = 1700000100;
    };

    RelocatingSource(QString generation, QVector<Entry> entries)
        : generation_(std::move(generation))
        , entries_(std::move(entries))
    {
    }

    DeviceInfo info() const override { return DeviceInfo{}; }

    Result<QByteArray> readRangeForTest(const RemoteFile &file)
    {
        const QByteArray data = dataForId(file.id);
        if (data.isNull())
            return Result<QByteArray>::failure(QStringLiteral("unknown id %1").arg(file.id));
        return Result<QByteArray>::success(data);
    }

protected:
    Result<QVector<RemoteFile>> listFiles(const ScanOptions &,
                                          const std::atomic_bool &) const override
    {
        QVector<RemoteFile> out;
        for (const Entry &e : entries_) {
            RemoteFile file;
            file.id = generation_ + QLatin1Char('/') + e.folder + QLatin1Char('/') + e.name;
            file.name = e.name;
            file.subfolder = e.folder;
            file.size = e.data.size();
            file.mtime = QDateTime::fromSecsSinceEpoch(e.mtime, QTimeZone::utc());
            out.push_back(std::move(file));
        }
        return Result<QVector<RemoteFile>>::success(std::move(out));
    }

    Result<qint64> readChunk(const QString &fileId, qint64 offset, char *buffer,
                             qint64 maxBytes) const override
    {
        const QByteArray data = dataForId(fileId);
        if (data.isNull())
            return Result<qint64>::failure(QStringLiteral("unknown id %1").arg(fileId));
        if (offset >= data.size())
            return Result<qint64>::success(0);
        const qint64 n = qMin<qint64>(maxBytes, data.size() - offset);
        std::memcpy(buffer, data.constData() + offset, static_cast<size_t>(n));
        return Result<qint64>::success(n);
    }

private:
    QString generation_;
    QVector<Entry> entries_;

    QByteArray dataForId(const QString &id) const
    {
        const QString prefix = generation_ + QLatin1Char('/');
        if (!id.startsWith(prefix))
            return {};
        const QString rest = id.mid(prefix.size());
        for (const Entry &e : entries_) {
            if (rest == e.folder + QLatin1Char('/') + e.name)
                return e.data;
        }
        return {};
    }
};

bool testHistory()
{
    DownloadedSQL history(QStringLiteral(":memory:"));
    CHECK(history.isOpen());
    CHECK(history.count() == 0);

    history.addDownloadedFile(QStringLiteral("IMG_0001.CR2"), 12345, 1700000100.0,
                              QStringLiteral("/photos/IMG_0001.cr2"));
    CHECK(history.count() == 1);

    HistoryRecord r = history.fileDownloaded(QStringLiteral("IMG_0001.CR2"), 12345, 1700000100.0);
    CHECK(r.found);
    CHECK(r.downloadName.endsWith(QStringLiteral("IMG_0001.cr2")));

    r = history.fileDownloaded(QStringLiteral("IMG_0001.CR2"), 12345, 1700000101.0);
    CHECK(!r.found);

    // Time zone offset tolerance: stored mtime + 3600 matches query mtime.
    r = history.fileDownloaded(QStringLiteral("IMG_0001.CR2"), 12345, 1700003700.0, 60);
    CHECK(r.found);

    history.updateTable(true);
    CHECK(history.count() == 0);
    return true;
}

bool testPreferences()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString ini = tmp.path() + QStringLiteral("/rpd.ini");

    {
        Preferences prefs(ini);
        CHECK(!prefs.photoDownloadFolder().isEmpty());
        CHECK(prefs.photoSubfolder() == NameGenerator::defaultSubfolderPrefs(FileKind::Photo));
        CHECK(prefs.videoRename() == NameGenerator::defaultRenamePrefs(FileKind::Video));
        CHECK(prefs.conflictResolution() == static_cast<int>(ConflictResolution::Skip));
        CHECK(prefs.storedSequenceNo() == 0);
        CHECK(prefs.foldersToScan()
              == QStringList({QStringLiteral("DCIM"), QStringLiteral("PRIVATE"),
                              QStringLiteral("MP_ROOT")}));
        CHECK(prefs.jobCodes().first() == QStringLiteral("Wedding"));
        CHECK(prefs.mostRecentJobCode() == QStringLiteral("Wedding"));
        CHECK(!prefs.mustSynchronizeRawJpg());

        prefs.setPhotoDownloadFolder(QStringLiteral("/tmp/photos-out"));
        prefs.setStoredSequenceNo(42);
        prefs.setValue(QStringLiteral("conflict_resolution"),
                       static_cast<int>(ConflictResolution::AddIdentifier));
        prefs.setValue(QStringLiteral("synchronize_raw_jpg"), true);
        prefs.setValue(QStringLiteral("photo_rename"),
                       QStringList{NamePrefs::Filename, NamePrefs::Name,
                                   NamePrefs::OriginalCase, NamePrefs::Sequences,
                                   NamePrefs::DownloadSeqNumber, NamePrefs::SequenceNumber2});
        CHECK(prefs.mustSynchronizeRawJpg());
        CHECK(prefs.fileTypeUsesJobCode(0) == false);

        prefs.setCustomPresets(PresetPrefType::presetPhotoRename,
                               {QStringLiteral("My Preset")},
                               {QStringList{NamePrefs::Filename, NamePrefs::Name,
                                            NamePrefs::OriginalCase}});
        prefs.sync();
    }

    {
        Preferences prefs(ini);
        CHECK(prefs.photoDownloadFolder() == QStringLiteral("/tmp/photos-out"));
        CHECK(prefs.storedSequenceNo() == 42);
        CHECK(prefs.conflictResolution() == static_cast<int>(ConflictResolution::AddIdentifier));
        CHECK(prefs.synchronizeRawJpg());
        CHECK(prefs.mustSynchronizeRawJpg());
        const QStringList names = prefs.getCustomPresetNames(PresetPrefType::presetPhotoRename);
        const QVector<QStringList> lists =
            prefs.getCustomPresetPrefLists(PresetPrefType::presetPhotoRename);
        CHECK(names.size() == 1 && names.first() == QStringLiteral("My Preset"));
        CHECK(lists.size() == 1 && lists.first().size() == 3);
    }

    DownloadsTodayTracker tracker;
    tracker.dayStart = QStringLiteral("03:00");
    tracker.resetDownloadsToday(0);
    CHECK(tracker.getOrResetDownloadsToday() == 0);
    CHECK(!tracker.incrementDownloadsToday());
    CHECK(tracker.value == 1);
    CHECK(tracker.getOrResetDownloadsToday() == 1);
    tracker.setDownloadsToday(QStringLiteral("1999-01-01"), 5);
    CHECK(tracker.getDownloadsToday() == -1);
    CHECK(tracker.incrementDownloadsToday());
    CHECK(tracker.value == 1);

    Preferences prefs(ini);
    DownloadsTodayTracker saved = prefs.downloadsTodayTracker();
    saved.setDownloadsToday(QStringLiteral("2026-01-02"), 7);
    prefs.saveDownloadsTodayTracker(saved);
    Preferences prefs2(ini);
    CHECK(prefs2.downloadsTodayTracker().value == 7);
    CHECK(prefs2.downloadsTodayTracker().date == QStringLiteral("2026-01-02"));

    // Legacy preference key migration.
    const QString legacyIni = tmp.path() + QStringLiteral("/legacy.ini");
    {
        QSettings legacy(legacyIni, QSettings::IniFormat);
        legacy.beginGroup(QStringLiteral("Display"));
        legacy.setValue(QStringLiteral("warn_no_libmediainfo"), false);
        legacy.endGroup();
        legacy.beginGroup(QStringLiteral("Device"));
        legacy.setValue(QStringLiteral("device_without_dcim_autodetection"), true);
        legacy.endGroup();
        legacy.sync();
    }
    {
        Preferences migrated(legacyIni);
        CHECK(!migrated.value(QStringLiteral("warn_broken_or_missing_libraries")).toBool());
        CHECK(!migrated.value(QStringLiteral("scan_specific_folders")).toBool());
        QSettings legacy(legacyIni, QSettings::IniFormat);
        legacy.beginGroup(QStringLiteral("Display"));
        CHECK(!legacy.contains(QStringLiteral("warn_no_libmediainfo")));
        legacy.endGroup();
        legacy.beginGroup(QStringLiteral("Device"));
        CHECK(!legacy.contains(QStringLiteral("device_without_dcim_autodetection")));
        legacy.endGroup();
    }
    return true;
}

bool testSyncRawJpegDownloader()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString card = tmp.path() + QStringLiteral("/card");
    CHECK(writeFile(card + QStringLiteral("/DCIM/IMG_0005.CR2"), "raw-data", 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/IMG_0005.JPG"), "jpg-data", 1700000200));

    auto opened = openDevice(card);
    CHECK(opened.ok());
    std::atomic_bool cancel{false};
    auto scanned = (*opened.value)->scan(ScanOptions{}, cancel);
    CHECK(scanned.ok() && scanned.value->size() == 2);

    const QString dest = tmp.path() + QStringLiteral("/out");
    DownloadSettings settings;
    settings.destinationFolder = dest;
    settings.photoSubfolderPrefs = {NamePrefs::Text, QStringLiteral("p"), QString()};
    settings.videoSubfolderPrefs = {NamePrefs::Text, QStringLiteral("v"), QString()};
    settings.photoRenamePrefs = {
        NamePrefs::Filename, NamePrefs::Name, NamePrefs::OriginalCase,
        NamePrefs::Text, QStringLiteral("-"), QString(),
        NamePrefs::Sequences, NamePrefs::DownloadSeqNumber, NamePrefs::SequenceNumber2,
    };
    settings.videoRenamePrefs = settings.photoRenamePrefs;
    settings.synchronizeRawJpeg = true;

    Downloader downloader(settings, [](const QString &, const DeviceFile &) {
        return sampleMetadata();
    });
    auto results = downloader.downloadFiles(*(*opened.value), *scanned.value, cancel);
    CHECK(results.size() == 2);
    for (const DownloadResult &r : results) {
        if (!r.success)
            std::fprintf(stderr, "sync download failed: %s\n", qPrintable(r.error));
        CHECK(r.success);
    }
    CHECK(QFileInfo::exists(dest + QStringLiteral("/p/IMG_0005-01.cr2")));
    CHECK(QFileInfo::exists(dest + QStringLiteral("/p/IMG_0005-01.jpg")));
    CHECK(downloader.downloadsTodayCount() == 1);

    // Different EXIF times produce a warning and separate sequence numbers.
    const QString dest2 = tmp.path() + QStringLiteral("/out2");
    DownloadSettings settings2 = settings;
    settings2.destinationFolder = dest2;
    Downloader mismatchDownloader(settings2, [](const QString &tempPath, const DeviceFile &) {
        const bool isRaw = tempPath.endsWith(QStringLiteral(".CR2"), Qt::CaseInsensitive);
        return sampleMetadata(QDateTime(QDate(2024, 6, 7), QTime(10, isRaw ? 20 : 30, 0)));
    });
    auto results2 = mismatchDownloader.downloadFiles(*(*opened.value), *scanned.value, cancel);
    CHECK(results2.size() == 2);
    bool sawWarning = false;
    for (const DownloadResult &r : results2) {
        CHECK(r.success);
        if (r.warning && !r.warnings.isEmpty()
            && r.warnings.join(QLatin1Char(' ')).contains(QStringLiteral("EXIF"))) {
            sawWarning = true;
        }
    }
    CHECK(sawWarning);
    CHECK(QFileInfo::exists(dest2 + QStringLiteral("/p/IMG_0005-01.cr2")));
    CHECK(QFileInfo::exists(dest2 + QStringLiteral("/p/IMG_0005-02.jpg")));
    CHECK(mismatchDownloader.downloadsTodayCount() == 2);
    return true;
}

bool testBackup()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString card = tmp.path() + QStringLiteral("/card");
    const QByteArray photoBytes = QByteArray(4096, 'P');
    const QByteArray sidecarBytes = "<x:xmpmeta/>";
    CHECK(writeFile(card + QStringLiteral("/DCIM/100/IMG_1.CR2"), photoBytes, 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100/IMG_1.XMP"), sidecarBytes, 1700000100));

    auto opened = openDevice(card);
    CHECK(opened.ok());
    std::atomic_bool cancel{false};
    auto scanned = (*opened.value)->scan(ScanOptions{}, cancel);
    CHECK(scanned.ok() && scanned.value->size() == 1);

    const QString dest = tmp.path() + QStringLiteral("/out");
    DownloadSettings settings;
    settings.destinationFolder = dest;
    settings.photoSubfolderPrefs = {NamePrefs::Text, QStringLiteral("2024"), QString()};
    Downloader downloader(settings, [](const QString &, const DeviceFile &) {
        return sampleMetadata();
    });
    auto results = downloader.downloadFiles(*(*opened.value), *scanned.value, cancel);
    CHECK(results.size() == 1 && results.first().success);
    CHECK(results.first().sidecars.size() == 1);

    const QString backupRoot = tmp.path() + QStringLiteral("/backup");
    BackupSettings backupSettings;
    backupSettings.backupFiles = true;
    backupSettings.deviceAutodetection = true;
    backupSettings.photoBackupIdentifier = QStringLiteral("Pictures");
    backupSettings.videoBackupIdentifier = QStringLiteral("Videos");
    BackupManager backup({BackupDestination{backupRoot, true, false}}, backupSettings);
    auto backupResults = backup.backupDownloads(results);
    CHECK(backupResults.size() == 1);
    CHECK(backupResults.first().success);
    const QString backedUp = backupRoot + QStringLiteral("/Pictures/2024/IMG_1.cr2");
    CHECK(backupResults.first().backupPath == backedUp);
    QFile f(backedUp);
    CHECK(f.open(QIODevice::ReadOnly));
    CHECK(f.readAll() == photoBytes);
    f.close();
    CHECK(QFileInfo::exists(backupRoot + QStringLiteral("/Pictures/2024/IMG_1.xmp")));

    // Existing backup is skipped unless overwrite is enabled.
    auto second = backup.backupDownloads(results);
    CHECK(second.size() == 1);
    CHECK(!second.first().success && second.first().skipped);

    backupSettings.overwriteDuplicates = true;
    BackupManager overwriting({BackupDestination{backupRoot, true, false}}, backupSettings);
    auto third = overwriting.backupDownloads(results);
    CHECK(third.size() == 1);
    CHECK(third.first().success && third.first().overwritten);

    // Manual backup (no identifier suffix): media subfolder under destination directly.
    BackupSettings manual = backupSettings;
    manual.deviceAutodetection = false;
    BackupManager manualBackup({BackupDestination{backupRoot + QStringLiteral("/manual"), true, true}},
                               manual);
    auto manualResults = manualBackup.backupDownloads(results);
    CHECK(manualResults.size() == 1 && manualResults.first().success);
    CHECK(QFileInfo::exists(backupRoot + QStringLiteral("/manual/2024/IMG_1.cr2")));
    return true;
}

bool testThumbnailerAndMetadata()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());

    const QString jpgPath = tmp.path() + QStringLiteral("/photo.jpg");
    QImage source(640, 480, QImage::Format_RGB32);
    source.fill(QColor(200, 40, 40));
    CHECK(source.save(jpgPath, "JPG"));

    const QString exiftool = QStandardPaths::findExecutable(QStringLiteral("exiftool"));
    if (!exiftool.isEmpty()) {
        CHECK(runTool(exiftool, {
            QStringLiteral("-overwrite_original"),
            QStringLiteral("-DateTimeOriginal=2024:06:07 10:20:30"),
            QStringLiteral("-FNumber=2.8"), QStringLiteral("-ISO=100"),
            QStringLiteral("-ExposureTime=1/4000"), QStringLiteral("-FocalLength=135"),
            QStringLiteral("-Make=Canon"), QStringLiteral("-Model=Canon EOS 5D Mark II"),
            QStringLiteral("-Artist=Artist Name"), QStringLiteral("-Copyright=Copyright X"),
            QStringLiteral("-SerialNumber=SN123"),
            jpgPath}));
        ExifToolProcess et;
        CHECK(et.start());
        const ExtractedMetadata meta = extractMetadata(jpgPath, FileKind::Photo, &et);
        CHECK(meta.loaded);
        CHECK(meta.fields.dateTime.has_value());
        CHECK(meta.fields.dateTime->date() == QDate(2024, 6, 7));
        CHECK(meta.fields.cameraMake == QStringLiteral("Canon"));
        CHECK(meta.fields.cameraModel == QStringLiteral("Canon EOS 5D Mark II"));
        CHECK(meta.fields.iso == QStringLiteral("100"));
        CHECK(meta.fields.aperture.has_value() && qAbs(*meta.fields.aperture - 2.8) < 0.01);
        CHECK(NameGenerator::formatExposureTime(meta.fields.exposureTime, true)
              == QStringLiteral("4000"));
        CHECK(meta.fields.artist == QStringLiteral("Artist Name"));
        CHECK(meta.fields.cameraSerial == QStringLiteral("SN123"));
        et.terminate();
    }

    ExifToolProcess shared;
    const bool haveEt = shared.start();

    const QString thumbCache = tmp.path() + QStringLiteral("/thumbcache");
    const QString fdoBase = tmp.path() + QStringLiteral("/fdo");
    Thumbnailer thumbnails(true, true, thumbCache, fdoBase);
    ThumbnailOptions options;
    options.exifTool = haveEt ? &shared : nullptr;
    options.useThumbnailCache = true;
    options.writeFdoThumbnails = true;
    const QDateTime mtime = QDateTime::fromSecsSinceEpoch(1700000100, QTimeZone::utc());

    ThumbnailResult result = thumbnails.generate(jpgPath, FileKind::Photo,
                                                 QFileInfo(jpgPath).size(), mtime, options);
    CHECK(result.success);
    CHECK(!result.thumbnail.isNull());
    CHECK(result.thumbnail.width() <= 160 && result.thumbnail.height() <= 120);
    CHECK(!result.thumbnail256.isNull());
    CHECK(qMax(result.thumbnail256.width(), result.thumbnail256.height()) <= 256);
    CHECK(!result.cachePath.isEmpty() && QFileInfo::exists(result.cachePath));
    if (result.fdo128Path.isEmpty() || !QFileInfo::exists(result.fdo128Path)
        || result.fdo256Path.isEmpty() || !QFileInfo::exists(result.fdo256Path)) {
        std::fprintf(stderr, "fdo paths: 128='%s' exists=%d 256='%s' exists=%d\n",
                     qPrintable(result.fdo128Path), QFileInfo::exists(result.fdo128Path),
                     qPrintable(result.fdo256Path), QFileInfo::exists(result.fdo256Path));
        return false;
    }
    CHECK(!result.fdo128Path.isEmpty() && QFileInfo::exists(result.fdo128Path));
    CHECK(!result.fdo256Path.isEmpty() && QFileInfo::exists(result.fdo256Path));
    CHECK(thumbnails.thumbnailCache()->count() == 1);

    ThumbnailResult cached = thumbnails.generate(jpgPath, FileKind::Photo,
                                                 QFileInfo(jpgPath).size(), mtime, options);
    CHECK(cached.success && cached.fromCache);
    CHECK(!cached.thumbnail.isNull());

    // Cache maintenance operations.
    const auto optimize = thumbnails.thumbnailCache()->optimize();
    CHECK(optimize.dbRowsRemoved == 0 && optimize.fsFilesRemoved == 0);
    thumbnails.thumbnailCache()->clear();
    CHECK(thumbnails.thumbnailCache()->count() == 0);

    // Rotation helper.
    QImage wide(160, 120, QImage::Format_RGB32);
    wide.fill(Qt::blue);
    const QImage rotated = Thumbnailer::rotateForOrientation(wide, 6);
    CHECK(rotated.width() == 120 && rotated.height() == 160);

    // Video metadata and thumbnail if ffmpeg is available.
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (!ffmpeg.isEmpty()) {
        const QString mp4Path = tmp.path() + QStringLiteral("/video.mp4");
        CHECK(runTool(ffmpeg, {QStringLiteral("-loglevel"), QStringLiteral("error"),
                               QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                               QStringLiteral("-i"), QStringLiteral("testsrc=duration=2:size=320x240:rate=24"),
                               QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), mp4Path}));
        const ExtractedMetadata vmeta =
            extractMetadata(mp4Path, FileKind::Video, haveEt ? &shared : nullptr);
        CHECK(vmeta.loaded);
        CHECK(vmeta.fields.width == QStringLiteral("320"));
        CHECK(vmeta.fields.height == QStringLiteral("240"));
        CHECK(!vmeta.fields.length.isEmpty());
        CHECK(vmeta.fields.fps == QStringLiteral("24"));
        CHECK(!vmeta.fields.codec.isEmpty());

        ThumbnailResult vresult = thumbnails.generate(mp4Path, FileKind::Video,
                                                      QFileInfo(mp4Path).size(), mtime, options);
        CHECK(vresult.success);
        CHECK(!vresult.thumbnail.isNull());
    }

    if (haveEt)
        shared.terminate();
    return true;
}

bool testProximityAndFoldersPreview()
{
    // Proximity grouping
    QVector<ProximityItem> items;
    const QDateTime base(QDate(2024, 6, 7), QTime(10, 0));
    items.push_back({QStringLiteral("a"), base, FileKind::Photo, false});
    items.push_back({QStringLiteral("b"), base.addSecs(30 * 60), FileKind::Video, true});
    items.push_back({QStringLiteral("c"), base.addSecs(120 * 60), FileKind::Photo, true});
    items.push_back({QStringLiteral("d"), base.addDays(1), FileKind::Photo, false});

    auto groups = ProximityBuilder::build(items, 60);
    // All dates are in June 2024, so there is 1 month group containing 3 proximity rows.
    CHECK(groups.size() == 1);
    CHECK(groups.first().month == 6 && groups.first().year == 2024);
    // 3 rows: (10:00-10:30), (12:00), (next day 10:00) -> wait next day at 10:00 is 22h after 12:00 -> separate row.
    CHECK(groups.first().rows.size() == 3);
    const ProximityRow &firstRow = groups.first().rows.first(); // newest is next day
    CHECK(firstRow.keys == QStringList{QStringLiteral("d")});
    CHECK(!firstRow.allPreviouslyDownloaded);
    bool foundPair = false;
    for (const ProximityRow &row : groups.first().rows) {
        if (row.keys.contains(QStringLiteral("a")) && row.keys.contains(QStringLiteral("b"))) {
            foundPair = true;
            CHECK(row.photoCount == 1 && row.videoCount == 1);
            CHECK(!row.allPreviouslyDownloaded);
            CHECK(!row.proximityText.isEmpty());
        }
        if (row.keys == QStringList{QStringLiteral("c")})
            CHECK(row.allPreviouslyDownloaded);
    }
    CHECK(foundPair);

    auto smaller = ProximityBuilder::build(items, 15);
    CHECK(smaller.first().rows.size() == 4);
    CHECK(!ProximityBuilder::humanizeTimeSpan(base, base.addSecs(3600)).isEmpty());

    // Folders preview creates and removes only provisional directories.
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString photoDest = tmp.path() + QStringLiteral("/photos");
    CHECK(QDir().mkpath(photoDest + QStringLiteral("/2024")));
    Preferences prefs(tmp.path() + QStringLiteral("/prefs.ini"));
    prefs.setPhotoDownloadFolder(photoDest);
    prefs.setValue(QStringLiteral("photo_subfolder"),
                   NameGenerator::defaultSubfolderPrefs(FileKind::Photo));
    prefs.setValue(QStringLiteral("video_subfolder"),
                   NameGenerator::defaultSubfolderPrefs(FileKind::Video));

    ScannedFile sf;
    sf.file.name = QStringLiteral("IMG_0001.CR2");
    sf.file.kind = FileKind::Photo;
    sf.file.mtime = QDateTime(QDate(2024, 6, 7), QTime(10, 20));
    sf.metadata = sampleMetadata();
    sf.dateTime = sampleMetadata().dateTime.value();

    FoldersPreview preview;
    preview.configure(prefs);
    preview.generateForFiles({sf});
    CHECK(preview.photoSubfolders() == QStringList{QStringLiteral("2024/20240607")});
    preview.createDirectories();
    CHECK(QFileInfo::exists(photoDest + QStringLiteral("/2024/20240607")));
    preview.clear();
    CHECK(!QFileInfo::exists(photoDest + QStringLiteral("/2024/20240607")));
    CHECK(QFileInfo::exists(photoDest + QStringLiteral("/2024"))); // pre-existing kept
    return true;
}

bool testAppCoreEndToEnd()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString card = tmp.path() + QStringLiteral("/card");
    const QString photoPath = card + QStringLiteral("/DCIM/100/IMG_0042.JPG");
    CHECK(QDir().mkpath(QFileInfo(photoPath).absolutePath()));
    QImage photo(640, 480, QImage::Format_RGB32);
    photo.fill(QColor(10, 120, 200));
    CHECK(photo.save(photoPath, "JPG"));

    const QString photosDest = tmp.path() + QStringLiteral("/photos");
    const QString videosDest = tmp.path() + QStringLiteral("/videos");
    const QString backupRoot = tmp.path() + QStringLiteral("/backup");
    CHECK(QDir().mkpath(backupRoot + QStringLiteral("/photos")));
    CHECK(QDir().mkpath(backupRoot + QStringLiteral("/videos")));

    AppCore::Options opts;
    opts.preferencesIni = tmp.path() + QStringLiteral("/prefs.ini");
    opts.historyDbPath = tmp.path() + QStringLiteral("/history.sqlite");
    opts.thumbnailCacheDir = tmp.path() + QStringLiteral("/thumbcache");
    opts.fdoBaseDir = tmp.path() + QStringLiteral("/fdo");
    AppCore core(opts);
    Preferences &prefs = core.prefs();
    prefs.setPhotoDownloadFolder(photosDest);
    prefs.setVideoDownloadFolder(videosDest);
    prefs.setValue(QStringLiteral("photo_subfolder"),
                   QStringList{NamePrefs::Text, QStringLiteral("P"), QString()});
    prefs.setValue(QStringLiteral("conflict_resolution"),
                   static_cast<int>(ConflictResolution::AddIdentifier));
    prefs.setValue(QStringLiteral("verify_file"), true);
    prefs.setValue(QStringLiteral("backup_files"), true);
    prefs.setValue(QStringLiteral("backup_device_autodetection"), false);
    prefs.setValue(QStringLiteral("backup_photo_location"), backupRoot + QStringLiteral("/photos"));
    prefs.setValue(QStringLiteral("backup_video_location"), backupRoot + QStringLiteral("/videos"));
    prefs.setValue(QStringLiteral("generate_thumbnails"), true);
    prefs.setValue(QStringLiteral("save_fdo_thumbnails"), true);
    prefs.sync();

    std::atomic_bool cancel{false};
    auto summary = core.scanAndDownload(card, false, QString(), cancel);
    CHECK(summary.ok());
    CHECK(!summary.cancelled);
    CHECK(summary.downloaded == 1);
    CHECK(summary.failed == 0);
    CHECK(summary.backupsSucceeded == 1);
    const QString finalPhoto = photosDest + QStringLiteral("/P/IMG_0042.jpg");
    CHECK(QFileInfo::exists(finalPhoto));
    CHECK(QFileInfo::exists(backupRoot + QStringLiteral("/photos/P/IMG_0042.jpg")));
    CHECK(core.history()->count() == 1);
    CHECK(prefs.downloadsTodayTracker().value == 1);
    CHECK(summary.outcomes.size() == 1);
    CHECK(summary.outcomes.first().fdoThumbnailWritten);

    // Second scan sees the file as previously downloaded and skips it by default.
    auto scanned = core.scan(card);
    CHECK(scanned.ok());
    CHECK(scanned.files.size() == 1);
    CHECK(scanned.files.first().previouslyDownloaded);
    auto second = core.scanAndDownload(card, false, QString(), cancel);
    CHECK(second.ok());
    CHECK(second.downloaded == 0 && second.failed == 0);

    // Explicitly re-downloading with AddIdentifier produces _1 and warns.
    auto third = core.scanAndDownload(card, true, QString(), cancel);
    CHECK(third.ok());
    CHECK(third.downloaded == 1);
    CHECK(QFileInfo::exists(photosDest + QStringLiteral("/P/IMG_0042_1.jpg")));
    CHECK(third.outcomes.first().download.addedIdentifier);
    // History is keyed by (file_name, mtime, size) and uses INSERT OR REPLACE.
    CHECK(core.history()->count() == 1);
    const HistoryRecord updated = core.history()->fileDownloaded(
        QStringLiteral("IMG_0042.JPG"), QFileInfo(photoPath).size(),
        QFileInfo(photoPath).lastModified().toMSecsSinceEpoch() / 1000.0);
    CHECK(updated.found && updated.downloadName.endsWith(QStringLiteral("IMG_0042_1.jpg")));
    return true;
}


bool testPlatformUtilities()
{
    // WSL drive parsing and mount command construction.
    const QString wmic =
        QStringLiteral("DeviceID  DriveType  VolumeName\r\n"
                       "C:        3          Windows\r\n"
                       "D:        2          USB DISK\r\n"
                       "E:        5\r\n");
    const QVector<WslDrive> drives = Wsl::parseWmicDrives(wmic);
    CHECK(drives.size() == 2);
    CHECK(drives.at(0).driveLetter == QStringLiteral("C"));
    CHECK(drives.at(0).driveType == 3);
    CHECK(drives.at(0).label == QStringLiteral("Windows"));
    CHECK(drives.at(1).driveLetter == QStringLiteral("D"));
    CHECK(drives.at(1).driveType == 2);
    CHECK(drives.at(1).label == QStringLiteral("USB DISK"));

    const QVector<WslDrive> psDrives =
        Wsl::parsePowerShellDrives(QStringLiteral("F:|2|Camera Card\nC:|3|System\n"));
    CHECK(psDrives.size() == 2);
    CHECK(psDrives.at(0).driveLetter == QStringLiteral("F"));
    CHECK(psDrives.at(0).label == QStringLiteral("Camera Card"));
    CHECK(Wsl::standardMountPoint(QStringLiteral("/mnt"), QStringLiteral("D"))
          == QStringLiteral("/mnt/d"));
    CHECK(Wsl::mountPointFromProcMounts(
              QStringLiteral("C:\\134 /mnt/c 9p rw,noatime,aname=drvfs;path=C:\\; 0 0\n"),
              QStringLiteral("C"))
          == QStringLiteral("/mnt/c"));
    CHECK(Wsl::mountPointFromProcMounts(
              QStringLiteral("drvfs /media/win 9p rw,path=D:\\; 0 0\n"),
              QStringLiteral("D"))
          == QStringLiteral("/media/win"));
    CHECK(Wsl::convertWindowsPath(QStringLiteral("%USERPROFILE%\\Pictures"),
                                  QStringLiteral("/mnt"),
                                  QStringLiteral("C:\\Users\\Bob"))
          == QStringLiteral("/mnt/c/Users/Bob/Pictures"));
    CHECK(Wsl::convertWindowsPath(QStringLiteral("\\\\?\\D:\\Media\\Clips"),
                                  QStringLiteral("/mnt"))
          == QStringLiteral("/mnt/d/Media/Clips"));
    CHECK(Wsl::parseUserShellFolder(
              QStringLiteral("    My Pictures    REG_EXPAND_SZ    %USERPROFILE%\\Pictures\n"),
              QStringLiteral("My Pictures"))
          == QStringLiteral("%USERPROFILE%\\Pictures"));
    const QStringList mountArgs =
        Wsl::mountArguments(QStringLiteral("D"), QStringLiteral("/mnt/d"), false, 1000, 1000);
    CHECK(mountArgs.contains(QStringLiteral("drvfs")));
    CHECK(mountArgs.contains(QStringLiteral("D:\\")));
    CHECK(mountArgs.last() == QStringLiteral("/mnt/d"));

    // UDisks volume discovery parsing.
    const QByteArray lsblk = R"({
        "blockdevices": [
            {"name":"sda","path":"/dev/sda","type":"disk","rm":false,"fstype":null,"mountpoint":null,
             "children":[
                 {"name":"sda1","path":"/dev/sda1","type":"part","rm":false,"fstype":"ext4","mountpoint":"/","label":null},
                 {"name":"sda2","path":"/dev/sda2","type":"part","rm":false,"fstype":"ext4","mountpoint":null,"label":"Data"}
             ]},
            {"name":"sdb","path":"/dev/sdb","type":"disk","rm":true,"fstype":null,"mountpoint":null,
             "children":[
                 {"name":"sdb1","path":"/dev/sdb1","type":"part","rm":true,"hotplug":true,"fstype":"vfat","mountpoint":null,"label":"USB"}
             ]},
            {"name":"sdc","path":"/dev/sdc","type":"part","rm":true,"tran":"usb","fstype":"swap","mountpoint":null,"label":"SWAP"}
        ]
    })";
    const QVector<UnmountedVolume> volumes = parseLsblkJson(lsblk);
    CHECK(volumes.size() == 1);
    CHECK(volumes.first().path == QStringLiteral("/dev/sdb1"));
    CHECK(volumes.first().label == QStringLiteral("USB"));
    CHECK(parseUdisksMountOutput(QStringLiteral("Mounted /dev/sdb1 at /media/user/USB\n"))
          == QStringLiteral("/media/user/USB"));

    // iOS utility helpers.
    CHECK(iosSerialToUdid(QStringLiteral("1234567890abcdef12345678"))
          == QStringLiteral("12345678-90abcdef12345678"));
    CHECK(iosMountPointForUdid(QStringLiteral("abc-123")).endsWith(QStringLiteral("rpd-tmp-abc-123")));
    CHECK(iosMountPointFromProcMounts(
              QStringLiteral("ifuse /tmp/rpd-tmp-abc fuse.ifuse rw 0 0\n"),
              QStringLiteral("/tmp/rpd-tmp-abc"))
          == QStringLiteral("/tmp/rpd-tmp-abc"));

    // WSL per-drive preferences round-trip.
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    Preferences prefs(tmp.path() + QStringLiteral("/rpd.ini"));
    QVector<WslDrivePreference> wslPrefs;
    wslPrefs.push_back({QStringLiteral("D"), QStringLiteral("USB"), true, false});
    wslPrefs.push_back({QStringLiteral("E"), QStringLiteral("Camera"), true, true});
    prefs.setWslDrives(wslPrefs);
    prefs.sync();
    const QVector<WslDrivePreference> loaded = prefs.getWslDrives();
    CHECK(loaded.size() == 2);
    CHECK(loaded.at(0).driveLetter == QStringLiteral("D") && loaded.at(0).autoMount);
    CHECK(!loaded.at(0).autoUnmount);
    CHECK(loaded.at(1).driveLetter == QStringLiteral("E") && loaded.at(1).autoUnmount);
    return true;
}

bool testCameraRelocation()
{
    const QDateTime mtime = QDateTime::fromSecsSinceEpoch(1700000200, QTimeZone::utc());
    RelocatingSource first(QStringLiteral("session1"), {
        {QStringLiteral("DCIM/100CANON"), QStringLiteral("IMG_0001.JPG"), QByteArray("photo-one"), 1700000200},
        {QStringLiteral("DCIM/100CANON"), QStringLiteral("IMG_0001.XMP"), QByteArray("<xmp/>"), 1700000200},
        {QStringLiteral("DCIM/100CANON"), QStringLiteral("DUP.JPG"), QByteArray("short"), 1700000200},
        {QStringLiteral("DCIM/101CANON"), QStringLiteral("DUP.JPG"), QByteArray("longer-photo"), 1700000200},
    });
    std::atomic_bool cancel{false};
    auto scanned = first.scan(ScanOptions{}, cancel);
    CHECK(scanned.ok());
    CHECK(scanned.value->size() == 3);
    CHECK(scanned.value->at(0).xmp.has_value());

    // Reopened session: folder names and backend IDs changed, file order differs.
    RelocatingSource second(QStringLiteral("session2"), {
        {QStringLiteral("DCIM/NEW-A"), QStringLiteral("IMG_0001.JPG"), QByteArray("photo-one"), 1700000200},
        {QStringLiteral("DCIM/NEW-A"), QStringLiteral("IMG_0001.XMP"), QByteArray("<xmp/>"), 1700000200},
        {QStringLiteral("DCIM/NEW-B"), QStringLiteral("DUP.JPG"), QByteArray("longer-photo"), 1700000200},
        {QStringLiteral("DCIM/NEW-C"), QStringLiteral("DUP.JPG"), QByteArray("short"), 1700000200},
    });
    auto relocated = second.relocateFiles(*scanned.value, ScanOptions{}, cancel);
    CHECK(relocated.ok());
    CHECK(relocated.value->size() == 3);
    Q_UNUSED(mtime);

    const DeviceFile &photo = relocated.value->at(0);
    CHECK(photo.name == QStringLiteral("IMG_0001.JPG"));
    CHECK(photo.sourcePath() == QStringLiteral("DCIM/100CANON/IMG_0001.JPG"));
    CHECK(photo.id == QStringLiteral("session2/DCIM/NEW-A/IMG_0001.JPG"));
    CHECK(photo.xmp.has_value());
    CHECK(photo.xmp->id == QStringLiteral("session2/DCIM/NEW-A/IMG_0001.XMP"));
    CHECK(second.readRangeForTest(photo).ok()
          && *second.readRangeForTest(photo).value == QByteArray("photo-one"));
    CHECK(second.readRangeForTest(*photo.xmp).ok()
          && *second.readRangeForTest(*photo.xmp).value == QByteArray("<xmp/>"));

    // Duplicate basenames in different folders are matched by size (and mtime).
    const DeviceFile &shortDup = relocated.value->at(1);
    const DeviceFile &longDup = relocated.value->at(2);
    Q_UNUSED(shortDup);
    Q_UNUSED(longDup);
    CHECK(second.readRangeForTest(relocated.value->at(1)).ok());
    CHECK(*second.readRangeForTest(relocated.value->at(1)).value == QByteArray("short"));
    CHECK(*second.readRangeForTest(relocated.value->at(2)).value == QByteArray("longer-photo"));
    return true;
}

bool testParallelThumbnails()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString cacheDir = tmp.path() + QStringLiteral("/thumbcache");
    const QString fdoDir = tmp.path() + QStringLiteral("/fdo");
    QVector<QString> paths;
    QImage image(120, 90, QImage::Format_RGB32);
    for (int i = 0; i < 8; ++i) {
        image.fill(QColor((i * 31) % 255, (i * 67) % 255, (i * 101) % 255));
        const QString path = tmp.path() + QStringLiteral("/img_%1.jpg").arg(i);
        CHECK(image.save(path, "JPG", 90));
        paths.append(path);
    }
    std::atomic<int> successes{0};
    std::vector<std::thread> threads;
    for (int w = 0; w < 4; ++w) {
        threads.emplace_back([&, w]() {
            Thumbnailer thumbnails(true, true, cacheDir, fdoDir);
            ThumbnailOptions to;
            to.useThumbnailCache = true;
            to.writeFdoThumbnails = false;
            for (int i = w; i < paths.size(); i += 4) {
                const QString path = paths.at(i);
                const ThumbnailResult result =
                    thumbnails.generate(path, FileKind::Photo, QFileInfo(path).size(),
                                        QFileInfo(path).lastModified(), to);
                if (result.success && !result.thumbnail.isNull())
                    successes.fetch_add(1);
            }
        });
    }
    for (std::thread &thread : threads)
        thread.join();
    CHECK(successes.load() == paths.size());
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
        {"history", testHistory},
        {"preferences", testPreferences},
        {"sync_raw_jpeg", testSyncRawJpegDownloader},
        {"backup", testBackup},
        {"thumbnailer_and_metadata", testThumbnailerAndMetadata},
        {"proximity_and_folders_preview", testProximityAndFoldersPreview},
        {"app_core_end_to_end", testAppCoreEndToEnd},
        {"platform_utilities", testPlatformUtilities},
        {"camera_relocation", testCameraRelocation},
        {"parallel_thumbnails", testParallelThumbnails},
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
