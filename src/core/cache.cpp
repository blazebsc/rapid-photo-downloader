#include "core/cache.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QVariant>

namespace {
bool ensurePrivateDir(const QString &path)
{
    QFileInfo info(path);
    if (info.exists() && !info.isDir()) {
        QFile::remove(path);
        info = QFileInfo(path);
    }
    if (!info.exists()) {
        if (!QDir().mkpath(path))
            return false;
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                         | QFileDevice::ExeOwner);
    }
    return QFileInfo(path).isDir();
}

QString randomTempPath(const QString &dir, const QString &extension)
{
    return QDir(dir).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces)
                              + QLatin1Char('.') + extension);
}
} // namespace

QString MD5Name::getUri(const QString &fullFileName, const QString &cameraModel)
{
    if (cameraModel.isEmpty()) {
        const QString abs = QFileInfo(fullFileName).absoluteFilePath();
        const QString encoded = QString::fromLatin1(
            QUrl::toPercentEncoding(abs, QByteArrayLiteral("/")));
        return QStringLiteral("file://") + encoded;
    }
    const QString path = cameraModel + QLatin1Char('/') + fullFileName;
    const QString encoded = QString::fromLatin1(
        QUrl::toPercentEncoding(path, QByteArrayLiteral("/")));
    return QStringLiteral("gphoto2://") + encoded;
}

QString MD5Name::md5HashName(const QString &fullFileName, const QString &cameraModel,
                             const QString &extension, QString *uriOut)
{
    const QString uri = getUri(fullFileName, cameraModel);
    if (uriOut)
        *uriOut = uri;
    const QByteArray hash = QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5)
                                .toHex();
    return QString::fromLatin1(hash) + QLatin1Char('.') + extension;
}

QString FdoCache::defaultFdoCacheBaseDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation))
        .filePath(QStringLiteral("thumbnails"));
}

FdoCache::FdoCache(const QString &cacheDir, const QString &failureDir)
    : cacheDir_(cacheDir)
    , failureDir_(failureDir)
{
    valid_ = ensurePrivateDir(cacheDir_);
    if (valid_ && !failureDir_.isEmpty())
        valid_ = ensurePrivateDir(failureDir_);
}

QString FdoCache::getThumbnailMd5Name(const QString &fullFileName,
                                      const QString &cameraModel) const
{
    return MD5Name::md5HashName(fullFileName, cameraModel);
}

