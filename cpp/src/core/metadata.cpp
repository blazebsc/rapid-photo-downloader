#include "core/metadata.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>

#include "core/exiftoolprocess.h"
#include "core/filetypes.h"

#ifdef RPD_HAS_EXIV2
#include <exiv2/exiv2.hpp>
#endif

#ifdef RPD_HAS_MEDIAINFO
#include <MediaInfo/MediaInfo.h>
#endif

namespace {

QString jsonToQString(const QJsonValue &v)
{
    if (v.isString())
        return v.toString();
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (std::floor(d) == d && std::abs(d) < 1e15)
            return QString::number(static_cast<qint64>(d));
        return QString::number(d);
    }
    if (v.isBool())
        return v.toBool() ? QStringLiteral("1") : QStringLiteral("0");
    return {};
}

std::optional<double> jsonToDouble(const QJsonValue &v)
{
    if (v.isDouble())
        return v.toDouble();
    if (v.isString()) {
        bool ok = false;
        const double d = v.toString().toDouble(&ok);
        if (ok)
            return d;
    }
    return std::nullopt;
}

QString jsonTag(const QJsonObject &obj, const QString &key)
{
    return jsonToQString(obj.value(key));
}

int jsonInt(const QJsonObject &obj, const QString &key, int fallback = 0)
{
    bool ok = false;
    const int value = jsonToQString(obj.value(key)).toInt(&ok);
    return ok ? value : fallback;
}

Rational parseExposureString(const QString &raw)
{
    Rational r;
    const QString s = raw.trimmed();
    if (s.isEmpty())
        return r;

    const qsizetype slash = s.indexOf(QLatin1Char('/'));
    if (slash > 0) {
        bool okNum = false;
        bool okDen = false;
        const qint64 num = s.left(slash).trimmed().toLongLong(&okNum);
        const qint64 den = s.mid(slash + 1).trimmed().toLongLong(&okDen);
        if (okNum && okDen && den != 0) {
            r.numerator = num;
            r.denominator = den;
            r.valid = true;
        }
        return r;
    }

    bool ok = false;
    const double value = s.toDouble(&ok);
    if (!ok || value <= 0.0)
        return r;
    // Preserve sufficient precision for fractional-second exposures like 2.5.
    r.numerator = static_cast<qint64>(std::llround(value * 1000.0));
    r.denominator = 1000;
    r.valid = true;
    return r;
}

QString formatRounded(const QJsonValue &v)
{
    const QString s = jsonToQString(v).trimmed();
    if (s.isEmpty())
        return {};
    const double d = s.toDouble();
    return QString::number(d, 'f', 0);
}

QDateTime parseMediaInfoDate(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.isEmpty())
        return {};
    bool isUtc = false;
    if (s.startsWith(QLatin1String("UTC "), Qt::CaseInsensitive)) {
        isUtc = true;
        s = s.mid(4).trimmed();
    }
    QDateTime dt = QDateTime::fromString(s, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (!dt.isValid())
        dt = QDateTime::fromString(s, Qt::ISODate);
    if (!dt.isValid())
        return {};
    if (isUtc) {
        dt.setTimeZone(QTimeZone::utc());
        return dt.toLocalTime();
    }
    return dt;
}

#ifdef RPD_HAS_EXIV2
const Exiv2::Exifdatum *findExif(const Exiv2::ExifData &exif, const char *key)
{
    try {
        const Exiv2::ExifKey exifKey(key);
        const auto it = exif.findKey(exifKey);
        return it == exif.end() ? nullptr : &(*it);
    } catch (...) {
        return nullptr;
    }
}

QString exifString(const Exiv2::ExifData &exif, const char *key)
{
    const Exiv2::Exifdatum *datum = findExif(exif, key);
    if (!datum)
        return {};
    try {
        return QString::fromStdString(datum->toString()).trimmed();
    } catch (...) {
        return {};
    }
}

std::optional<double> exifDouble(const Exiv2::ExifData &exif, const char *key)
{
    const Exiv2::Exifdatum *datum = findExif(exif, key);
    if (!datum)
        return std::nullopt;
    try {
        return static_cast<double>(datum->toFloat());
    } catch (...) {
        return std::nullopt;
    }
}

Rational exifRational(const Exiv2::ExifData &exif, const char *key)
{
    Rational r;
    const Exiv2::Exifdatum *datum = findExif(exif, key);
    if (!datum)
        return r;
    try {
        const auto pair = datum->toRational();
        if (pair.second != 0) {
            r.numerator = pair.first;
            r.denominator = pair.second;
            r.valid = true;
        }
    } catch (...) {
    }
    return r;
}

