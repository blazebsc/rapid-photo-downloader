#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrl>

#include "core/devicefactory.h"
#include "core/downloader.h"
#include "core/namegenerator.h"

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "CHECK failed at line %d: %s\n", __LINE__, #cond);  \
            return false;                                                           \
        }                                                                           \
    } while (0)

namespace {

bool writeFile(const QString &path, const QByteArray &data, qint64 mtimeSecs = 1700000000)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        return false;
    f.flush();
    if (!f.setFileTime(QDateTime::fromSecsSinceEpoch(mtimeSecs, QTimeZone::utc()),
                       QFileDevice::FileModificationTime))
        return false;
    f.close();
    return true;
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QByteArrayLiteral("<missing>");
    return f.readAll();
}

FileMetadata sampleMetadata()
{
    FileMetadata md;
    md.dateTime = QDateTime(QDate(2024, 6, 7), QTime(10, 20, 30));
    md.subSeconds = QStringLiteral("42");
    md.aperture = 2.8;
    md.iso = QStringLiteral("100");
    md.exposureTime = {1, 4000, true};
    md.focalLength = 135.0;
    md.cameraMake = QStringLiteral("Canon");
    md.cameraModel = QStringLiteral("Canon EOS 5D Mark II");
    md.cameraSerial = QStringLiteral("SN123");
    md.shutterCount = QStringLiteral("1234");
    md.fileNumber = QStringLiteral("123-4567");
    md.ownerName = QStringLiteral("Owner");
    md.artist = QStringLiteral("Artist");
    md.copyright = QStringLiteral("Copyright");
    md.codec = QStringLiteral("h264");
    md.width = QStringLiteral("1920");
    md.height = QStringLiteral("1080");
    md.fps = QStringLiteral("29.97");
    md.length = QStringLiteral("61");
    return md;
}

NameGenerator::Input nameInput(const QString &originalName, FileKind kind = FileKind::Photo)
{
    NameGenerator::Input in;
    in.originalName = originalName;
    in.metadata = sampleMetadata();
    in.modificationTime = QDateTime(QDate(2020, 1, 2), QTime(3, 4, 5));
    in.creationTime = in.modificationTime;
    in.downloadStartTime = QDateTime(QDate(2024, 6, 8), QTime(11, 12, 13));
    in.sequences = {7, 26, 5, 9};
    in.jobCode = QStringLiteral("Wedding");
    in.extensionCase = NamePrefs::Lowercase;
    (void)kind;
    return in;
}

