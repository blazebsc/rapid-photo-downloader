#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

#include "core/filetypes.h"

struct ProximityItem {
    QString key;
    QDateTime dateTime;
    FileKind kind = FileKind::Photo;
    bool previouslyDownloaded = false;
};

struct ProximityRow {
    QDateTime start;
    QDateTime end;
    QString dateLabel;    // e.g. "Mon 7"
    QString proximityText; // humanized time span
    int photoCount = 0;
    int videoCount = 0;
    bool allPreviouslyDownloaded = true;
    QStringList keys;
};

struct ProximityGroup {
    int year = 0;
    int month = 0;
    QString monthLabel; // e.g. "June 2024"
    QVector<ProximityRow> rows;
};

// Simplified port of TemporalProximityGroups (raphodo/proximity.py): groups photos/videos
// into time-proximity rows using the configured threshold in minutes.
class ProximityBuilder
{
public:
    static QVector<ProximityGroup> build(const QVector<ProximityItem> &items,
                                         int proximityMinutes = 60);

    // Port-inspired human-readable time span text for a proximity row.
    static QString humanizeTimeSpan(const QDateTime &start, const QDateTime &end);
};
