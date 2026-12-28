#include "core/namegenerator.h"

#include <cmath>

#include <QCoreApplication>
#include <QLocale>
#include <QRegularExpression>

namespace {

void splitNameExtension(const QString &fileName, QString &base, QString &extWithDot)
{
    const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) {
        base = fileName.left(dot);
        extWithDot = fileName.mid(dot);
    } else {
        base = fileName;
        extWithDot.clear();
    }
}

QString applyCase(QString value, const QString &l2)
{
    if (l2 == NamePrefs::Uppercase)
        return value.toUpper();
    if (l2 == NamePrefs::Lowercase)
        return value.toLower();
    return value;
}

QString stripWhitespaceAroundSeparator(const QString &subfolders)
{
    // Port of re.compile(r"\s*%s\s*" % os.sep).sub(os.sep, subfolders) without a regex.
    QString out;
    out.reserve(subfolders.size());
    for (qsizetype i = 0; i < subfolders.size(); ++i) {
        const QChar c = subfolders.at(i);
        if (c == QLatin1Char('/')) {
            while (!out.isEmpty() && out.back().isSpace())
                out.chop(1);
            out.append(c);
            while (i + 1 < subfolders.size() && subfolders.at(i + 1).isSpace())
                ++i;
        } else {
            out.append(c);
        }
    }
    return out;
}

} // namespace

QStringList NameGenerator::defaultSubfolderPrefs(FileKind kind)
{
    const QString date = kind == FileKind::Video ? NamePrefs::VideoDate : NamePrefs::ImageDate;
    return {
        NamePrefs::DateTime, date, NamePrefs::dateTimeL2().at(11), // YYYY
        NamePrefs::Separator, QString(), QString(),
        NamePrefs::DateTime, date, NamePrefs::dateTimeL2().at(0), // YYYYMMDD
    };
}

QStringList NameGenerator::defaultRenamePrefs(FileKind)
{
    return {NamePrefs::Filename, NamePrefs::Name, NamePrefs::OriginalCase};
}

NameGenerator::NameGenerator(const QStringList &prefList, NameTarget target, bool noMetadata)
    : prefList_(prefList)
    , target_(target)
    , noMetadata_(noMetadata)
{
    isVideo_ = target == NameTarget::VideoFile || target == NameTarget::VideoSubfolder;
    isSubfolder_ = target == NameTarget::PhotoSubfolder || target == NameTarget::VideoSubfolder;
    dateCheckL1_ = isVideo_ ? NamePrefs::VideoDate : NamePrefs::ImageDate;

    if (isSubfolder_) {
        if (noMetadata_)
            prefList_ = truncateBeforeUnwantedSubfolderComponent(prefList);
        addExtension_ = false;
        stripForwardSlash_ = false;
    } else {
        addExtension_ = true;
        stripForwardSlash_ = true;
    }
}

QStringList NameGenerator::truncateBeforeUnwantedSubfolderComponent(const QStringList &prefList)
{
    QStringList rl;
    for (qsizetype i = 0; i < prefList.size(); i += 3)
        rl.append(prefList.at(i));

    qsizetype truncate = -1;
    for (qsizetype idx = 0; idx < rl.size(); ++idx) {
        const QString &value = rl.at(idx);
        if (value == NamePrefs::Metadata || value == NamePrefs::Sequences
            || value == NamePrefs::JobCode) {
            break;
        }
        if (idx == rl.size() - 1)
            truncate = idx + 1;
        else if (value == NamePrefs::Separator)
            truncate = idx;
    }
    if (truncate >= 0)
        return prefList.mid(0, truncate * 3);
    return {};
}

QString NameGenerator::shortCameraModel(const QString &model, const QString &includeCharacters)
{
    QString m = model;
    m.replace(QStringLiteral(" Mark "), QStringLiteral("Mk"));
    if (m.isEmpty())
        return {};

    QString inc = includeCharacters;
    inc.replace(QLatin1Char('-'), QStringLiteral("\\-"));
    const QString pattern = QStringLiteral(
        "(?:[^a-zA-Z0-9%1]?)([a-zA-Z0-9%1]*\\d+[a-zA-Z0-9%1]*)").arg(inc);
    const QRegularExpression re(pattern);
    const QRegularExpressionMatch match = re.match(m);
    if (match.hasMatch())
        return match.captured(1);

    const QString trimmed = m.trimmed();
    const qsizetype lastSpace = trimmed.lastIndexOf(QLatin1Char(' '));
    return lastSpace > 0 ? trimmed.mid(lastSpace + 1) : trimmed;
}