QString firstVendorString(const Exiv2::ExifData &exif, const QStringList &keys)
{
    for (const QString &key : keys) {
        const QString value = exifString(exif, key.toUtf8().constData());
        if (!value.isEmpty())
            return value;
    }
    return {};
}

QString exifPhotoDate(const Exiv2::ExifData &exif, FileMetadata &fields)
{
    static const char *const keys[] = {
        "Exif.Photo.DateTimeOriginal",
        "Exif.Image.DateTimeOriginal",
        "Exif.Image.DateTime",
    };
    for (const char *key : keys) {
        const Exiv2::Exifdatum *datum = findExif(exif, key);
        if (!datum)
            continue;
        QString value;
        try {
            value = QString::fromStdString(datum->toString()).trimmed();
        } catch (...) {
            continue;
        }
        if (value.isEmpty())
            continue;
        // Ignore all-zero date values like '0000:00:00 00:00:00'.
        bool anyNonZeroDigit = false;
        for (const QChar c : value) {
            if (c.isDigit() && c != QLatin1Char('0')) {
                anyNonZeroDigit = true;
                break;
            }
        }
        if (!anyNonZeroDigit)
            continue;
        const QDateTime parsed = parseFlexibleDateTime(value);
        if (parsed.isValid()) {
            fields.dateTime = parsed;
            return value;
        }
    }
    return {};
}

bool fillPhotoFromExiv2(const QString &path, ExtractedMetadata &out, ExifToolProcess *et)
{
    try {
        auto image = Exiv2::ImageFactory::open(path.toStdString());
        if (!image)
            return false;
        image->readMetadata();
        const Exiv2::ExifData &exif = image->exifData();
        if (exif.empty())
            return false;

        FileMetadata &fields = out.fields;
        exifPhotoDate(exif, fields);

        if (const auto aperture = exifDouble(exif, "Exif.Photo.FNumber"))
            fields.aperture = aperture;

        fields.iso = exifString(exif, "Exif.Photo.ISOSpeedRatings");

        fields.exposureTime = exifRational(exif, "Exif.Photo.ExposureTime");

        if (const auto focal = exifDouble(exif, "Exif.Photo.FocalLength"))
            fields.focalLength = focal;

        fields.cameraMake = exifString(exif, "Exif.Image.Make");
        fields.cameraModel = exifString(exif, "Exif.Image.Model");

        static const QStringList serialKeys = {
            QStringLiteral("Exif.Photo.BodySerialNumber"),
            QStringLiteral("Exif.Canon.SerialNumber"),
            QStringLiteral("Exif.Nikon3.SerialNumber"),
            QStringLiteral("Exif.OlympusEq.SerialNumber"),
            QStringLiteral("Exif.Olympus.SerialNumber"),
            QStringLiteral("Exif.Olympus.SerialNumber2"),
            QStringLiteral("Exif.Panasonic.SerialNumber"),
            QStringLiteral("Exif.Fujifilm.SerialNumber"),
            QStringLiteral("Exif.Image.CameraSerialNumber"),
        };
        fields.cameraSerial = firstVendorString(exif, serialKeys);

        static const QStringList shutterKeys = {
            QStringLiteral("Exif.Nikon3.ShutterCount"),
            QStringLiteral("Exif.Canon.FileNumber"),
        };
        fields.shutterCount = firstVendorString(exif, shutterKeys);
        if (fields.shutterCount.isEmpty() && et
            && fields.cameraMake.compare(QLatin1String("sony"), Qt::CaseInsensitive) == 0) {
            const QJsonObject ic = et->getTags({QStringLiteral("ImageCount")}, path);
            fields.shutterCount = jsonTag(ic, QStringLiteral("ImageCount"));
        }

        fields.ownerName = exifString(exif, "Exif.Canon.OwnerName");
        fields.copyright = exifString(exif, "Exif.Image.Copyright");
        fields.artist = exifString(exif, "Exif.Image.Artist");
        fields.subSeconds = exifString(exif, "Exif.Photo.SubSecTimeOriginal");

        // File number and subseconds: follow the Python app's use of ExifTool's formatted value.
        if (et) {
            const QJsonObject formatted = et->getAllFormatted(path);
            const QString fileNumber = jsonTag(formatted, QStringLiteral("FileNumber"));
            if (!fileNumber.isEmpty())
                fields.fileNumber = fileNumber;
            if (fields.subSeconds.isEmpty())
                fields.subSeconds = jsonTag(formatted, QStringLiteral("SubSecTime"));
        }
        if (fields.fileNumber.isEmpty())
            fields.fileNumber = exifString(exif, "Exif.CanonFi.FileNumber");

        out.orientation = exifString(exif, "Exif.Image.Orientation").toInt();
        out.source = QStringLiteral("exiv2");
        out.loaded = true;
        return true;
    } catch (const Exiv2::Error &) {
        return false;
    } catch (const std::exception &) {
        return false;
    }
}
#endif

