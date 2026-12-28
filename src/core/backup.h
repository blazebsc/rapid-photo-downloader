#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include "core/downloader.h"

class Preferences;

struct BackupDestination {
    QString path;
    bool photos = false;
    bool videos = false;
};

struct BackupSettings {
    bool backupFiles = false;
    bool deviceAutodetection = true;
    QString photoBackupLocation;
    QString videoBackupLocation;
    QString photoBackupIdentifier;
    QString videoBackupIdentifier;
    bool overwriteDuplicates = false;
    bool verifyFile = false;
    bool warnFsMetadataError = false;
};

struct BackupResult {
    bool success = false;
    bool skipped = false;
    bool overwritten = false;
    QString sourceName;
    QString backupPath;
    QString destinationPath;
    QStringList sidecarPaths;
    QStringList warnings;
    QString error;
};

// Port of BackupFilesWorker (raphodo/backupfile.py) and backup destination handling
// from devices.py / rapid.py. Backs up completed downloads (and their sidecars) to one
// or more backup destinations, applying the identifier suffix when autodetection is used.
class BackupManager
{
public:
    BackupManager(QVector<BackupDestination> destinations, BackupSettings settings);

    // Backs up every successful download result to each applicable destination.
    QVector<BackupResult> backupDownloads(const QVector<DownloadResult> &downloads) const;

    BackupResult backupOne(const DownloadResult &download,
                           const BackupDestination &destination) const;

    const QVector<BackupDestination> &destinations() const { return destinations_; }

    // Mirrors Preferences.get_all_backup_devices / check_backup_destination.
    static QVector<BackupDestination> destinationsFromPreferences(const Preferences &prefs);
    static BackupSettings settingsFromPreferences(const Preferences &prefs);

    // Copies a file preserving modification time; returns false and fills error on failure.
    static bool copyFileWithMetadata(const QString &source, const QString &destination,
                                     QString *error, bool verifyMd5 = false,
                                     const QString &expectedMd5 = QString());

private:
    QVector<BackupDestination> destinations_;
    BackupSettings settings_;
};
