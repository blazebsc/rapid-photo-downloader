#include "core/syncrawjpeg.h"

#include <QtGlobal>

namespace {
bool dateWithin(const QDateTime &a, const QDateTime &b, qint64 seconds)
{
    if (!a.isValid() || !b.isValid())
        return false;
    const qint64 diff = qAbs(a.toMSecsSinceEpoch() - b.toMSecsSinceEpoch());
    return diff < seconds * 1000;
}
} // namespace

void SyncRawJpeg::addDownload(const QString &name, const QString &extension,
                              const QDateTime &dateTime,
                              const SequenceValues &sequenceUsed)
{
    if (!dateTime.isValid())
        return;
    auto it = photos_.find(name);
    if (it == photos_.end()) {
        Record record;
        record.extensions.append(extension);
        record.dateTime = dateTime;
        record.sequence = sequenceUsed;
        photos_.insert(name, record);
    } else if (!it->extensions.contains(extension)) {
        it->extensions.append(extension);
    }
}

SyncRawJpegMatch SyncRawJpeg::matchingPair(const QString &name, const QString &extension,
                                           const QDateTime &dateTime) const
{
    SyncRawJpegMatch match;
    const auto it = photos_.constFind(name);
    if (it == photos_.constEnd()) {
        match.status = SyncRawJpegStatus::noMatch;
        return match;
    }
    if (dateWithin(it->dateTime, dateTime, 30)) {
        if (it->extensions.contains(extension)) {
            match.status = SyncRawJpegStatus::errorAlreadyDownloaded;
            match.sequenceNumber = it->sequence;
        } else {
            match.status = SyncRawJpegStatus::matchingPair;
            match.sequenceNumber = it->sequence;
        }
        return match;
    }
    match.status = SyncRawJpegStatus::errorDatetimeMismatch;
    return match;
}
