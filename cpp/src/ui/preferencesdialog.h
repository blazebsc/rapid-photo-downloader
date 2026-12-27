#pragma once

#include <QDialog>
#include <QPair>
#include <QVector>

class Preferences;
class QCheckBox;
class QSpinBox;
class QLineEdit;
class QComboBox;

// Port of raphodo/prefs/preferencedialog.py (main settings tabs).
class PreferencesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PreferencesDialog(Preferences &prefs, QWidget *parent = nullptr);

signals:
    void preferencesChanged();

private slots:
    void acceptChanges();
    void resetDefaults();

private:
    void reload();

    Preferences &prefs_;
    QVector<QPair<QString, QCheckBox *>> boolFields_;
    QVector<QPair<QString, QSpinBox *>> intFields_;
    QVector<QPair<QString, QLineEdit *>> listFields_;
    QComboBox *conflictResolution_ = nullptr;
    QComboBox *timeZoneResolution_ = nullptr;
    QComboBox *language_ = nullptr;
    QComboBox *theme_ = nullptr;
};
