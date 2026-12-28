#pragma once

#include <QDateTime>
#include <QString>
#include <QSqlDatabase>

struct HistoryRecord {
    bool found = false;
    QString downloadName;
    QDateTime downloadDateTime;
};

// Port of DownloadedSQL in raphodo/rpdsql.py.
// Detects previously downloaded files by name + size + modification time.
class DownloadedSQL
{
public:
    // Defaults to <GenericDataLocation>/rapid-photo-downloader/downloaded_files.sqlite
    // (same location as the Python app). Pass ":memory:" for tests.
    explicit DownloadedSQL(const QString &dbPath = QString());
    ~DownloadedSQL();

    DownloadedSQL(const DownloadedSQL &) = delete;
    DownloadedSQL &operator=(const DownloadedSQL &) = delete;

    bool isOpen() const { return open_; }
    QString databasePath() const { return dbPath_; }

    void updateTable(bool reset = false);
    int count() const;

    void addDownloadedFile(const QString &name, qint64 size, double modificationTimeSeconds,
                           const QString &downloadFullFileName);

    // Imports existing media files from destination folders that are not yet in the
    // history database (best-effort reconstruction after a history reset).
    void importExistingMedia(const QString &photoFolder, const QString &videoFolder);

    // timeZoneOffsetResolutionMinutes: 0 disables the +/-24h time-zone tolerance logic,
    // 15/30/60 match the Python preferences.time_zone_offset_resolution values.
    HistoryRecord fileDownloaded(const QString &name, qint64 size,
                                 double modificationTimeSeconds,
                                 int timeZoneOffsetResolutionMinutes = 0);

    static QString defaultDatabasePath();

private:
    static QVector<int> timeZoneOffsets(int resolutionMinutes);

    QString dbPath_;
    QString connectionName_;
    QSqlDatabase db_;
    bool open_ = false;
    int foundOffsetSeconds_ = 0;
};
