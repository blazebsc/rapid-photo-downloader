#pragma once

#include <optional>

#include <QDateTime>
#include <QHash>
#include <QString>

#include "core/namegenerator.h"

enum class SyncRawJpegStatus {
    matchingPair = 1,
    noMatch = 2,
    errorAlreadyDownloaded = 3,
    errorDatetimeMismatch = 4,
};

struct SyncRawJpegMatch {
    SyncRawJpegStatus status = SyncRawJpegStatus::noMatch;
    std::optional<SequenceValues> sequenceNumber;
};

// Port of SyncRawJpeg in raphodo/renameandmovefile.py.
// Matches RAW and JPEG photos so both get the same generated sequence name.
class SyncRawJpeg
{
public:
    void addDownload(const QString &name, const QString &extension,
                     const QDateTime &dateTime, const SequenceValues &sequenceUsed);

    SyncRawJpegMatch matchingPair(const QString &name, const QString &extension,
                                  const QDateTime &dateTime) const;

    struct Record {
        QStringList extensions;
        QDateTime dateTime;
        SequenceValues sequence;
    };

    const QHash<QString, Record> &photos() const { return photos_; }

private:
    QHash<QString, Record> photos_;
};
