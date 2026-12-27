#pragma once

#include <QVector>
#include <QWidget>

#include "core/proximity.h"

class Preferences;
class QSlider;
class QLabel;
class QTreeWidget;
class QTreeWidgetItem;

// Port-inspired timeline panel grouping scanned files by time proximity.
class TimelinePanel : public QWidget
{
    Q_OBJECT
public:
    explicit TimelinePanel(Preferences &prefs, QWidget *parent = nullptr);

    void setItems(const QVector<ProximityItem> &items);

signals:
    void filesSelected(const QStringList &keys);

private slots:
    void rebuild();
    void onItemClicked(QTreeWidgetItem *item, int column);

private:
    void updateThresholdLabel();

    Preferences &prefs_;
    QVector<ProximityItem> items_;
    QSlider *slider_;
    QLabel *thresholdLabel_;
    QTreeWidget *tree_;
    QVector<QStringList> rowKeys_;
};
