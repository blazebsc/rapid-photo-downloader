#include "ui/mainwindow.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "core/deviceactions.h"
#include "core/devicefactory.h"
#include "core/exiftoolprocess.h"
#include "core/preferences.h"
#include "ui/panels.h"
#include "ui/preferencesdialog.h"
#include "ui/theme.h"
#include "ui/timelinepanel.h"

namespace {
QString gridKey(const QString &uri, const QString &sourcePath)
{
    return uri + QLatin1Char('\n') + sourcePath;
}

QString formatSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    const double kb = bytes / 1024.0;
    if (kb < 1024.0)
        return QStringLiteral("%1 KB").arg(kb, 0, 'f', 0);
    const double mb = kb / 1024.0;
    if (mb < 1024.0)
        return QStringLiteral("%1 MB").arg(mb, 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(mb / 1024.0, 0, 'f', 2);
}

bool isDarkUi(const QWidget *widget)
{
    return widget->palette().color(QPalette::Window).lightness() < 128;
}

QColor successColor(const QWidget *widget)
{
    return isDarkUi(widget) ? QColor(63, 185, 80) : QColor(22, 163, 74);
}

QColor dangerColor(const QWidget *widget)
{
    return isDarkUi(widget) ? QColor(248, 113, 113) : QColor(220, 38, 38);
}

QColor mutedColor(const QWidget *widget)
{
    return widget->palette().color(QPalette::Disabled, QPalette::Text);
}
} // namespace

MainWindow::MainWindow(const AppCore::Options &options, QWidget *parent)
    : QMainWindow(parent)
    , core_(options)
    , options_(options)
    , shutdownFlag_(std::make_shared<std::atomic_bool>(false))
{
    setWindowTitle(tr("Rapid Photo Downloader"));
    resize(1440, 900);

    setupUi();
    setupMenus();
    applyThemeFromPrefs();

    QSettings settings(QStringLiteral("Rapid Photo Downloader"),
                       QStringLiteral("Rapid Photo Downloader"));
    const QByteArray geom = settings.value(QStringLiteral("CppGui/mainWindowGeometry")).toByteArray();
    if (!geom.isEmpty())
        restoreGeometry(geom);

    deviceTimer_ = new QTimer(this);
    deviceTimer_->setInterval(2500);
    connect(deviceTimer_, &QTimer::timeout, this, &MainWindow::refreshDevices);
    deviceTimer_->start();
    refreshDevices();

    // Restore "This Computer" state.
    const QString tcPath = core_.prefs().value(QStringLiteral("this_computer_path")).toString();
    sourcePanel_->setThisComputerPath(tcPath);
    if (core_.prefs().thisComputerSource() && QFileInfo(tcPath).isDir()) {
        sourcePanel_->setThisComputerChecked(true);
        onThisComputerToggled(true, tcPath);
    }

    progressLabel_->setText(tr("Ready"));
    updateSelectionSummary();
}

MainWindow::~MainWindow()
{
    shuttingDown_ = true;
    shutdownFlag_->store(true);
    for (QThread *t : threads_) {
        if (t && t->isRunning()) {
            t->quit();
            t->wait(3000);
        }
    }
}

