#include "core/preferences.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QHash>
#include <QStandardPaths>
#include <QThread>
#include <QTime>

#include "core/downloader.h"
#include "core/namegenerator.h"
#include "core/wslutils.h"

namespace {

struct PrefDefinition {
    QString group;
    QVariant defaultValue;
};

QString platformPicturesDirectory()
{
    if (Wsl::isWsl2()) {
        const QString wsl = Wsl::windowsPicturesFolder();
        if (!wsl.isEmpty())
            return wsl;
    }
    QString p = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (p.isEmpty())
        p = QDir::homePath();
    return p;
}

QString platformVideosDirectory()
{
    if (Wsl::isWsl2()) {
        const QString wsl = Wsl::windowsVideosFolder();
        if (!wsl.isEmpty())
            return wsl;
    }
    QString p = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (p.isEmpty())
        p = QDir::homePath();
    return p;
}

QString defaultPhotoBackupIdentifier()
{
    const QDir dir(platformPicturesDirectory());
    const QString name = dir.dirName();
    return name.isEmpty() ? QStringLiteral("Pictures") : name;
}

QString defaultVideoBackupIdentifier()
{
    const QDir dir(platformVideosDirectory());
    const QString name = dir.dirName();
    return name.isEmpty() ? QStringLiteral("Videos") : name;
}

int defaultThumbnailProcessCount()
{
    const int cores = QThread::idealThreadCount() > 0 ? QThread::idealThreadCount() : 2;
    return qMin(qMax(cores, 2), 8);
}

const QHash<QString, PrefDefinition> &definitions()
{
    static const QHash<QString, PrefDefinition> defs = [] {
        QHash<QString, PrefDefinition> d;
        auto add = [&d](const char *group, const char *key, const QVariant &def) {
            d.insert(QString::fromLatin1(key), {QString::fromLatin1(group), def});
        };

        add("Program", "program_version", QString());

        add("Rename", "photo_download_folder", platformPicturesDirectory());
        add("Rename", "video_download_folder", platformVideosDirectory());
        add("Rename", "photo_subfolder",
            NameGenerator::defaultSubfolderPrefs(FileKind::Photo));
        add("Rename", "video_subfolder",
            NameGenerator::defaultSubfolderPrefs(FileKind::Video));
        add("Rename", "photo_rename", NameGenerator::defaultRenamePrefs(FileKind::Photo));
        add("Rename", "video_rename", NameGenerator::defaultRenamePrefs(FileKind::Video));
        add("Rename", "photo_extension", NamePrefs::Lowercase);
        add("Rename", "video_extension", NamePrefs::Lowercase);
        add("Rename", "day_start", QStringLiteral("03:00"));
        add("Rename", "downloads_today",
            QStringList{DownloadsTodayTracker::todayString(), QStringLiteral("0")});
        add("Rename", "stored_sequence_no", 0);
        add("Rename", "strip_characters", true);
        add("Rename", "synchronize_raw_jpg", false);
        add("Rename", "job_codes",
            QStringList{QStringLiteral("Wedding"), QStringLiteral("Birthday")});
        add("Rename", "remember_job_code", true);
        add("Rename", "ignore_mdatatime_for_mtp_dng", true);

        add("Timeline", "proximity_seconds", 3600);

        add("Display", "detailed_time_remaining", false);
        add("Display", "warn_downloading_all", true);
        add("Display", "warn_backup_problem", true);
        add("Display", "warn_broken_or_missing_libraries", true);
        add("Display", "warn_fs_metadata_error", true);
        add("Display", "warn_unhandled_files", true);
        add("Display", "ignore_unhandled_file_exts",
            QStringList{QStringLiteral("TMP"), QStringLiteral("DAT")});
        add("Display", "job_code_sort_key", 0);
        add("Display", "job_code_sort_order", 0);
        add("Display", "did_you_know_on_startup", true);
        add("Display", "did_you_know_index", 0);
        add("Display", "completed_downloads", 3);
        add("Display", "consolidate_identical", true);
        add("Display", "treat_raw_jpeg", 2);
        add("Display", "mark_raw_jpeg", 3);
        add("Display", "auto_scroll", true);
        add("Display", "language", QString());
        add("Display", "theme", QStringLiteral("system"));
        add("Display", "show_system_folders", false);
        add("Display", "survey_countdown", 10);
        add("Display", "survey_taken", 0);
        add("Display", "never_prompt_for_survey", false);

        add("Device", "only_external_mounts", true);
        add("Device", "device_autodetection", true);
        add("Device", "this_computer_source", false);
        add("Device", "this_computer_path", QString());
        add("Device", "scan_specific_folders", true);
        add("Device", "folders_to_scan",
            QStringList{QStringLiteral("DCIM"), QStringLiteral("PRIVATE"),
                        QStringLiteral("MP_ROOT")});
        add("Device", "ignored_paths",
            QStringList{QStringLiteral(".Trash"), QStringLiteral(".thumbnails"),
                        QStringLiteral("THMBNL"), QStringLiteral("__MACOSX"),
                        QStringLiteral("Screenshots")});
        add("Device", "use_re_ignored_paths", false);
        add("Device", "volume_whitelist", QStringList{QString()});
        add("Device", "volume_blacklist", QStringList{QString()});
        add("Device", "camera_blacklist", QStringList{QString()});

        add("Backup", "backup_files", false);
        add("Backup", "backup_device_autodetection", true);
        add("Backup", "photo_backup_identifier", defaultPhotoBackupIdentifier());
        add("Backup", "video_backup_identifier", defaultVideoBackupIdentifier());
        add("Backup", "backup_photo_location", QDir::homePath());
        add("Backup", "backup_video_location", QDir::homePath());

        add("Automation", "auto_download_at_startup", false);
        add("Automation", "auto_download_upon_device_insertion", false);
        add("Automation", "auto_unmount", false);
        add("Automation", "auto_exit", false);
        add("Automation", "auto_exit_force", false);
        add("Automation", "move", false);
        add("Automation", "verify_file", false);
        add("Automation", "auto_mount", true);

        add("Performance", "generate_thumbnails", true);
        add("Performance", "use_thumbnail_cache", true);
        add("Performance", "save_fdo_thumbnails", true);
        add("Performance", "max_cpu_cores", defaultThumbnailProcessCount());
        add("Performance", "keep_thumbnails_days", 30);

        add("ErrorHandling", "conflict_resolution", static_cast<int>(ConflictResolution::Skip));
        add("ErrorHandling", "backup_duplicate_overwrite", false);

        add("Destinations", "photo_backup_destinations", QStringList{QString()});
        add("Destinations", "video_backup_destinations", QStringList{QString()});

        add("VersionCheck", "check_for_new_versions", true);
        add("VersionCheck", "include_development_release", false);
        add("VersionCheck", "ignore_versions", QStringList{QString()});

        add("RestartDirectives", "purge_thumbnails", false);
        add("RestartDirectives", "optimize_thumbnail_db", false);

        add("Metadata", "force_exiftool", false);
        add("Metadata", "force_exiftool_video", false);
        add("Metadata", "ignore_time_zone_changes", true);
        add("Metadata", "time_zone_offset_resolution", 60);

        add("WindowsSubsystemLinux", "wsl_automount_removable_drives", true);
        add("WindowsSubsystemLinux", "wsl_automount_all_removable_drives", false);
        return d;
    }();
    return defs;
}

QString groupForKey(const QString &key)
{
    return definitions().value(key).group.isEmpty() ? QStringLiteral("General")
                                                    : definitions().value(key).group;
}

bool prefListUsesL1(const QStringList &prefs, const QString &l1)
{
    for (qsizetype i = 0; i + 1 < prefs.size(); i += 3) {
        if (prefs.at(i + 1) == l1)
            return true;
    }
    return false;
}

bool prefListUsesL0(const QStringList &prefs, const QString &l0)
{
    for (qsizetype i = 0; i < prefs.size(); i += 3) {
        if (prefs.at(i) == l0)
            return true;
    }
    return false;
}

QString presetTypeName(PresetPrefType type)
{
    switch (type) {
    case PresetPrefType::presetPhotoSubfolder: return QStringLiteral("preset_photo_subfolder");
    case PresetPrefType::presetVideoSubfolder: return QStringLiteral("preset_video_subfolder");
    case PresetPrefType::presetPhotoRename: return QStringLiteral("preset_photo_rename");
    case PresetPrefType::presetVideoRename: return QStringLiteral("preset_video_rename");
    }
    return {};
}

} // namespace

