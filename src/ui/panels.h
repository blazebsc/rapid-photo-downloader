#pragma once

#include <QHash>
#include <QVector>
#include <optional>
#include <QWidget>
#include <Qt>

#include "core/devicesource.h"
#include "core/namegenerator.h"
#include "core/namepresets.h"

class Preferences;
class QVBoxLayout;
class QHBoxLayout;
class QTreeWidget;
class QTreeWidgetItem;
class QCheckBox;
class QLineEdit;
class QPushButton;
class QComboBox;
class QLabel;
class QSpinBox;
class QTimeEdit;
class QGroupBox;
class QListWidget;
class QTreeWidget;
class PanelView;
class ToggleView;
class ChevronCombo;
class DeviceDisplayWidget;
class DestinationFolderWidget;
class StorageDisplayWidget;
class BackupStatusWidget;
class FileSystemTree;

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
    void setThisComputerBusy(bool busy);
    void setDevicesAutoDetection(bool on);
    void setDeviceBusy(const QString &uri, bool busy);
    void setDeviceStorage(const QString &uri, qint64 capacity, qint64 free,
                          int photos = 0, qint64 photoBytes = 0,
                          int videos = 0, qint64 videoBytes = 0);
    void setShowSystemFolders(bool on);
    void setMarkedStats(int photos, qint64 photoBytes, int videos, qint64 videoBytes);
    void applyTheme();
    QString thisComputerPath() const;
    bool thisComputerChecked() const;

signals:
    void deviceToggled(const QString &uri, bool checked);
    void deviceSelected(const QString &uri);
    void thisComputerToggled(bool checked, const QString &path);
    void devicesAutoDetectionToggled(bool on);
    void showSystemFoldersToggled(bool on);
    void deviceIgnoreRequested(const QString &uri, bool permanently);
    void deviceRescanRequested(const QString &uri);

private:
    void updateThisComputerDisplay();
    void updateDeviceListHeight();
    void onThisComputerSwitch(bool on);
    void onThisComputerCardToggled(bool checked);
    void onFileTreeFolderChosen(const QString &path);

    ToggleView *devicesToggle_ = nullptr;
    QWidget *deviceList_ = nullptr;
    QVBoxLayout *deviceListLayout_ = nullptr;
    QHash<QString, DeviceDisplayWidget *> deviceCards_;
    QHash<QString, bool> deviceChecked_;
    ToggleView *thisComputerToggle_ = nullptr;
    DeviceDisplayWidget *thisComputerCard_ = nullptr;
    FileSystemTree *fileTree_ = nullptr;
    QString thisComputerPath_;
    bool thisComputerChecked_ = false;
    bool updating_ = false;
    int markedPhotos_ = 0;
    qint64 markedPhotoBytes_ = 0;
    int markedVideos_ = 0;
    qint64 markedVideoBytes_ = 0;
};

class DestinationPanel : public QWidget
{
    Q_OBJECT
public:
    explicit DestinationPanel(Preferences &prefs, QWidget *parent = nullptr);
    void refreshFromPrefs();
    void setSubfolderPreview(const QStringList &photoSubfolders,
                             const QStringList &videoSubfolders);
    void setSample(FileKind kind, const NameGenerator::Input &input);
    void setMarkedStats(int photos, qint64 photoBytes, int videos, qint64 videoBytes);
    void setShowSystemFolders(bool on);

signals:
    void preferencesChanged();
    void showSystemFoldersToggled(bool on);

private slots:
    void browsePhoto();
    void browseVideo();
    void editPhotoSubfolder();
    void editVideoSubfolder();
    void resetPhoto();
    void resetVideo();

private:
    void commitFolders();
    void updateStorage();
    void setFolder(Preferences &prefs, bool video, const QString &dir);

