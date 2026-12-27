#include "ui/timelinepanel.h"

#include <QColor>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QSlider>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "core/preferences.h"

namespace {
const QVector<int> &proximitySteps()
{
    static const QVector<int> steps = {5, 10, 15, 30, 45, 60, 90, 120, 180, 240, 480, 960, 1440};
    return steps;
}
} // namespace

TimelinePanel::TimelinePanel(Preferences &prefs, QWidget *parent)
    : QWidget(parent)
    , prefs_(prefs)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 8);

    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("<b>Timeline</b>")));
    row->addStretch();
    thresholdLabel_ = new QLabel;
    row->addWidget(thresholdLabel_);
    layout->addLayout(row);

    slider_ = new QSlider(Qt::Horizontal);
    slider_->setRange(0, proximitySteps().size() - 1);
    const int minutes = qMax(5, prefs_.value(QStringLiteral("proximity_seconds")).toInt() / 60);
    int closest = 0;
    for (int i = 0; i < proximitySteps().size(); ++i) {
        if (qAbs(proximitySteps()[i] - minutes) < qAbs(proximitySteps()[closest] - minutes))
            closest = i;
    }
    slider_->setValue(closest);
    slider_->setToolTip(tr("Time elapsed between consecutive shots used to group the timeline"));
    layout->addWidget(slider_);

    tree_ = new QTreeWidget;
    tree_->setHeaderLabels({tr("Date"), tr("Time span"), tr("Files")});
    tree_->setRootIsDecorated(true);
    tree_->setAlternatingRowColors(true);
    tree_->header()->setStretchLastSection(true);
    tree_->setColumnWidth(0, 86);
    tree_->setColumnWidth(1, 108);
    layout->addWidget(tree_, 1);

    connect(slider_, &QSlider::valueChanged, this, [this](int) {
        updateThresholdLabel();
        prefs_.setValue(QStringLiteral("proximity_seconds"),
                        proximitySteps().at(slider_->value()) * 60);
        prefs_.sync();
        rebuild();
    });
    connect(tree_, &QTreeWidget::itemClicked, this, &TimelinePanel::onItemClicked);

    updateThresholdLabel();
    rebuild();
}

void TimelinePanel::updateThresholdLabel()
{
    const int minutes = proximitySteps().at(slider_->value());
    if (minutes >= 60 && minutes % 60 == 0)
        thresholdLabel_->setText(tr("%1 hour(s)").arg(minutes / 60));
    else if (minutes > 60)
        thresholdLabel_->setText(tr("%1h %2m").arg(minutes / 60).arg(minutes % 60));
    else
        thresholdLabel_->setText(tr("%1 minutes").arg(minutes));
}

void TimelinePanel::setItems(const QVector<ProximityItem> &items)
{
    items_ = items;
    rebuild();
}

void TimelinePanel::rebuild()
{
    tree_->clear();
    rowKeys_.clear();

    const int minutes = proximitySteps().at(slider_->value());
    const QVector<ProximityGroup> groups = ProximityBuilder::build(items_, minutes);
    for (const ProximityGroup &group : groups) {
        auto *groupItem = new QTreeWidgetItem(tree_);
        groupItem->setText(0, group.monthLabel);
        groupItem->setFirstColumnSpanned(true);
        QFont bold = groupItem->font(0);
        bold.setBold(true);
        groupItem->setFont(0, bold);
        groupItem->setData(0, Qt::UserRole, -1);

        for (const ProximityRow &row : group.rows) {
            const int rowIndex = rowKeys_.size();
            rowKeys_.append(row.keys);
            auto *rowItem = new QTreeWidgetItem(groupItem);
            rowItem->setText(0, row.dateLabel);
            rowItem->setText(1, row.proximityText);
            QStringList counts;
            if (row.photoCount > 0)
                counts.append(tr("%n photo(s)", nullptr, row.photoCount));
            if (row.videoCount > 0)
                counts.append(tr("%n video(s)", nullptr, row.videoCount));
            if (row.allPreviouslyDownloaded && !row.keys.isEmpty())
                counts.append(tr("previously downloaded"));
            rowItem->setText(2, counts.join(QStringLiteral(", ")));
            rowItem->setData(0, Qt::UserRole, rowIndex);
            if (row.allPreviouslyDownloaded)
                rowItem->setForeground(2, QColor(130, 130, 130));
        }
        groupItem->setExpanded(true);
    }
}

void TimelinePanel::onItemClicked(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!item)
        return;
    const int rowIndex = item->data(0, Qt::UserRole).toInt();
    if (rowIndex >= 0 && rowIndex < rowKeys_.size()) {
        emit filesSelected(rowKeys_.at(rowIndex));
        return;
    }
    // Clicking a month/year group selects all files in its rows.
    QStringList allKeys;
    for (int i = 0; i < item->childCount(); ++i) {
        const int idx = item->child(i)->data(0, Qt::UserRole).toInt();
        if (idx >= 0 && idx < rowKeys_.size())
            allKeys += rowKeys_.at(idx);
    }
    if (!allKeys.isEmpty())
        emit filesSelected(allKeys);
}
