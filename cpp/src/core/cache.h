#pragma once

#include <QImage>
#include <QSqlDatabase>
#include <QString>

enum class ThumbnailCacheDiskStatus { NotFound, Found, Failure };

struct GetThumbnail {
    ThumbnailCacheDiskStatus diskStatus = ThumbnailCacheDiskStatus::NotFound;
    QImage thumbnail;
    QString path;
};

struct GetThumbnailPath {
    ThumbnailCacheDiskStatus diskStatus = ThumbnailCacheDiskStatus::NotFound;
    QString path;
    double mdatatime = 0.0;
    bool orientationUnknown = false;
};

// Port of MD5Name / Cache / FdoCacheNormal / FdoCacheLarge in raphodo/cache.py.
class MD5Name
{
public:
    static QString getUri(const QString &fullFileName, const QString &cameraModel = QString());
    static QString md5HashName(const QString &fullFileName, const QString &cameraModel = QString(),
                               const QString &extension = QStringLiteral("png"),
                               QString *uriOut = nullptr);
};

class FdoCache
{
public:
    explicit FdoCache(const QString &cacheDir, const QString &failureDir = QString());
    virtual ~FdoCache() = default;

    bool valid() const { return valid_; }
    QString cacheDir() const { return cacheDir_; }

    QString saveThumbnail(const QString &fullFileName, qint64 size, double modificationTime,
                          bool generationFailed, const QImage &thumbnail,
                          const QString &cameraModel = QString(),
                          bool freeDesktopOrg = true) const;

    GetThumbnail getThumbnail(const QString &fullFileName, double modificationTime,
                              qint64 size, const QString &cameraModel = QString()) const;

    QString getThumbnailMd5Name(const QString &fullFileName,
                                const QString &cameraModel = QString()) const;

    QString modifyExistingThumbnailAndSaveCopy(const QString &existingCacheThumbnail,
                                               const QString &fullFileName,
                                               double modificationTime, qint64 size,
                                               bool errorOnMissingThumbnail) const;

    static QString defaultFdoCacheBaseDirectory();

protected:
    QString cacheDir_;
    QString failureDir_;
    bool valid_ = false;
};

class FdoCacheNormal : public FdoCache
{
public:
    explicit FdoCacheNormal(const QString &cacheDir = QString());
};

class FdoCacheLarge : public FdoCache
{
public:
    explicit FdoCacheLarge(const QString &cacheDir = QString());
};

// Port of CacheSQL / ThumbnailCacheSql in raphodo/rpdsql.py and cache.py.
class ThumbnailCacheSql
{
public:
    explicit ThumbnailCacheSql(bool createTableIfNotExists = true,
                               const QString &cacheDir = QString());
    ~ThumbnailCacheSql();

    ThumbnailCacheSql(const ThumbnailCacheSql &) = delete;
    ThumbnailCacheSql &operator=(const ThumbnailCacheSql &) = delete;

    bool valid() const { return valid_ && dbOpen_; }
    QString cacheDir() const { return cacheDir_; }
    QString databasePath() const;

    QString saveThumbnail(const QString &fullFileName, qint64 size, double mtime,
                          double mdatatime, bool generationFailed, bool orientationUnknown,
                          const QImage *thumbnail,
                          const QString &cameraModel = QString());

    GetThumbnailPath getThumbnailPath(const QString &fullFileName, double mtime, qint64 size,
                                      const QString &cameraModel = QString()) const;

    void cleanupCache(int days = 30);
    void purgeCache();
    // Deletes all cached thumbnail files and database rows while keeping the database open.
    void clear();
    int count() const;
    qint64 cacheSize() const;
    qint64 dbSize() const;
    struct OptimizeResult {
        int dbRowsRemoved = 0;
        int fsFilesRemoved = 0;
        qint64 bytesReclaimed = 0;
    };
    OptimizeResult optimize();

    static QString defaultCacheDirectory();

private:
    void updateTable(bool reset = false);
    bool haveThumbnail(const QString &uri, qint64 size, double mtime, QString &md5Name,
                       double &mdatatime, bool &orientationUnknown, bool &failure) const;
    void deleteThumbnails(const QStringList &md5Names);
    QStringList allMd5Names() const;
    void vacuum();

    QString cacheDir_;
    QString connectionName_;
    QSqlDatabase db_;
    bool valid_ = false;
    bool dbOpen_ = false;
};
