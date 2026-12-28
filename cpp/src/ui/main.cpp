#include <cstdio>

#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QSocketNotifier>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QLocale>
#include <QLockFile>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTextStream>
#include <QTranslator>

#include "core/cache.h"
#include "core/devicefactory.h"
#include "core/exiftoolprocess.h"
#include "core/filetypes.h"
#include "core/history.h"
#include "core/namegenerator.h"
#include "core/preferences.h"
#include "ui/mainwindow.h"
#include "ui/theme.h"
#ifdef RPD_HAS_GPHOTO2
#include "source/gphotosource.h"
#endif

#if defined(Q_OS_UNIX)
#include <csignal>
#include <unistd.h>
#endif

namespace {

#if defined(Q_OS_UNIX)
int gSignalPipe[2] = {-1, -1};

void unixSignalHandler(int)
{
    const char byte = 1;
    const ssize_t written = ::write(gSignalPipe[1], &byte, sizeof(byte));
    (void)written;
}

void installSignalHandlers(QApplication &app)
{
    if (::pipe(gSignalPipe) != 0)
        return;
    auto *notifier = new QSocketNotifier(gSignalPipe[0], QSocketNotifier::Read, &app);
    QObject::connect(notifier, &QSocketNotifier::activated, &app, [notifier]() {
        char byte = 0;
        const ssize_t r = ::read(gSignalPipe[0], &byte, sizeof(byte));
        (void)r;
        notifier->setEnabled(false);
        QApplication::closeAllWindows();
    });
    struct sigaction action {};
    action.sa_handler = &unixSignalHandler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);
}
#endif
const QString kVersion = QStringLiteral("0.9.38a1.dev1");

QStringList simpleRenamePrefs(bool video)
{
    const QString dateL1 = video ? NamePrefs::VideoDate : NamePrefs::ImageDate;
    return {
        NamePrefs::DateTime, dateL1, QStringLiteral("YYYYMMDD"),
        NamePrefs::Text, QStringLiteral("-"), QString(),
        NamePrefs::DateTime, dateL1, QStringLiteral("HHMM"),
        NamePrefs::Text, QStringLiteral("-"), QString(),
        NamePrefs::Sequences, NamePrefs::DownloadSeqNumber, NamePrefs::SequenceNumber1,
    };
}

bool isOn(const QString &value)
{
    return value.compare(QLatin1String("on"), Qt::CaseInsensitive) == 0;
}

QString gLogFilePath;
QMutex gLogMutex;
int gConsoleLevel = 2; // 0 debug, 1 info, 2 warning+

void messageHandler(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    const char *level = "debug";
    int severity = 0;
    switch (type) {
    case QtDebugMsg: level = "debug"; severity = 0; break;
    case QtInfoMsg: level = "info"; severity = 1; break;
    case QtWarningMsg: level = "warning"; severity = 2; break;
    case QtCriticalMsg: level = "critical"; severity = 2; break;
    case QtFatalMsg: level = "fatal"; severity = 2; break;
    }
    const QString line = QStringLiteral("[%1] %2: %3\n")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                                  QString::fromLatin1(level), message);
    {
        QMutexLocker locker(&gLogMutex);
        if (!gLogFilePath.isEmpty()) {
            QFile file(gLogFilePath);
            if (file.open(QIODevice::Append | QIODevice::Text)) {
                QTextStream stream(&file);
                stream << line;
            }
        }
    }
    if (severity >= gConsoleLevel)
        std::fprintf(stderr, "%s", line.toLocal8Bit().constData());
}

void rotateLogFileIfNeeded(const QString &logPath)
{
    // Rotate at 1 MB, keeping up to 10 previous logs (mirrors iplogging.py rotation).
    const QFileInfo info(logPath);
    if (!info.exists() || info.size() < 1024 * 1024)
        return;
    for (int i = 10; i >= 1; --i) {
        const QString older = i == 1 ? logPath : logPath + QStringLiteral(".%1").arg(i - 1);
        const QString target = logPath + QStringLiteral(".%1").arg(i);
        if (QFileInfo::exists(target))
            QFile::remove(target);
        if (QFileInfo::exists(older))
            QFile::rename(older, target);
    }
}