bool testNameGenerator()
{
    // Defaults: subfolder YYYY/YYYYMMDD and original file name with lowercase extension.
    GenerationProblem problem;
    NameGenerator photoSub(NameGenerator::defaultSubfolderPrefs(FileKind::Photo),
                           NameTarget::PhotoSubfolder);
    CHECK(photoSub.generate(nameInput(QStringLiteral("IMG_1234.CR2")), &problem)
          == QStringLiteral("2024/20240607"));
    CHECK(!problem.hasError);

    NameGenerator videoSub(NameGenerator::defaultSubfolderPrefs(FileKind::Video),
                           NameTarget::VideoSubfolder);
    CHECK(videoSub.generate(nameInput(QStringLiteral("VID_0001.MP4")), &problem)
          == QStringLiteral("2024/20240607"));

    NameGenerator photoName(NameGenerator::defaultRenamePrefs(FileKind::Photo),
                            NameTarget::PhotoFile);
    CHECK(photoName.generate(nameInput(QStringLiteral("IMG_1234.CR2")), &problem)
          == QStringLiteral("IMG_1234.cr2"));

    auto in = nameInput(QStringLiteral("IMG_1234.CR2"));
    in.extensionCase = NamePrefs::Uppercase;
    CHECK(photoName.generate(in, &problem) == QStringLiteral("IMG_1234.CR2"));
    in.extensionCase = NamePrefs::OriginalCase;
    CHECK(photoName.generate(in, &problem) == QStringLiteral("IMG_1234.CR2"));

    // Metadata tokens (photo).
    struct TokenCase {
        QStringList prefs;
        QString expected;
    };
    const QVector<TokenCase> photoTokens = {
        {{NamePrefs::Metadata, NamePrefs::Aperture, QString()}, QStringLiteral("2.8")},
        {{NamePrefs::Metadata, NamePrefs::Iso, QString()}, QStringLiteral("100")},
        {{NamePrefs::Metadata, NamePrefs::ExposureTime, QString()}, QStringLiteral("4000")},
        {{NamePrefs::Metadata, NamePrefs::FocalLength, QString()}, QStringLiteral("135")},
        {{NamePrefs::Metadata, NamePrefs::CameraMake, NamePrefs::Uppercase}, QStringLiteral("CANON")},
        {{NamePrefs::Metadata, NamePrefs::CameraModel, NamePrefs::Lowercase}, QStringLiteral("canon eos 5d mark ii")},
        {{NamePrefs::Metadata, NamePrefs::ShortCameraModel, NamePrefs::OriginalCase}, QStringLiteral("5DMkII")},
        {{NamePrefs::Metadata, NamePrefs::ShortCameraModelHyphen, NamePrefs::OriginalCase}, QStringLiteral("5DMkII")},
        {{NamePrefs::Metadata, NamePrefs::SerialNumber, QString()}, QStringLiteral("SN123")},
        {{NamePrefs::Metadata, NamePrefs::ShutterCount, NamePrefs::SequenceNumber5}, QStringLiteral("01234")},
        {{NamePrefs::Metadata, NamePrefs::FileNumber, NamePrefs::FileNumberFolder}, QStringLiteral("123")},
        {{NamePrefs::Metadata, NamePrefs::FileNumber, NamePrefs::FileNumberAll}, QStringLiteral("123-4567")},
        {{NamePrefs::Metadata, NamePrefs::OwnerName, QString()}, QStringLiteral("Owner")},
        {{NamePrefs::Metadata, NamePrefs::Artist, QString()}, QStringLiteral("Artist")},
        {{NamePrefs::Metadata, NamePrefs::Copyright, QString()}, QStringLiteral("Copyright")},
    };
    // Only Name + extension are appended by PhotoFile; test via subfolder target too for pure tokens
    // (subfolder has add_extension false and no slash stripping of other chars).
    for (const TokenCase &tc : photoTokens) {
        auto metaIn = nameInput(QStringLiteral("IMG_1234.CR2"));
        metaIn.extensionCase = NamePrefs::OriginalCase;
        NameGenerator gen(tc.prefs, NameTarget::PhotoSubfolder);
        const QString got = gen.generate(metaIn, &problem);
        if (got != tc.expected) {
            std::fprintf(stderr, "token expected '%s' got '%s'\n",
                         qPrintable(tc.expected), qPrintable(got));
            return false;
        }
    }

    // Video metadata tokens.
    const QVector<TokenCase> videoTokens = {
        {{NamePrefs::Metadata, NamePrefs::Codec, NamePrefs::Uppercase}, QStringLiteral("H264")},
        {{NamePrefs::Metadata, NamePrefs::Width, QString()}, QStringLiteral("1920")},
        {{NamePrefs::Metadata, NamePrefs::Height, QString()}, QStringLiteral("1080")},
        {{NamePrefs::Metadata, NamePrefs::Fps, QString()}, QStringLiteral("29.97")},
        {{NamePrefs::Metadata, NamePrefs::Length, QString()}, QStringLiteral("61")},
    };
    for (const TokenCase &tc : videoTokens) {
        NameGenerator gen(tc.prefs, NameTarget::VideoSubfolder);
        CHECK(gen.generate(nameInput(QStringLiteral("VID_1.MP4"), FileKind::Video), &problem)
              == tc.expected);
    }

    // Filename tokens, sequences, text, job code.
    NameGenerator gen({
        NamePrefs::Filename, NamePrefs::ImageNumber, NamePrefs::ImageNumber2,
        NamePrefs::Text, QStringLiteral("-"), QString(),
        NamePrefs::Sequences, NamePrefs::DownloadSeqNumber, NamePrefs::SequenceNumber2,
        NamePrefs::Text, QStringLiteral("-"), QString(),
        NamePrefs::Sequences, NamePrefs::SessionSeqNumber, NamePrefs::SequenceNumber1,
        NamePrefs::Text, QStringLiteral("-"), QString(),
        NamePrefs::Sequences, NamePrefs::StoredSeqNumber, NamePrefs::SequenceNumber3,
        NamePrefs::Text, QStringLiteral("-"), QString(),
        NamePrefs::Sequences, NamePrefs::SequenceLetter, NamePrefs::Uppercase,
        NamePrefs::Text, QStringLiteral("-"), QString(),
        NamePrefs::JobCode, QString(), QString(),
    }, NameTarget::PhotoFile);
    // Image number 34, downloads today 05, session 07, stored 009, letter for 26 = 'aa' -> 'AA', job code.
    CHECK(gen.generate(nameInput(QStringLiteral("IMG_1234.CR2")), &problem)
          == QStringLiteral("34-05-7-009-AA-Wedding.cr2"));

    // Sequence letter examples: 0->a, 25->z, 26->aa.
    CHECK(NameGenerator::letters(0) == QStringLiteral("a"));
    CHECK(NameGenerator::letters(25) == QStringLiteral("z"));
    CHECK(NameGenerator::letters(26) == QStringLiteral("aa"));
    CHECK(NameGenerator::letters(27) == QStringLiteral("ab"));

    // Extension filename token used in subfolder.
    {
        NameGenerator extGen({NamePrefs::Filename, NamePrefs::Extension, NamePrefs::Uppercase},
                             NameTarget::PhotoSubfolder);
        CHECK(extGen.generate(nameInput(QStringLiteral("IMG_1234.CR2")), &problem)
              == QStringLiteral("CR2"));
    }

    // Date format tokens and fallback to modification time when metadata has no date.
    {
        NameGenerator dateGen({
            NamePrefs::DateTime, NamePrefs::ImageDate, QStringLiteral("YYYY-MM-DD"),
            NamePrefs::Separator, QString(), QString(),
            NamePrefs::DateTime, NamePrefs::ImageDate, QStringLiteral("HHMM"),
        }, NameTarget::PhotoSubfolder);
        CHECK(dateGen.generate(nameInput(QStringLiteral("A.CR2")), &problem)
              == QStringLiteral("2024-06-07/1020"));
    }
    {
        auto noDateIn = nameInput(QStringLiteral("A.CR2"));
        noDateIn.metadata.dateTime.reset();
        NameGenerator dateGen({
            NamePrefs::DateTime, NamePrefs::ImageDate, QStringLiteral("YYYYMMDD"),
        }, NameTarget::PhotoSubfolder);
        CHECK(dateGen.generate(noDateIn, &problem) == QStringLiteral("20200102"));
    }
    {
        auto subIn = nameInput(QStringLiteral("A.CR2"));
        NameGenerator subsecGen({
            NamePrefs::DateTime, NamePrefs::ImageDate, NamePrefs::Subseconds,
        }, NameTarget::PhotoSubfolder);
        CHECK(subsecGen.generate(subIn, &problem) == QStringLiteral("42"));
    }
    {
        NameGenerator dateGen({
            NamePrefs::DateTime, NamePrefs::DownloadTime, QStringLiteral("HHMMSS"),
        }, NameTarget::PhotoSubfolder);
        CHECK(dateGen.generate(nameInput(QStringLiteral("A.CR2")), &problem)
              == QStringLiteral("111213"));
    }

    // Missing metadata reports problems and leaves the component blank.
    {
        auto missingIn = nameInput(QStringLiteral("A.CR2"));
        missingIn.metadata.cameraModel.clear();
        GenerationProblem missingProblem;
        NameGenerator missingGen({
            NamePrefs::Text, QStringLiteral("x"), QString(),
            NamePrefs::Metadata, NamePrefs::CameraModel, QString(),
        }, NameTarget::PhotoSubfolder);
        CHECK(missingGen.generate(missingIn, &missingProblem) == QStringLiteral("x"));
        CHECK(missingProblem.hasError);
        CHECK(missingProblem.missingMetadata.contains(NamePrefs::CameraModel));
    }

    // Missing image number and missing extension.
    {
        GenerationProblem p;
        NameGenerator numGen({NamePrefs::Filename, NamePrefs::ImageNumber,
                              NamePrefs::ImageNumberAll},
                             NameTarget::PhotoSubfolder);
        CHECK(numGen.generate(nameInput(QStringLiteral("NO_DIGITS.CR2")), &p).isEmpty());
        CHECK(p.hasError && p.missingImageNo);
    }

    // Character stripping and subfolder cleanup.
    {
        auto stripIn = nameInput(QStringLiteral("A.CR2"));
        NameGenerator textGen({NamePrefs::Text, QStringLiteral("a:b?c/d"), QString()},
                              NameTarget::PhotoFile);
        // Forward slashes are always stripped from file names; other chars only when enabled.
        CHECK(textGen.generate(stripIn, &problem) == QStringLiteral("abcd.cr2"));
        stripIn.stripCharacters = false;
        CHECK(textGen.generate(stripIn, &problem) == QStringLiteral("a:b?cd.cr2"));

        auto folderIn = nameInput(QStringLiteral("A.CR2"));
        NameGenerator folderGen({
            NamePrefs::Text, QStringLiteral("/a  /  b:c//d/"), QString(),
        }, NameTarget::PhotoSubfolder);
        CHECK(folderGen.generate(folderIn, &problem) == QStringLiteral("a/bc/d"));
        folderIn.stripCharacters = false;
        CHECK(folderGen.generate(folderIn, &problem) == QStringLiteral("a  /  b:c/d"));
    }

    // Truncation of subfolder preferences when metadata is unwanted.
    {
        const QStringList full = NameGenerator::defaultSubfolderPrefs(FileKind::Photo);
        CHECK(NameGenerator::truncateBeforeUnwantedSubfolderComponent(full) == full);
        const QStringList withMeta = {
            NamePrefs::DateTime, NamePrefs::ImageDate, QStringLiteral("YYYY"),
            NamePrefs::Separator, QString(), QString(),
            NamePrefs::Metadata, NamePrefs::CameraModel, QString(),
        };
        CHECK(NameGenerator::truncateBeforeUnwantedSubfolderComponent(withMeta)
              == QStringList({NamePrefs::DateTime, NamePrefs::ImageDate, QStringLiteral("YYYY")}));
        CHECK(NameGenerator::truncateBeforeUnwantedSubfolderComponent(
                  {NamePrefs::JobCode, QString(), QString()}).isEmpty());
    }

    // Short camera model examples from metadataexiftool.py doctests.
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Nikon Zf")) == QStringLiteral("Zf"));
    // Verified against the Python implementation (its doctest claims 'a9III', but the code
    // actually returns 'a9'; match the shipped behavior).
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Sony a9 III")) == QStringLiteral("a9"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Canon EOS 5D Mark II"))
          == QStringLiteral("5DMkII"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Panasonic Lumix DC-G9 II"), QStringLiteral("-"))
          == QStringLiteral("DC-G9"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Fujifilm X-S20")) == QStringLiteral("S20"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Fujifilm X-S20"), QStringLiteral("-"))
          == QStringLiteral("X-S20"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Canon EOS 5D Mark II"))
          == QStringLiteral("5DMkII"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("DSC-P92")) == QStringLiteral("P92"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("DSC-P92"), QStringLiteral("-"))
          == QStringLiteral("DSC-P92"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("NIKON D70")) == QStringLiteral("D70"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Canon EOS DIGITAL REBEL XSi"))
          == QStringLiteral("XSi"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("EOS Kiss Digital"))
          == QStringLiteral("Digital"));
    CHECK(NameGenerator::shortCameraModel(QStringLiteral("Canon Digital IXUS Wireless"))
          == QStringLiteral("Wireless"));

    // Exposure time formatting.
    CHECK(NameGenerator::formatExposureTime({1, 4000, true}, true) == QStringLiteral("4000"));
    CHECK(NameGenerator::formatExposureTime({1, 4000, true}, false) == QStringLiteral("1/4000"));
    CHECK(NameGenerator::formatExposureTime({30, 1, true}, true) == QStringLiteral("30s"));
    CHECK(NameGenerator::formatExposureTime({30, 1, true}, false) == QStringLiteral("30"));
    CHECK(NameGenerator::formatExposureTime({1, 1, true}, true) == QStringLiteral("1s"));
    CHECK(NameGenerator::formatExposureTime({}, true).isEmpty());

    return true;
}

