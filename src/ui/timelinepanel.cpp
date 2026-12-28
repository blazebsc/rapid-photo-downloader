#include "ui/timelinepanel.h"

#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

#include "core/preferences.h"
#include "ui/originalwidgets.h"

namespace {
const QVector<int> &proximitySteps()
{
    static const QVector<int> steps = {5, 10, 15, 30, 45, 60, 90, 120, 180, 240, 480, 960, 1440};
    return steps;
}

QString stepDisplayString(int minutes)
{
    if (minutes < 60)
        return QStringLiteral("%1m").arg(minutes);
    if (minutes == 90)
        return QStringLiteral("1.5h");
    return QStringLiteral("%1h").arg(minutes / 60);
}
} // namespace

class TimelineSlider : public QSlider
{
public:
    explicit TimelineSlider(QWidget *parent = nullptr)
        : QSlider(Qt::Horizontal, parent)
    {
        setFixedHeight(19);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPalette pal = palette();
        const bool dark = rpd::isDark(this);
        const QColor highlight = pal.color(QPalette::Highlight);
        const int span = maximum() - minimum();
        const double frac = span > 0 ? static_cast<double>(value() - minimum()) / span : 0.0;
        const double handleW = 14.0;
        const QRectF groove(0.0, 2.5, width(), 4.0);
        const qreal radius = 2.5;
        QPainterPath groovePath;
        groovePath.addRoundedRect(groove, radius, radius);
        p.setClipPath(groovePath);
        QLinearGradient grayGrad(0, groove.top(), 0, groove.bottom());
        grayGrad.setColorAt(0.0, dark ? pal.color(QPalette::Window).lighter(118)
                                      : QColor(210, 210, 210));
        grayGrad.setColorAt(1.0, dark ? pal.color(QPalette::Window).lighter(106)
                                      : QColor(224, 224, 224));
        p.fillRect(groove, grayGrad);
        const double center = handleW / 2.0 + frac * (width() - handleW);
        QLinearGradient blueGrad(0, groove.top(), 0, groove.bottom());
        blueGrad.setColorAt(0.0, highlight.lighter(125));
        blueGrad.setColorAt(1.0, highlight.lighter(140));
        p.fillRect(QRectF(0.0, groove.top(), qMax(0.0, center), groove.height()), blueGrad);
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        p.setPen(dark ? pal.color(QPalette::Midlight).lighter(135)
                      : QColor(171, 171, 171));
        p.drawRoundedRect(groove, radius, radius);
        QPainterPath leftPath;
        leftPath.addRoundedRect(groove, radius, radius);
        QPainterPath clipRect;
        clipRect.addRect(QRectF(0.0, groove.top() - 1.0, qMax(0.0, center),
                                groove.height() + 2.0));
        p.setClipPath(leftPath.intersected(clipRect));
        p.setPen(highlight.darker(140));
        p.drawRoundedRect(groove, radius, radius);
        p.setClipping(false);

        p.setRenderHint(QPainter::Antialiasing, false);
        const QColor tickColor =
            dark ? pal.color(QPalette::WindowText).darker(180) : QColor(136, 136, 136);
        for (int i = 0; i <= span; ++i) {
            const double tx =
                handleW / 2.0 + (span > 0 ? static_cast<double>(i) * (width() - handleW) / span : 0.0);
            p.fillRect(QRectF(qRound(tx), 14.0, 1.0, 3.0), tickColor);
        }

        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF handle(center - handleW / 2.0, 0.0, handleW, 12.0);
        QLinearGradient hg(handle.topLeft(), handle.bottomRight());
        hg.setColorAt(0.0, dark ? pal.color(QPalette::Button).lighter(145)
                                : QColor(255, 255, 255));
        hg.setColorAt(1.0, dark ? pal.color(QPalette::Button)
                                : QColor(235, 235, 235));
        p.setBrush(hg);
        p.setPen(dark ? pal.color(QPalette::Midlight).lighter(135)
                      : QColor(180, 180, 180));
        p.drawRoundedRect(handle, 3.0, 3.0);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            updateFromX(event->position().x());
            event->accept();
            return;
        }
        QSlider::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons() & Qt::LeftButton) {
            updateFromX(event->position().x());
            event->accept();
            return;
        }
        QSlider::mouseMoveEvent(event);
    }

