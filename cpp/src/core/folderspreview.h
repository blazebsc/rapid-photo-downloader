#pragma once

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include "core/scanner.h"

class Preferences;

// Port-inspired version of FoldersPreview (raphodo/folderspreview.py): calculates the
// destination subfolders for scanned files, optionally creates them as provisional
// previews, and removes only the directories it created when cleared.
class FoldersPreview
{
public:
    FoldersPreview() = default;
    ~FoldersPreview();
    FoldersPreview(const FoldersPreview &) = delete;
    FoldersPreview &operator=(const FoldersPreview &) = delete;

    void configure(const Preferences &prefs, const QString &jobCode = QString());
    void generateForFiles(const QVector<ScannedFile> &files);
    void clear();
    void createDirectories();
    void removeCreatedDirectories();

    QStringList photoSubfolders() const;
    QStringList videoSubfolders() const;
    QStringList photoPaths() const;
    QStringList videoPaths() const;

private:
    void addDestinationPaths(const QString &destination, const QString &subfolder);

    QString photoDestination_;
    QString videoDestination_;
    QStringList photoSubfolderPrefs_;
    QStringList videoSubfolderPrefs_;
    QString photoExtensionCase_;
    QString videoExtensionCase_;
    bool stripCharacters_ = true;
    QString jobCode_;

    QSet<QString> photoSubs_;
    QSet<QString> videoSubs_;
    QStringList createdDirs_;
};