QString DownloadsTodayTracker::todayString()
{
    return QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
}

QPair<int, int> DownloadsTodayTracker::dayStartHourMinute() const
{
    const QStringList parts = dayStart.split(QLatin1Char(':'));
    if (parts.size() == 2) {
        bool okH = false;
        bool okM = false;
        const int h = parts.at(0).toInt(&okH);
        const int m = parts.at(1).toInt(&okM);
        if (okH && okM && h >= 0 && h <= 23 && m >= 0 && m <= 59)
            return {h, m};
    }
    return {0, 0};
}

int DownloadsTodayTracker::getDownloadsToday() const
{
    const auto [hour, minute] = dayStartHourMinute();
    const QDate date = QDate::fromString(this->date, QStringLiteral("yyyy-MM-dd"));
    if (!date.isValid())
        return -1;
    const QDateTime adjustedToday(date, QTime(hour, minute));
    const QDateTime now = QDateTime::currentDateTime();
    if (now < adjustedToday)
        return value;
    return -1;
}

int DownloadsTodayTracker::getOrResetDownloadsToday()
{
    int v = getDownloadsToday();
    if (v <= 0) {
        resetDownloadsToday(0);
        v = 0;
    }
    return v;
}

bool DownloadsTodayTracker::incrementDownloadsToday()
{
    const int v = getDownloadsToday();
    if (v >= 0) {
        setDownloadsToday(date, v + 1);
        return false;
    }
    resetDownloadsToday(1);
    return true;
}

