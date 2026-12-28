#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QVector>

#include <atomic>
#include <memory>

#include "core/controller.h"
#include "core/folderspreview.h"

class Preferences;
class SourcePanel;
class TimelinePanel;
class DestinationPanel;
class RenamePanel;
class BackupPanel;
class JobCodePanel;
class ChevronCombo;
class RotatedButton;
class QListWidget;
class QListWidgetItem;
class QProgressBar;
class QLabel;
class QPushButton;
class QCheckBox;
class QTimer;
class QThread;
class QAction;
class QCloseEvent;
class QStackedWidget;
class QToolButton;
class QSplitter;
class QDialog;
class DidYouKnowDialog;
class ErrorReportDialog;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(const AppCore::Options &options, QWidget *parent = nullptr);
    ~MainWindow() override;

    // Selects a detected device or a folder on this computer (for command-line paths).
    void selectPath(const QString &path);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void refreshDevices();
    void onDeviceToggled(const QString &uri, bool checked);
    void onThisComputerToggled(bool checked, const QString &path);
    void onPreferencesChanged();
    void showPreferences();
    void selectAll();
    void selectNone();
    void updateSelectionSummary();
    void startDownload();
    void onDownloadButtonClicked();
    void cancelDownload();
    void showAbout();
    void showDidYouKnow();
    void showErrorLog();
    void onTimelineFilesSelected(const QStringList &keys);
    void clearCompletedDownloads();
    void rescanCheckedDevices();
    void ejectSelectedDevice();
    void onDeviceSelected(const QString &uri);
    void reportProblem();
    void openHelp();
    void openDonate();
    void openTranslate();
    void checkForUpdates();

