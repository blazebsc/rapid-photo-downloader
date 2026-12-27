#include "core/filetypes.h"

#include <QSet>

namespace {
const QSet<QString> &rawExtensions()
{
    // Port of RAW_EXTENSIONS in raphodo/metadata/fileformats.py (CR3 always enabled here).
    static const QSet<QString> exts = {
        QStringLiteral("3fr"), QStringLiteral("arw"), QStringLiteral("cr2"),
        QStringLiteral("cr3"), QStringLiteral("crw"), QStringLiteral("dcr"),
        QStringLiteral("dng"), QStringLiteral("fff"), QStringLiteral("iiq"),
        QStringLiteral("mef"), QStringLiteral("mos"), QStringLiteral("mrw"),
        QStringLiteral("nef"), QStringLiteral("nrw"), QStringLiteral("orf"),
        QStringLiteral("ori"), QStringLiteral("pef"), QStringLiteral("raf"),
        QStringLiteral("raw"), QStringLiteral("rw2"), QStringLiteral("sr2"),
        QStringLiteral("srw"), QStringLiteral("x3f"),
    };
    return exts;
}

const QSet<QString> &jpegExtensions()
{
    static const QSet<QString> exts = {
        QStringLiteral("jpg"), QStringLiteral("jpe"), QStringLiteral("jpeg"),
    };
    return exts;
}

const QSet<QString> &heifExtensions()
{
    static const QSet<QString> exts = {
        QStringLiteral("heif"), QStringLiteral("heic"), QStringLiteral("hif"),
    };
    return exts;
}

const QSet<QString> &otherPhotoExtensions()
{
    static const QSet<QString> exts = {
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("mpo"),
    };
    return exts;
}

const QSet<QString> &videoExtensions()
{
    // Port of VIDEO_EXTENSIONS in raphodo/metadata/fileformats.py.
    static const QSet<QString> exts = {
        QStringLiteral("3gp"),  QStringLiteral("avi"), QStringLiteral("braw"),
        QStringLiteral("crm"),  QStringLiteral("lrv"), QStringLiteral("m2t"),
        QStringLiteral("m2ts"), QStringLiteral("mod"), QStringLiteral("mov"),
        QStringLiteral("mp4"),  QStringLiteral("mpeg"), QStringLiteral("mpg"),
        QStringLiteral("mts"),  QStringLiteral("nev"), QStringLiteral("tod"),
    };
    return exts;
}
} // namespace

QString extractExtension(const QString &fileName)
{
    const int slash = qMax(fileName.lastIndexOf(QLatin1Char('/')),
                           fileName.lastIndexOf(QLatin1Char('\\')));
    const QString base = fileName.mid(slash + 1);

    qsizetype firstNonDot = 0;
    while (firstNonDot < base.size() && base.at(firstNonDot) == QLatin1Char('.'))
        ++firstNonDot;

    const qsizetype dot = base.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot < firstNonDot)
        return {};
    return base.mid(dot + 1).toLower();
}

ExtensionType extensionType(const QString &extLower)
{
    const QString ext = extLower.toLower();
    if (rawExtensions().contains(ext))
        return ExtensionType::Raw;
    if (jpegExtensions().contains(ext))
        return ExtensionType::Jpeg;
    if (heifExtensions().contains(ext))
        return ExtensionType::Heif;
    if (otherPhotoExtensions().contains(ext))
        return ExtensionType::OtherPhoto;
    if (videoExtensions().contains(ext))
        return ExtensionType::Video;
    if (ext == QLatin1String("wav") || ext == QLatin1String("mp3"))
        return ExtensionType::Audio;
    return ExtensionType::Unknown;
}

std::optional<FileKind> fileKindForExtension(const QString &extLower)
{
    switch (extensionType(extLower)) {
    case ExtensionType::Raw:
    case ExtensionType::Jpeg:
    case ExtensionType::Heif:
    case ExtensionType::OtherPhoto:
        return FileKind::Photo;
    case ExtensionType::Video:
        return FileKind::Video;
    default:
        return std::nullopt;
    }
}

SidecarKind sidecarKindForExtension(const QString &extLower)
{
    const QString ext = extLower.toLower();
    if (ext == QLatin1String("xmp"))
        return SidecarKind::Xmp;
    if (ext == QLatin1String("wav") || ext == QLatin1String("mp3"))
        return SidecarKind::Audio;
    if (ext == QLatin1String("thm"))
        return SidecarKind::Thumbnail;
    if (ext == QLatin1String("log"))
        return SidecarKind::Log;
    return SidecarKind::None;
}

namespace {
QStringList sortedSet(const QSet<QString> &set)
{
    QStringList list(set.begin(), set.end());
    list.sort();
    return list;
}
} // namespace

QStringList rawPhotoExtensions() { return sortedSet(rawExtensions()); }
QStringList jpegExtensionsList() { return sortedSet(jpegExtensions()); }
QStringList heifExtensionsList() { return sortedSet(heifExtensions()); }
QStringList otherPhotoExtensionsList() { return sortedSet(otherPhotoExtensions()); }

QStringList photoExtensionsList()
{
    QStringList list = rawPhotoExtensions();
    list += jpegExtensionsList();
    list += heifExtensionsList();
    list += otherPhotoExtensionsList();
    list.sort();
    return list;
}

QStringList videoExtensionsList() { return sortedSet(videoExtensions()); }