bool testDownloaderEndToEnd()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString card = tmp.path() + QStringLiteral("/card");
    const QByteArray rawBytes = QByteArray(7000, 'R');
    const QByteArray jpgBytes = QByteArray(3000, 'J');
    const QByteArray mp4Bytes = QByteArray(9000, 'V');

    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/IMG_0001.CR2"), rawBytes, 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/IMG_0001.XMP"), "<x:xmpmeta/>", 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/IMG_0002.JPG"), jpgBytes, 1700000300));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/VID_0003.MP4"), mp4Bytes, 1700000200));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/VID_0003.THM"), "video-thumb", 1700000200));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/VID_0003.WAV"), "wav-audio", 1700000200));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/VID_0003.LOG"), "ml-log", 1700000200));

    auto opened = openDevice(card);
    CHECK(opened.ok());
    std::atomic_bool cancel{false};
    auto scanned = (*opened.value)->scan(ScanOptions{}, cancel);
    CHECK(scanned.ok());
    CHECK(scanned.value->size() == 3);

    const QString dest = tmp.path() + QStringLiteral("/downloads");
    DownloadSettings settings;
    settings.destinationFolder = dest;
    Downloader downloader(settings, [](const QString &, const DeviceFile &) {
        return sampleMetadata();
    });

    auto results = downloader.downloadFiles(*(*opened.value), *scanned.value, cancel);
    CHECK(results.size() == 3);
    for (const DownloadResult &r : results) {
        if (!r.success) {
            std::fprintf(stderr, "download failed for %s: %s\n",
                         qPrintable(r.sourceName), qPrintable(r.error));
            return false;
        }
        CHECK(!r.warning);
    }

    const QString folder = dest + QStringLiteral("/2024/20240607");
    const QString raw = folder + QStringLiteral("/IMG_0001.cr2");
    const QString xmp = folder + QStringLiteral("/IMG_0001.xmp");
    const QString jpg = folder + QStringLiteral("/IMG_0002.jpg");
    const QString mp4 = folder + QStringLiteral("/VID_0003.mp4");
    const QString thm = folder + QStringLiteral("/VID_0003.thm");
    const QString wav = folder + QStringLiteral("/VID_0003.wav");
    const QString log = folder + QStringLiteral("/VID_0003.log");

    CHECK(readFile(raw) == rawBytes);
    CHECK(readFile(jpg) == jpgBytes);
    CHECK(readFile(mp4) == mp4Bytes);
    CHECK(readFile(xmp) == "<x:xmpmeta/>");
    CHECK(readFile(thm) == "video-thumb");
    CHECK(readFile(wav) == "wav-audio");
    CHECK(readFile(log) == "ml-log");

    // mtime preserved through download + rename.
    CHECK(QFileInfo(raw).lastModified().toSecsSinceEpoch() == 1700000100);

    // No temp directories left behind inside destination.
    CHECK(QDir(dest).entryList({QStringLiteral("rpd-tmp-*")}, QDir::Dirs).isEmpty());

    // Conflict resolution: skip by default.
    {
        auto open2 = openDevice(card);
        CHECK(open2.ok());
        auto scan2 = (*open2.value)->scan(ScanOptions{}, cancel);
        CHECK(scan2.ok());
        Downloader skipDownloader(settings, [](const QString &, const DeviceFile &) {
            return sampleMetadata();
        });
        auto skipResults = skipDownloader.downloadFiles(*(*open2.value), *scan2.value, cancel);
        CHECK(skipResults.size() == 3);
        for (const DownloadResult &r : skipResults) {
            CHECK(!r.success);
            CHECK(r.error.contains(QStringLiteral("already exists")));
        }
    }

    // Conflict resolution: add identifier.
    {
        DownloadSettings addSettings = settings;
        addSettings.conflictResolution = ConflictResolution::AddIdentifier;
        auto open3 = openDevice(card);
        CHECK(open3.ok());
        auto scan3 = (*open3.value)->scan(ScanOptions{}, cancel);
        CHECK(scan3.ok());
        Downloader addDownloader(addSettings, [](const QString &, const DeviceFile &) {
            return sampleMetadata();
        });
        auto addResults = addDownloader.downloadFiles(*(*open3.value), *scan3.value, cancel);
        CHECK(addResults.size() == 3);
        for (const DownloadResult &r : addResults) {
            CHECK(r.success);
            CHECK(r.addedIdentifier);
            CHECK(r.identifier == QStringLiteral("_1"));
            CHECK(r.warning);
        }
        CHECK(readFile(folder + QStringLiteral("/IMG_0001_1.cr2")) == rawBytes);
        CHECK(readFile(folder + QStringLiteral("/IMG_0001_1.xmp")) == "<x:xmpmeta/>");
        CHECK(readFile(folder + QStringLiteral("/IMG_0002_1.jpg")) == jpgBytes);
        CHECK(readFile(folder + QStringLiteral("/VID_0003_1.mp4")) == mp4Bytes);
        CHECK(readFile(folder + QStringLiteral("/VID_0003_1.thm")) == "video-thumb");
        CHECK(readFile(folder + QStringLiteral("/VID_0003_1.wav")) == "wav-audio");
        CHECK(readFile(folder + QStringLiteral("/VID_0003_1.log")) == "ml-log");
    }

    // Sequence numbers and downloads today advance in modification-time order.
    {
        const QString seqDest = tmp.path() + QStringLiteral("/seq");
        DownloadSettings seqSettings;
        seqSettings.destinationFolder = seqDest;
        seqSettings.photoSubfolderPrefs = {NamePrefs::Text, QStringLiteral("p"), QString()};
        seqSettings.videoSubfolderPrefs = {NamePrefs::Text, QStringLiteral("v"), QString()};
        const QStringList seqPrefs = {
            NamePrefs::Filename, NamePrefs::Name, NamePrefs::OriginalCase,
            NamePrefs::Text, QStringLiteral("-"), QString(),
            NamePrefs::Sequences, NamePrefs::DownloadSeqNumber, NamePrefs::SequenceNumber2,
            NamePrefs::Text, QStringLiteral("-"), QString(),
            NamePrefs::Sequences, NamePrefs::SessionSeqNumber, NamePrefs::SequenceNumber1,
            NamePrefs::Text, QStringLiteral("-"), QString(),
            NamePrefs::Sequences, NamePrefs::StoredSeqNumber, NamePrefs::SequenceNumber2,
        };
        seqSettings.photoRenamePrefs = seqPrefs;
        seqSettings.videoRenamePrefs = seqPrefs;
        seqSettings.storedSequenceBase = 10;

        auto open4 = openDevice(card);
        CHECK(open4.ok());
        auto scan4 = (*open4.value)->scan(ScanOptions{}, cancel);
        CHECK(scan4.ok());
        Downloader seqDownloader(seqSettings, [](const QString &, const DeviceFile &) {
            return sampleMetadata();
        });
        auto seqResults = seqDownloader.downloadFiles(*(*open4.value), *scan4.value, cancel);
        CHECK(seqResults.size() == 3);
        CHECK(seqDownloader.downloadsTodayCount() == 3);
        CHECK(seqDownloader.storedSequenceBase() == 13);

        // Sorted by mtime: IMG_0001 (100), VID_0003 (200), IMG_0002 (300).
        CHECK(readFile(seqDest + QStringLiteral("/p/IMG_0001-01-1-11.cr2")) == rawBytes);
        CHECK(readFile(seqDest + QStringLiteral("/v/VID_0003-02-2-12.mp4")) == mp4Bytes);
        CHECK(readFile(seqDest + QStringLiteral("/p/IMG_0002-03-3-13.jpg")) == jpgBytes);
    }

    // End-to-end via factory URI (file:// ...) as well.
    {
        auto viaUri = openDevice(QUrl::fromLocalFile(card).toString());
        CHECK(viaUri.ok());
        auto scannedViaUri = (*viaUri.value)->scan(ScanOptions{}, cancel);
        CHECK(scannedViaUri.ok());
        CHECK(scannedViaUri.value->size() == 3);
    }

    return true;
}