private:
    struct SourceEntry {
        DeviceInfo info;
        bool checked = false;
        bool scanning = false;
        ScanResult scan;
        std::shared_ptr<std::atomic_bool> cancel;
    };
    struct GridEntry {
        QString sourceUri;
        ScannedFile file;
        QListWidgetItem *item = nullptr;
        bool downloaded = false;
        QString downloadedPath;
    };
    struct ThumbJob {
        QString sourceUri;
        QString sourcePath;
        QString localPath;
        FileKind kind;
        qint64 size;
        QDateTime mtime;
        bool remote = false;
        DeviceFile remoteFile;
    };
    struct DownloadTask {
        QString uri;
        QVector<DeviceFile> files;
        QHash<QString, QString> fileJobCodes;
    };

    void setupUi();
    void setupMenus();
    void trackThread(QThread *thread);
    SourceEntry *findSource(const QString &uri);
    void rebuildSourceIndex();
    void removeSource(const QString &uri);
    void startScanForSource(const QString &uri);
    void onScanFinished(const QString &uri, const ScanResult &result);
    void addGridEntriesForSource(const QString &uri, const ScanResult &scan);
    void removeGridEntriesForSource(const QString &uri);
    void startThumbnailJobs(const QVector<ThumbJob> &jobs);
    void applyThumbnail(const QString &uri, const QString &sourcePath, const QImage &image);
    void onDownloadProgress(const QString &uri, const QString &fileName, qint64 done, qint64 total);
    void onDownloadFinished(const QVector<FileOutcome> &outcomes, const QString &error,
                            bool cancelled);
    QVector<DownloadTask> selectedTasks() const;
    void refreshPanelsFromPrefs();
    void appendLog(const QString &message);
    void updateErrorIndicator();
    void setUiBusy(bool busy);
    void applyThemeFromPrefs();
    void applyThemeStyles();
    void updateTimeline();
    void updateFoldersPreview();
    void applyGridFilter();
    void applyGridSort();
    void selectAllType(FileKind kind, bool select);
    void updateSourceButtonLabel();
    void handleShowSystemFolders(bool on);
    void onGridContextMenu(const QPoint &pos);
    void applyJobCodeToSelection(const QString &jobCode);
    bool askJobCode(bool onDownload, QString *code);
    bool confirmWarnDownloadingAll();
    bool confirmBackupWarnings(const QVector<DownloadTask> &tasks);
    bool validateDownloadFolders(const QVector<DownloadTask> &tasks);
    void togglePauseDownload();
    void handleCompletedDownloadsOnNewDevice();
    void checkMissingLibraries();
    void checkShowSystemFolders();
    void handleDeviceIgnore(const QString &uri, bool permanently);
    void handleDeviceRescan(const QString &uri);
    void autoMountRemovableVolumes();
    void autoMountWslDrives();
    void showWslDrivesDialog();
    void unmountWslDrivesAtExit();
    void scheduleSurveyPrompt();
    void promptForSurvey();
    void launchVersionCheck(bool silent);
    void handleAutoUnmount(const QSet<QString> &failedUris);
    void showRightPage(int index);
    void setStatusMessage(const QString &message, int timeout = 0);
    void updateStatusAndProgress();
    void updateProgressIndicator();
    void onThumbnailProgress(const QString &uri);
    void onThumbnailsFinished(const QString &uri);
    QString sourceDisplayName(const QString &uri);
    bool anyScanning() const;
    QString currentSortKey() const;

    AppCore core_;
    AppCore::Options options_;
    bool shuttingDown_ = false;
    std::shared_ptr<std::atomic_bool> shutdownFlag_;

    QTimer *deviceTimer_ = nullptr;
    SourcePanel *sourcePanel_ = nullptr;
    TimelinePanel *timelinePanel_ = nullptr;
    DestinationPanel *destinationPanel_ = nullptr;
    RenamePanel *renamePanel_ = nullptr;
    BackupPanel *backupPanel_ = nullptr;
    JobCodePanel *jobCodePanel_ = nullptr;

    QSplitter *centerSplitter_ = nullptr;
    QSplitter *leftSplitter_ = nullptr;
    QStackedWidget *rightStack_ = nullptr;
    QToolButton *menuButton_ = nullptr;
    QPushButton *sourceButton_ = nullptr;
    RotatedButton *timelineButton_ = nullptr;
    RotatedButton *destinationButton_ = nullptr;
    RotatedButton *renameButton_ = nullptr;
    RotatedButton *jobCodeButton_ = nullptr;
    RotatedButton *backupButton_ = nullptr;

    QListWidget *grid_ = nullptr;
    ChevronCombo *showCombo_ = nullptr;
    ChevronCombo *sortCombo_ = nullptr;
    ChevronCombo *sortOrderCombo_ = nullptr;
    QCheckBox *photosCheck_ = nullptr;
    QCheckBox *videosCheck_ = nullptr;
    QLabel *selectionLabel_ = nullptr;
    QLabel *progressLabel_ = nullptr;
    QProgressBar *progressBar_ = nullptr;
    QPushButton *downloadButton_ = nullptr;
    QPushButton *cancelButton_ = nullptr;
    QPushButton *errorButton_ = nullptr;
    QAction *ejectAction_ = nullptr;
    QAction *rescanSelectedAction_ = nullptr;
    QAction *wslDrivesAction_ = nullptr;
    QString selectedDeviceUri_;
    QElapsedTimer downloadTimer_;

    QVector<SourceEntry> sources_;
    QHash<QString, int> sourceIndex_;
    QVector<GridEntry> gridEntries_;
    QHash<QString, int> gridIndexByKey_;
    QString thisComputerUri_;
    bool updatingGrid_ = false;

    QVector<QThread *> threads_;
    bool downloading_ = false;
    std::shared_ptr<std::atomic_bool> downloadCancel_;
    qint64 downloadTotalBytes_ = 0;
    QHash<QString, qint64> progressByFile_;
    QStringList errorLog_;
    bool autoDownloadStartupDone_ = false;
    FoldersPreview foldersPreview_;
    QHash<QString, QAction *> themeActions_;
    QString markedSummaryText_;
    QHash<QString, int> thumbTotalBySource_;
    QHash<QString, int> thumbDoneBySource_;
    QSet<QString> downloadSourceUris_;
    std::shared_ptr<std::atomic_bool> downloadPauseFlag_;
    bool downloadPaused_ = false;
    bool initialDeviceRefreshDone_ = false;
    QSet<QString> temporarilyIgnoredUris_;
    QSet<QString> autoMountAttempted_;
    QSet<QString> wslMountAttempted_;
    bool promptSurveyAfterDownload_ = false;
    QPointer<DidYouKnowDialog> tipDialog_;
    QPointer<ErrorReportDialog> errorReportDialog_;
};