void fillPhotoFromExifTool(ExifToolProcess &et, const QString &path, ExtractedMetadata &out)
{
    const QJsonObject j = et.getMetadata(path);
    if (j.isEmpty())
        return;

    QJsonObject formatted;
    bool formattedLoaded = false;
    auto getFormatted = [&]() -> const QJsonObject & {
        if (!formattedLoaded) {
            formatted = et.getAllFormatted(path);
            formattedLoaded = true;
        }
        return formatted;
    };

    FileMetadata &fields = out.fields;

    for (const QString &key : {QStringLiteral("DateTimeOriginal"),
                               QStringLiteral("CreateDate"),
                               QStringLiteral("FileModifyDate")}) {
        const QString raw = jsonTag(j, key);
        if (raw.isEmpty())
            continue;
        const QDateTime dt = parseFlexibleDateTime(raw);
        if (dt.isValid()) {
            fields.dateTime = dt;
            break;
        }
    }

    if (const auto aperture = jsonToDouble(j.value(QStringLiteral("FNumber"))))
        fields.aperture = aperture;

    fields.iso = jsonTag(j, QStringLiteral("ISO"));
    if (fields.iso.isEmpty())
        fields.iso = jsonTag(j, QStringLiteral("ISOSpeedRatings"));

    const QJsonObject &fmt = getFormatted();
    fields.exposureTime = parseExposureString(jsonTag(fmt, QStringLiteral("ExposureTime")));

    if (const auto focal = jsonToDouble(j.value(QStringLiteral("FocalLength"))))
        fields.focalLength = focal;

    fields.cameraMake = jsonTag(j, QStringLiteral("Make")).trimmed();
    fields.cameraModel = jsonTag(j, QStringLiteral("Model")).trimmed();
    fields.cameraSerial = jsonTag(j, QStringLiteral("SerialNumber")).trimmed();
    fields.shutterCount = jsonTag(j, QStringLiteral("ShutterCount"));
    if (fields.shutterCount.isEmpty())
        fields.shutterCount = jsonTag(j, QStringLiteral("ImageNumber"));
    fields.fileNumber = jsonTag(fmt, QStringLiteral("FileNumber"));
    fields.ownerName = jsonTag(j, QStringLiteral("OwnerName")).trimmed();
    fields.copyright = jsonTag(j, QStringLiteral("Copyright")).trimmed();
    fields.artist = jsonTag(j, QStringLiteral("Artist")).trimmed();
    fields.subSeconds = jsonTag(j, QStringLiteral("SubSecTime")).trimmed();

    out.orientation = jsonInt(j, QStringLiteral("Orientation"));
    out.rotation = jsonInt(j, QStringLiteral("Rotation"));
    out.source = QStringLiteral("exiftool");
    out.usedExifTool = true;
    out.loaded = true;
}

#ifdef RPD_HAS_MEDIAINFO
template <typename S>
S toMiString(const QString &s)
{
    if constexpr (std::is_same_v<S, std::wstring>)
        return s.toStdWString();
    else
        return s.toStdString();
}

template <typename S>
QString fromMiString(const S &s)
{
    if constexpr (std::is_same_v<S, std::wstring>)
        return QString::fromStdWString(s);
    else
        return QString::fromStdString(s);
}

MediaInfoLib::String miFromQString(const QString &s)
{
    return toMiString<MediaInfoLib::String>(s);
}

MediaInfoLib::String miParam(const char *ascii)
{
    MediaInfoLib::String s;
    for (const char *p = ascii; p && *p; ++p)
        s.push_back(static_cast<typename MediaInfoLib::String::value_type>(*p));
    return s;
}

QString miToQString(const MediaInfoLib::String &s)
{
    return fromMiString(s);
}

QString miGet(MediaInfoLib::MediaInfo &mi, MediaInfoLib::stream_t kind, size_t number,
              const char *parameter)
{
    return miToQString(mi.Get(kind, number, miParam(parameter))).trimmed();
}
#endif