bool testMoveSourcesAndPerFileJobCodes()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString card = tmp.path() + QStringLiteral("/card");
    const QByteArray one = QByteArray(1200, 'A');
    const QByteArray two = QByteArray(1500, 'B');
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/IMG_0001.JPG"), one, 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/IMG_0001.XMP"), "<xmp/>", 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/100CANON/IMG_0002.JPG"), two, 1700000200));

    auto opened = openDevice(card);
    CHECK(opened.ok());
    std::atomic_bool cancel{false};
    auto scanned = (*opened.value)->scan(ScanOptions{}, cancel);
    CHECK(scanned.ok());
    CHECK(scanned.value->size() == 2);

    const QString dest = tmp.path() + QStringLiteral("/downloads");
    DownloadSettings settings;
    settings.photoDestinationFolder = dest;
    settings.videoDestinationFolder = dest;
    settings.photoRenamePrefs = {NamePrefs::JobCode, QString(), QString()};
    settings.videoRenamePrefs = {NamePrefs::JobCode, QString(), QString()};
    settings.moveSourceFiles = true;
    settings.jobCodesBySourcePath = {
        {QStringLiteral("DCIM/100CANON/IMG_0001.JPG"), QStringLiteral("Trip")},
        {QStringLiteral("DCIM/100CANON/IMG_0002.JPG"), QStringLiteral("Party")},
    };
    Downloader downloader(settings, [](const QString &, const DeviceFile &) {
        return sampleMetadata();
    });
    auto results = downloader.downloadFiles(*(*opened.value), *scanned.value, cancel);
    CHECK(results.size() == 2);
    for (const DownloadResult &r : results) {
        if (!r.success)
            std::fprintf(stderr, "move/jobcode download failed: %s\n", qPrintable(r.error));
        CHECK(r.success);
    }
    // Per-file job code chose the output name.
    CHECK(readFile(dest + QStringLiteral("/2024/20240607/Trip.jpg")) == one);
    CHECK(readFile(dest + QStringLiteral("/2024/20240607/Party.jpg")) == two);
    CHECK(QFileInfo::exists(dest + QStringLiteral("/2024/20240607/Trip.xmp")));
    // Move source files deleted the originals and their sidecar.
    CHECK(!QFileInfo::exists(card + QStringLiteral("/DCIM/100CANON/IMG_0001.JPG")));
    CHECK(!QFileInfo::exists(card + QStringLiteral("/DCIM/100CANON/IMG_0001.XMP")));
    CHECK(!QFileInfo::exists(card + QStringLiteral("/DCIM/100CANON/IMG_0002.JPG")));
    return true;
}


