#pragma once

#include <optional>

#include <QDateTime>
#include <QString>
#include <QStringList>

#include "core/filetypes.h"

// Port of raphodo/generatenameconfig.py preference tokens.
namespace NamePrefs {

// Level 0
inline const QString DateTime = QStringLiteral("Date time");
inline const QString Text = QStringLiteral("Text");
inline const QString Filename = QStringLiteral("Filename");
inline const QString Metadata = QStringLiteral("Metadata");
inline const QString Sequences = QStringLiteral("Sequences");
inline const QString JobCode = QStringLiteral("Job code");
inline const QString Separator = QStringLiteral("/");

// Level 1 - date time
inline const QString ImageDate = QStringLiteral("Image date");
inline const QString Today = QStringLiteral("Today");
inline const QString Yesterday = QStringLiteral("Yesterday");
inline const QString VideoDate = QStringLiteral("Video date");
inline const QString DownloadTime = QStringLiteral("Download time");

// Level 1 - filename
inline const QString Name = QStringLiteral("Name");
inline const QString ImageNumber = QStringLiteral("Image number");
inline const QString VideoNumber = QStringLiteral("Video number");
inline const QString Extension = QStringLiteral("Extension");

// Level 1 - metadata
inline const QString Aperture = QStringLiteral("Aperture");
inline const QString Iso = QStringLiteral("ISO");
inline const QString ExposureTime = QStringLiteral("Exposure time");
inline const QString FocalLength = QStringLiteral("Focal length");
inline const QString CameraMake = QStringLiteral("Camera make");
inline const QString CameraModel = QStringLiteral("Camera model");
inline const QString ShortCameraModel = QStringLiteral("Short camera model");
inline const QString ShortCameraModelHyphen = QStringLiteral("Hyphenated short camera model");
inline const QString SerialNumber = QStringLiteral("Serial number");
inline const QString ShutterCount = QStringLiteral("Shutter count");
inline const QString FileNumber = QStringLiteral("File number");
inline const QString OwnerName = QStringLiteral("Owner name");
inline const QString Copyright = QStringLiteral("Copyright");
inline const QString Artist = QStringLiteral("Artist");

// Level 1 - video metadata
inline const QString Codec = QStringLiteral("Codec");
inline const QString Width = QStringLiteral("Width");
inline const QString Height = QStringLiteral("Height");
inline const QString Fps = QStringLiteral("Frames Per Second");
inline const QString Length = QStringLiteral("Length");

// Level 1 - sequences
inline const QString DownloadSeqNumber = QStringLiteral("Downloads today");
inline const QString SessionSeqNumber = QStringLiteral("Session number");
inline const QString SubfolderSeqNumber = QStringLiteral("Subfolder number");
inline const QString StoredSeqNumber = QStringLiteral("Stored number");
inline const QString SequenceLetter = QStringLiteral("Sequence letter");

// Level 2
inline const QString ImageNumberAll = QStringLiteral("All digits");
inline const QString ImageNumber1 = QStringLiteral("Last digit");
inline const QString ImageNumber2 = QStringLiteral("Last 2 digits");
inline const QString ImageNumber3 = QStringLiteral("Last 3 digits");
inline const QString ImageNumber4 = QStringLiteral("Last 4 digits");

inline const QString OriginalCase = QStringLiteral("Original Case");
inline const QString Uppercase = QStringLiteral("UPPERCASE");
inline const QString Lowercase = QStringLiteral("lowercase");

inline const QString SequenceNumber1 = QStringLiteral("One digit");
inline const QString SequenceNumber2 = QStringLiteral("Two digits");
inline const QString SequenceNumber3 = QStringLiteral("Three digits");
inline const QString SequenceNumber4 = QStringLiteral("Four digits");
inline const QString SequenceNumber5 = QStringLiteral("Five digits");
inline const QString SequenceNumber6 = QStringLiteral("Six digits");
inline const QString SequenceNumber7 = QStringLiteral("Seven digits");

inline const QString FileNumberFolder = QStringLiteral("Folder only");
inline const QString FileNumberAll = QStringLiteral("Folder and file");

inline const QString Subseconds = QStringLiteral("Subseconds");

// Indexed lists matching LIST_DATE_TIME_L2 / DATE_TIME_CONVERT in generatenameconfig.py,
// converted to Qt date format strings.
inline const QStringList &dateTimeL2()
{
    static const QStringList list = {
        QStringLiteral("YYYYMMDD"), QStringLiteral("YYYY-MM-DD"), QStringLiteral("YYYY_MM_DD"),
        QStringLiteral("YYMMDD"), QStringLiteral("YY-MM-DD"), QStringLiteral("YY_MM_DD"),
        QStringLiteral("MMDDYYYY"), QStringLiteral("MMDDYY"), QStringLiteral("MMDD"),
        QStringLiteral("DDMMYYYY"), QStringLiteral("DDMMYY"), QStringLiteral("YYYY"),
        QStringLiteral("YY"), QStringLiteral("MM"), QStringLiteral("DD"),
        QStringLiteral("Month (full)"), QStringLiteral("Month (abbreviated)"),
        QStringLiteral("Weekday (full)"), QStringLiteral("Weekday (abbreviated)"),
        QStringLiteral("HHMMSS"), QStringLiteral("HHMM"), QStringLiteral("HH-MM-SS"),
        QStringLiteral("HH-MM"), QStringLiteral("HH"), QStringLiteral("MM (minutes)"),
        QStringLiteral("SS"),
    };
    return list;
}

inline const QStringList &dateTimeQtFormats()
{
    static const QStringList list = {
        QStringLiteral("yyyyMMdd"), QStringLiteral("yyyy-MM-dd"), QStringLiteral("yyyy_MM_dd"),
        QStringLiteral("yyMMdd"), QStringLiteral("yy-MM-dd"), QStringLiteral("yy_MM_dd"),
        QStringLiteral("MMddyyyy"), QStringLiteral("MMddyy"), QStringLiteral("MMdd"),
        QStringLiteral("ddMMyyyy"), QStringLiteral("ddMMyy"), QStringLiteral("yyyy"),
        QStringLiteral("yy"), QStringLiteral("MM"), QStringLiteral("dd"),
        QStringLiteral("MMMM"), QStringLiteral("MMM"),
        QStringLiteral("dddd"), QStringLiteral("ddd"),
        QStringLiteral("HHmmss"), QStringLiteral("HHmm"), QStringLiteral("HH-mm-ss"),
        QStringLiteral("HH-mm"), QStringLiteral("HH"), QStringLiteral("mm"),
        QStringLiteral("ss"),
    };
    return list;
}

inline const QStringList &sequenceNumbersL2()
{
    static const QStringList list = {
        SequenceNumber1, SequenceNumber2, SequenceNumber3, SequenceNumber4,
        SequenceNumber5, SequenceNumber6, SequenceNumber7,
    };
    return list;
}

inline const QStringList &shutterCountL2()
{
    static const QStringList list = {
        SequenceNumber3, SequenceNumber4, SequenceNumber5, SequenceNumber6,
    };
    return list;
}

} // namespace NamePrefs

