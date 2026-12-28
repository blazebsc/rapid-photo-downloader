#include "core/folderspreview.h"

#include <algorithm>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>

#include "core/namegenerator.h"
#include "core/preferences.h"

FoldersPreview::~FoldersPreview()
{
    removeCreatedDirectories();
}

void FoldersPreview::configure(const Preferences &prefs, const QString &jobCode)
{
    photoDestination_ = prefs.photoDownloadFolder();
    videoDestination_ = prefs.videoDownloadFolder();
    photoSubfolderPrefs_ = prefs.photoSubfolder();
    videoSubfolderPrefs_ = prefs.videoSubfolder();
    photoExtensionCase_ = prefs.photoExtension();
    videoExtensionCase_ = prefs.videoExtension();
    stripCharacters_ = prefs.stripCharacters();
    jobCode_ = jobCode.isEmpty() ? prefs.mostRecentJobCode() : jobCode;
}

void FoldersPreview::clear()
{
    removeCreatedDirectories();
    photoSubs_.clear();
    videoSubs_.clear();
}

void FoldersPreview::generateForFiles(const QVector<ScannedFile> &files)
{
    removeCreatedDirectories();
    photoSubs_.clear();
    videoSubs_.clear();

    for (const ScannedFile &sf : files) {
        const bool video = sf.file.kind == FileKind::Video;
        NameGenerator generator(video ? videoSubfolderPrefs_ : photoSubfolderPrefs_,
                                video ? NameTarget::VideoSubfolder : NameTarget::PhotoSubfolder);
        NameGenerator::Input in;
        in.originalName = sf.file.name;
        in.metadata = sf.metadata;
        in.modificationTime = sf.file.mtime.isValid() ? sf.file.mtime.toLocalTime()
                                                      : sf.dateTime;
        in.creationTime = in.modificationTime;
        in.downloadStartTime = QDateTime::currentDateTime();
        in.sequences = {1, 0, 1, 1};
        in.jobCode = sf.jobCode.isEmpty() ? jobCode_ : sf.jobCode;
        in.extensionCase = video ? videoExtensionCase_ : photoExtensionCase_;
        in.stripCharacters = stripCharacters_;
        GenerationProblem problem;
        const QString subfolder = generator.generate(in, &problem);
        if (subfolder.isEmpty())
            continue;
        if (video)
            videoSubs_.insert(subfolder);
        else
            photoSubs_.insert(subfolder);
    }
}

void FoldersPreview::addDestinationPaths(const QString &destination, const QString &subfolder)
{
    if (destination.isEmpty() || subfolder.isEmpty())
        return;
    QString path = QDir::cleanPath(destination);
    const QStringList parts = subfolder.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        path = QDir(path).filePath(part);
        if (!QFileInfo::exists(path)) {
            if (QDir().mkpath(path))
                createdDirs_.append(path);
        }
    }
}

void FoldersPreview::createDirectories()
{
    for (const QString &sub : photoSubs_)
        addDestinationPaths(photoDestination_, sub);
    for (const QString &sub : videoSubs_)
        addDestinationPaths(videoDestination_, sub);
}

void FoldersPreview::removeCreatedDirectories()
{
    // Remove deepest directories first; only empty directories created by us are removed.
    QStringList dirs = createdDirs_;
    std::sort(dirs.begin(), dirs.end(), [](const QString &a, const QString &b) {
        return a.size() > b.size();
    });
    for (const QString &dir : dirs)
        QDir().rmdir(dir);
    createdDirs_.clear();
}

QStringList FoldersPreview::photoSubfolders() const
{
    QStringList list(photoSubs_.begin(), photoSubs_.end());
    list.sort();
    return list;
}

QStringList FoldersPreview::videoSubfolders() const
{
    QStringList list(videoSubs_.begin(), videoSubs_.end());
    list.sort();
    return list;
}

QStringList FoldersPreview::photoPaths() const
{
    QStringList paths;
    for (const QString &sub : photoSubfolders())
        paths.append(QDir(photoDestination_).filePath(sub));
    return paths;
}

QStringList FoldersPreview::videoPaths() const
{
    QStringList paths;
    for (const QString &sub : videoSubfolders())
        paths.append(QDir(videoDestination_).filePath(sub));
    return paths;
}