void DownloadsTodayTracker::resetDownloadsToday(int newValue)
{
    const auto [hour, minute] = dayStartHourMinute();
    const QDateTime now = QDateTime::currentDateTime();
    const QTime start(hour, minute);
    QDate date;
    if (now.time() < start)
        date = now.date();
    else
        date = now.date().addDays(1);
    setDownloadsToday(date.toString(QStringLiteral("yyyy-MM-dd")), newValue);
}

void DownloadsTodayTracker::setDownloadsToday(const QString &newDate, int newValue)
{
    date = newDate;
    value = newValue;
}

Preferences::Preferences()
    : settings_(std::make_unique<QSettings>(QStringLiteral("Rapid Photo Downloader"),
                                            QStringLiteral("Rapid Photo Downloader")))
{
    migrateLegacyKeys();
}

void Preferences::migrateLegacyKeys()
{
    // Port of the relevant upgrade_prefs() key transfers in preferences.py.
    QSettings &s = *settings_;
    s.beginGroup(QStringLiteral("Display"));
    if (s.contains(QStringLiteral("warn_no_libmediainfo"))
        && !s.contains(QStringLiteral("warn_broken_or_missing_libraries"))) {
        const bool value = s.value(QStringLiteral("warn_no_libmediainfo"), true).toBool();
        s.remove(QStringLiteral("warn_no_libmediainfo"));
        s.setValue(QStringLiteral("warn_broken_or_missing_libraries"), value);
    }
    s.endGroup();

    s.beginGroup(QStringLiteral("Device"));
    if (s.contains(QStringLiteral("device_without_dcim_autodetection"))
        && !s.contains(QStringLiteral("scan_specific_folders"))) {
        const bool oldValue =
            s.value(QStringLiteral("device_without_dcim_autodetection"), true).toBool();
        s.remove(QStringLiteral("device_without_dcim_autodetection"));
        s.setValue(QStringLiteral("scan_specific_folders"), !oldValue);
    }
    s.endGroup();
}

Preferences::Preferences(const QString &iniFilePath)
    : settings_(std::make_unique<QSettings>(iniFilePath, QSettings::IniFormat))
{
    migrateLegacyKeys();
}

Preferences::~Preferences() = default;

QVariant Preferences::value(const QString &key) const
{
    const PrefDefinition def = definitions().value(key);
    settings_->beginGroup(def.group.isEmpty() ? QStringLiteral("General") : def.group);
    const QVariant v = settings_->value(key, def.defaultValue);
    settings_->endGroup();
    return v;
}