QString FdoCache::saveThumbnail(const QString &fullFileName, qint64 size,
                                double modificationTime, bool generationFailed,
                                const QImage &thumbnail, const QString &cameraModel,
                                bool freeDesktopOrg) const
{
    if (!valid_)
        return {};

    // Save under both the real path and the path passed, which may include symlinks.
    const QString realPath = QFileInfo(fullFileName).canonicalFilePath();
    if (!realPath.isEmpty() && realPath != fullFileName) {
        saveThumbnail(realPath, size, modificationTime, generationFailed, thumbnail,
                      cameraModel, freeDesktopOrg);
    }

    QString uri;
    const QString md5Name = MD5Name::md5HashName(fullFileName, cameraModel,
                                                 QStringLiteral("png"), &uri);
    QString saveDir = cacheDir_;
    QImage img;
    if (generationFailed) {
        img = QImage(1, 1, QImage::Format_ARGB32);
        img.fill(Qt::transparent);
        saveDir = failureDir_.isEmpty() ? cacheDir_ : failureDir_;
    } else {
        img = thumbnail;
    }

    img.setText(QStringLiteral("Thumb::URI"), uri);
    img.setText(QStringLiteral("Thumb::MTime"),
                QString::number(static_cast<float>(modificationTime), 'g', 9));
    img.setText(QStringLiteral("Thumb::Size"), QString::number(size));

    if (freeDesktopOrg && !generationFailed && img.depth() != 8)
        img = img.convertToFormat(QImage::Format_Indexed8);

    const QString path = QDir(saveDir).filePath(md5Name);
    const QString tempPath = randomTempPath(saveDir, QStringLiteral("png"));
    if (!img.save(tempPath, "PNG"))
        return {};
    if (QFile::exists(path))
        QFile::remove(path);
    if (!QFile::rename(tempPath, path)) {
        QFile::remove(tempPath);
        return {};
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return md5Name;
}

GetThumbnail FdoCache::getThumbnail(const QString &fullFileName, double modificationTime,
                                    qint64 size, const QString &cameraModel) const
{
    GetThumbnail result;
    if (!valid_)
        return result;

    const QString md5Name = MD5Name::md5HashName(fullFileName, cameraModel);
    auto checkFile = [&](const QString &path) -> QImage {
        if (!QFileInfo::exists(path))
            return {};
        QImage png(path);
        if (png.isNull())
            return {};
        bool okM = false;
        bool okS = false;
        const double mtime = png.text(QStringLiteral("Thumb::MTime")).toDouble(&okM);
        const qint64 thumbSize = png.text(QStringLiteral("Thumb::Size")).toLongLong(&okS);
        if (okM && okS && qFuzzyCompare(mtime + 1.0, modificationTime + 1.0)
            && thumbSize == size) {
            return png;
        }
        return {};
    };

    const QString path = QDir(cacheDir_).filePath(md5Name);
    const QImage png = checkFile(path);
    if (!png.isNull()) {
        result.diskStatus = ThumbnailCacheDiskStatus::Found;
        result.thumbnail = png;
        result.path = path;
        return result;
    }
    if (!failureDir_.isEmpty()) {
        const QString failPath = QDir(failureDir_).filePath(md5Name);
        if (!checkFile(failPath).isNull())
            result.diskStatus = ThumbnailCacheDiskStatus::Failure;
    }
    return result;
}

QString FdoCache::modifyExistingThumbnailAndSaveCopy(
    const QString &existingCacheThumbnail, const QString &fullFileName,
    double modificationTime, qint64 size, bool errorOnMissingThumbnail) const
{
    const QString existing = QDir(cacheDir_).filePath(existingCacheThumbnail);
    if (!QFileInfo::exists(existing)) {
        Q_UNUSED(errorOnMissingThumbnail);
        return {};
    }
    const QImage thumbnail(existing);
    if (thumbnail.isNull())
        return {};
    return saveThumbnail(fullFileName, size, modificationTime, false, thumbnail, QString(),
                         false);
}

FdoCacheNormal::FdoCacheNormal(const QString &cacheDir)
    : FdoCache(cacheDir.isEmpty()
                   ? QDir(FdoCache::defaultFdoCacheBaseDirectory()).filePath(QStringLiteral("normal"))
                   : cacheDir)
{
}

FdoCacheLarge::FdoCacheLarge(const QString &cacheDir)
    : FdoCache(cacheDir.isEmpty()
                   ? QDir(FdoCache::defaultFdoCacheBaseDirectory()).filePath(QStringLiteral("large"))
                   : cacheDir)
{
}

QString ThumbnailCacheSql::defaultCacheDirectory()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (base.isEmpty())
        base = QDir::homePath() + QStringLiteral("/.cache");
    return QDir(base).filePath(QStringLiteral("rapid-photo-downloader/thumbnails"));
}

ThumbnailCacheSql::ThumbnailCacheSql(bool createTableIfNotExists, const QString &cacheDir)
    : cacheDir_(cacheDir.isEmpty() ? defaultCacheDirectory() : cacheDir)
    , connectionName_(QStringLiteral("rpd_thumbs_")
                      + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    valid_ = ensurePrivateDir(cacheDir_);
    if (!valid_)
        return;

    db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName_);
    db_.setDatabaseName(databasePath());
    dbOpen_ = db_.open();
    if (dbOpen_) {
        QSqlQuery pragma(db_);
        pragma.exec(QStringLiteral("PRAGMA busy_timeout=5000"));
    }
    if (dbOpen_ && createTableIfNotExists)
        updateTable(false);
}

ThumbnailCacheSql::~ThumbnailCacheSql()
{
    if (db_.isValid()) {
        db_.close();
        db_ = QSqlDatabase();
    }
    QSqlDatabase::removeDatabase(connectionName_);
}

QString ThumbnailCacheSql::databasePath() const
{
    return QDir(cacheDir_).filePath(QStringLiteral("thumbnail_cache.sqlite"));
}