private:
    void updateFromX(double x)
    {
        const int span = maximum() - minimum();
        if (span <= 0)
            return;
        const double t = qBound(0.0, (x - 7.0) / qMax(1.0, width() - 14.0), 1.0);
        setValue(minimum() + qRound(t * span));
    }
};

class TimelineView : public QWidget
{
    Q_OBJECT
public:
    explicit TimelineView(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        setMinimumHeight(120);
    }

    void setGroups(const QVector<ProximityGroup> &groups)
    {
        groups_ = groups;
        scroll_ = 0;
        update();
    }

signals:
    void filesSelected(const QStringList &keys);

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QPalette pal = palette();
        p.fillRect(rect(), pal.color(QPalette::Base));
        const QColor border = rpd::isDark(this) ? pal.color(QPalette::Midlight)
                                                : QColor(QStringLiteral("#b8b8b8"));
        p.setPen(border);
        p.drawRect(rect().adjusted(0, 0, -1, -1));

        rows_.clear();
        if (groups_.isEmpty())
            return;

        QFont base = font();
        QFont monthFont = base;
        monthFont.setPointSize(qMax(5, base.pointSize() - 2));
        monthFont.setLetterSpacing(QFont::PercentageSpacing, 120.0);
        monthFont.setStretch(QFont::SemiExpanded);
        QFont weekdayFont = base;
        weekdayFont.setPointSize(qMax(5, base.pointSize() - 3));
        QFont dayFont = base;
        dayFont.setPointSize(base.pointSize() + 1);
        QFont timeFont = base;
        timeFont.setPointSize(qMax(5, base.pointSize() - 2));
        const QFontMetrics fmMonth(monthFont);
        const QFontMetrics fmWeekday(weekdayFont);
        const QFontMetrics fmDay(dayFont);

        const int col0W = 50;
        const int col1W = 25;
        const int col2X = 1 + col0W + col1W;
        const int col2W = qMax(0, width() - 1 - col2X);
        const int innerH = height() - 2;

        const QColor dark = rpd::darkGray();
        const QColor green = rpd::green();

        p.setClipRect(rect().adjusted(1, 1, -1, -1));
        p.setRenderHint(QPainter::Antialiasing, false);

        int totalHeight = 0;
        for (const ProximityGroup &group : groups_) {
            const int rowCount = qMax(1, group.rows.size());
            const int monthWidth =
                static_cast<int>(fmMonth.horizontalAdvance(group.monthLabel.toUpper()) * 1.065) + 21;
            const int groupHeight = qMax(86 * rowCount, monthWidth);
            totalHeight += groupHeight;
        }
        const int maxScroll = qMax(0, totalHeight - innerH);
        scroll_ = qBound(0, scroll_, maxScroll);

