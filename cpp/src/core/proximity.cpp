#include "core/proximity.h"

#include <algorithm>
#include <cmath>

#include <QLocale>

namespace {
QString shortTime(const QDateTime &dt)
{
    QString text = QLocale::system().toString(dt.time(), QLocale::ShortFormat);
    // Qt 6 formats the day-period suffix lowercase ("am"); the original UI shows "AM".
    if (text.endsWith(QStringLiteral("am"), Qt::CaseInsensitive))
        text.replace(text.size() - 2, 2, QStringLiteral("AM"));
    else if (text.endsWith(QStringLiteral("pm"), Qt::CaseInsensitive))
        text.replace(text.size() - 2, 2, QStringLiteral("PM"));
    return text;
}

QString shortDate(const QDateTime &dt, bool includeYear)
{
    const QLocale locale = QLocale::system();
    const QString month = locale.monthName(dt.date().month(), QLocale::ShortFormat);
    return includeYear ? QStringLiteral("%1 %2 %3").arg(month).arg(dt.date().day()).arg(dt.date().year())
                       : QStringLiteral("%1 %2").arg(month).arg(dt.date().day());
}
} // namespace

QString ProximityBuilder::humanizeTimeSpan(const QDateTime &start, const QDateTime &end)
{
    if (!start.isValid() || !end.isValid())
        return {};
    const QDateTime a = start <= end ? start : end;
    const QDateTime b = start <= end ? end : start;

    if (a.date() == b.date()) {
        const QString ta = shortTime(a);
        const QString tb = shortTime(b);
        if (a.time().hour() == b.time().hour() && a.time().minute() == b.time().minute())
            return ta;
        return QStringLiteral("%1 - %2").arg(ta, tb);
    }
    const bool sameYear = a.date().year() == b.date().year();
    return QStringLiteral("%1, %2 - %3, %4")
        .arg(shortDate(a, !sameYear), shortTime(a), shortDate(b, !sameYear), shortTime(b));
}

QVector<ProximityGroup> ProximityBuilder::build(const QVector<ProximityItem> &input,
                                                int proximityMinutes)
{
    QVector<ProximityGroup> groups;
    if (input.isEmpty())
        return groups;

    QVector<ProximityItem> items;
    items.reserve(input.size());
    for (const ProximityItem &item : input) {
        if (item.dateTime.isValid())
            items.push_back(item);
    }
    if (items.isEmpty())
        return groups;

    // Newest first, like the timeline view.
    std::stable_sort(items.begin(), items.end(), [](const ProximityItem &a, const ProximityItem &b) {
        return a.dateTime > b.dateTime;
    });

    const qint64 thresholdMs = static_cast<qint64>(qMax(1, proximityMinutes)) * 60 * 1000;

    QVector<ProximityRow> rows;
    ProximityRow current;
    bool haveCurrent = false;
    QDateTime currentNewest;

    auto flush = [&]() {
        if (!haveCurrent)
            return;
        rows.push_back(current);
        haveCurrent = false;
    };

    for (const ProximityItem &item : items) {
        bool startNew = !haveCurrent;
        if (!startNew) {
            const qint64 gap = qAbs(currentNewest.toMSecsSinceEpoch()
                                    - item.dateTime.toMSecsSinceEpoch());
            if (gap > thresholdMs)
                startNew = true;
        }
        if (startNew) {
            flush();
            current = ProximityRow{};
            current.start = item.dateTime;
            current.end = item.dateTime;
            current.allPreviouslyDownloaded = true;
            currentNewest = item.dateTime;
            haveCurrent = true;
        } else {
            current.start = item.dateTime; // oldest in group as we descend
        }
        if (item.kind == FileKind::Video)
            current.videoCount++;
        else
            current.photoCount++;
        if (!item.previouslyDownloaded)
            current.allPreviouslyDownloaded = false;
        current.keys.append(item.key);
    }
    flush();

    for (ProximityRow &row : rows) {
        row.proximityText = humanizeTimeSpan(row.start, row.end);
        const QLocale locale = QLocale::system();
        row.dateLabel = QStringLiteral("%1 %2")
                            .arg(locale.dayName(row.end.date().dayOfWeek(), QLocale::ShortFormat))
                            .arg(row.end.date().day());
    }

    // Group rows into year/month groups in descending order.
    int currentYear = -1;
    int currentMonth = -1;
    for (const ProximityRow &row : rows) {
        const int year = row.end.date().year();
        const int month = row.end.date().month();
        if (groups.isEmpty() || year != currentYear || month != currentMonth) {
            ProximityGroup group;
            group.year = year;
            group.month = month;
            group.monthLabel = QStringLiteral("%1 %2")
                                   .arg(QLocale::system().monthName(month, QLocale::LongFormat))
                                   .arg(year);
            groups.push_back(group);
            currentYear = year;
            currentMonth = month;
        }
        groups.last().rows.push_back(row);
    }

    return groups;
}