void ThumbnailCacheSql::updateTable(bool reset)
{
    if (!dbOpen_)
        return;
    QSqlQuery q(db_);
    if (reset) {
        q.exec(QStringLiteral("DROP TABLE IF EXISTS cache"));
        q.exec(QStringLiteral("VACUUM"));
    }
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS cache ("
        "uri TEXT NOT NULL, "
        "mtime REAL NOT NULL, "
        "mdatatime REAL, "
        "size INTEGER NOT NULL, "
        "md5_name TEXT NOT NULL, "
        "orientation_unknown BOOLEAN NOT NULL, "
        "failure BOOLEAN NOT NULL, "
        "PRIMARY KEY (uri, mtime, size))"));
    q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS md5_name_idx ON cache (md5_name)"));
}

QString ThumbnailCacheSql::saveThumbnail(const QString &fullFileName, qint64 size,
                                         double mtime, double mdatatime,
                                         bool generationFailed, bool orientationUnknown,
                                         const QImage *thumbnail,
                                         const QString &cameraModel)
{
    if (!valid() || !dbOpen_)
        return {};

    QString uri;
    const QString md5Name = MD5Name::md5HashName(fullFileName, cameraModel,
                                                 QStringLiteral("jpg"), &uri);
    {
        QSqlQuery q(db_);
        q.prepare(QStringLiteral(
            "INSERT OR REPLACE INTO cache "
            "(uri, size, mtime, mdatatime, md5_name, orientation_unknown, failure) "
            "VALUES (?, ?, ?, ?, ?, ?, ?)"));
        q.addBindValue(uri);
        q.addBindValue(size);
        q.addBindValue(mtime);
        q.addBindValue(mdatatime);
        q.addBindValue(md5Name);
        q.addBindValue(orientationUnknown ? 1 : 0);
        q.addBindValue(generationFailed ? 1 : 0);
        if (!q.exec())
            return {};
    }

    if (generationFailed || !thumbnail || thumbnail->isNull())
        return {};

    const QString md5FullName = QDir(cacheDir_).filePath(md5Name);
    const QString tempPath = randomTempPath(cacheDir_, QStringLiteral("jpg"));
    if (!thumbnail->save(tempPath, "JPG", 75))
        return {};
    if (QFile::exists(md5FullName))
        QFile::remove(md5FullName);
    if (!QFile::rename(tempPath, md5FullName)) {
        QFile::remove(tempPath);
        return {};
    }
    QFile::setPermissions(md5FullName, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return md5FullName;
}

bool ThumbnailCacheSql::haveThumbnail(const QString &uri, qint64 size, double mtime,
                                      QString &md5Name, double &mdatatime,
                                      bool &orientationUnknown, bool &failure) const
{
    if (!dbOpen_)
        return false;
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "SELECT md5_name, mdatatime, orientation_unknown, failure FROM cache "
        "WHERE uri=? AND size=? AND mtime=?"));
    q.addBindValue(uri);
    q.addBindValue(size);
    q.addBindValue(mtime);
    if (!q.exec() || !q.next())
        return false;
    md5Name = q.value(0).toString();
    mdatatime = q.value(1).toDouble();
    orientationUnknown = q.value(2).toInt() != 0;
    failure = q.value(3).toInt() != 0;
    return true;
}

GetThumbnailPath ThumbnailCacheSql::getThumbnailPath(const QString &fullFileName, double mtime,
                                                     qint64 size,
                                                     const QString &cameraModel) const
{
    GetThumbnailPath result;
    if (!valid())
        return result;

    const QString uri = MD5Name::getUri(fullFileName, cameraModel);
    QString md5Name;
    double mdatatime = 0.0;
    bool orientationUnknown = false;
    bool failure = false;
    if (!haveThumbnail(uri, size, mtime, md5Name, mdatatime, orientationUnknown, failure))
        return result;

    result.mdatatime = mdatatime;
    if (failure) {
        result.diskStatus = ThumbnailCacheDiskStatus::Failure;
        return result;
    }

    const QString path = QDir(cacheDir_).filePath(md5Name);
    if (!QFileInfo::exists(path)) {
        const_cast<ThumbnailCacheSql *>(this)->deleteThumbnails({md5Name});
        return result;
    }
    result.diskStatus = ThumbnailCacheDiskStatus::Found;
    result.path = path;
    result.orientationUnknown = orientationUnknown;
    return result;
}