    Preferences &prefs_;
    PanelView *storagePanel_ = nullptr;
    StorageDisplayWidget *storageDisplay_ = nullptr;
    DestinationFolderWidget *photoWidget_ = nullptr;
    DestinationFolderWidget *videoWidget_ = nullptr;
    QStringList photoPreview_;
    QStringList videoPreview_;
    std::optional<NameGenerator::Input> photoSample_;
    std::optional<NameGenerator::Input> videoSample_;
    int markedPhotos_ = 0;
    qint64 markedPhotoBytes_ = 0;
    int markedVideos_ = 0;
    qint64 markedVideoBytes_ = 0;
};

class RenamePanel : public QWidget
{
    Q_OBJECT
public:
    explicit RenamePanel(Preferences &prefs, QWidget *parent = nullptr);
    void refreshFromPrefs();
    void setSample(FileKind kind, const NameGenerator::Input &input);

signals:
    void preferencesChanged();

private:
    struct Section {
        FileKind kind;
        QComboBox *renamePreset = nullptr;
        QComboBox *extensionCase = nullptr;
        QLabel *example = nullptr;
        std::optional<NameGenerator::Input> sample;
    };

    Preferences &prefs_;
    Section photo_;
    Section video_;
    QTimeEdit *dayStart_ = nullptr;
    QSpinBox *downloadsToday_ = nullptr;
    QSpinBox *storedNumber_ = nullptr;
    QCheckBox *syncRawJpg_ = nullptr;
    QCheckBox *stripCharacters_ = nullptr;
    bool updating_ = false;

    void buildSection(Section &section, const QString &title);
    void rebuildPresetCombo(Section &section);
    void onRenamePresetChanged(Section &section, int index);
    void updateExample(Section &section);
    void commitOptions();
};

class BackupPanel : public QWidget
{
    Q_OBJECT
public:
    explicit BackupPanel(Preferences &prefs, QWidget *parent = nullptr);
    void refreshFromPrefs();
    void setMarkedStats(int photos, qint64 photoBytes, int videos, qint64 videoBytes);

signals:
    void preferencesChanged();

private:
    Preferences &prefs_;
    BackupStatusWidget *statusRow_ = nullptr;
    QCheckBox *backupFiles_ = nullptr;
    QCheckBox *autoDetect_ = nullptr;
    QLabel *folderExplanation_ = nullptr;
    QLabel *photoFolderNameLabel_ = nullptr;
    QLabel *videoFolderNameLabel_ = nullptr;
    QLabel *manualExplanation_ = nullptr;
    QLabel *photoLocationLabel_ = nullptr;
    QLabel *videoLocationLabel_ = nullptr;
    QLineEdit *photoIdentifier_ = nullptr;
    QLineEdit *videoIdentifier_ = nullptr;
    QComboBox *photoLocation_ = nullptr;
    QComboBox *videoLocation_ = nullptr;
    QGroupBox *exampleBox_ = nullptr;
    QLabel *exampleLabel_ = nullptr;
    bool updating_ = false;
    int markedPhotos_ = 0;
    qint64 markedPhotoBytes_ = 0;
    int markedVideos_ = 0;
    qint64 markedVideoBytes_ = 0;
    void commit();
    void updateEnabledState();
    void updateExample();
    void updateStatusRow();
};

class JobCodePanel : public QWidget
{
    Q_OBJECT
public:
    explicit JobCodePanel(Preferences &prefs, QWidget *parent = nullptr);
    void refreshFromPrefs();
    QString currentJobCode() const;
    void setFileSelectionAvailable(bool selected);

signals:
    void jobCodeChanged(const QString &jobCode);
    void jobCodeApplied(const QString &jobCode);

private:
    Preferences &prefs_;
    QListWidget *list_ = nullptr;
    ChevronCombo *sortCombo_ = nullptr;
    ChevronCombo *orderCombo_ = nullptr;
    QPushButton *applyButton_ = nullptr;
    bool updating_ = false;
    bool fileSelected_ = false;

    void rebuildList(const QString &select = QString());
    void newJobCode();
    void applyJobCode();
    void removeJobCode();
    void removeAllJobCodes();
};