struct Rational {
    qint64 numerator = 0;
    qint64 denominator = 1;
    bool valid = false;
};

// Values exposed by photo / video metadata (port of MetaData / MetadataExiftool getters).
struct FileMetadata {
    std::optional<QDateTime> dateTime;
    QString subSeconds;

    std::optional<double> aperture;
    QString iso;
    Rational exposureTime;
    std::optional<double> focalLength;
    QString cameraMake;
    QString cameraModel;
    QString cameraSerial;
    QString shutterCount;
    QString fileNumber;
    QString ownerName;
    QString copyright;
    QString artist;

    QString codec;
    QString width;
    QString height;
    QString fps;
    QString length;
};

// Effective sequence values for the file currently being named.
struct SequenceValues {
    int sessionSequenceNo = 1;
    int sequenceLetter = 0; // 0 -> 'a', 26 -> 'aa'
    int downloadsToday = 1;
    int storedSequenceNo = 1;
};

struct GenerationProblem {
    bool hasError = false;
    bool missingExtension = false;
    bool missingImageNo = false;
    bool badConversionDateTime = false;
    bool invalidDateTime = false;
    QStringList missingMetadata; // display strings of missing components
    QString componentProblem;
    QString componentException;
};

enum class NameTarget { PhotoFile, VideoFile, PhotoSubfolder, VideoSubfolder };

// Port of NameGeneration / PhotoName / VideoName / PhotoSubfolder / VideoSubfolder.
class NameGenerator
{
public:
    NameGenerator(const QStringList &prefList, NameTarget target, bool noMetadata = false);

    struct Input {
        QString originalName;
        FileMetadata metadata;
        QDateTime modificationTime; // local time; used when metadata lacks a date
        QDateTime creationTime;
        QDateTime downloadStartTime;
        SequenceValues sequences;
        QString jobCode;
        // Extension case preference (NamePrefs::OriginalCase / Uppercase / Lowercase).
        QString extensionCase = NamePrefs::Lowercase;
        bool stripCharacters = true;
    };

    // Returns the generated file name (with extension) or subfolder path.
    // Missing metadata is reported through `problem` and leaves the relevant component empty.
    QString generate(const Input &input, GenerationProblem *problem = nullptr) const;

    static QStringList defaultSubfolderPrefs(FileKind kind);
    static QStringList defaultRenamePrefs(FileKind kind);

    // Port of truncate_before_unwanted_subfolder_component().
    static QStringList truncateBeforeUnwantedSubfolderComponent(const QStringList &prefList);

    // Port of generate_short_camera_model() in metadataexiftool.py.
    static QString shortCameraModel(const QString &model, const QString &includeCharacters = {});

    // Port of letters() in tools/utilities.py (0 -> 'a', 25 -> 'z', 26 -> 'aa').
    static QString letters(int x);

    // Port of exposure_time(alternative_format=...) formatting.
    static QString formatExposureTime(const Rational &r, bool alternativeFormat);

    // Applies an extension-case preference to an extension including its leading dot.
    static QString caseExtension(const QString &extensionWithDot, const QString &casePref);

private:
    QStringList prefList_;
    NameTarget target_;
    bool noMetadata_;
    bool isVideo_ = false;
    bool isSubfolder_ = false;
    QString dateCheckL1_;
    bool addExtension_ = false;
    bool stripForwardSlash_ = false;

    QString dateComponent(const Input &in, const QString &l1, const QString &l2,
                          GenerationProblem &problem) const;
    QString filenameComponent(const Input &in, const QString &l1, const QString &l2,
                              GenerationProblem &problem) const;
    QString metadataComponent(const Input &in, const QString &l1, const QString &l2,
                              GenerationProblem &problem) const;
    QString sequencesComponent(const Input &in, const QString &l1, const QString &l2) const;
    QString component(const Input &in, const QString &l0, const QString &l1, const QString &l2,
                      GenerationProblem &problem) const;
    QString filterStripCharacters(const QString &name, bool stripCharacters) const;
    QString filterSubfolderCharacters(const QString &subfolders, bool stripCharacters) const;
};