void MainWindow::setupUi()
{
    auto *central = new QWidget;
    auto *outer = new QHBoxLayout(central);
    outer->setContentsMargins(8, 8, 8, 8);

    auto *splitter = new QSplitter(Qt::Horizontal);
    outer->addWidget(splitter);

    // Left: sources + timeline
    auto *leftSplitter = new QSplitter(Qt::Vertical);
    sourcePanel_ = new SourcePanel;
    sourcePanel_->setMinimumWidth(290);
    timelinePanel_ = new TimelinePanel(core_.prefs());
    leftSplitter->addWidget(sourcePanel_);
    leftSplitter->addWidget(timelinePanel_);
    leftSplitter->setStretchFactor(0, 1);
    leftSplitter->setStretchFactor(1, 1);
    leftSplitter->setSizes({420, 380});
    splitter->addWidget(leftSplitter);
    connect(sourcePanel_, &SourcePanel::deviceToggled, this, &MainWindow::onDeviceToggled);
    connect(sourcePanel_, &SourcePanel::thisComputerToggled, this,
            &MainWindow::onThisComputerToggled);
    connect(timelinePanel_, &TimelinePanel::filesSelected, this,
            &MainWindow::onTimelineFilesSelected);
    connect(sourcePanel_, &SourcePanel::deviceSelected, this, &MainWindow::onDeviceSelected);

    // Center: thumbnails and controls
    auto *center = new QWidget;
    auto *centerLayout = new QVBoxLayout(center);
    centerLayout->setContentsMargins(8, 4, 8, 4);
    centerLayout->setSpacing(8);

    auto *topRow = new QHBoxLayout;
    selectionLabel_ = new QLabel;
    selectionLabel_->setObjectName(QStringLiteral("selectionLabel"));
    showNewOnly_ = new QCheckBox(tr("Show new files only"));
    auto *selectAllButton = new QPushButton(tr("Select All"));
    auto *selectNoneButton = new QPushButton(tr("Select None"));
    topRow->addWidget(selectionLabel_, 1);
    topRow->addWidget(showNewOnly_);
    topRow->addWidget(selectAllButton);
    topRow->addWidget(selectNoneButton);
    centerLayout->addLayout(topRow);

    grid_ = new QListWidget;
    grid_->setViewMode(QListView::IconMode);
    grid_->setIconSize(QSize(160, 120));
    grid_->setGridSize(QSize(204, 194));
    grid_->setSpacing(8);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setMovement(QListView::Static);
    grid_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    grid_->setUniformItemSizes(true);
    grid_->setWordWrap(true);
    centerLayout->addWidget(grid_, 1);

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setSpacing(8);
    downloadButton_ = new QPushButton(tr("Download"));
    downloadButton_->setObjectName(QStringLiteral("primaryButton"));
    downloadButton_->setMinimumHeight(34);
    cancelButton_ = new QPushButton(tr("Cancel"));
    cancelButton_->setObjectName(QStringLiteral("dangerButton"));
    cancelButton_->setEnabled(false);
    cancelButton_->setMinimumHeight(34);
    progressBar_ = new QProgressBar;
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
    progressLabel_ = new QLabel;
    progressLabel_->setObjectName(QStringLiteral("progressLabel"));
    progressLabel_->setMinimumWidth(200);
    bottomRow->addWidget(downloadButton_);
    bottomRow->addWidget(cancelButton_);
    bottomRow->addWidget(progressBar_, 1);
    bottomRow->addWidget(progressLabel_);
    centerLayout->addLayout(bottomRow);
    splitter->addWidget(center);

    // Right: settings panels inside scroll area
    auto *rightScroll = new QScrollArea;
    rightScroll->setWidgetResizable(true);
    rightScroll->setMinimumWidth(400);
    rightScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *rightWidget = new QWidget;
    auto *rightLayout = new QVBoxLayout(rightWidget);
    rightLayout->setContentsMargins(6, 4, 6, 4);
    rightLayout->setSpacing(10);
    destinationPanel_ = new DestinationPanel(core_.prefs(), rightWidget);
    renamePanel_ = new RenamePanel(core_.prefs(), rightWidget);
    backupPanel_ = new BackupPanel(core_.prefs(), rightWidget);
    jobCodePanel_ = new JobCodePanel(core_.prefs(), rightWidget);
    rightLayout->addWidget(destinationPanel_);
    rightLayout->addWidget(jobCodePanel_);
    rightLayout->addWidget(renamePanel_);
    rightLayout->addWidget(backupPanel_);
    rightLayout->addStretch();
    rightScroll->setWidget(rightWidget);
    splitter->addWidget(rightScroll);

    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 0);
    splitter->setHandleWidth(5);
    splitter->setSizes({300, 690, 430});
    setCentralWidget(central);
    statusBar()->showMessage(tr("Ready"));
    errorButton_ = new QPushButton(tr("Errors: 0"));
    errorButton_->setObjectName(QStringLiteral("errorButton"));
    errorButton_->setFlat(true);
    errorButton_->setToolTip(tr("Open the error log"));
    connect(errorButton_, &QPushButton::clicked, this, &MainWindow::showErrorLog);
    statusBar()->addPermanentWidget(errorButton_);

    connect(showNewOnly_, &QCheckBox::toggled, this, [this](bool checked) {
        for (GridEntry &entry : gridEntries_) {
            entry.item->setHidden(checked && entry.file.previouslyDownloaded);
        }
        updateSelectionSummary();
        updateFoldersPreview();
    });
    connect(selectAllButton, &QPushButton::clicked, this, &MainWindow::selectAll);
    connect(selectNoneButton, &QPushButton::clicked, this, &MainWindow::selectNone);
    connect(downloadButton_, &QPushButton::clicked, this, &MainWindow::startDownload);
    connect(cancelButton_, &QPushButton::clicked, this, &MainWindow::cancelDownload);
    connect(grid_, &QListWidget::itemChanged, this, [this](QListWidgetItem *) {
        if (!updatingGrid_) {
            updateSelectionSummary();
            updateFoldersPreview();
        }
    });

    connect(destinationPanel_, &DestinationPanel::preferencesChanged, this,
            &MainWindow::onPreferencesChanged);
    connect(renamePanel_, &RenamePanel::preferencesChanged, this,
            &MainWindow::onPreferencesChanged);
    connect(backupPanel_, &BackupPanel::preferencesChanged, this,
            &MainWindow::onPreferencesChanged);
    connect(jobCodePanel_, &JobCodePanel::jobCodeChanged, this, [this](const QString &) {
        onPreferencesChanged();
    });
}

void MainWindow::setupMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(tr("&Refresh Devices"), QKeySequence(Qt::Key_F5), this,
                        &MainWindow::refreshDevices);
    fileMenu->addAction(tr("&Rescan Checked Devices"), QKeySequence(Qt::CTRL | Qt::Key_R), this,
                        &MainWindow::rescanCheckedDevices);
    fileMenu->addSeparator();
    fileMenu->addAction(tr("&Preferences..."), QKeySequence(Qt::CTRL | Qt::Key_P), this,
                        &MainWindow::showPreferences);
    fileMenu->addSeparator();
    fileMenu->addAction(tr("&Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q), this,
                        [this]() { close(); });

    QMenu *editMenu = menuBar()->addMenu(tr("&Edit"));
    editMenu->addAction(tr("Select &All"), QKeySequence::SelectAll, this, &MainWindow::selectAll);
    editMenu->addAction(tr("Select &None"), QKeySequence(Qt::CTRL | Qt::Key_D), this,
                        &MainWindow::selectNone);
    editMenu->addSeparator();
    editMenu->addAction(tr("Clear Completed Downloads"), this,
                        &MainWindow::clearCompletedDownloads);

    QMenu *downloadMenu = menuBar()->addMenu(tr("&Download"));
    downloadMenu->addAction(tr("&Start Download"), QKeySequence(Qt::CTRL | Qt::Key_Return),
                            this, &MainWindow::startDownload);
    downloadMenu->addAction(tr("&Cancel Download"), this, &MainWindow::cancelDownload);

    QMenu *deviceMenu = menuBar()->addMenu(tr("&Device"));
    ejectAction_ = deviceMenu->addAction(tr("&Eject / Unmount Selected Device"), this,
                                         &MainWindow::ejectSelectedDevice);
    ejectAction_->setEnabled(false);
    rescanSelectedAction_ = deviceMenu->addAction(tr("Rescan Selected &Device"), this, [this]() {
        if (!selectedDeviceUri_.isEmpty())
            onDeviceToggled(selectedDeviceUri_, true);
    });
    rescanSelectedAction_->setEnabled(false);

    QMenu *viewMenu = menuBar()->addMenu(tr("&View"));
    QMenu *themeMenu = viewMenu->addMenu(tr("&Theme"));
    auto *themeGroup = new QActionGroup(this);
    themeGroup->setExclusive(true);
    const QList<QPair<QString, QString>> themeOptions = {
        {QStringLiteral("system"), tr("System")},
        {QStringLiteral("light"), tr("Light")},
        {QStringLiteral("dark"), tr("Dark")},
    };
    for (const auto &option : themeOptions) {
        QAction *action = themeMenu->addAction(option.second);
        action->setCheckable(true);
        action->setData(option.first);
        themeGroup->addAction(action);
        themeActions_.insert(option.first, action);
        connect(action, &QAction::triggered, this, [this, mode = option.first]() {
            core_.prefs().setValue(QStringLiteral("theme"), mode);
            core_.prefs().sync();
            applyThemeFromPrefs();
        });
    }

    QMenu *helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(tr("&Get Help Online..."), QKeySequence(Qt::Key_F1), this,
                        &MainWindow::openHelp);
    helpMenu->addAction(tr("&Tip of the Day..."), this, &MainWindow::showDidYouKnow);
    helpMenu->addAction(tr("Error &Log..."), this, &MainWindow::showErrorLog);
    helpMenu->addAction(tr("&Report a Problem..."), this, &MainWindow::reportProblem);
    helpMenu->addAction(tr("Make a &Donation..."), this, &MainWindow::openDonate);
    helpMenu->addAction(tr("&Translate this Application..."), this, &MainWindow::openTranslate);
    helpMenu->addSeparator();
    helpMenu->addAction(tr("&About"), this, &MainWindow::showAbout);
}