void fillVideo(ExifToolProcess *et, const QString &path, ExtractedMetadata &out,
               bool forceExifTool)
{
    QString miDate;
    QString miWidth;
    QString miHeight;
    QString miFps;
    QString miCodec;
    double miDurationMs = -1.0;
    bool mediaInfoOpened = false;

#ifdef RPD_HAS_MEDIAINFO
    if (!forceExifTool) {
        MediaInfoLib::MediaInfo mi;
        if (mi.Open(miFromQString(path)) != 0) {
            mediaInfoOpened = true;
            miDate = miGet(mi, MediaInfoLib::Stream_General, 0, "Encoded_Date");
            const QString dur = miGet(mi, MediaInfoLib::Stream_General, 0, "Duration");
            if (!dur.isEmpty())
                miDurationMs = dur.toDouble();
            miWidth = miGet(mi, MediaInfoLib::Stream_Video, 0, "Width");
            miHeight = miGet(mi, MediaInfoLib::Stream_Video, 0, "Height");
            miFps = miGet(mi, MediaInfoLib::Stream_Video, 0, "FrameRate");
            miCodec = miGet(mi, MediaInfoLib::Stream_Video, 0, "Format");
        }
    }
#endif

    QJsonObject j;
    QJsonObject formatted;
    if (et) {
        j = et->getMetadata(path);
        if (!j.isEmpty())
            formatted = et->getAllFormatted(path);
    }

    FileMetadata &fields = out.fields;

    // Date/time: MediaInfo first (matching metadatavideo.py), ExifTool as fallback.
    QDateTime etDate;
    if (!j.isEmpty()) {
        for (const QString &key : {QStringLiteral("DateTimeOriginal"),
                                   QStringLiteral("CreateDate"),
                                   QStringLiteral("FileModifyDate")}) {
            const QString raw = jsonTag(j, key);
            if (raw.isEmpty())
                continue;
            const QDateTime dt = parseFlexibleDateTime(raw);
            if (dt.isValid()) {
                etDate = dt;
                break;
            }
        }
    }

    const QDateTime miParsedDate = parseMediaInfoDate(miDate);
    const bool hasTimeZone = j.contains(QStringLiteral("TimeZone"));
    if (miParsedDate.isValid() && !(hasTimeZone && etDate.isValid()))
        fields.dateTime = miParsedDate;
    else if (etDate.isValid())
        fields.dateTime = etDate;
    else if (miParsedDate.isValid())
        fields.dateTime = miParsedDate;

    const QString width = jsonTag(j, QStringLiteral("ImageWidth"));
    fields.width = width.isEmpty() ? miWidth : width;
    const QString height = jsonTag(j, QStringLiteral("ImageHeight"));
    fields.height = height.isEmpty() ? miHeight : height;

    const QString duration = formatRounded(j.value(QStringLiteral("Duration")));
    if (!duration.isEmpty()) {
        fields.length = duration;
        out.durationSeconds = jsonToDouble(j.value(QStringLiteral("Duration"))).value_or(-1.0);
    } else if (mediaInfoOpened && miDurationMs >= 0.0) {
        const double seconds = miDurationMs / 1000.0;
        fields.length = QString::number(seconds, 'f', 0);
        out.durationSeconds = seconds;
    }

    QString fps = formatRounded(j.value(QStringLiteral("FrameRate")));
    if (fps.isEmpty())
        fps = formatRounded(j.value(QStringLiteral("VideoFrameRate")));
    if (fps.isEmpty() && !miFps.isEmpty()) {
        const double f = miFps.toDouble();
        fps = QString::number(f, 'f', 0);
    }
    fields.fps = fps;

    QString codec = jsonTag(formatted, QStringLiteral("VideoStreamType"));
    if (codec.isEmpty())
        codec = jsonTag(formatted, QStringLiteral("VideoCodec"));
    if (codec.isEmpty() && !formatted.isEmpty())
        codec = jsonTag(formatted, QStringLiteral("CodecID"));
    if (codec.isEmpty())
        codec = miCodec;
    fields.codec = codec;

    out.fourcc = jsonTag(j, QStringLiteral("CompressorID"));
    out.rotation = jsonInt(j, QStringLiteral("Rotation"));
    out.source = mediaInfoOpened ? QStringLiteral("mediainfo") : QString();
    if (!j.isEmpty()) {
        if (!out.source.isEmpty())
            out.source += QStringLiteral("+exiftool");
        else
            out.source = QStringLiteral("exiftool");
        out.usedExifTool = true;
    }
    out.loaded = out.loaded || mediaInfoOpened || !j.isEmpty();
}

bool hasAnyNamingFields(const ExtractedMetadata &out)
{
    const FileMetadata &f = out.fields;
    return f.dateTime.has_value() || !f.cameraModel.isEmpty() || !f.cameraMake.isEmpty()
           || !f.iso.isEmpty() || f.aperture.has_value() || !f.width.isEmpty();
}

} // namespace