QString NameGenerator::letters(int x)
{
    QString v;
    while (x > 25) {
        const int r = x % 26;
        v.prepend(QChar(QLatin1Char('a').unicode() + r));
        x = x / 26 - 1;
    }
    if (x >= 0)
        v.prepend(QChar(QLatin1Char('a').unicode() + x));
    return v;
}

QString NameGenerator::formatExposureTime(const Rational &r, bool alternativeFormat)
{
    if (!r.valid)
        return {};
    const qint64 e0 = r.numerator;
    const qint64 e1 = r.denominator;
    if (e1 <= 0)
        return {};
    if (e1 > e0) {
        if (alternativeFormat)
            return QString::number(e0 == 1 ? e1 : e0);
        return QStringLiteral("%1/%2").arg(e0).arg(e1);
    }
    if (e0 > e1) {
        const double e = static_cast<double>(e0) / static_cast<double>(e1);
        return alternativeFormat ? QString::number(e, 'f', 0) + QLatin1Char('s')
                                 : QString::number(e, 'f', 0);
    }
    return QStringLiteral("1s");
}

QString NameGenerator::caseExtension(const QString &extensionWithDot, const QString &casePref)
{
    if (casePref == NamePrefs::Uppercase)
        return extensionWithDot.toUpper();
    if (casePref == NamePrefs::Lowercase)
        return extensionWithDot.toLower();
    return extensionWithDot;
}

QString NameGenerator::dateComponent(const Input &in, const QString &l1, const QString &l2,
                                     GenerationProblem &problem) const
{
    const QStringList &formats = NamePrefs::dateTimeL2();
    const qsizetype formatIdx = formats.indexOf(l2);

    if (l1 == dateCheckL1_ && l2 == NamePrefs::Subseconds) {
        if (noMetadata_) {
            const QTime t = in.modificationTime.time();
            const int ms = t.msec();
            if (ms == 0)
                return QStringLiteral("00");
            return QString::number(qRound(ms / 10.0));
        }
        if (in.metadata.subSeconds.isEmpty()) {
            problem.missingMetadata.append(l2);
            problem.hasError = true;
            return {};
        }
        return in.metadata.subSeconds;
    }

    if (formatIdx < 0) {
        problem.componentProblem = l1;
        problem.componentException = QStringLiteral("Invalid date format option");
        problem.hasError = true;
        return {};
    }

    std::optional<QDateTime> d;
    if (l1 == dateCheckL1_) {
        if (noMetadata_)
            d = in.creationTime.isValid() ? in.creationTime : in.modificationTime;
        else
            d = in.metadata.dateTime;
    } else if (l1 == NamePrefs::Today) {
        d = QDateTime::currentDateTime();
    } else if (l1 == NamePrefs::Yesterday) {
        d = QDateTime::currentDateTime().addDays(-1);
    } else if (l1 == NamePrefs::DownloadTime) {
        d = in.downloadStartTime;
    } else {
        problem.componentProblem = l1;
        problem.componentException = QStringLiteral("Date options invalid");
        problem.hasError = true;
        return {};
    }

    if (d.has_value() && d->isValid())
        return QLocale::system().toString(*d, NamePrefs::dateTimeQtFormats().at(formatIdx));

    // Missing metadata value: fall back to file modification time.
    if (in.modificationTime.isValid())
        return QLocale::system().toString(in.modificationTime,
                                          NamePrefs::dateTimeQtFormats().at(formatIdx));

    problem.missingMetadata.append(l1);
    problem.hasError = true;
    return {};
}