void Preferences::setValue(const QString &key, const QVariant &value)
{
    settings_->beginGroup(groupForKey(key));
    settings_->setValue(key, value);
    settings_->endGroup();
}

bool Preferences::contains(const QString &key) const
{
    settings_->beginGroup(groupForKey(key));
    const bool present = settings_->contains(key);
    settings_->endGroup();
    return present;
}

void Preferences::sync()
{
    settings_->sync();
}

void Preferences::reset()
{
    settings_->clear();
    sync();
}

QString Preferences::settingsFilePath() const
{
    return settings_->fileName();
}

QString Preferences::photoDownloadFolder() const
{
    return value(QStringLiteral("photo_download_folder")).toString();
}

void Preferences::setPhotoDownloadFolder(const QString &folder)
{
    setValue(QStringLiteral("photo_download_folder"), folder);
}

QString Preferences::videoDownloadFolder() const
{
    return value(QStringLiteral("video_download_folder")).toString();
}

void Preferences::setVideoDownloadFolder(const QString &folder)
{
    setValue(QStringLiteral("video_download_folder"), folder);
}

QStringList Preferences::photoSubfolder() const
{
    return value(QStringLiteral("photo_subfolder")).toStringList();
}

QStringList Preferences::videoSubfolder() const
{
    return value(QStringLiteral("video_subfolder")).toStringList();
}

QStringList Preferences::photoRename() const
{
    return value(QStringLiteral("photo_rename")).toStringList();
}

QStringList Preferences::videoRename() const
{
    return value(QStringLiteral("video_rename")).toStringList();
}

QString Preferences::photoExtension() const
{
    return value(QStringLiteral("photo_extension")).toString();
}

QString Preferences::videoExtension() const
{
    return value(QStringLiteral("video_extension")).toString();
}

QString Preferences::dayStart() const
{
    return value(QStringLiteral("day_start")).toString();
}

QStringList Preferences::downloadsToday() const
{
    return value(QStringLiteral("downloads_today")).toStringList();
}

void Preferences::setDownloadsToday(const QStringList &list)
{
    setValue(QStringLiteral("downloads_today"), list);
}

int Preferences::storedSequenceNo() const
{
    return value(QStringLiteral("stored_sequence_no")).toInt();
}

void Preferences::setStoredSequenceNo(int sequence)
{
    setValue(QStringLiteral("stored_sequence_no"), sequence);
}

bool Preferences::stripCharacters() const
{
    return value(QStringLiteral("strip_characters")).toBool();
}

bool Preferences::synchronizeRawJpg() const
{
    return value(QStringLiteral("synchronize_raw_jpg")).toBool();
}

bool Preferences::mustSynchronizeRawJpg() const
{
    if (!synchronizeRawJpg())
        return false;
    static const QStringList sequenceL1 = {
        NamePrefs::DownloadSeqNumber, NamePrefs::SessionSeqNumber,
        NamePrefs::SubfolderSeqNumber, NamePrefs::StoredSeqNumber,
        NamePrefs::SequenceLetter,
    };
    const QStringList prefs = photoRename();
    for (const QString &l1 : sequenceL1) {
        if (prefListUsesL1(prefs, l1))
            return true;
    }
    return false;
}

QStringList Preferences::jobCodes() const
{
    return value(QStringLiteral("job_codes")).toStringList();
}

QString Preferences::mostRecentJobCode() const
{
    const QStringList codes = jobCodes();
    return codes.isEmpty() ? QString() : codes.first();
}

bool Preferences::fileTypeUsesJobCode(int kind) const
{
    const QStringList rename = kind == 1 ? videoRename() : photoRename();
    const QStringList subfolder = kind == 1 ? videoSubfolder() : photoSubfolder();
    return prefListUsesL0(rename, NamePrefs::JobCode)
           || prefListUsesL0(subfolder, NamePrefs::JobCode);
}

bool Preferences::ignoredMdatatimeForMtpDng() const
{
    return value(QStringLiteral("ignore_mdatatime_for_mtp_dng")).toBool();
}

QStringList Preferences::foldersToScan() const
{
    return value(QStringLiteral("folders_to_scan")).toStringList();
}

