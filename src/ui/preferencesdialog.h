#pragma once

#include <QDialog>
#include <QPair>
#include <QVector>

class Preferences;
class QCheckBox;
class QSpinBox;
class QLineEdit;
class QComboBox;

// Port of raphodo/prefs/preferencedialog.py plus Display/Theme/Version tabs.
class PreferencesDialog : public QDialog
{
    Q_OBJECT
public:
    struct ComboField {
        QString key;
        QComboBox *combo = nullptr;
    };
    explicit PreferencesDialog(Preferences &prefs, QWidget *parent = nullptr);

signals:
    void preferencesChanged();
    void scanPreferencesChanged();

private slots:
    void acceptChanges();
    void resetDefaults();

private:
    void reload();

    Preferences &prefs_;
    QVector<QPair<QString, QCheckBox *>> boolFields_;
    QVector<QPair<QString, QSpinBox *>> intFields_;
    QVector<QPair<QString, QLineEdit *>> listFields_;
    QVector<QPair<QString, QLineEdit *>> stringFields_;
    QVector<ComboField> comboFields_;
};