QString NameGenerator::filenameComponent(const Input &in, const QString &l1, const QString &l2,
                                         GenerationProblem &problem) const
{
    QString base;
    QString extWithDot;
    splitNameExtension(in.originalName, base, extWithDot);

    QString value;
    if (l1 == NamePrefs::Name) {
        value = base;
    } else if (l1 == NamePrefs::Extension) {
        if (extWithDot.isEmpty()) {
            problem.missingExtension = true;
            problem.hasError = true;
            return {};
        }
        value = extWithDot.mid(1);
    } else if (l1 == NamePrefs::ImageNumber || l1 == NamePrefs::VideoNumber) {
        static const QRegularExpression digitsAtEnd(QStringLiteral("([0-9]+)$"));
        const QRegularExpressionMatch match = digitsAtEnd.match(base);
        if (!match.hasMatch()) {
            problem.missingImageNo = true;
            problem.hasError = true;
            return {};
        }
        const QString digits = match.captured(1);
        if (l2 == NamePrefs::ImageNumberAll)
            value = digits;
        else if (l2 == NamePrefs::ImageNumber1)
            value = digits.right(1);
        else if (l2 == NamePrefs::ImageNumber2)
            value = digits.right(2);
        else if (l2 == NamePrefs::ImageNumber3)
            value = digits.right(3);
        else if (l2 == NamePrefs::ImageNumber4)
            value = digits.right(4);
        else {
            problem.componentProblem = NamePrefs::Filename;
            problem.componentException = QStringLiteral("Invalid image number option");
            problem.hasError = true;
            return {};
        }
    } else {
        problem.componentProblem = NamePrefs::Filename;
        problem.componentException = QStringLiteral("Incorrect filename option");
        problem.hasError = true;
        return {};
    }

    return applyCase(value, l2);
}

QString NameGenerator::metadataComponent(const Input &in, const QString &l1, const QString &l2,
                                         GenerationProblem &problem) const
{
    const FileMetadata &md = in.metadata;
    QString v;

    if (isVideo_) {
        if (l1 == NamePrefs::Codec) {
            v = applyCase(md.codec, l2);
        } else if (l1 == NamePrefs::Width) {
            v = md.width;
        } else if (l1 == NamePrefs::Height) {
            v = md.height;
        } else if (l1 == NamePrefs::Fps) {
            v = md.fps;
        } else if (l1 == NamePrefs::Length) {
            v = md.length;
        } else {
            problem.componentProblem = NamePrefs::Metadata;
            problem.componentException = QStringLiteral("Invalid metadata option specified");
            problem.hasError = true;
            return {};
        }
        if (v.isEmpty()) {
            problem.missingMetadata.append(l1);
            problem.hasError = true;
        }
        return v;
    }

    if (l1 == NamePrefs::Aperture) {
        if (md.aperture.has_value())
            v = QString::number(*md.aperture, 'f', 1);
    } else if (l1 == NamePrefs::Iso) {
        v = md.iso;
    } else if (l1 == NamePrefs::ExposureTime) {
        v = formatExposureTime(md.exposureTime, true);
    } else if (l1 == NamePrefs::FocalLength) {
        if (md.focalLength.has_value())
            v = QString::number(*md.focalLength, 'f', 0);
    } else if (l1 == NamePrefs::CameraMake) {
        v = applyCase(md.cameraMake, l2);
    } else if (l1 == NamePrefs::CameraModel) {
        v = applyCase(md.cameraModel, l2);
    } else if (l1 == NamePrefs::ShortCameraModel) {
        v = applyCase(shortCameraModel(md.cameraModel), l2);
    } else if (l1 == NamePrefs::ShortCameraModelHyphen) {
        v = applyCase(shortCameraModel(md.cameraModel, QStringLiteral("-")), l2);
    } else if (l1 == NamePrefs::SerialNumber) {
        v = md.cameraSerial;
    } else if (l1 == NamePrefs::ShutterCount) {
        if (!md.shutterCount.isEmpty()) {
            bool ok = false;
            const qlonglong n = md.shutterCount.toLongLong(&ok);
            if (!ok) {
                problem.componentProblem = NamePrefs::Metadata;
                problem.componentException = QStringLiteral("Invalid shutter count");
                problem.hasError = true;
                return {};
            }
            const qsizetype idx = NamePrefs::shutterCountL2().indexOf(l2);
            if (idx < 0) {
                problem.componentProblem = NamePrefs::Metadata;
                problem.componentException = QStringLiteral("Invalid shutter count padding option");
                problem.hasError = true;
                return {};
            }
            v = QString::number(n).rightJustified(static_cast<qsizetype>(idx + 3), QLatin1Char('0'));
        }
    } else if (l1 == NamePrefs::FileNumber) {
        v = md.fileNumber;
        if (!v.isEmpty() && l2 == NamePrefs::FileNumberFolder)
            v = v.left(3);
    } else if (l1 == NamePrefs::OwnerName) {
        v = applyCase(md.ownerName, l2);
    } else if (l1 == NamePrefs::Artist) {
        v = applyCase(md.artist, l2);
    } else if (l1 == NamePrefs::Copyright) {
        v = applyCase(md.copyright, l2);
    } else {
        problem.componentProblem = NamePrefs::Metadata;
        problem.componentException = QStringLiteral("Invalid metadata option specified");
        problem.hasError = true;
        return {};
    }

    if (v.isEmpty()) {
        problem.missingMetadata.append(l1);
        problem.hasError = true;
    }
    return v;
}

