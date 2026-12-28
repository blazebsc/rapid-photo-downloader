#pragma once

#include <memory>

#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>

// Port of WSLWindowsDrivePrefs in raphodo/prefs/preferences.py.
struct WslDrivePreference {
    QString driveLetter;
    QString label;
    bool autoMount = false;
    bool autoUnmount = false;
};

// Port of DownloadsTodayTracker in raphodo/prefs/preferences.py.
struct DownloadsTodayTracker {
    QString date; // YYYY-MM-DD representing the current download day
    int value = 0;
    QString dayStart = QStringLiteral("03:00");

    static QString todayString();
    QPair<int, int> dayStartHourMinute() const;

    // Returns stored count when the download day has not rolled over, else -1.
    int getDownloadsToday() const;
    int getOrResetDownloadsToday();
    bool incrementDownloadsToday();
    void resetDownloadsToday(int value = 0);
    void setDownloadsToday(const QString &date, int value = 0);
};

enum class PresetPrefType {
    presetPhotoSubfolder = 1,
    presetVideoSubfolder = 2,
    presetPhotoRename = 3,
    presetVideoRename = 4,
};

// Port of Preferences in raphodo/prefs/preferences.py. Uses the same QSettings
// organization/application names and group layout as the Python app.
class Preferences
{
public:
    // Uses QSettings("Rapid Photo Downloader", "Rapid Photo Downloader").
    Preferences();
    // Uses an INI file at the given path (for tests and portable mode).
    explicit Preferences(const QString &iniFilePath);
    ~Preferences();

    Preferences(const Preferences &) = delete;
    Preferences &operator=(const Preferences &) = delete;

    QVariant value(const QString &key) const;
    void setValue(const QString &key, const QVariant &value);
    bool contains(const QString &key) const;
    void sync();
    void reset();
    QString settingsFilePath() const;

    // Rename / naming
    QString photoDownloadFolder() const;
    void setPhotoDownloadFolder(const QString &folder);
    QString videoDownloadFolder() const;
    void setVideoDownloadFolder(const QString &folder);
    QStringList photoSubfolder() const;
    QStringList videoSubfolder() const;
    QStringList photoRename() const;
    QStringList videoRename() const;
    QString photoExtension() const;
    QString videoExtension() const;
    QString dayStart() const;
    QStringList downloadsToday() const;
    void setDownloadsToday(const QStringList &value);
    int storedSequenceNo() const;
    void setStoredSequenceNo(int value);
    bool stripCharacters() const;
    bool synchronizeRawJpg() const;
    bool mustSynchronizeRawJpg() const;
    QStringList jobCodes() const;
    QString mostRecentJobCode() const;
    bool fileTypeUsesJobCode(int kind) const; // 0 photo, 1 video
    bool ignoredMdatatimeForMtpDng() const;

    // Scanning / devices
    QStringList foldersToScan() const;
    QStringList ignoredPaths() const;
    bool useReIgnoredPaths() const;
    bool scanSpecificFolders() const;
    bool deviceAutodetection() const;
    bool thisComputerSource() const;
    QString thisComputerPath() const;
    QStringList volumeWhitelist() const;
    QStringList volumeBlacklist() const;
    QStringList cameraBlacklist() const;

    // Download behaviour
    int conflictResolution() const;
    bool verifyFile() const;
    bool moveFiles() const;
    bool autoDownloadAtStartup() const;
    bool autoDownloadUponInsertion() const;
    bool autoUnmount() const;
    bool autoExit() const;

    // Backup
    bool backupFiles() const;
    bool backupDeviceAutodetection() const;
    QString photoBackupIdentifier() const;
    QString videoBackupIdentifier() const;
    QString backupPhotoLocation() const;
    QString backupVideoLocation() const;
    QStringList photoBackupDestinations() const;
    QStringList videoBackupDestinations() const;
    bool backupDuplicateOverwrite() const;

    // Metadata
    bool forceExiftool() const;
    bool forceExiftoolVideo() const;
    bool ignoreTimeZoneChanges() const;
    int timeZoneOffsetResolution() const;

    // Performance / thumbnails
    bool generateThumbnails() const;
    bool useThumbnailCache() const;
    bool saveFdoThumbnails() const;
    int maxCpuCores() const;
    int keepThumbnailsDays() const;

    // Display
    bool showSystemFolders() const;

    // Downloads today persistence
    DownloadsTodayTracker downloadsTodayTracker() const;
    void saveDownloadsTodayTracker(const DownloadsTodayTracker &tracker);

    // WSL Windows drive per-drive preferences (stored as /WindowsSubsystemLinux/drives).
    QVector<WslDrivePreference> getWslDrives() const;
    void setWslDrives(const QVector<WslDrivePreference> &drives);

    // Custom presets (stored under the "Presets" group as in the Python app).
    QStringList getCustomPresetNames(PresetPrefType type) const;
    QVector<QStringList> getCustomPresetPrefLists(PresetPrefType type) const;
    void setCustomPresets(PresetPrefType type, const QStringList &names,
                          const QVector<QStringList> &prefLists);

private:
    void migrateLegacyKeys();

    std::unique_ptr<QSettings> settings_;
};