bool testScanExtrasAndPause()
{
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString card = tmp.path() + QStringLiteral("/card");
    const QByteArray jpg = QByteArray(200000, 'J');
    CHECK(writeFile(card + QStringLiteral("/DCIM/IMG_0001.JPG"), jpg, 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/notes.txt"), "notes", 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/EMPTY.JPG"), QByteArray(), 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/SCAN.TIF"), "tif", 1700000100));
    CHECK(writeFile(card + QStringLiteral("/DCIM/skip/IMG_0002.JPG"), "skip", 1700000100));

    auto opened = openDevice(card);
    CHECK(opened.ok());
    DeviceSource &source = **opened.value;
    std::atomic_bool cancel{false};

    ScanOptions options;
    options.includeUnhandledFiles = true;
    options.ignoredPaths = {QStringLiteral("skip")};
    ScanExtras extras;
    auto scanned = source.scan(options, cancel, &extras);
    CHECK(scanned.ok() && scanned.value->size() == 2);
    CHECK(extras.unhandledFiles.contains(QStringLiteral("DCIM/notes.txt")));
    CHECK(extras.zeroLengthFiles.contains(QStringLiteral("DCIM/EMPTY.JPG")));
    for (const DeviceFile &f : *scanned.value)
        CHECK(!f.sourcePath().contains(QStringLiteral("skip")));

    // --ignore-other-photo-file-types drops TIFF/MPO.
    options.ignoreOtherPhotoTypes = true;
    auto noOther = source.scan(options, cancel);
    CHECK(noOther.ok() && noOther.value->size() == 1);

    // Regex ignored paths.
    ScanOptions regexOptions;
    regexOptions.useRegexIgnoredPaths = true;
    regexOptions.ignoredPaths = {QStringLiteral("^skip$")};
    // Need includeUnhandledFiles to force the filesystem lister to emit unknown files;
    // folder filtering occurs for both modes.
    regexOptions.includeUnhandledFiles = true;
    auto regexScanned = source.scan(regexOptions, cancel);
    CHECK(regexScanned.ok());
    for (const DeviceFile &f : *regexScanned.value)
        CHECK(!f.sourcePath().contains(QStringLiteral("skip")));

    // Pausing a transfer delays completion until resumed.
    RemoteFile mainFile;
    mainFile.id = card + QStringLiteral("/DCIM/IMG_0001.JPG");
    mainFile.name = QStringLiteral("IMG_0001.JPG");
    mainFile.subfolder = QStringLiteral("DCIM");
    mainFile.size = jpg.size();
    std::atomic_bool paused{true};
    QElapsedTimer timer;
    timer.start();
    std::thread releaser([&paused]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(160));
        paused.store(false);
    });
    auto downloaded = source.download(mainFile, tmp.path() + QStringLiteral("/out.jpg"),
                                      cancel, false, 64 * 1024, {}, &paused);
    releaser.join();
    CHECK(downloaded.ok());
    CHECK(timer.elapsed() >= 120);
    CHECK(readFile(tmp.path() + QStringLiteral("/out.jpg")) == jpg);
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    const struct {
        const char *name;
        bool (*fn)();
    } tests[] = {
        {"name_generator", testNameGenerator},
        {"downloader_end_to_end", testDownloaderEndToEnd},
        {"move_sources_and_job_codes", testMoveSourcesAndPerFileJobCodes},
        {"scan_extras_and_pause", testScanExtrasAndPause},
    };

    for (const auto &t : tests) {
        if (!t.fn()) {
            std::fprintf(stderr, "FAIL: %s\n", t.name);
            return 1;
        }
        std::printf("PASS: %s\n", t.name);
    }
    return 0;
}