QStringList Preferences::ignoredPaths() const
{
    return value(QStringLiteral("ignored_paths")).toStringList();
}

bool Preferences::useReIgnoredPaths() const
{
    return value(QStringLiteral("use_re_ignored_paths")).toBool();
}

bool Preferences::scanSpecificFolders() const
{
    return value(QStringLiteral("scan_specific_folders")).toBool();
}

bool Preferences::deviceAutodetection() const
{
    return value(QStringLiteral("device_autodetection")).toBool();
}

bool Preferences::thisComputerSource() const
{
    return value(QStringLiteral("this_computer_source")).toBool();
}

QString Preferences::thisComputerPath() const
{
    return value(QStringLiteral("this_computer_path")).toString();
}

QStringList Preferences::volumeWhitelist() const
{
    return value(QStringLiteral("volume_whitelist")).toStringList();
}

QStringList Preferences::volumeBlacklist() const
{
    return value(QStringLiteral("volume_blacklist")).toStringList();
}

QStringList Preferences::cameraBlacklist() const
{
    return value(QStringLiteral("camera_blacklist")).toStringList();
}

int Preferences::conflictResolution() const
{
    return value(QStringLiteral("conflict_resolution")).toInt();
}

bool Preferences::verifyFile() const
{
    return value(QStringLiteral("verify_file")).toBool();
}

bool Preferences::moveFiles() const
{
    return value(QStringLiteral("move")).toBool();
}

bool Preferences::autoDownloadAtStartup() const
{
    return value(QStringLiteral("auto_download_at_startup")).toBool();
}

bool Preferences::autoDownloadUponInsertion() const
{
    return value(QStringLiteral("auto_download_upon_device_insertion")).toBool();
}

bool Preferences::autoUnmount() const
{
    return value(QStringLiteral("auto_unmount")).toBool();
}

bool Preferences::autoExit() const
{
    return value(QStringLiteral("auto_exit")).toBool();
}

bool Preferences::backupFiles() const
{
    return value(QStringLiteral("backup_files")).toBool();
}

bool Preferences::backupDeviceAutodetection() const
{
    return value(QStringLiteral("backup_device_autodetection")).toBool();
}

QString Preferences::photoBackupIdentifier() const
{
    return value(QStringLiteral("photo_backup_identifier")).toString();
}

QString Preferences::videoBackupIdentifier() const
{
    return value(QStringLiteral("video_backup_identifier")).toString();
}

QString Preferences::backupPhotoLocation() const
{
    return value(QStringLiteral("backup_photo_location")).toString();
}

QString Preferences::backupVideoLocation() const
{
    return value(QStringLiteral("backup_video_location")).toString();
}

QStringList Preferences::photoBackupDestinations() const
{
    return value(QStringLiteral("photo_backup_destinations")).toStringList();
}

QStringList Preferences::videoBackupDestinations() const
{
    return value(QStringLiteral("video_backup_destinations")).toStringList();
}

bool Preferences::backupDuplicateOverwrite() const
{
    return value(QStringLiteral("backup_duplicate_overwrite")).toBool();
}

bool Preferences::forceExiftool() const
{
    return value(QStringLiteral("force_exiftool")).toBool();
}

bool Preferences::forceExiftoolVideo() const
{
    return value(QStringLiteral("force_exiftool_video")).toBool();
}

bool Preferences::ignoreTimeZoneChanges() const
{
    return value(QStringLiteral("ignore_time_zone_changes")).toBool();
}

int Preferences::timeZoneOffsetResolution() const
{
    return value(QStringLiteral("time_zone_offset_resolution")).toInt();
}

bool Preferences::generateThumbnails() const
{
    return value(QStringLiteral("generate_thumbnails")).toBool();
}

bool Preferences::useThumbnailCache() const
{
    return value(QStringLiteral("use_thumbnail_cache")).toBool();
}

bool Preferences::saveFdoThumbnails() const
{
    return value(QStringLiteral("save_fdo_thumbnails")).toBool();
}

int Preferences::maxCpuCores() const
{
    return value(QStringLiteral("max_cpu_cores")).toInt();
}

int Preferences::keepThumbnailsDays() const
{
    return value(QStringLiteral("keep_thumbnails_days")).toInt();
}