QString NameGenerator::sequencesComponent(const Input &in, const QString &l1, const QString &l2) const
{
    if (l1 == NamePrefs::SequenceLetter) {
        QString v = letters(in.sequences.sequenceLetter);
        if (l2 == NamePrefs::Uppercase)
            v = v.toUpper();
        return v;
    }

    const qsizetype idx = NamePrefs::sequenceNumbersL2().indexOf(l2);
    if (idx < 0)
        return {};
    const qsizetype padding = idx + 1;

    if (l1 == NamePrefs::DownloadSeqNumber)
        return QString::number(in.sequences.downloadsToday).rightJustified(padding, QLatin1Char('0'));
    if (l1 == NamePrefs::SessionSeqNumber)
        return QString::number(in.sequences.sessionSequenceNo).rightJustified(padding, QLatin1Char('0'));
    if (l1 == NamePrefs::StoredSeqNumber)
        return QString::number(in.sequences.storedSequenceNo).rightJustified(padding, QLatin1Char('0'));
    if (l1 == NamePrefs::SubfolderSeqNumber)
        return QString::number(in.sequences.sessionSequenceNo).rightJustified(padding, QLatin1Char('0'));
    return {};
}

QString NameGenerator::component(const Input &in, const QString &l0, const QString &l1,
                                 const QString &l2, GenerationProblem &problem) const
{
    if (l0 == NamePrefs::DateTime)
        return dateComponent(in, l1, l2, problem);
    if (l0 == NamePrefs::Text)
        return l1;
    if (l0 == NamePrefs::Filename)
        return filenameComponent(in, l1, l2, problem);
    if (l0 == NamePrefs::Metadata)
        return metadataComponent(in, l1, l2, problem);
    if (l0 == NamePrefs::Sequences) {
        const QString v = sequencesComponent(in, l1, l2);
        if (!v.isEmpty())
            return v;
        problem.componentProblem = l0;
        problem.componentException = QStringLiteral("Invalid sequence option");
        problem.hasError = true;
        return {};
    }
    if (l0 == NamePrefs::JobCode)
        return in.jobCode;
    if (l0 == NamePrefs::Separator)
        return QLatin1String("/");

    problem.componentProblem = l0;
    problem.componentException = QStringLiteral("Unknown preference component");
    problem.hasError = true;
    return {};
}

QString NameGenerator::filterStripCharacters(const QString &name, bool stripCharacters) const
{
    QString out = name;
    out.remove(QChar(0));
    out.remove(QLatin1Char('\n'));
    if (stripCharacters) {
        for (const QChar c : QStringLiteral("\\:*?\"<>|"))
            out.remove(c);
    }
    if (stripForwardSlash_)
        out.remove(QLatin1Char('/'));
    return out;
}

QString NameGenerator::filterSubfolderCharacters(const QString &subfolders,
                                                 bool stripCharacters) const
{
    QString out = subfolders;
    if (out.startsWith(QLatin1Char('/')))
        out.remove(0, 1);
    if (stripCharacters)
        out = stripWhitespaceAroundSeparator(out);
    out.replace(QStringLiteral("//"), QStringLiteral("/"));
    while (out.endsWith(QLatin1Char('/')))
        out.chop(1);
    return out;
}

QString NameGenerator::generate(const Input &in, GenerationProblem *problem) const
{
    GenerationProblem local;
    if (problem)
        *problem = GenerationProblem{};
    GenerationProblem &prob = problem ? *problem : local;

    QString name;
    for (qsizetype i = 0; i + 2 < prefList_.size(); i += 3) {
        name += component(in, prefList_.at(i), prefList_.at(i + 1), prefList_.at(i + 2), prob);
    }

    name = filterStripCharacters(name, in.stripCharacters);
    name = name.trimmed();

    if (addExtension_) {
        QString base;
        QString extWithDot;
        splitNameExtension(in.originalName, base, extWithDot);
        name += caseExtension(extWithDot, in.extensionCase);
    } else {
        name = filterSubfolderCharacters(name, in.stripCharacters);
    }
    return name;
}
