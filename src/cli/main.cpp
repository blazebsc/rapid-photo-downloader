#include <atomic>
#include <cstdio>

#include <QCommandLineParser>
#include <QCoreApplication>

#include "core/devicefactory.h"
#include "core/downloader.h"
#include "core/filetypes.h"
#include "core/metadata.h"

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("rpd-cli"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Device source demo for the C++/Qt6 rewrite"));
    parser.addHelpOption();
    const QCommandLineOption listOpt({QStringLiteral("l"), QStringLiteral("list")},
                                     QStringLiteral("List detected volumes and cameras"));
    const QCommandLineOption scanOpt({QStringLiteral("s"), QStringLiteral("scan")},
                                     QStringLiteral("Scan a device URI or folder path"),
                                     QStringLiteral("uriOrPath"));
    const QCommandLineOption allOpt(QStringLiteral("all"), QStringLiteral("Print every file found"));
    const QCommandLineOption downloadOpt({QStringLiteral("d"), QStringLiteral("download")},
                                         QStringLiteral("Scan and download from a device URI or folder"),
                                         QStringLiteral("uriOrPath"));
    const QCommandLineOption destOpt({QStringLiteral("o"), QStringLiteral("dest")},
                                     QStringLiteral("Destination folder for --download"),
                                     QStringLiteral("folder"));
    const QCommandLineOption idOpt(QStringLiteral("add-identifier"),
                                   QStringLiteral("Resolve existing files by adding _1, _2..."));
    const QCommandLineOption md5Opt(QStringLiteral("verify-md5"),
                                    QStringLiteral("Compute MD5 while downloading"));
    const QCommandLineOption metaOpt(QStringLiteral("metadata"),
                                     QStringLiteral("Print extracted metadata for a media file"),
                                     QStringLiteral("file"));
    parser.addOption(listOpt);
    parser.addOption(scanOpt);
    parser.addOption(allOpt);
    parser.addOption(downloadOpt);
    parser.addOption(destOpt);
    parser.addOption(idOpt);
    parser.addOption(md5Opt);
    parser.addOption(metaOpt);
    parser.process(app);

    if (parser.isSet(metaOpt)) {
        const QString path = parser.value(metaOpt);
        const auto kind = fileKindForExtension(extractExtension(path));
        if (!kind.has_value()) {
            std::fprintf(stderr, "Unsupported media extension: %s\n", qPrintable(path));
            return 2;
        }
        const ExtractedMetadata meta = extractMetadata(path, *kind);
        const FileMetadata &f = meta.fields;
        std::printf("loaded: %s source: %s\n", meta.loaded ? "yes" : "no", qPrintable(meta.source));
        std::printf("date_time: %s\n", f.dateTime ? qPrintable(f.dateTime->toString(Qt::ISODate))
                                                  : "(none)");
        std::printf("camera: %s / %s serial=%s\n", qPrintable(f.cameraMake),
                    qPrintable(f.cameraModel), qPrintable(f.cameraSerial));
        std::printf("aperture: %s iso: %s exposure: %s focal: %s\n",
                    f.aperture ? qPrintable(QString::number(*f.aperture, 'f', 1)) : "",
                    qPrintable(f.iso),
                    qPrintable(NameGenerator::formatExposureTime(f.exposureTime, true)),
                    f.focalLength ? qPrintable(QString::number(*f.focalLength, 'f', 0)) : "");
        std::printf("shutter: %s file_number: %s subseconds: %s orientation: %d\n",
                    qPrintable(f.shutterCount), qPrintable(f.fileNumber),
                    qPrintable(f.subSeconds), meta.orientation);
        std::printf("video: codec=%s %sx%s fps=%s length=%s rotation=%d\n",
                    qPrintable(f.codec), qPrintable(f.width), qPrintable(f.height),
                    qPrintable(f.fps), qPrintable(f.length), meta.rotation);
        std::printf("artist: %s copyright: %s owner: %s\n", qPrintable(f.artist),
                    qPrintable(f.copyright), qPrintable(f.ownerName));
        return 0;
    }

    if (parser.isSet(downloadOpt)) {
        if (!parser.isSet(destOpt)) {
            std::fprintf(stderr, "--download requires --dest <folder>\n");
            return 2;
        }
        const QString target = parser.value(downloadOpt);
        auto opened = openDevice(target);
        if (!opened.ok()) {
            std::fprintf(stderr, "open failed: %s\n", qPrintable(opened.error));
            return 1;
        }

        std::atomic_bool cancelled{false};
        auto scanned = (*opened.value)->scan(ScanOptions{}, cancelled);
        if (!scanned.ok()) {
            std::fprintf(stderr, "scan failed: %s\n", qPrintable(scanned.error));
            return 1;
        }

        DownloadSettings settings;
        settings.destinationFolder = parser.value(destOpt);
        settings.verifyMd5 = parser.isSet(md5Opt);
        if (parser.isSet(idOpt))
            settings.conflictResolution = ConflictResolution::AddIdentifier;

        Downloader downloader(settings);
        const auto results = downloader.downloadFiles(*(*opened.value), *scanned.value, cancelled);

        int succeeded = 0;
        int failed = 0;
        for (const DownloadResult &r : results) {
            if (r.success) {
                ++succeeded;
                std::printf("OK   %s -> %s%s\n",
                            qPrintable(r.sourceName),
                            qPrintable(r.finalPath),
                            r.addedIdentifier ? qPrintable(QStringLiteral(" (added %1)").arg(r.identifier)) : "");
            } else {
                ++failed;
                std::printf("FAIL %s: %s\n", qPrintable(r.sourceName), qPrintable(r.error));
            }
            for (const QString &w : r.warnings)
                std::printf("     warning: %s\n", qPrintable(w));
        }
        std::printf("Downloaded %d, failed %d\n", succeeded, failed);
        return failed == 0 ? 0 : 1;
    }

    if (parser.isSet(scanOpt)) {
        const QString target = parser.value(scanOpt);
        auto opened = openDevice(target);
        if (!opened.ok()) {
            std::fprintf(stderr, "open failed: %s\n", qPrintable(opened.error));
            return 1;
        }
        const std::atomic_bool cancelled{false};
        auto scanned = (*opened.value)->scan(ScanOptions{}, cancelled);
        if (!scanned.ok()) {
            std::fprintf(stderr, "scan failed: %s\n", qPrintable(scanned.error));
            return 1;
        }

        int photos = 0;
        int videos = 0;
        for (const DeviceFile &f : *scanned.value) {
            if (f.kind == FileKind::Photo)
                ++photos;
            else
                ++videos;
        }
        std::printf("%s: %d photo(s), %d video(s)\n",
                    qPrintable((*opened.value)->info().displayName), photos, videos);

        const qsizetype limit = parser.isSet(allOpt) ? scanned.value->size()
                                                     : qMin<qsizetype>(20, scanned.value->size());
        for (qsizetype i = 0; i < limit; ++i) {
            const DeviceFile &f = scanned.value->at(i);
            std::printf("  %-50s %10lld bytes  %s%s\n",
                        qPrintable(f.sourcePath()),
                        static_cast<long long>(f.size),
                        f.kind == FileKind::Photo ? "photo" : "video",
                        f.xmp.has_value() ? " (+xmp)" : "");
        }
        return 0;
    }

    const QVector<DeviceInfo> devices = discoverDevices();
    for (const DeviceInfo &d : devices) {
        std::printf("%-70s %-7s %s\n",
                    qPrintable(d.uri),
                    d.kind == DeviceKind::Camera ? "camera" : (d.kind == DeviceKind::Phone ? "phone" : "volume"),
                    qPrintable(d.displayName));
    }
    std::printf("Total: %lld device(s)\n", static_cast<long long>(devices.size()));
    return 0;
}