        int y = 1 - scroll_;
        for (const ProximityGroup &group : groups_) {
            const int rowCount = qMax(1, group.rows.size());
            const int monthWidth =
                static_cast<int>(fmMonth.horizontalAdvance(group.monthLabel.toUpper()) * 1.065) + 21;
            const int groupHeight = qMax(86 * rowCount, monthWidth);

            // Month column (rotated text, dark background).
            const QRect monthRect(1, y, col0W, groupHeight);
            p.fillRect(monthRect, dark);
            p.save();
            p.setPen(green);
            p.setFont(monthFont);
            p.translate(monthRect.x(), monthRect.y());
            p.rotate(270.0);
            p.translate(-monthRect.height(), 0);
            p.drawText(QRectF(0, 0, monthRect.height(), monthRect.width()), Qt::AlignCenter,
                       group.monthLabel.toUpper());
            p.restore();

            int rowY = y;
            const int baseRowH = groupHeight / rowCount;
            for (int r = 0; r < rowCount; ++r) {
                const int rowH = (r == rowCount - 1)
                                     ? (y + groupHeight - rowY)
                                     : baseRowH;
                const ProximityRow &row = group.rows.at(r);

                const QRect dayRect(1 + col0W, rowY, col1W, rowH);
                p.fillRect(dayRect, dark);

                QString weekday = row.dateLabel;
                QString day = row.dateLabel;
                const int sep = row.dateLabel.lastIndexOf(QLatin1Char(' '));
                if (sep > 0) {
                    weekday = row.dateLabel.left(sep).toUpper();
                    day = row.dateLabel.mid(sep + 1);
                } else {
                    weekday.clear();
                }
                const int weekdayH = fmWeekday.height();
                const int dayH = fmDay.height();
                const int blockH = weekdayH + 2 + dayH;
                const int blockTop = dayRect.y() + (dayRect.height() - blockH) / 2;
                p.setFont(weekdayFont);
                p.setPen(QColor(221, 221, 221));
                p.drawText(QRect(dayRect.x(), blockTop, dayRect.width(), weekdayH),
                           Qt::AlignHCenter | Qt::AlignVCenter, weekday);
                p.setFont(dayFont);
                p.setPen(Qt::white);
                p.drawText(QRect(dayRect.x(), blockTop + weekdayH + 2, dayRect.width(), dayH),
                           Qt::AlignHCenter | Qt::AlignVCenter, day);

                const QRect timeRect(col2X, rowY, col2W, rowH);
                p.fillRect(timeRect, green);
                p.setFont(timeFont);
                p.setPen(row.allPreviouslyDownloaded ? dark : QColor(Qt::white));
                p.drawText(timeRect.adjusted(10, 0, -4, -14),
                           Qt::AlignLeft | Qt::AlignBottom, row.proximityText);

                // Subtle row divider.
                p.setPen(green.darker(110));
                p.drawLine(col2X, rowY + rowH - 1, col2X + col2W - 1, rowY + rowH - 1);
                p.setPen(dark.darker(140));
                p.drawLine(1, rowY + rowH - 1, col0W + col1W, rowY + rowH - 1);

                rows_.push_back({QRect(1, rowY, width() - 2, rowH), row.keys});
                rowY += rowH;
            }
            y += groupHeight;
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        for (const RowHit &hit : rows_) {
            if (hit.rect.contains(event->pos())) {
                emit filesSelected(hit.keys);
                return;
            }
        }
    }

    void wheelEvent(QWheelEvent *event) override
    {
        const int innerH = height() - 2;
        int total = 0;
        for (const ProximityGroup &group : groups_)
            total += qMax(86 * qMax(1, group.rows.size()), 86);
        const int maxScroll = qMax(0, total - innerH);
        if (maxScroll > 0) {
            scroll_ = qBound(0, scroll_ - event->angleDelta().y() / 4, maxScroll);
            update();
        } else {
            QWidget::wheelEvent(event);
        }
    }

private:
    struct RowHit {
        QRect rect;
        QStringList keys;
    };
    QVector<ProximityGroup> groups_;
    QVector<RowHit> rows_;
    int scroll_ = 0;
};

#include "timelinepanel.moc"