void MainWindow::trackThread(QThread *thread)
{
    threads_.append(thread);
    connect(thread, &QThread::finished, this, [this, thread]() {
        threads_.removeAll(thread);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

MainWindow::SourceEntry *MainWindow::findSource(const QString &uri)
{
    const auto it = sourceIndex_.constFind(uri);
    if (it == sourceIndex_.constEnd() || it.value() < 0 || it.value() >= sources_.size())
        return nullptr;
    return &sources_[it.value()];
}

void MainWindow::rebuildSourceIndex()
{
    sourceIndex_.clear();
    for (int i = 0; i < sources_.size(); ++i)
        sourceIndex_[sources_[i].info.uri] = i;
}

void MainWindow::removeSource(const QString &uri)
{
    SourceEntry *source = findSource(uri);
    if (!source)
        return;
    if (source->cancel)
        source->cancel->store(true);
    removeGridEntriesForSource(uri);
    const int index = sourceIndex_.value(uri, -1);
    if (index >= 0) {
        sources_.removeAt(index);
        rebuildSourceIndex();
    }
    if (uri == thisComputerUri_)
        thisComputerUri_.clear();
}

void MainWindow::refreshDevices()
{
    if (downloading_ || shuttingDown_)
        return;

    const QVector<DeviceInfo> found = core_.discoverDevices();
    QSet<QString> foundUris;
    for (const DeviceInfo &info : found)
        foundUris.insert(info.uri);

    // Remove devices that are gone (but keep the pseudo "This Computer" source).
    const QVector<SourceEntry> existing = sources_;
    for (const SourceEntry &source : existing) {
        if (source.info.uri == thisComputerUri_)
            continue;
        if (!foundUris.contains(source.info.uri)) {
            const QString uri = source.info.uri;
            removeSource(uri);
            sourcePanel_->setDeviceStatus(uri, QString());
        }
    }

    // Add new devices.
    for (const DeviceInfo &info : found) {
        if (!sourceIndex_.contains(info.uri)) {
            SourceEntry entry;
            entry.info = info;
            sources_.append(entry);
        } else {
            SourceEntry *s = findSource(info.uri);
            if (s)
                s->info = info;
        }
    }
    rebuildSourceIndex();
    sourcePanel_->setDevices(found);
    updateSelectionSummary();
}

void MainWindow::selectPath(const QString &path)
{
    if (path.trimmed().isEmpty())
        return;
    const QString abs = QDir(path).absolutePath();
    const QString fileUri = QUrl::fromLocalFile(abs).toString();
    DeviceInfo matched;
    bool haveMatch = false;
    for (const SourceEntry &source : sources_) {
        if (source.info.uri == fileUri || source.info.uri == path
            || QUrl(source.info.uri).toLocalFile() == abs) {
            matched = source.info;
            haveMatch = true;
            break;
        }
    }
    if (haveMatch) {
        sourcePanel_->setDeviceChecked(matched.uri, true);
        onDeviceToggled(matched.uri, true);
        return;
    }
    if (QFileInfo(abs).isDir()) {
        sourcePanel_->setThisComputerPath(abs);
        sourcePanel_->setThisComputerChecked(true);
        onThisComputerToggled(true, abs);
    } else {
        appendLog(tr("Path not found: %1").arg(path));
    }
}

void MainWindow::onDeviceToggled(const QString &uri, bool checked)
{
    SourceEntry *source = findSource(uri);
    if (!source)
        return;
    source->checked = checked;
    if (checked) {
        startScanForSource(uri);
    } else {
        if (source->cancel)
            source->cancel->store(true);
        source->scanning = false;
        sourcePanel_->setDeviceStatus(uri, QString());
        removeGridEntriesForSource(uri);
        updateSelectionSummary();
    }
}

void MainWindow::onThisComputerToggled(bool checked, const QString &path)
{
    // Disable the previous pseudo source when replacing path or unchecking.
    if (!thisComputerUri_.isEmpty()) {
        const QString oldUri = thisComputerUri_;
        thisComputerUri_.clear();
        SourceEntry *old = findSource(oldUri);
        if (old) {
            if (old->cancel)
                old->cancel->store(true);
            old->checked = false;
        }
        if (!checked || QUrl::fromLocalFile(QDir(path).absolutePath()).toString() != oldUri) {
            removeGridEntriesForSource(oldUri);
            const int index = sourceIndex_.value(oldUri, -1);
            if (index >= 0) {
                sources_.removeAt(index);
                rebuildSourceIndex();
            }
        }
    }

    core_.prefs().setValue(QStringLiteral("this_computer_path"), path);
    core_.prefs().setValue(QStringLiteral("this_computer_source"), checked);
    core_.prefs().sync();

    if (!checked)
        return;
    if (path.trimmed().isEmpty() || !QFileInfo(path).isDir()) {
        appendLog(tr("This Computer path does not exist: %1").arg(path));
        return;
    }

    const QString abs = QDir(path).absolutePath();
    const QString uri = QUrl::fromLocalFile(abs).toString();
    thisComputerUri_ = uri;
    SourceEntry *existing = findSource(uri);
    if (!existing) {
        SourceEntry entry;
        entry.info.uri = uri;
        entry.info.displayName = tr("This Computer (%1)").arg(QFileInfo(abs).fileName().isEmpty()
                                                                  ? abs
                                                                  : QFileInfo(abs).fileName());
        entry.info.kind = DeviceKind::Volume;
        sources_.append(entry);
        rebuildSourceIndex();
        existing = findSource(uri);
    }
    if (existing) {
        existing->checked = true;
        startScanForSource(uri);
    }
}

void MainWindow::startScanForSource(const QString &uri)
{
    SourceEntry *source = findSource(uri);
    if (!source || source->scanning)
        return;

    source->scanning = true;
    source->cancel = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> cancelFlag = source->cancel;
    const AppCore::Options opts = options_;
    if (uri != thisComputerUri_)
        sourcePanel_->setDeviceStatus(uri, tr("Scanning..."));

    QThread *thread = QThread::create([this, uri, opts, cancelFlag]() {
        AppCore workerCore(opts);
        ScanResult result = workerCore.scan(uri, true, *cancelFlag);
        QMetaObject::invokeMethod(
            this, [this, uri, result]() { onScanFinished(uri, result); }, Qt::QueuedConnection);
    });
    trackThread(thread);
}

void MainWindow::onScanFinished(const QString &uri, const ScanResult &result)
{
    if (shuttingDown_)
        return;
    SourceEntry *source = findSource(uri);
    if (!source || !source->checked) {
        removeGridEntriesForSource(uri);
        return;
    }
    source->scanning = false;
    source->scan = result;

    if (result.cancelled) {
        if (uri != thisComputerUri_)
            sourcePanel_->setDeviceStatus(uri, QString());
        return;
    }
    if (!result.error.isEmpty()) {
        if (uri != thisComputerUri_)
            sourcePanel_->setDeviceStatus(uri, tr("Scan failed"));
        appendLog(tr("Scan failed for %1: %2").arg(source->info.displayName, result.error));
        return;
    }

    if (uri != thisComputerUri_) {
        sourcePanel_->setDeviceStatus(uri, tr("%1 photos, %2 videos")
                                               .arg(result.photoCount)
                                               .arg(result.videoCount));
    }
    addGridEntriesForSource(uri, result);
    updateSelectionSummary();

    if (core_.prefs().autoDownloadAtStartup() && !autoDownloadStartupDone_) {
        autoDownloadStartupDone_ = true;
        QTimer::singleShot(0, this, &MainWindow::startDownload);
    } else if (core_.prefs().autoDownloadUponInsertion()) {
        QTimer::singleShot(0, this, &MainWindow::startDownload);
    }
}

void MainWindow::addGridEntriesForSource(const QString &uri, const ScanResult &scan)
{
    removeGridEntriesForSource(uri);

    updatingGrid_ = true;
    QVector<ThumbJob> jobs;
    const bool newOnly = showNewOnly_->isChecked();
    for (const ScannedFile &sf : scan.files) {
        GridEntry entry;
        entry.sourceUri = uri;
        entry.file = sf;
        entry.item = new QListWidgetItem(sf.file.name);
        entry.item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        entry.item->setSizeHint(QSize(180, 165));
        entry.item->setCheckState(sf.previouslyDownloaded ? Qt::Unchecked : Qt::Checked);
        entry.item->setIcon(QIcon(style()->standardIcon(
            sf.file.kind == FileKind::Video ? QStyle::SP_MediaPlay : QStyle::SP_FileIcon)));

        QStringList tip;
        tip << tr("Path: %1").arg(sf.file.sourcePath())
            << tr("Size: %1").arg(formatSize(sf.file.size))
            << tr("Captured: %1").arg(sf.dateTime.toString(Qt::ISODate));
        if (sf.metadata.cameraModel.size())
            tip << tr("Camera: %1").arg(sf.metadata.cameraModel);
        if (sf.previouslyDownloaded)
            tip << tr("Previously downloaded: %1").arg(sf.previousDownloadName);
        entry.item->setToolTip(tip.join(QLatin1Char('\n')));
        if (sf.previouslyDownloaded)
            entry.item->setForeground(mutedColor(this));
        entry.item->setHidden(newOnly && sf.previouslyDownloaded);

        const int index = gridEntries_.size();
        gridEntries_.push_back(entry);
        gridIndexByKey_.insert(gridKey(uri, sf.file.sourcePath()), index);
        grid_->addItem(entry.item);

        // Local files can be thumbnailed immediately; remote files show a placeholder.
        if (QFileInfo::exists(sf.file.id)) {
            ThumbJob job;
            job.sourceUri = uri;
            job.sourcePath = sf.file.sourcePath();
            job.localPath = sf.file.id;
            job.kind = sf.file.kind;
            job.size = sf.file.size;
            job.mtime = sf.file.mtime;
            jobs.append(job);
        }
    }
    updatingGrid_ = false;

    updateTimeline();
    updateFoldersPreview();

    if (!jobs.isEmpty())
        startThumbnailJobs(jobs);
}

void MainWindow::removeGridEntriesForSource(const QString &uri)
{
    updatingGrid_ = true;
    QVector<GridEntry> kept;
    kept.reserve(gridEntries_.size());
    for (const GridEntry &entry : gridEntries_) {
        if (entry.sourceUri == uri) {
            delete grid_->takeItem(grid_->row(entry.item));
        } else {
            kept.push_back(entry);
        }
    }
    gridEntries_ = kept;
    gridIndexByKey_.clear();
    for (int i = 0; i < gridEntries_.size(); ++i) {
        gridEntries_[i].item->setData(Qt::UserRole, i);
        gridIndexByKey_.insert(
            gridKey(gridEntries_[i].sourceUri, gridEntries_[i].file.file.sourcePath()), i);
    }
    updatingGrid_ = false;
    updateTimeline();
    updateFoldersPreview();
}

void MainWindow::updateTimeline()
{
    if (!timelinePanel_)
        return;
    QVector<ProximityItem> items;
    items.reserve(gridEntries_.size());
    for (const GridEntry &entry : gridEntries_) {
        ProximityItem item;
        item.key = gridKey(entry.sourceUri, entry.file.file.sourcePath());
        item.dateTime = entry.file.dateTime;
        item.kind = entry.file.file.kind;
        item.previouslyDownloaded = entry.file.previouslyDownloaded || entry.downloaded;
        items.push_back(item);
    }
    timelinePanel_->setItems(items);
}

void MainWindow::updateFoldersPreview()
{
    if (!destinationPanel_)
        return;
    QVector<ScannedFile> files;
    for (const GridEntry &entry : gridEntries_) {
        if (!entry.item || entry.item->isHidden() || entry.downloaded)
            continue;
        if (entry.item->checkState() == Qt::Checked)
            files.push_back(entry.file);
    }
    foldersPreview_.configure(core_.prefs(), jobCodePanel_ ? jobCodePanel_->currentJobCode()
                                                           : QString());
    foldersPreview_.generateForFiles(files);
    if (!files.isEmpty())
        foldersPreview_.createDirectories();
    destinationPanel_->setSubfolderPreview(foldersPreview_.photoSubfolders(),
                                           foldersPreview_.videoSubfolders());
}

void MainWindow::onTimelineFilesSelected(const QStringList &keys)
{
    QSet<QString> wanted(keys.begin(), keys.end());
    updatingGrid_ = true;
    grid_->clearSelection();
    QListWidgetItem *first = nullptr;
    for (const GridEntry &entry : gridEntries_) {
        if (!entry.item || entry.item->isHidden())
            continue;
        const QString key = gridKey(entry.sourceUri, entry.file.file.sourcePath());
        if (wanted.contains(key)) {
            entry.item->setSelected(true);
            if (!first)
                first = entry.item;
        }
    }
    updatingGrid_ = false;
    if (first)
        grid_->scrollToItem(first, QAbstractItemView::PositionAtCenter);
    updateSelectionSummary();
}

void MainWindow::startThumbnailJobs(const QVector<ThumbJob> &jobs)
{
    const AppCore::Options opts = options_;
    std::shared_ptr<std::atomic_bool> shutdown = shutdownFlag_;

    QThread *thread = QThread::create([this, jobs, opts, shutdown]() {
        Thumbnailer thumbnails(true, true, opts.thumbnailCacheDir, opts.fdoBaseDir);
        std::unique_ptr<Preferences> prefs =
            opts.preferencesIni.isEmpty() ? std::make_unique<Preferences>()
                                          : std::make_unique<Preferences>(opts.preferencesIni);
        ExifToolProcess exifTool;
        ExifToolProcess *et = nullptr;
        if (opts.openExifTool && exifTool.start())
            et = &exifTool;

        ThumbnailOptions to;
        to.useThumbnailCache = prefs->useThumbnailCache();
        to.writeFdoThumbnails = false;
        to.exifTool = et;

        for (const ThumbJob &job : jobs) {
            if (shutdown->load())
                break;
            ThumbnailResult result =
                thumbnails.generate(job.localPath, job.kind, job.size, job.mtime, to);
            if (result.success && !result.thumbnail.isNull()) {
                const QImage image = result.thumbnail;
                QMetaObject::invokeMethod(
                    this,
                    [this, uri = job.sourceUri, path = job.sourcePath, image]() {
                        applyThumbnail(uri, path, image);
                    },
                    Qt::QueuedConnection);
            }
        }
    });
    trackThread(thread);
}

void MainWindow::applyThumbnail(const QString &uri, const QString &sourcePath,
                                const QImage &image)
{
    const auto it = gridIndexByKey_.constFind(gridKey(uri, sourcePath));
    if (it == gridIndexByKey_.constEnd())
        return;
    if (it.value() < 0 || it.value() >= gridEntries_.size())
        return;
    QListWidgetItem *item = gridEntries_[it.value()].item;
    if (!item)
        return;
    item->setIcon(QIcon(QPixmap::fromImage(image)));
}

void MainWindow::selectAll()
{
    updatingGrid_ = true;
    for (GridEntry &entry : gridEntries_) {
        if (!entry.item->isHidden() && !entry.downloaded)
            entry.item->setCheckState(Qt::Checked);
    }
    updatingGrid_ = false;
    updateSelectionSummary();
    updateFoldersPreview();
}

void MainWindow::selectNone()
{
    updatingGrid_ = true;
    for (GridEntry &entry : gridEntries_) {
        if (!entry.item->isHidden())
            entry.item->setCheckState(Qt::Unchecked);
    }
    updatingGrid_ = false;
    updateSelectionSummary();
    updateFoldersPreview();
}

void MainWindow::updateSelectionSummary()
{
    int checked = 0;
    int visible = 0;
    qint64 bytes = 0;
    for (const GridEntry &entry : gridEntries_) {
        if (!entry.item || entry.item->isHidden())
            continue;
        visible++;
        if (!entry.downloaded && entry.item->checkState() == Qt::Checked) {
            checked++;
            bytes += qMax<qint64>(0, entry.file.file.size);
        }
    }
    selectionLabel_->setText(tr("%1 of %2 files selected (%3)")
                                 .arg(checked)
                                 .arg(visible)
                                 .arg(formatSize(bytes)));
    downloadButton_->setEnabled(!downloading_ && checked > 0);
    downloadButton_->setText(checked > 0 ? tr("Download %1 Files").arg(checked)
                                         : tr("Download"));
}

QVector<MainWindow::DownloadTask> MainWindow::selectedTasks() const
{
    QHash<QString, int> taskIndex;
    QVector<DownloadTask> tasks;
    for (const GridEntry &entry : gridEntries_) {
        if (!entry.item || entry.item->isHidden() || entry.downloaded)
            continue;
        if (entry.item->checkState() != Qt::Checked)
            continue;
        const QString uri = entry.sourceUri;
        int index = taskIndex.value(uri, -1);
        if (index < 0) {
            index = tasks.size();
            taskIndex.insert(uri, index);
            tasks.append({uri, {}});
        }
        tasks[index].files.append(entry.file.file);
    }
    return tasks;
}

void MainWindow::setUiBusy(bool busy)
{
    downloading_ = busy;
    sourcePanel_->setEnabled(!busy);
    destinationPanel_->setEnabled(!busy);
    renamePanel_->setEnabled(!busy);
    backupPanel_->setEnabled(!busy);
    jobCodePanel_->setEnabled(!busy);
    grid_->setEnabled(!busy);
    showNewOnly_->setEnabled(!busy);
    cancelButton_->setEnabled(busy);
    downloadButton_->setEnabled(!busy);
    updateSelectionSummary();
}

void MainWindow::startDownload()
{
    if (downloading_)
        return;
    const QVector<DownloadTask> tasks = selectedTasks();
    if (tasks.isEmpty())
        return;

    downloadTotalBytes_ = 0;
    progressByFile_.clear();
    for (const GridEntry &entry : gridEntries_) {
        if (!entry.item || entry.item->isHidden() || entry.downloaded)
            continue;
        if (entry.item->checkState() == Qt::Checked)
            downloadTotalBytes_ += qMax<qint64>(0, entry.file.file.size);
    }

    downloadCancel_ = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> cancelFlag = downloadCancel_;
    const QString jobCode = jobCodePanel_->currentJobCode();
    if (!jobCode.isEmpty() && core_.prefs().value(QStringLiteral("remember_job_code")).toBool()) {
        QStringList codes = core_.prefs().jobCodes();
        if (!codes.contains(jobCode)) {
            codes.prepend(jobCode);
            core_.prefs().setValue(QStringLiteral("job_codes"), codes);
            core_.prefs().sync();
        }
    }

    setUiBusy(true);
    downloadTimer_.start();
    progressBar_->setValue(0);
    progressLabel_->setText(tr("Starting download..."));
    statusBar()->showMessage(tr("Downloading %1 file(s)...").arg(progressByFile_.size()));

    const AppCore::Options opts = options_;
    QThread *thread = QThread::create([this, tasks, opts, cancelFlag, jobCode]() {
        AppCore workerCore(opts);
        QVector<FileOutcome> outcomes;
        QString error;
        for (const DownloadTask &task : tasks) {
            if (cancelFlag->load())
                break;
            DownloadSummary summary = workerCore.download(
                task.uri, task.files, jobCode, *cancelFlag,
                [this, uri = task.uri](const QString &fileName, qint64 done, qint64 total) {
                    QMetaObject::invokeMethod(
                        this,
                        [this, uri, fileName, done, total]() {
                            onDownloadProgress(uri, fileName, done, total);
                        },
                        Qt::QueuedConnection);
                });
            if (!summary.error.isEmpty())
                error += summary.error + QLatin1Char('\n');
            outcomes += summary.outcomes;
        }
        const bool cancelled = cancelFlag->load();
        QMetaObject::invokeMethod(
            this, [this, outcomes, error, cancelled]() {
                onDownloadFinished(outcomes, error.trimmed(), cancelled);
            },
            Qt::QueuedConnection);
    });
    trackThread(thread);
}

void MainWindow::onDownloadProgress(const QString &uri, const QString &fileName, qint64 done,
                                    qint64 total)
{
    Q_UNUSED(total);
    progressByFile_.insert(uri + QLatin1Char('\n') + fileName, done);
    qint64 current = 0;
    for (qint64 v : progressByFile_)
        current += v;
    const int percent = downloadTotalBytes_ > 0
                            ? static_cast<int>((current * 100) / downloadTotalBytes_)
                            : 0;
    progressBar_->setValue(qBound(0, percent, 100));
    QString etaText;
    if (downloadTotalBytes_ > current && current > 0 && downloadTimer_.isValid()) {
        const double elapsed = downloadTimer_.elapsed() / 1000.0;
        const double remaining = elapsed * (downloadTotalBytes_ - current) / current;
        if (remaining >= 1.0) {
            const int secs = static_cast<int>(remaining + 0.5);
            etaText = secs >= 60
                          ? tr(" — about %1 min %2 sec remaining").arg(secs / 60).arg(secs % 60)
                          : tr(" — about %1 sec remaining").arg(secs);
        }
    }
    progressLabel_->setText(tr("Downloading %1%2").arg(fileName, etaText));
    statusBar()->showMessage(tr("Downloading %1 (%2%)%3").arg(fileName).arg(percent).arg(etaText));
}

void MainWindow::onDownloadFinished(const QVector<FileOutcome> &outcomes, const QString &error,
                                    bool cancelled)
{
    if (!error.isEmpty())
        appendLog(error);

    int downloaded = 0;
    int failed = 0;
    int warnings = 0;
    int backupsOk = 0;
    int backupsFailed = 0;

    for (const FileOutcome &outcome : outcomes) {
        const DownloadResult &r = outcome.download;
        const auto it = gridIndexByKey_.constFind(gridKey(outcome.sourceUri, r.sourcePath));
        if (r.success) {
            downloaded++;
            if (r.warning)
                warnings++;
            if (it != gridIndexByKey_.constEnd() && it.value() >= 0
                && it.value() < gridEntries_.size()) {
                GridEntry &entry = gridEntries_[it.value()];
                entry.downloaded = true;
                entry.item->setCheckState(Qt::Unchecked);
                entry.item->setForeground(successColor(this));
                entry.item->setText(QStringLiteral("✓ ") + entry.file.file.name);
                entry.item->setToolTip(entry.item->toolTip()
                                       + QLatin1Char('\n') + tr("Downloaded to %1").arg(r.finalPath));
            }
            for (const QString &w : r.warnings)
                appendLog(tr("%1: %2").arg(r.sourceName, w));
        } else {
            failed++;
            appendLog(tr("Download failed: %1: %2").arg(r.sourceName, r.error));
            if (it != gridIndexByKey_.constEnd() && it.value() >= 0
                && it.value() < gridEntries_.size()) {
                GridEntry &entry = gridEntries_[it.value()];
                entry.item->setForeground(dangerColor(this));
                entry.item->setToolTip(entry.item->toolTip()
                                       + QLatin1Char('\n') + tr("Failed: %1").arg(r.error));
            }
        }

        for (const BackupResult &br : outcome.backups) {
            if (br.success) {
                backupsOk++;
                for (const QString &w : br.warnings)
                    appendLog(tr("Backup warning: %1").arg(w));
            } else {
                backupsFailed++;
                appendLog(tr("Backup failed: %1: %2").arg(br.sourceName, br.error));
            }
        }
    }

    setUiBusy(false);
    progressBar_->setValue(cancelled ? progressBar_->value() : 100);
    QString summary = tr("Downloaded %1, failed %2").arg(downloaded).arg(failed);
    if (warnings)
        summary += tr(", %1 warning(s)").arg(warnings);
    if (backupsOk || backupsFailed)
        summary += tr("; backups: %1 ok, %2 failed").arg(backupsOk).arg(backupsFailed);
    if (cancelled)
        summary = tr("Download cancelled. ") + summary;
    progressLabel_->setText(summary);
    statusBar()->showMessage(summary);
    refreshPanelsFromPrefs();
    updateSelectionSummary();
    updateTimeline();
    updateFoldersPreview();
    updateErrorIndicator();

    if (!cancelled && core_.prefs().autoExit() && failed == 0)
        QTimer::singleShot(0, qApp, &QApplication::quit);
}

void MainWindow::cancelDownload()
{
    if (downloadCancel_)
        downloadCancel_->store(true);
    cancelButton_->setEnabled(false);
    progressLabel_->setText(tr("Cancelling..."));
}

void MainWindow::onPreferencesChanged()
{
    applyThemeFromPrefs();
    refreshPanelsFromPrefs();
    refreshDevices();
}

void MainWindow::refreshPanelsFromPrefs()
{
    destinationPanel_->refreshFromPrefs();
    renamePanel_->refreshFromPrefs();
    backupPanel_->refreshFromPrefs();
    jobCodePanel_->refreshFromPrefs();
    sourcePanel_->setThisComputerPath(
        core_.prefs().value(QStringLiteral("this_computer_path")).toString());
    const bool tcChecked = core_.prefs().thisComputerSource();
    sourcePanel_->setThisComputerChecked(tcChecked);
    updateSelectionSummary();
    updateFoldersPreview();
}

void MainWindow::showPreferences()
{
    PreferencesDialog dialog(core_.prefs(), this);
    connect(&dialog, &PreferencesDialog::preferencesChanged, this,
            &MainWindow::onPreferencesChanged);
    dialog.exec();
}

void MainWindow::appendLog(const QString &message)
{
    errorLog_.append(QStringLiteral("[%1] %2")
                         .arg(QDateTime::currentDateTime().toString(Qt::ISODate), message));
    if (!message.trimmed().isEmpty())
        statusBar()->showMessage(message, 5000);
    updateErrorIndicator();
}

void MainWindow::updateErrorIndicator()
{
    if (!errorButton_)
        return;
    const int count = errorLog_.size();
    errorButton_->setText(count > 0 ? tr("Errors: %1").arg(count) : tr("Errors: 0"));
    errorButton_->setProperty("alert", count > 0);
    errorButton_->style()->unpolish(errorButton_);
    errorButton_->style()->polish(errorButton_);
}

void MainWindow::applyThemeFromPrefs()
{
    const QString mode = core_.prefs().value(QStringLiteral("theme")).toString();
    if (auto *app = qobject_cast<QApplication *>(QCoreApplication::instance()))
        applyTheme(*app, mode);
    for (auto it = themeActions_.begin(); it != themeActions_.end(); ++it)
        it.value()->setChecked(it.key() == mode);
    for (GridEntry &entry : gridEntries_) {
        if (!entry.item)
            continue;
        if (entry.downloaded)
            entry.item->setForeground(successColor(this));
        else if (entry.file.previouslyDownloaded)
            entry.item->setForeground(mutedColor(this));
    }
    updateErrorIndicator();
}

void MainWindow::onDeviceSelected(const QString &uri)
{
    selectedDeviceUri_ = uri;
    const bool valid = findSource(uri) != nullptr;
    if (ejectAction_)
        ejectAction_->setEnabled(valid);
    if (rescanSelectedAction_)
        rescanSelectedAction_->setEnabled(valid);
}

void MainWindow::rescanCheckedDevices()
{
    if (downloading_)
        return;
    const QVector<SourceEntry> current = sources_;
    for (const SourceEntry &source : current) {
        if (!source.checked)
            continue;
        SourceEntry *entry = findSource(source.info.uri);
        if (entry) {
            entry->scanning = false;
            if (entry->cancel)
                entry->cancel->store(true);
            startScanForSource(source.info.uri);
        }
    }
}

void MainWindow::clearCompletedDownloads()
{
    updatingGrid_ = true;
    QVector<GridEntry> kept;
    for (const GridEntry &entry : gridEntries_) {
        if (entry.downloaded) {
            delete grid_->takeItem(grid_->row(entry.item));
        } else {
            kept.push_back(entry);
        }
    }
    gridEntries_ = kept;
    gridIndexByKey_.clear();
    for (int i = 0; i < gridEntries_.size(); ++i) {
        gridEntries_[i].item->setData(Qt::UserRole, i);
        gridIndexByKey_.insert(
            gridKey(gridEntries_[i].sourceUri, gridEntries_[i].file.file.sourcePath()), i);
    }
    updatingGrid_ = false;
    updateSelectionSummary();
    updateTimeline();
    updateFoldersPreview();
}

void MainWindow::ejectSelectedDevice()
{
    SourceEntry *source = findSource(selectedDeviceUri_);
    if (!source)
        return;
    const Result<QString> result = unmountOrEjectDevice(source->info);
    if (result.ok()) {
        appendLog(*result.value);
        statusBar()->showMessage(*result.value, 5000);
        refreshDevices();
    } else {
        appendLog(result.error);
        QMessageBox::warning(this, tr("Eject / Unmount"), result.error);
    }
}

void MainWindow::openHelp()
{
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://damonlynch.net/rapid/help.html")));
}

void MainWindow::openDonate()
{
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://damonlynch.net/rapid/donate.html")));
}

void MainWindow::openTranslate()
{
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://damonlynch.net/rapid/translate.html")));
}

void MainWindow::reportProblem()
{
    QString body = tr("Thank you for reporting a problem in Rapid Photo Downloader.<br><br>"
                      "Please report bugs at <a href='https://bugs.rapidphotodownloader.com'>"
                      "https://bugs.rapidphotodownloader.com</a>.<br><br>"
                      "Click Save to create a diagnostic archive containing the preferences "
                      "and log file.");
    QMessageBox box(this);
    box.setWindowTitle(tr("Report a Problem"));
    box.setTextFormat(Qt::RichText);
    box.setText(body);
    box.setStandardButtons(QMessageBox::Save | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Save);
    if (box.exec() != QMessageBox::Save)
        return;

    const QString dest = QFileDialog::getSaveFileName(
        this, tr("Save Diagnostic Archive"), QDir::home().filePath(QStringLiteral("rpd-report.tar.gz")),
        tr("Archive (*.tar.gz *.tgz)"));
    if (dest.isEmpty())
        return;

    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        QMessageBox::warning(this, tr("Report a Problem"), tr("Could not create temporary folder"));
        return;
    }
    const QString prefsSrc = core_.prefs().settingsFilePath();
    const QString prefsCopy = tempDir.filePath(QStringLiteral("rapid-photo-downloader.conf"));
    if (QFileInfo::exists(prefsSrc))
        QFile::copy(prefsSrc, prefsCopy);
    QString logSrc =
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation))
            .filePath(QStringLiteral("rapid-photo-downloader/log/rapid-photo-downloader.log"));
    if (!QFileInfo::exists(logSrc))
        logSrc = QDir(QCoreApplication::applicationDirPath())
                     .filePath(QStringLiteral("rapid-photo-downloader.log"));
    const QString logCopy = tempDir.filePath(QStringLiteral("rapid-photo-downloader.log"));
    if (QFileInfo::exists(logSrc))
        QFile::copy(logSrc, logCopy);

    QStringList files;
    if (QFileInfo::exists(prefsCopy))
        files << QStringLiteral("rapid-photo-downloader.conf");
    if (QFileInfo::exists(logCopy))
        files << QStringLiteral("rapid-photo-downloader.log");
    bool archived = false;
    if (!files.isEmpty()) {
        QProcess proc;
        proc.start(QStringLiteral("tar"),
                   QStringList{QStringLiteral("-czf"), dest, QStringLiteral("-C"), tempDir.path()} + files);
        archived = proc.waitForFinished(15000) && proc.exitStatus() == QProcess::NormalExit
                   && proc.exitCode() == 0;
    }
    if (!archived) {
        QFile f(dest);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&f);
            out << "Preferences: " << prefsSrc << "\nLog: " << logSrc << "\n\n"
                << errorLog_.join(QLatin1Char('\n')) << "\n";
            archived = true;
        }
    }
    if (archived)
        QMessageBox::information(this, tr("Report a Problem"),
                                 tr("Saved diagnostic archive to %1").arg(dest));
    else
        QMessageBox::warning(this, tr("Report a Problem"), tr("Could not save the archive"));
}