bool Preferences::showSystemFolders() const
{
    return value(QStringLiteral("show_system_folders")).toBool();
}

DownloadsTodayTracker Preferences::downloadsTodayTracker() const
{
    DownloadsTodayTracker tracker;
    const QStringList dt = downloadsToday();
    tracker.date = dt.value(0);
    bool ok = false;
    const int v = dt.value(1).toInt(&ok);
    tracker.value = ok ? v : 0;
    tracker.dayStart = dayStart();
    return tracker;
}

void Preferences::saveDownloadsTodayTracker(const DownloadsTodayTracker &tracker)
{
    setDownloadsToday({tracker.date, QString::number(tracker.value)});
}

QVector<WslDrivePreference> Preferences::getWslDrives() const
{
    QVector<WslDrivePreference> drives;
    settings_->beginGroup(QStringLiteral("WindowsSubsystemLinux"));
    const int size = settings_->beginReadArray(QStringLiteral("drives"));
    for (int i = 0; i < size; ++i) {
        settings_->setArrayIndex(i);
        const QStringList value = settings_->value(QStringLiteral("drive")).toStringList();
        if (value.isEmpty())
            continue;
        WslDrivePreference pref;
        pref.driveLetter = value.value(0);
        pref.label = value.value(1);
        pref.autoMount = value.value(2).compare(QLatin1String("true"), Qt::CaseInsensitive) == 0
                         || value.value(2) == QLatin1String("1");
        pref.autoUnmount =
            value.value(3).compare(QLatin1String("true"), Qt::CaseInsensitive) == 0
            || value.value(3) == QLatin1String("1");
        drives.push_back(pref);
    }
    settings_->endArray();
    settings_->endGroup();
    return drives;
}

void Preferences::setWslDrives(const QVector<WslDrivePreference> &drives)
{
    settings_->beginGroup(QStringLiteral("WindowsSubsystemLinux"));
    settings_->remove(QStringLiteral("drives"));
    settings_->beginWriteArray(QStringLiteral("drives"));
    int index = 0;
    for (const WslDrivePreference &drive : drives) {
        if (!drive.autoMount && !drive.autoUnmount)
            continue;
        settings_->setArrayIndex(index++);
        settings_->setValue(QStringLiteral("drive"),
                            QStringList{drive.driveLetter, drive.label,
                                        drive.autoMount ? QStringLiteral("true")
                                                        : QStringLiteral("false"),
                                        drive.autoUnmount ? QStringLiteral("true")
                                                          : QStringLiteral("false")});
    }
    settings_->endArray();
    settings_->endGroup();
}

QStringList Preferences::getCustomPresetNames(PresetPrefType type) const
{
    QStringList names;
    settings_->beginGroup(QStringLiteral("Presets"));
    const int size = settings_->beginReadArray(presetTypeName(type));
    for (int i = 0; i < size; ++i) {
        settings_->setArrayIndex(i);
        names.append(settings_->value(QStringLiteral("name")).toString());
    }
    settings_->endArray();
    settings_->endGroup();
    return names;
}

QVector<QStringList> Preferences::getCustomPresetPrefLists(PresetPrefType type) const
{
    QVector<QStringList> lists;
    settings_->beginGroup(QStringLiteral("Presets"));
    const int size = settings_->beginReadArray(presetTypeName(type));
    for (int i = 0; i < size; ++i) {
        settings_->setArrayIndex(i);
        lists.append(settings_->value(QStringLiteral("pref_list")).toStringList());
    }
    settings_->endArray();
    settings_->endGroup();
    return lists;
}

void Preferences::setCustomPresets(PresetPrefType type, const QStringList &names,
                                   const QVector<QStringList> &prefLists)
{
    settings_->beginGroup(QStringLiteral("Presets"));
    settings_->remove(presetTypeName(type));
    settings_->beginWriteArray(presetTypeName(type));
    const int count = qMin(names.size(), prefLists.size());
    for (int i = 0; i < count; ++i) {
        settings_->setArrayIndex(i);
        settings_->setValue(QStringLiteral("name"), names.at(i));
        settings_->setValue(QStringLiteral("pref_list"), prefLists.at(i));
    }
    settings_->endArray();
    settings_->endGroup();
}
