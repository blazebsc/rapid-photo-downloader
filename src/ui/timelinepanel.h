#pragma once

#include <QVector>
#include <QWidget>

#include "core/proximity.h"

class Preferences;
class QSlider;
class QLabel;
class QScrollBar;
class QToolButton;
class TimelineView;

// Timeline panel painted to match raphodo/proximity.py.
class TimelinePanel : public QWidget
{
    Q_OBJECT
public:
    explicit TimelinePanel(Preferences &prefs, QWidget *parent = nullptr);

    void setItems(const QVector<ProximityItem> &items);
    void applyTheme();

signals:
    void filesSelected(const QStringList &keys);

private:
    void rebuild();
    void updateSliderStyle();

    Preferences &prefs_;
    QVector<ProximityItem> items_;
    TimelineView *view_ = nullptr;
    QScrollBar *hbar_ = nullptr;
    QSlider *slider_ = nullptr;
    QLabel *thresholdLabel_ = nullptr;
    QToolButton *syncButton_ = nullptr;
};