QDateTime parseFlexibleDateTime(const QString &value)
{
    const QString s = value.trimmed();
    if (s.isEmpty())
        return {};

    // Accepts EXIF "YYYY:MM:DD HH:MM:SS", ISO "YYYY-MM-DDTHH:MM:SS",
    // optional subseconds and timezone offsets (including trailing " DST").
    static const QRegularExpression re(QStringLiteral(
        R"((\d{4})[:-](\d{2})[:-](\d{2})[\sT](\d{2}):(\d{2}):(\d{2})(?:\.(\d+))?(?:\s*([+-]\d{2}:\d{2}|Z))?)"));
    const QRegularExpressionMatch m = re.match(s);
    if (!m.hasMatch())
        return {};

    const QDate date(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt());
    int millis = 0;
    const QString frac = m.captured(7);
    if (!frac.isEmpty()) {
        QString ms = frac.left(3);
        while (ms.size() < 3)
            ms.append(QLatin1Char('0'));
        millis = ms.toInt();
    }
    const QTime time(m.captured(4).toInt(), m.captured(5).toInt(), m.captured(6).toInt(), millis);
    if (!date.isValid() || !time.isValid())
        return {};

    const QString tz = m.captured(8);
    if (tz == QLatin1String("Z"))
        return QDateTime(date, time, QTimeZone::utc());
    if (tz.size() == 6 && (tz.at(0) == QLatin1Char('+') || tz.at(0) == QLatin1Char('-'))) {
        const int hours = tz.mid(1, 2).toInt();
        const int minutes = tz.mid(4, 2).toInt();
        int offset = hours * 3600 + minutes * 60;
        if (tz.at(0) == QLatin1Char('-'))
            offset = -offset;
        return QDateTime(date, time, QTimeZone::fromSecondsAheadOfUtc(offset));
    }
    return QDateTime(date, time);
}

bool photoPrefersExifTool(const QString &extensionLower)
{
    static const QSet<QString> exiftoolOnly = {
        QStringLiteral("mos"), QStringLiteral("mrw"), QStringLiteral("x3f"),
        QStringLiteral("heif"), QStringLiteral("heic"), QStringLiteral("hif"),
    };
    return exiftoolOnly.contains(extensionLower.toLower());
}

ExtractedMetadata extractMetadata(const QString &filePath, FileKind kind,
                                  ExifToolProcess *exifTool, bool forceExifTool,
                                  bool forceExifToolVideo)
{
    ExtractedMetadata out;

    std::unique_ptr<ExifToolProcess> localExifTool;
    ExifToolProcess *et = exifTool;
    if (!et) {
        localExifTool = std::make_unique<ExifToolProcess>();
        if (localExifTool->start())
            et = localExifTool.get();
        else
            localExifTool.reset();
    } else if (!et->isRunning()) {
        et->start();
        if (!et->isRunning())
            et = nullptr;
    }

    if (kind == FileKind::Video) {
        fillVideo(et, filePath, out, forceExifToolVideo);
        return out;
    }

    const QString ext = extractExtension(filePath);
    bool exiv2Ok = false;
    const bool tryExifToolFirst =
        et != nullptr && (forceExifTool || photoPrefersExifTool(ext));

    if (tryExifToolFirst)
        fillPhotoFromExifTool(*et, filePath, out);

#ifdef RPD_HAS_EXIV2
    if (!tryExifToolFirst) {
        exiv2Ok = fillPhotoFromExiv2(filePath, out, et);
        if (!exiv2Ok && et) {
            fillPhotoFromExifTool(*et, filePath, out);
            if (out.source.contains(QLatin1String("exiftool")) && !exiv2Ok)
                out.source = QStringLiteral("exiftool");
        }
    } else if (!hasAnyNamingFields(out)) {
        exiv2Ok = fillPhotoFromExiv2(filePath, out, et);
        if (exiv2Ok)
            out.source = QStringLiteral("exiv2");
    }
#else
    if (!tryExifToolFirst && et)
        fillPhotoFromExifTool(*et, filePath, out);
#endif

    out.loaded = out.loaded || hasAnyNamingFields(out);
    return out;
}

FileMetadata readFileMetadata(const QString &filePath, FileKind kind,
                              ExifToolProcess *exifTool, bool forceExifTool,
                              bool forceExifToolVideo)
{
    return extractMetadata(filePath, kind, exifTool, forceExifTool, forceExifToolVideo).fields;
}