TimelinePanel::TimelinePanel(Preferences &prefs, QWidget *parent)
    : QWidget(parent)
    , prefs_(prefs)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    view_ = new TimelineView(this);
    layout->addWidget(view_, 1);

    hbar_ = new QScrollBar(Qt::Horizontal, this);
    hbar_->setFixedHeight(15);
    hbar_->setRange(0, 0);
    layout->addWidget(hbar_);

    auto *controls = new QWidget(this);
    auto *cl = new QHBoxLayout(controls);
    cl->setContentsMargins(0, 6, 2, 0);
    cl->setSpacing(0);

    slider_ = new TimelineSlider(controls);
    slider_->setRange(0, proximitySteps().size() - 1);
    slider_->setPageStep(1);
    slider_->setSingleStep(1);
    slider_->setToolTip(tr("The time elapsed between consecutive photos and videos that is "
                           "used to build the Timeline"));
    const int minutes = qMax(5, prefs_.value(QStringLiteral("proximity_seconds")).toInt() / 60);
    int closest = 0;
    for (int i = 0; i < proximitySteps().size(); ++i) {
        if (qAbs(proximitySteps()[i] - minutes)
            < qAbs(proximitySteps()[closest] - minutes))
            closest = i;
    }
    slider_->setValue(closest);
    updateSliderStyle();
    cl->addWidget(slider_, 1);

    thresholdLabel_ = new QLabel(controls);
    QFont small = font();
    small.setPointSize(qMax(5, small.pointSize() - 2));
    thresholdLabel_->setFont(small);
    thresholdLabel_->setAlignment(Qt::AlignCenter);
    const QFontMetricsF fm{QFont()};
    int maxWidth = 0;
    for (int m : proximitySteps())
        maxWidth = qMax(maxWidth, static_cast<int>(fm.boundingRect(stepDisplayString(m)).width()));
    thresholdLabel_->setFixedWidth(maxWidth + 12);
    cl->addWidget(thresholdLabel_);

    syncButton_ = new QToolButton(controls);
    syncButton_->setAutoRaise(true);
    syncButton_->setCheckable(true);
    syncButton_->setIconSize(QSize(16, 16));
    syncButton_->setChecked(prefs_.value(QStringLiteral("auto_scroll")).toBool());
    syncButton_->setToolTip(tr("Synchronize Timeline and thumbnail scrolling"));
    syncButton_->setIcon(rpd::icon(QStringLiteral(":/assets/icons/sync.svg"), QSize(16, 16), this));
    syncButton_->setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; }"));
    cl->addWidget(syncButton_);
    layout->addWidget(controls);

    connect(slider_, &QSlider::valueChanged, this, [this](int) {
        const int mins = proximitySteps().at(slider_->value());
        thresholdLabel_->setText(stepDisplayString(mins));
        prefs_.setValue(QStringLiteral("proximity_seconds"), mins * 60);
        prefs_.sync();
        rebuild();
    });
    connect(syncButton_, &QToolButton::toggled, this, [this](bool on) {
        prefs_.setValue(QStringLiteral("auto_scroll"), on);
        prefs_.sync();
    });
    connect(view_, &TimelineView::filesSelected, this, &TimelinePanel::filesSelected);

    thresholdLabel_->setText(stepDisplayString(proximitySteps().at(closest)));
    rebuild();
}

void TimelinePanel::updateSliderStyle()
{
    if (slider_)
        slider_->setStyleSheet(QString());
}

void TimelinePanel::applyTheme()
{
    updateSliderStyle();
    if (syncButton_) {
        syncButton_->setIcon(rpd::icon(QStringLiteral(":/assets/icons/sync.svg"),
                                       QSize(16, 16), this, false));
    }
}

void TimelinePanel::setItems(const QVector<ProximityItem> &items)
{
    items_ = items;
    rebuild();
}

void TimelinePanel::rebuild()
{
    const int mins = proximitySteps().at(slider_->value());
    QVector<ProximityGroup> groups = ProximityBuilder::build(items_, mins);
    // Display chronological, oldest first, matching the original Timeline.
    std::reverse(groups.begin(), groups.end());
    for (ProximityGroup &group : groups)
        std::reverse(group.rows.begin(), group.rows.end());
    view_->setGroups(groups);
}
