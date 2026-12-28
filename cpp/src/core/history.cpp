#include "core/history.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>
#include <QVariant>

#include "core/filetypes.h"

namespace {
constexpr qint64 kMaxOffsetSeconds = 86400;
}

QString DownloadedSQL::defaultDatabasePath()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (base.isEmpty())
        base = QDir::homePath() + QStringLiteral("/.local/share");
    const QString dir = QDir(base).filePath(QStringLiteral("rapid-photo-downloader"));
    QDir().mkpath(dir);
    return QDir(dir).filePath(QStringLiteral("downloaded_files.sqlite"));
}

DownloadedSQL::DownloadedSQL(const QString &dbPath)
    : dbPath_(dbPath.isEmpty() ? defaultDatabasePath() : dbPath)
    , connectionName_(QStringLiteral("rpd_downloaded_")
                      + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName_);
    db_.setDatabaseName(dbPath_);
    open_ = db_.open();
    if (open_)
        updateTable(false);
}

DownloadedSQL::~DownloadedSQL()
{
    if (db_.isValid()) {
        db_.close();
        db_ = QSqlDatabase();
    }
    QSqlDatabase::removeDatabase(connectionName_);
}

void DownloadedSQL::updateTable(bool reset)
{
    if (!open_)
        return;

    QSqlQuery q(db_);
    if (reset) {
        q.exec(QStringLiteral("DROP TABLE IF EXISTS downloaded"));
        q.exec(QStringLiteral("VACUUM"));
    }
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS downloaded ("
        "file_name TEXT NOT NULL, "
        "mtime REAL NOT NULL, "
        "size INTEGER NOT NULL, "
        "download_name TEXT NOT NULL, "
        "download_datetime TEXT, "
        "PRIMARY KEY (file_name, mtime, size))"));
    q.exec(QStringLiteral(
        "CREATE INDEX IF NOT EXISTS download_datetime_idx ON downloaded (download_name)"));
}

int DownloadedSQL::count() const
{
    if (!open_)
        return 0;
    QSqlQuery q(db_);
    if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM downloaded")) || !q.next())
        return 0;
    return q.value(0).toInt();
}

void DownloadedSQL::addDownloadedFile(const QString &name, qint64 size,
                                      double modificationTimeSeconds,
                                      const QString &downloadFullFileName)
{
    if (!open_)
        return;
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO downloaded "
        "(file_name, size, mtime, download_name, download_datetime) "
        "VALUES (?, ?, ?, ?, ?)"));
    q.addBindValue(name);
    q.addBindValue(size);
    q.addBindValue(modificationTimeSeconds);
    q.addBindValue(downloadFullFileName);
    q.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
    q.exec();
}

void DownloadedSQL::importExistingMedia(const QString &photoFolder, const QString &videoFolder)
{
    if (!open_)
        return;
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "INSERT OR IGNORE INTO downloaded "
        "(file_name, size, mtime, download_name, download_datetime) "
        "VALUES (?, ?, ?, ?, ?)"));
    const QStringList roots = {photoFolder, videoFolder};
    db_.transaction();
    for (const QString &root : roots) {
        if (root.isEmpty() || !QFileInfo(root).isDir())
            continue;
        QDirIterator it(root, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo fi = it.fileInfo();
            const QString ext = extractExtension(fi.fileName());
            if (!fileKindForExtension(ext).has_value())
                continue;
            const QDateTime modified = fi.lastModified();
            q.addBindValue(fi.fileName());
            q.addBindValue(fi.size());
            q.addBindValue(modified.toMSecsSinceEpoch() / 1000.0);
            q.addBindValue(fi.absoluteFilePath());
            q.addBindValue(modified.toString(Qt::ISODate));
            q.exec();
        }
    }
    db_.commit();
}

QVector<int> DownloadedSQL::timeZoneOffsets(int resolutionMinutes)
{
    // Port of DownloadedSQL.time_zone_offsets generation:
    // interleave positive and negative offsets in steps of resolution up to +/-24h.
    const int step = resolutionMinutes * 60;
    QVector<int> offsets;
    const int maxSteps = kMaxOffsetSeconds / step;
    offsets.reserve(maxSteps * 2);
    for (int i = 1; i <= maxSteps; ++i) {
        offsets.push_back(i * step);
        offsets.push_back(-i * step);
    }
    return offsets;
}

HistoryRecord DownloadedSQL::fileDownloaded(const QString &name, qint64 size,
                                            double modificationTimeSeconds,
                                            int timeZoneOffsetResolutionMinutes)
{
    HistoryRecord record;
    if (!open_)
        return record;

    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "SELECT download_name, download_datetime FROM downloaded "
        "WHERE lower(file_name)=lower(?) AND size=? AND mtime=?"));
    q.addBindValue(name);
    q.addBindValue(size);
    q.addBindValue(modificationTimeSeconds);
    if (q.exec() && q.next()) {
        record.found = true;
        record.downloadName = q.value(0).toString();
        record.downloadDateTime = QDateTime::fromString(q.value(1).toString(), Qt::ISODate);
        return record;
    }

    if (timeZoneOffsetResolutionMinutes <= 0)
        return record;

    if (foundOffsetSeconds_ != 0) {
        QSqlQuery cached(db_);
        cached.prepare(QStringLiteral(
            "SELECT download_name, download_datetime FROM downloaded "
            "WHERE lower(file_name)=lower(?) AND size=? AND mtime=?"));
        cached.addBindValue(name);
        cached.addBindValue(size);
        cached.addBindValue(modificationTimeSeconds - foundOffsetSeconds_);
        if (cached.exec() && cached.next()) {
            record.found = true;
            record.downloadName = cached.value(0).toString();
            record.downloadDateTime = QDateTime::fromString(cached.value(1).toString(), Qt::ISODate);
            return record;
        }
    }

    QSqlQuery range(db_);
    range.prepare(QStringLiteral(
        "SELECT download_name, download_datetime, mtime FROM downloaded "
        "WHERE lower(file_name)=lower(?) AND size=? AND mtime<=? AND mtime>=?"));
    range.addBindValue(name);
    range.addBindValue(size);
    range.addBindValue(modificationTimeSeconds + kMaxOffsetSeconds);
    range.addBindValue(modificationTimeSeconds - kMaxOffsetSeconds);
    if (range.exec() && range.next()) {
        const double storedMtime = range.value(2).toDouble();
        const QVector<int> offsets = timeZoneOffsets(timeZoneOffsetResolutionMinutes);
        for (const int offset : offsets) {
            if (storedMtime + offset == modificationTimeSeconds) {
                foundOffsetSeconds_ = offset;
                record.found = true;
                record.downloadName = range.value(0).toString();
                record.downloadDateTime =
                    QDateTime::fromString(range.value(1).toString(), Qt::ISODate);
                return record;
            }
        }
    }
    return record;
}
