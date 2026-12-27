#pragma once

#include <QGroupBox>
#include <QHash>
#include <QVector>
#include <QWidget>
#include <Qt>

#include "core/devicesource.h"
#include "core/namepresets.h"

class Preferences;
class QVBoxLayout;
class QTreeWidget;
class QTreeWidgetItem;
class QCheckBox;
class QLineEdit;
class QPushButton;
class QComboBox;
class QLabel;
class QSpinBox;
class QTimeEdit;
class QStackedWidget;

class SourcePanel : public QWidget
{
    Q_OBJECT
public:
    explicit SourcePanel(QWidget *parent = nullptr);

    void setDevices(const QVector<DeviceInfo> &devices);
    void setDeviceStatus(const QString &uri, const QString &status);
    void setDeviceChecked(const QString &uri, bool checked);
    void setThisComputerPath(const QString &path);
    void setThisComputerChecked(bool checked);
    QString thisComputerPath() const;
    bool thisComputerChecked() const;

signals:
    void deviceToggled(const QString &uri, bool checked);
    void deviceSelected(const QString &uri);
    void thisComputerToggled(bool checked, const QString &path);

private slots:
    void onItemChanged(QTreeWidgetItem *item, int column);
    void onBrowseThisComputer();
    void onThisComputerPathEdited();
    void onThisComputerCheckChanged(Qt::CheckState state);

private:
    QTreeWidget *tree_;
    QHash<QString, QTreeWidgetItem *> items_;
    QCheckBox *thisComputerCheck_;
    QLineEdit *thisComputerPath_;
    QPushButton *thisComputerBrowse_;
    bool updating_ = false;
};

class DestinationPanel : public QGroupBox
{
    Q_OBJECT
public:
    explicit DestinationPanel(Preferences &prefs, QWidget *parent = nullptr);
    void refreshFromPrefs();
    void setSubfolderPreview(const QStringList &photoSubfolders,
                             const QStringList &videoSubfolders);

signals:
    void preferencesChanged();

private slots:
    void browsePhoto();
    void browseVideo();
    void commit();

private:
    Preferences &prefs_;
    QLineEdit *photoPath_;
    QLineEdit *videoPath_;
    QLabel *photoSpace_;
    QLabel *videoSpace_;
    QLabel *photoPreview_;
    QLabel *videoPreview_;
    QPushButton *photoBrowse_;
    QPushButton *videoBrowse_;
    void updateSpace();
};

class RenamePanel : public QWidget
{
    Q_OBJECT
public:
    explicit RenamePanel(Preferences &prefs, QWidget *parent = nullptr);
    void refreshFromPrefs();

signals:
    void preferencesChanged();

private:
    struct Section {
        FileKind kind;
        QComboBox *subfolderPreset = nullptr;
        QComboBox *renamePreset = nullptr;
        QPushButton *editSubfolder = nullptr;
        QPushButton *editFilename = nullptr;
        QComboBox *extensionCase = nullptr;
        QLabel *example = nullptr;
    };

    Preferences &prefs_;
    Section photo_;
    Section video_;
    QTimeEdit *dayStart_;
    QSpinBox *downloadsToday_;
    QSpinBox *storedNumber_;
    QCheckBox *syncRawJpg_;
    QCheckBox *stripCharacters_;
    bool updating_ = false;

    void buildSection(QWidget *parent, QVBoxLayout *layout, Section &section,
                      const QString &title);
    void rebuildPresetCombos(Section &section);
    void onSubfolderPresetChanged(Section &section, int index);
    void onRenamePresetChanged(Section &section, int index);
    void editPrefList(Section &section, bool subfolder);
    void updateExample(Section &section);
    void commitOptions();
};

class BackupPanel : public QGroupBox
{
    Q_OBJECT
public:
    explicit BackupPanel(Preferences &prefs, QWidget *parent = nullptr);
    void refreshFromPrefs();

signals:
    void preferencesChanged();

private slots:
    void browsePhoto();
    void browseVideo();
    void commit();

private:
    Preferences &prefs_;
    QCheckBox *backupFiles_;
    QCheckBox *autoDetect_;
    QLineEdit *photoLocation_;
    QLineEdit *videoLocation_;
    QPushButton *photoBrowse_;
    QPushButton *videoBrowse_;
    QLineEdit *photoIdentifier_;
    QLineEdit *videoIdentifier_;
    QCheckBox *overwriteDuplicates_;
    bool updating_ = false;
};

class JobCodePanel : public QGroupBox
{
    Q_OBJECT
public:
    explicit JobCodePanel(Preferences &prefs, QWidget *parent = nullptr);
    void refreshFromPrefs();
    QString currentJobCode() const;

signals:
    void jobCodeChanged(const QString &jobCode);

private slots:
    void commit();

private:
    Preferences &prefs_;
    QComboBox *combo_;
    bool updating_ = false;
};
