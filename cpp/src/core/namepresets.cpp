#include "core/namepresets.h"

#include "core/namegenerator.h"

namespace {
QStringList subfolderDatePrefs(const QString &dateL1, bool jobCode, bool jobCodeSubfolder,
                               const QString &dateL2)
{
    QStringList p = {
        NamePrefs::DateTime, dateL1, NamePrefs::dateTimeL2().at(11),
        NamePrefs::Separator, QString(), QString(),
        NamePrefs::DateTime, dateL1, dateL2,
    };
    if (jobCodeSubfolder) {
        p << NamePrefs::DateTime << dateL1 << NamePrefs::dateTimeL2().at(13) // month
          << NamePrefs::Separator << QString() << QString() << NamePrefs::JobCode << QString()
          << QString();
    } else if (jobCode) {
        p << NamePrefs::DateTime << dateL1 << NamePrefs::dateTimeL2().at(13) // month
          << NamePrefs::Text << QStringLiteral("_") << QString() << NamePrefs::JobCode
          << QString() << QString();
    }
    return p;
}

QStringList downloadsTodaySeq(const QString &digits = NamePrefs::SequenceNumber1)
{
    return {NamePrefs::Sequences, NamePrefs::DownloadSeqNumber, digits};
}
} // namespace

QVector<PrefPreset> photoSubfolderPresets()
{
    const QString d = NamePrefs::ImageDate;
    const QStringList l2 = NamePrefs::dateTimeL2();
    return {
        {QStringLiteral("Date"), subfolderDatePrefs(d, false, false, l2.at(0))},
        {QStringLiteral("Date (hyphens)"),
         subfolderDatePrefs(d, false, false, l2.at(1))},
        {QStringLiteral("Date (underscores)"),
         subfolderDatePrefs(d, false, false, l2.at(2))},
        {QStringLiteral("Date and Job Code"),
         subfolderDatePrefs(d, true, false, l2.at(11))},
        {QStringLiteral("Date and Job Code Subfolder"),
         subfolderDatePrefs(d, false, true, l2.at(11))},
    };
}

QVector<PrefPreset> videoSubfolderPresets()
{
    const QString d = NamePrefs::VideoDate;
    const QStringList l2 = NamePrefs::dateTimeL2();
    return {
        {QStringLiteral("Date"), subfolderDatePrefs(d, false, false, l2.at(0))},
        {QStringLiteral("Date (hyphens)"),
         subfolderDatePrefs(d, false, false, l2.at(1))},
        {QStringLiteral("Date (underscores)"),
         subfolderDatePrefs(d, false, false, l2.at(2))},
        {QStringLiteral("Date and Job Code"),
         subfolderDatePrefs(d, true, false, l2.at(11))},
        {QStringLiteral("Date and Job Code Subfolder"),
         subfolderDatePrefs(d, false, true, l2.at(11))},
    };
}

QVector<PrefPreset> photoRenamePresets()
{
    const QString d = NamePrefs::ImageDate;
    const QStringList l2 = NamePrefs::dateTimeL2();
    const QStringList original = {NamePrefs::Filename, NamePrefs::Name, NamePrefs::OriginalCase};
    QStringList dateTime = {NamePrefs::DateTime, d, l2.at(0)};
    dateTime << NamePrefs::Text << QStringLiteral("-") << QString();
    dateTime << NamePrefs::DateTime << d << l2.at(20);
    QStringList dateOnly = {NamePrefs::DateTime, d, l2.at(0)};
    return {
        {QStringLiteral("Original Filename"), original},
        {QStringLiteral("Date-Time and Downloads today"),
         dateTime + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()} + downloadsTodaySeq()},
        {QStringLiteral("Date and Downloads today"),
         dateOnly + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()} + downloadsTodaySeq()},
        {QStringLiteral("Date-Time and Image number"),
         dateTime + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()}
             + QStringList{NamePrefs::Filename, NamePrefs::ImageNumber, NamePrefs::ImageNumberAll}},
        {QStringLiteral("Date-Time and Job Code"),
         dateTime + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()}
             + QStringList{NamePrefs::JobCode, QString(), QString(), NamePrefs::Text,
                           QStringLiteral("-"), QString()}
             + downloadsTodaySeq()},
        {QStringLiteral("Date and Job Code"),
         dateOnly + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()}
             + QStringList{NamePrefs::JobCode, QString(), QString(), NamePrefs::Text,
                           QStringLiteral("-"), QString()}
             + downloadsTodaySeq()},
    };
}

QVector<PrefPreset> videoRenamePresets()
{
    const QString d = NamePrefs::VideoDate;
    const QStringList l2 = NamePrefs::dateTimeL2();
    const QStringList original = {NamePrefs::Filename, NamePrefs::Name, NamePrefs::OriginalCase};
    QStringList dateTime = {NamePrefs::DateTime, d, l2.at(0)};
    dateTime << NamePrefs::Text << QStringLiteral("-") << QString();
    dateTime << NamePrefs::DateTime << d << l2.at(20);
    QStringList dateOnly = {NamePrefs::DateTime, d, l2.at(0)};
    return {
        {QStringLiteral("Original Filename"), original},
        {QStringLiteral("Date-Time and Downloads today"),
         dateTime + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()} + downloadsTodaySeq()},
        {QStringLiteral("Date and Downloads today"),
         dateOnly + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()} + downloadsTodaySeq()},
        {QStringLiteral("Date-Time and Video number"),
         dateTime + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()}
             + QStringList{NamePrefs::Filename, NamePrefs::VideoNumber, NamePrefs::ImageNumberAll}},
        {QStringLiteral("Date-Time and Job Code"),
         dateTime + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()}
             + QStringList{NamePrefs::JobCode, QString(), QString(), NamePrefs::Text,
                           QStringLiteral("-"), QString()}
             + downloadsTodaySeq()},
        {QStringLiteral("Date and Job Code"),
         dateOnly + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()}
             + QStringList{NamePrefs::JobCode, QString(), QString(), NamePrefs::Text,
                           QStringLiteral("-"), QString()}
             + downloadsTodaySeq()},
        {QStringLiteral("Resolution"),
         dateTime + QStringList{NamePrefs::Text, QStringLiteral("-"), QString()}
             + downloadsTodaySeq()
             + QStringList{NamePrefs::Text, QStringLiteral("-"), QString(),
                           NamePrefs::Metadata, NamePrefs::Width, QString(),
                           NamePrefs::Text, QStringLiteral("x"), QString(),
                           NamePrefs::Metadata, NamePrefs::Height, QString()}},
    };
}

QVector<PrefPreset> builtinPresetsFor(FileKind kind, bool rename)
{
    if (rename)
        return kind == FileKind::Video ? videoRenamePresets() : photoRenamePresets();
    return kind == FileKind::Video ? videoSubfolderPresets() : photoSubfolderPresets();
}