void ThumbnailCacheSql::deleteThumbnails(const QStringList &md5Names)
{
    if (!dbOpen_ || md5Names.isEmpty())
        return;
    // SQLite parameter limit: chunk large deletes like rpdsql.py.
    for (qsizetype start = 0; start < md5Names.size(); start += 900) {
        const QStringList chunk = md5Names.mid(start, 900);
        QStringList placeholders;
        for (qsizetype i = 0; i < chunk.size(); ++i)
            placeholders.append(QStringLiteral("?"));
        QSqlQuery q(db_);
        q.prepare(QStringLiteral("DELETE FROM cache WHERE md5_name IN (%1)")
                      .arg(placeholders.join(QLatin1Char(','))));
        for (const QString &name : chunk)
            q.addBindValue(name);
        q.exec();
    }
}

QStringList ThumbnailCacheSql::allMd5Names() const
{
    QStringList names;
    if (!dbOpen_)
        return names;
    QSqlQuery q(db_);
    if (q.exec(QStringLiteral("SELECT md5_name FROM cache"))) {
        while (q.next())
            names.append(q.value(0).toString());
    }
    return names;
}

void ThumbnailCacheSql::cleanupCache(int days)
{
    if (!valid())
        return;
    const qint64 periodMs = static_cast<qint64>(days) * 24 * 60 * 60 * 1000;
    const QDateTime cutoff = QDateTime::currentDateTime().addMSecs(-periodMs);
    QStringList deleted;
    const QFileInfoList entries =
        QDir(cacheDir_).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries) {
        if (fi.lastRead() < cutoff) {
            if (QFile::remove(fi.absoluteFilePath()))
                deleted.append(fi.fileName());
        }
    }
    if (!deleted.isEmpty())
        deleteThumbnails(deleted);
}

void ThumbnailCacheSql::clear()
{
    if (!valid())
        return;
    if (dbOpen_) {
        QSqlQuery q(db_);
        q.exec(QStringLiteral("DELETE FROM cache"));
    }
    const QFileInfoList entries =
        QDir(cacheDir_).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries) {
        if (fi.fileName() == QLatin1String("thumbnail_cache.sqlite"))
            continue;
        QFile::remove(fi.absoluteFilePath());
    }
}

void ThumbnailCacheSql::purgeCache()
{
    if (valid() && !cacheDir_.isEmpty() && QDir(cacheDir_).exists()) {
        if (db_.isValid()) {
            db_.close();
            dbOpen_ = false;
        }
        QDir(cacheDir_).removeRecursively();
    }
}

int ThumbnailCacheSql::count() const
{
    if (!dbOpen_)
        return 0;
    QSqlQuery q(db_);
    if (!q.exec(QStringLiteral("SELECT COUNT(*) FROM cache")) || !q.next())
        return 0;
    return q.value(0).toInt();
}

qint64 ThumbnailCacheSql::cacheSize() const
{
    if (!valid())
        return 0;
    qint64 total = 0;
    const QFileInfoList entries =
        QDir(cacheDir_).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries)
        total += fi.size();
    return total;
}

qint64 ThumbnailCacheSql::dbSize() const
{
    const QFileInfo info(databasePath());
    return info.exists() ? info.size() : 0;
}

void ThumbnailCacheSql::vacuum()
{
    if (dbOpen_) {
        QSqlQuery q(db_);
        q.exec(QStringLiteral("VACUUM"));
    }
}

ThumbnailCacheSql::OptimizeResult ThumbnailCacheSql::optimize()
{
    OptimizeResult result;
    if (!valid())
        return result;

    const QStringList rows = allMd5Names();
    QSet<QString> rowSet(rows.begin(), rows.end());

    QStringList toDeleteFromDb;
    for (const QString &md5 : rows) {
        if (!QFileInfo::exists(QDir(cacheDir_).filePath(md5)))
            toDeleteFromDb.append(md5);
    }
    deleteThumbnails(toDeleteFromDb);

    QStringList toDeleteFromFs;
    const QFileInfoList entries =
        QDir(cacheDir_).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries) {
        if (fi.fileName() == QLatin1String("thumbnail_cache.sqlite"))
            continue;
        if (!rowSet.contains(fi.fileName()))
            toDeleteFromFs.append(fi.absoluteFilePath());
    }
    for (const QString &path : toDeleteFromFs)
        QFile::remove(path);

    const qint64 before = dbSize();
    vacuum();
    result.dbRowsRemoved = toDeleteFromDb.size();
    result.fsFilesRemoved = toDeleteFromFs.size();
    result.bytesReclaimed = before - dbSize();
    return result;
}