void MainWindow::showErrorLog()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Error Log"));
    dialog.resize(720, 420);
    auto *layout = new QVBoxLayout(&dialog);
    auto *text = new QPlainTextEdit;
    text->setReadOnly(true);
    text->setPlainText(errorLog_.isEmpty() ? tr("No errors or warnings recorded.") : errorLog_.join(QLatin1Char('\n')));
    layout->addWidget(text);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *clearButton = buttons->addButton(tr("Clear Log"), QDialogButtonBox::ActionRole);
    connect(clearButton, &QPushButton::clicked, &dialog, [this, text]() {
        errorLog_.clear();
        text->setPlainText(tr("No errors or warnings recorded."));
        updateErrorIndicator();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    dialog.exec();
}

void MainWindow::showAbout()
{
    const QString exifToolVersion = ExifToolProcess::version();
    const QString html = tr(
        "<h2>Rapid Photo Downloader</h2>"
        "<p>Version 0.9.38a1.dev1 (C++/Qt6 port)</p>"
        "<p>Downloads, renames and backs up photos and videos from cameras, phones, "
        "memory cards and other devices.</p>"
        "<p>Author: Damon Lynch<br>License: GNU GPL v3 or later</p>"
        "<p>Qt %1<br>ExifTool: %2</p>"
        "<p><a href='https://damonlynch.net/rapid'>https://damonlynch.net/rapid</a></p>")
                         .arg(QString::fromLatin1(qVersion()),
                              exifToolVersion.isEmpty() ? tr("not found") : exifToolVersion);
    QMessageBox::about(this, tr("About Rapid Photo Downloader"), html);
}

void MainWindow::showDidYouKnow()
{
    static const QStringList tips = {
        tr("Click on a file's checkbox to mark or unmark it for download."),
        tr("Files that have already been downloaded are remembered. Previously downloaded "
           "files are unmarked by default and dimmed."),
        tr("Click on a device's checkbox to mark or unmark all its files for downloading."),
        tr("You can simultaneously download from multiple devices—as many as your computer "
           "can handle at one time."),
        tr("Use Edit → Preferences to configure renaming, backup destinations, device "
           "detection and more."),
        tr("You can edit subfolder and filename generation rules with the Edit buttons in "
           "the rename panel."),
        tr("Backups can be sent automatically to a second drive when downloading."),
    };
    const int index = QRandomGenerator::global()->bounded(tips.size());
    QMessageBox::information(this, tr("Did you know?"), tips.at(index));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    shuttingDown_ = true;
    shutdownFlag_->store(true);
    foldersPreview_.clear();
    if (deviceTimer_)
        deviceTimer_->stop();
    for (SourceEntry &source : sources_) {
        if (source.cancel)
            source.cancel->store(true);
    }
    if (downloadCancel_)
        downloadCancel_->store(true);

    const QVector<QThread *> pending = threads_;
    for (QThread *thread : pending) {
        if (thread && thread->isRunning())
            thread->wait(4000);
    }

    QSettings settings(QStringLiteral("Rapid Photo Downloader"),
                       QStringLiteral("Rapid Photo Downloader"));
    settings.setValue(QStringLiteral("CppGui/mainWindowGeometry"), saveGeometry());
    settings.sync();
    core_.prefs().sync();
    event->accept();
}