void setupLogging()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (base.isEmpty())
        base = QDir::homePath() + QStringLiteral("/.cache");
    const QString logDir =
        QDir(base).filePath(QStringLiteral("rapid-photo-downloader/log"));
    if (!QDir().mkpath(logDir))
        return;
    gLogFilePath = QDir(logDir).filePath(QStringLiteral("rapid-photo-downloader.log"));
    rotateLogFileIfNeeded(gLogFilePath);
    qInstallMessageHandler(messageHandler);
    qInfo("Rapid Photo Downloader %s starting", qPrintable(kVersion));
}

void loadTranslations(QApplication &app, const Preferences &prefs)
{
    QStringList languages;
    const QString prefLang = prefs.value(QStringLiteral("language")).toString();
    if (!prefLang.isEmpty())
        languages.append(prefLang);
    const QLocale locale = QLocale::system();
    for (const QString &uiLang : locale.uiLanguages()) {
        QString normalized = uiLang;
        normalized.replace(QLatin1Char('-'), QLatin1Char('_'));
        languages.append(normalized);
        const qsizetype underscore = normalized.indexOf(QLatin1Char('_'));
        if (underscore > 0)
            languages.append(normalized.left(underscore));
    }

    QStringList dirs;
#ifdef RPD_TRANSLATIONS_DIR
    dirs.append(QStringLiteral(RPD_TRANSLATIONS_DIR));
#endif
    dirs.append(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations")));
    dirs.append(QDir(QCoreApplication::applicationDirPath())
                    .filePath(QStringLiteral("../share/rapid-photo-downloader/translations")));

    auto *translator = new QTranslator(&app);
    for (const QString &dir : dirs) {
        for (const QString &lang : languages) {
            if (translator->load(QDir(dir).filePath(lang + QStringLiteral(".qm")))) {
                app.installTranslator(translator);
                return;
            }
        }
    }
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Rapid Photo Downloader"));
    QApplication::setOrganizationDomain(QStringLiteral("damonlynch.net"));
    QApplication::setApplicationName(QStringLiteral("Rapid Photo Downloader"));
    QApplication::setApplicationVersion(kVersion);
    QApplication::setDesktopFileName(QStringLiteral("net.damonlynch.RapidPhotoDownloader"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Downloads, renames and backs up photos and videos from cameras, "
                       "phones, memory cards and other devices."));
    parser.addHelpOption();
    parser.addOption(QCommandLineOption(QStringLiteral("version"),
                                        QStringLiteral("Displays version information.")));
    parser.addOption({QStringLiteral("detailed-version"),
                      QStringLiteral("Show version numbers of program and libraries and exit.")});
    parser.addOption(QCommandLineOption(
        {QStringLiteral("e"), QStringLiteral("extensions")},
        QStringLiteral("List recognized photo and video extensions and exit.")));
    parser.addOption({QStringLiteral("photo-renaming"),
                      QStringLiteral("Turn photo renaming on or off."), QStringLiteral("on|off")});
    parser.addOption({QStringLiteral("video-renaming"),
                      QStringLiteral("Turn video renaming on or off."), QStringLiteral("on|off")});
    parser.addOption(QCommandLineOption(
        {QStringLiteral("a"), QStringLiteral("auto-detect")},
        QStringLiteral("Turn device auto detection on or off."), QStringLiteral("on|off")));
    parser.addOption(QCommandLineOption(
        {QStringLiteral("t"), QStringLiteral("this-computer")},
        QStringLiteral("Turn downloading from This Computer on or off."),
        QStringLiteral("on|off")));
    parser.addOption({QStringLiteral("this-computer-location"),
                      QStringLiteral("Folder on this computer to download from."), QStringLiteral("PATH")});
    parser.addOption({QStringLiteral("photo-destination"),
                      QStringLiteral("Where photos are downloaded to."), QStringLiteral("PATH")});
    parser.addOption({QStringLiteral("video-destination"),
                      QStringLiteral("Where videos are downloaded to."), QStringLiteral("PATH")});
    parser.addOption(QCommandLineOption(
        {QStringLiteral("b"), QStringLiteral("backup")},
        QStringLiteral("Turn backing up photos and videos on or off."),
        QStringLiteral("on|off")));
    parser.addOption({QStringLiteral("backup-auto-detect"),
                      QStringLiteral("Turn automatic backup device detection on or off."), QStringLiteral("on|off")});
    parser.addOption({QStringLiteral("photo-backup-identifier"),
                      QStringLiteral("Folder identifying auto-detected photo backup devices."),
                      QStringLiteral("FOLDER")});
    parser.addOption({QStringLiteral("video-backup-identifier"),
                      QStringLiteral("Folder identifying auto-detected video backup devices."),
                      QStringLiteral("FOLDER")});
    parser.addOption({QStringLiteral("photo-backup-location"),
                      QStringLiteral("Photo backup path when auto-detection is off."), QStringLiteral("PATH")});
    parser.addOption({QStringLiteral("video-backup-location"),
                      QStringLiteral("Video backup path when auto-detection is off."), QStringLiteral("PATH")});
    parser.addOption({QStringLiteral("ignore-other-photo-file-types"),
                      QStringLiteral("Ignore TIFF/MPO photos.")});
    parser.addOption({QStringLiteral("auto-download-startup"),
                      QStringLiteral("Start downloading on startup."), QStringLiteral("on|off")});
    parser.addOption({QStringLiteral("auto-download-device-insertion"),
                      QStringLiteral("Start downloading when a device is inserted."), QStringLiteral("on|off")});
    parser.addOption({QStringLiteral("thumbnail-cache"),
                      QStringLiteral("Use the thumbnail cache."), QStringLiteral("on|off")});
    parser.addOption({QStringLiteral("delete-thumbnail-cache"),
                      QStringLiteral("Delete the thumbnail cache and exit.")});
    parser.addOption({QStringLiteral("forget-remembered-files"),
                      QStringLiteral("Forget previously downloaded files and exit.")});
    parser.addOption({QStringLiteral("reset"),
                      QStringLiteral("Reset all settings, caches and history, and exit.")});
    parser.addOption({QStringLiteral("log-gphoto2"),
                      QStringLiteral("Include gphoto2 debugging information in logs.")});
    parser.addOption({QStringLiteral("camera-info"),
                      QStringLiteral("Print information about attached cameras and exit.")});
    parser.addOption({QStringLiteral("theme"),
                      QStringLiteral("Color theme: system, light or dark."), QStringLiteral("mode")});
    parser.addOption({QStringLiteral("force-system-theme"),
                      QStringLiteral("Use system Qt theme instead of the built-in theme.")});
    parser.addOption(QCommandLineOption(
        {QStringLiteral("v"), QStringLiteral("verbose")}, QStringLiteral("Verbose output.")));
    parser.addOption({QStringLiteral("debug"), QStringLiteral("Debug output.")});
    parser.addPositionalArgument(QStringLiteral("path"),
                                 QStringLiteral("Device or folder path to select."),
                                 QStringLiteral("[path]"));
    parser.process(app);

#if defined(Q_OS_LINUX)
    if (::geteuid() == 0) {
        std::fprintf(stderr, "Never run this program as the sudo / root user.\n");
        return 1;
    }
#endif

    if (parser.isSet(QStringLiteral("version"))) {
        std::printf("Rapid Photo Downloader %s\n", qPrintable(kVersion));
        return 0;
    }

    if (parser.isSet(QStringLiteral("detailed-version"))) {
        std::printf("Rapid Photo Downloader %s (C++/Qt6)\n", qPrintable(kVersion));
        std::printf("Qt: %s\n", qVersion());
        const QString et = ExifToolProcess::version();
        std::printf("ExifTool: %s\n", et.isEmpty() ? "not found" : qPrintable(et));
#ifdef RPD_HAS_EXIV2
        std::printf("Exiv2: %s\n", RPD_EXIV2_VERSION);
#else
        std::printf("Exiv2: not built\n");
#endif
#ifdef RPD_HAS_MEDIAINFO
        std::printf("MediaInfo: %s\n", RPD_MEDIAINFO_VERSION);
#else
        std::printf("MediaInfo: not built\n");
#endif
#ifdef RPD_HAS_LIBHEIF
        std::printf("libheif: %s\n", RPD_LIBHEIF_VERSION);
#else
        std::printf("libheif: not built\n");
#endif
#ifdef RPD_HAS_LIBRAW
        std::printf("LibRaw: %s\n", RPD_LIBRAW_VERSION);
#else
        std::printf("LibRaw: not built\n");
#endif
#ifdef RPD_HAS_GPHOTO2
        std::printf("libgphoto2: %s\n", RPD_GPHOTO2_VERSION);
#else
        std::printf("libgphoto2: not built\n");
#endif
        return 0;
    }

    if (parser.isSet(QStringLiteral("extensions"))) {
        QStringList photos = photoExtensionsList();
        QStringList videos = videoExtensionsList();
        for (QString &s : photos)
            s = s.toUpper();
        for (QString &s : videos)
            s = s.toUpper();
        std::printf("Photos: %s\n", qPrintable(photos.join(QStringLiteral(", "))));
        std::printf("Videos: %s\n", qPrintable(videos.join(QStringLiteral(", "))));
        return 0;
    }

    Preferences prefs;

    if (parser.isSet(QStringLiteral("reset"))) {
        prefs.reset();
        DownloadedSQL history;
        history.updateTable(true);
        ThumbnailCacheSql cache(true);
        cache.purgeCache();
        std::printf("All settings and caches have been reset.\n");
        return 0;
    }

    if (parser.isSet(QStringLiteral("forget-remembered-files"))) {
        DownloadedSQL history;
        const int count = history.count();
        history.updateTable(true);
        std::printf("%d remembered files have been forgotten.\n", count);
        return 0;
    }

    if (parser.isSet(QStringLiteral("delete-thumbnail-cache"))) {
        ThumbnailCacheSql cache(true);
        const int count = cache.count();
        cache.purgeCache();
        std::printf("Thumbnail cache reset (%d thumbnails removed).\n", count);
        return 0;
    }

    if (parser.isSet(QStringLiteral("camera-info"))) {
        for (const DeviceInfo &info : discoverDevices()) {
            if (info.kind == DeviceKind::Camera || info.kind == DeviceKind::Phone) {
                std::printf("%s\n  model: %s\n  uri: %s\n",
                            qPrintable(info.displayName), qPrintable(info.model),
                            qPrintable(info.uri));
            }
        }
        return 0;
    }

    // Apply command-line preference overrides.
    if (parser.isSet(QStringLiteral("photo-renaming"))) {
        const bool on = isOn(parser.value(QStringLiteral("photo-renaming")));
        prefs.setValue(QStringLiteral("photo_rename"),
                       on ? simpleRenamePrefs(false)
                          : NameGenerator::defaultRenamePrefs(FileKind::Photo));
    }
    if (parser.isSet(QStringLiteral("video-renaming"))) {
        const bool on = isOn(parser.value(QStringLiteral("video-renaming")));
        prefs.setValue(QStringLiteral("video_rename"),
                       on ? simpleRenamePrefs(true)
                          : NameGenerator::defaultRenamePrefs(FileKind::Video));
    }
    if (parser.isSet(QStringLiteral("a")))
        prefs.setValue(QStringLiteral("device_autodetection"),
                       isOn(parser.value(QStringLiteral("a"))));
    if (parser.isSet(QStringLiteral("t")))
        prefs.setValue(QStringLiteral("this_computer_source"),
                       isOn(parser.value(QStringLiteral("t"))));
    if (parser.isSet(QStringLiteral("this-computer-location")))
        prefs.setValue(QStringLiteral("this_computer_path"),
                       QDir(parser.value(QStringLiteral("this-computer-location"))).absolutePath());
    if (parser.isSet(QStringLiteral("photo-destination")))
        prefs.setPhotoDownloadFolder(
            QDir(parser.value(QStringLiteral("photo-destination"))).absolutePath());
    if (parser.isSet(QStringLiteral("video-destination")))
        prefs.setVideoDownloadFolder(
            QDir(parser.value(QStringLiteral("video-destination"))).absolutePath());
    if (parser.isSet(QStringLiteral("backup")))
        prefs.setValue(QStringLiteral("backup_files"),
                       isOn(parser.value(QStringLiteral("backup"))));
    if (parser.isSet(QStringLiteral("backup-auto-detect")))
        prefs.setValue(QStringLiteral("backup_device_autodetection"),
                       isOn(parser.value(QStringLiteral("backup-auto-detect"))));
    if (parser.isSet(QStringLiteral("photo-backup-identifier")))
        prefs.setValue(QStringLiteral("photo_backup_identifier"),
                       parser.value(QStringLiteral("photo-backup-identifier")));
    if (parser.isSet(QStringLiteral("video-backup-identifier")))
        prefs.setValue(QStringLiteral("video_backup_identifier"),
                       parser.value(QStringLiteral("video-backup-identifier")));
    if (parser.isSet(QStringLiteral("photo-backup-location")))
        prefs.setValue(QStringLiteral("backup_photo_location"),
                       QDir(parser.value(QStringLiteral("photo-backup-location"))).absolutePath());
    if (parser.isSet(QStringLiteral("video-backup-location")))
        prefs.setValue(QStringLiteral("backup_video_location"),
                       QDir(parser.value(QStringLiteral("video-backup-location"))).absolutePath());
    if (parser.isSet(QStringLiteral("auto-download-startup")))
        prefs.setValue(QStringLiteral("auto_download_at_startup"),
                       isOn(parser.value(QStringLiteral("auto-download-startup"))));
    if (parser.isSet(QStringLiteral("auto-download-device-insertion")))
        prefs.setValue(QStringLiteral("auto_download_upon_device_insertion"),
                       isOn(parser.value(QStringLiteral("auto-download-device-insertion"))));
    if (parser.isSet(QStringLiteral("thumbnail-cache")))
        prefs.setValue(QStringLiteral("use_thumbnail_cache"),
                       isOn(parser.value(QStringLiteral("thumbnail-cache"))));
    if (parser.isSet(QStringLiteral("theme"))) {
        const QString themeMode = parser.value(QStringLiteral("theme")).toLower();
        if (themeModes().contains(themeMode))
            prefs.setValue(QStringLiteral("theme"), themeMode);
    }
    QString initialPath;
    if (!parser.positionalArguments().isEmpty()) {
        initialPath = parser.positionalArguments().first();
        if (parser.isSet(QStringLiteral("a")) || parser.isSet(QStringLiteral("t"))) {
            std::fprintf(stderr,
                         "When specifying a path on the command line, do not also specify\n"
                         "an option for device auto detection or a path on \"This Computer\".\n");
            return 1;
        }
        const bool mediaPath =
            initialPath.startsWith(QLatin1String("/media/"))
            || initialPath.startsWith(QLatin1String("/run/media/"))
            || initialPath.startsWith(QLatin1String("/run/user/"))
            || initialPath.startsWith(QLatin1String("gphoto2://"))
            || initialPath.startsWith(QLatin1String("wpd://"))
            || initialPath.startsWith(QLatin1String("icdevice://"));
        if (mediaPath) {
            prefs.setValue(QStringLiteral("device_autodetection"), true);
            prefs.setValue(QStringLiteral("this_computer_source"), false);
        } else {
            prefs.setValue(QStringLiteral("device_autodetection"), false);
            prefs.setValue(QStringLiteral("this_computer_source"), true);
            prefs.setValue(QStringLiteral("this_computer_path"),
                           QDir(initialPath).absolutePath());
        }
    }
    prefs.sync();

    // Single instance, matching QtSingleApplication behaviour in rapid.py.
    QLockFile instanceLock(QDir(QDir::tempPath())
                               .filePath(QStringLiteral("rapid-photo-downloader-cpp.lock")));
    if (!instanceLock.tryLock(0)) {
        std::printf("Rapid Photo Downloader is already running\n");
        return 0;
    }
    setupLogging();
#ifdef RPD_HAS_GPHOTO2
    if (parser.isSet(QStringLiteral("log-gphoto2")))
        GPhotoSource::enableLogging();
#endif
#if defined(Q_OS_UNIX)
    installSignalHandlers(app);
#endif
    loadTranslations(app, prefs);

    if (parser.isSet(QStringLiteral("debug")))
        gConsoleLevel = 0;
    else if (parser.isSet(QStringLiteral("verbose")))
        gConsoleLevel = 1;

    QApplication::setWindowIcon(QIcon(QStringLiteral(":/assets/rapid-photo-downloader.svg")));
#ifdef RPD_SOURCE_DATA_DIR
    if (QApplication::windowIcon().isNull()) {
        const QString iconPath = QStringLiteral(
            RPD_SOURCE_DATA_DIR "/icons/256x256/apps/rapid-photo-downloader.png");
        if (QFileInfo::exists(iconPath))
            QApplication::setWindowIcon(QIcon(iconPath));
    }
#endif

    if (!parser.isSet(QStringLiteral("force-system-theme")))
        applyTheme(app, prefs.value(QStringLiteral("theme")).toString());

    AppCore::Options options;
    options.ignoreOtherPhotoTypes =
        parser.isSet(QStringLiteral("ignore-other-photo-file-types"));
    MainWindow window(options);
    if (!initialPath.isEmpty())
        window.selectPath(initialPath);
    window.show();
    return app.exec();
}
