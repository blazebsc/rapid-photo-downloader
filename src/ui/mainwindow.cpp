#include "ui/mainwindow.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QAbstractButton>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFormLayout>
#include <QCloseEvent>
#include <QColor>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRandomGenerator>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStyle>
#include <QStyleOption>
#include <QStyleOptionButton>
#include <QTemporaryDir>
#include <QTextStream>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#include "core/automount.h"
#include "core/cache.h"
#include "core/deviceactions.h"
#include "core/devicefactory.h"
#include "core/exiftoolprocess.h"
#include "core/history.h"
#include "core/iosutils.h"
#include "core/preferences.h"
#include "core/wslutils.h"
#include "ui/dialogs.h"
#include "ui/originalwidgets.h"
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

QString sourceButtonStyle(const QWidget *widget)
{
    const QPalette pal = QApplication::palette();
    const QColor window = pal.color(QPalette::Window);
    const QColor hover = rpd::isDark(widget) ? pal.color(QPalette::Highlight)
                                             : window.darker(110);
    const QFontMetrics fm(widget->font());
    const int fontHeight = fm.height();
    const int side = qMax(2, (fontHeight + 3) / 4 + 2);
    const int bottom = 4;
    const int top = 4;
    return QStringLiteral(R"(
        QPushButton {
            background-color: %1;
            border: 0px;
            outline: none;
            color: %2;
            padding-left: %3px;
            padding-right: %3px;
            padding-top: %4px;
            padding-bottom: %5px;
        }
        QPushButton:checked {
            background-color: %1;
            border: none;
        }
        QPushButton:hover {
            background-color: %6;
            border-style: inset;
        }
    )")
        .arg(window.name(), pal.color(QPalette::WindowText).name(), QString::number(side),
             QString::number(top), QString::number(bottom), hover.name());
}

QString menuButtonStyle(const QWidget *widget)
{
    const QPalette pal = QApplication::palette();
    const QColor hover = rpd::isDark(widget) ? pal.color(QPalette::Highlight)
                                             : pal.color(QPalette::Window).darker(110);
    return QStringLiteral(R"(
        QToolButton { border: none; background: transparent; }
        QToolButton::menu-indicator { image: none; }
        QToolButton:hover { background-color: %1; outline: none; }
    )")
        .arg(hover.name());
}

NameGenerator::Input sampleInputFromScan(const ScannedFile &sf, const Preferences &prefs)
{
    NameGenerator::Input in;
    const bool video = sf.file.kind == FileKind::Video;
    in.originalName = sf.file.name;
    in.metadata = sf.metadata;
    const bool hasMetadata = sf.metadata.dateTime.has_value()
                             || !sf.metadata.cameraMake.isEmpty()
                             || !sf.metadata.cameraModel.isEmpty()
                             || !sf.metadata.iso.isEmpty()
                             || sf.metadata.aperture.has_value()
                             || !sf.metadata.width.isEmpty();
    if (!hasMetadata) {
        // Remote scans skip full metadata extraction; keep representative metadata rather
        // than showing empty components in the sample filename.
        NameGenerator::Input fallback;
        fallback.originalName = in.originalName;
        fallback.metadata.dateTime = sf.dateTime.isValid() ? sf.dateTime
                                                           : QDateTime::currentDateTime();
        fallback.metadata.cameraModel = QStringLiteral("Canon EOS 5D Mark II");
        fallback.metadata.cameraMake = QStringLiteral("Canon");
        fallback.metadata.iso = QStringLiteral("100");
        fallback.metadata.aperture = 2.8;
        fallback.metadata.exposureTime = {1, 4000, true};
        fallback.metadata.focalLength = 50.0;
        fallback.metadata.width = QStringLiteral("1920");
        fallback.metadata.height = QStringLiteral("1080");
        fallback.modificationTime = sf.file.mtime.isValid() ? sf.file.mtime.toLocalTime()
                                                            : QDateTime::currentDateTime();
        fallback.creationTime = fallback.modificationTime;
        fallback.downloadStartTime = QDateTime::currentDateTime();
        fallback.jobCode = prefs.mostRecentJobCode();
        fallback.extensionCase = video ? prefs.videoExtension() : prefs.photoExtension();
        fallback.stripCharacters = prefs.stripCharacters();
        DownloadsTodayTracker tracker = prefs.downloadsTodayTracker();
        fallback.sequences.sessionSequenceNo = 1;
        fallback.sequences.sequenceLetter = 0;
        fallback.sequences.downloadsToday = qMax(0, tracker.getOrResetDownloadsToday()) + 1;
        fallback.sequences.storedSequenceNo = prefs.storedSequenceNo() + 1;
        return fallback;
    }
    if (!in.metadata.dateTime.has_value() && sf.dateTime.isValid())
        in.metadata.dateTime = sf.dateTime;
    in.modificationTime = sf.file.mtime.isValid() ? sf.file.mtime.toLocalTime()
                                                  : QDateTime::currentDateTime();
    in.creationTime = in.modificationTime;
    in.downloadStartTime = QDateTime::currentDateTime();
    in.jobCode = prefs.mostRecentJobCode();
    in.extensionCase = video ? prefs.videoExtension() : prefs.photoExtension();
    in.stripCharacters = prefs.stripCharacters();
    DownloadsTodayTracker tracker = prefs.downloadsTodayTracker();
    in.sequences.sessionSequenceNo = 1;
    in.sequences.sequenceLetter = 0;
    in.sequences.downloadsToday = qMax(0, tracker.getOrResetDownloadsToday()) + 1;
    in.sequences.storedSequenceNo = prefs.storedSequenceNo() + 1;
    return in;
}

QString joinDeviceNames(const QStringList &names)
{
    if (names.isEmpty())
        return {};
    if (names.size() == 1)
        return names.first();
    if (names.size() == 2)
        return QObject::tr("%1 and %2").arg(names.at(0), names.at(1));
    QStringList head = names.mid(0, names.size() - 1);
    return QObject::tr("%1 and %2").arg(head.join(QStringLiteral(", ")), names.last());
}

void sendDesktopNotification(const QString &title, const QString &body)
{
    const QString safeTitle = title;
    const QString safeBody = body;
#if defined(Q_OS_LINUX)
    const QString notify = QStandardPaths::findExecutable(QStringLiteral("notify-send"));
    if (!notify.isEmpty()) {
        QProcess::startDetached(notify,
                                {QStringLiteral("-a"), QStringLiteral("Rapid Photo Downloader"),
                                 QStringLiteral("-i"), QStringLiteral("rapid-photo-downloader"),
                                 safeTitle, safeBody});
    }
#elif defined(Q_OS_MACOS)
    const QString escapedTitle =
        QString(safeTitle).replace(QLatin1Char('\\'), QStringLiteral("\\\\"))
            .replace(QLatin1Char('"'), QStringLiteral("\\\""));
    const QString escapedBody =
        QString(safeBody).replace(QLatin1Char('\\'), QStringLiteral("\\\\"))
            .replace(QLatin1Char('"'), QStringLiteral("\\\""))
            .replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    QProcess::startDetached(QStringLiteral("osascript"),
                            {QStringLiteral("-e"),
                             QStringLiteral("display notification \"%1\" with title \"%2\"")
                                 .arg(escapedBody, escapedTitle)});
#else
    Q_UNUSED(safeTitle);
    Q_UNUSED(safeBody);
#endif
}

bool folderIsWritable(const QString &path, qint64 requiredBytes = 0)
{
    if (path.trimmed().isEmpty())
        return false;
    const QFileInfo info(path);
    if (!info.isDir() || !info.isWritable())
        return false;
    if (requiredBytes > 0) {
        const QStorageInfo storage(path);
        if (storage.isValid() && storage.isReady()
            && storage.bytesAvailable() + 4096 < requiredBytes) {
            return false;
        }
    }
    return true;
}

QString formatRemainingTime(int secs, bool detailed)
{
    if (secs < 4)
        return QObject::tr("A few seconds");
    if (detailed) {
        if (secs >= 3600)
            return QObject::tr("%1 h %2 min %3 sec").arg(secs / 3600).arg((secs % 3600) / 60).arg(secs % 60);
        if (secs >= 60)
            return QObject::tr("%1 min %2 sec").arg(secs / 60).arg(secs % 60);
        return QObject::tr("%1 sec").arg(secs);
    }
    if (secs >= 86400)
        return QObject::tr("%1 days").arg(qRound(secs / 86400.0));
    if (secs >= 3600)
        return QObject::tr("%1 hours").arg(qRound(secs / 3600.0));
    if (secs >= 60)
        return QObject::tr("%1 minutes").arg(qRound(secs / 60.0));
    return QObject::tr("%1 seconds").arg(secs);
}

QString formatFileTypeCounts(int photos, int videos)
{
    auto part = [](int count, const QString &singular, const QString &plural) -> QString {
        if (count <= 1)
            return count == 1 ? QStringLiteral("1 ") + singular : QString();
        return QStringLiteral("%1 %2").arg(count).arg(plural);
    };
    const QString p = part(photos, QObject::tr("Photo"), QObject::tr("Photos"));
    const QString v = part(videos, QObject::tr("Video"), QObject::tr("Videos"));
    if (!p.isEmpty() && !v.isEmpty())
        return QObject::tr("%1 and %2").arg(p, v);
    return p.isEmpty() ? v : p;
}

// QStatusBar whose text and progress bar align with the reference layout.
class RpdStatusBar : public QStatusBar
{
public:
    explicit RpdStatusBar(QWidget *parent = nullptr)
        : QStatusBar(parent)
    {
        setSizeGripEnabled(true);
    }

    void showMessage(const QString &message, int timeout = 0)
    {
        message_ = message;
        update();
        if (timeout > 0) {
            QTimer::singleShot(timeout, this, [this, message]() {
                if (message_ == message) {
                    message_.clear();
                    update();
                }
            });
        }
    }

    void clearMessage()
    {
        message_.clear();
        update();
    }

    void setProgressWidget(QWidget *widget) { progress_ = widget; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Window));
        if (!message_.isEmpty()) {
            p.setPen(palette().color(QPalette::WindowText));
            p.setFont(font());
            p.drawText(QRect(6, -2, width() - 180, height()),
                       Qt::AlignLeft | Qt::AlignVCenter, message_);
        }
    }

    bool event(QEvent *event) override
    {
        const bool result = QStatusBar::event(event);
        if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize)
            placeProgress();
        return result;
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QStatusBar::resizeEvent(event);
        placeProgress();
    }

private:
    void placeProgress()
    {
        if (progress_)
            progress_->setGeometry(progress_->x(), 1, progress_->width(),
                                   progress_->height());
    }

    QString message_;
    QWidget *progress_ = nullptr;
};
} // namespace

MainWindow::MainWindow(const AppCore::Options &options, QWidget *parent)
    : QMainWindow(parent)
    , core_(options)
    , options_(options)
    , shutdownFlag_(std::make_shared<std::atomic_bool>(false))
{
    setWindowTitle(tr("Rapid Photo Downloader"));
    {
        QScreen *screen = QGuiApplication::primaryScreen();
        const QRect avail = screen ? screen->availableGeometry()
                                   : QRect(0, 0, 1156, 770);
        const int w = qMin(1156, qMax(760, avail.width() - 4));
        const int h = qMin(static_cast<int>(w / 1.5), qMax(540, avail.height() - 4));
        resize(w, h);
    }

    {
        const bool purge = core_.prefs().value(QStringLiteral("purge_thumbnails")).toBool();
        const bool optimize = core_.prefs().value(QStringLiteral("optimize_thumbnail_db")).toBool();
        if (purge) {
            ThumbnailCacheSql cache(true);
            cache.purgeCache();
            core_.prefs().setValue(QStringLiteral("purge_thumbnails"), false);
            core_.prefs().sync();
        } else if (optimize) {
            ThumbnailCacheSql cache(true);
            cache.optimize();
            core_.prefs().setValue(QStringLiteral("optimize_thumbnail_db"), false);
            core_.prefs().sync();
        }
    }

    checkShowSystemFolders();
    setupUi();
    setupMenus();
    applyThemeFromPrefs();
    sourcePanel_->setShowSystemFolders(core_.prefs().showSystemFolders());
    destinationPanel_->setShowSystemFolders(core_.prefs().showSystemFolders());

    QSettings settings(QStringLiteral("Rapid Photo Downloader"),
                       QStringLiteral("Rapid Photo Downloader"));
    const QByteArray geom = settings.value(QStringLiteral("CppGui/mainWindowGeometryV2")).toByteArray();
    if (!geom.isEmpty())
        restoreGeometry(geom);
    const QByteArray centerState =
        settings.value(QStringLiteral("CppGui/centerSplitterState")).toByteArray();
    if (!centerState.isEmpty())
        centerSplitter_->restoreState(centerState);
    const QByteArray leftState =
        settings.value(QStringLiteral("CppGui/leftSplitterState")).toByteArray();
    if (!leftState.isEmpty())
        leftSplitter_->restoreState(leftState);
    sourceButton_->setChecked(
        settings.value(QStringLiteral("CppGui/sourcePanelVisible"), true).toBool());
    sourcePanel_->setVisible(sourceButton_->isChecked());
    timelineButton_->setChecked(
        settings.value(QStringLiteral("CppGui/timelinePanelVisible"), true).toBool());
    timelinePanel_->setVisible(timelineButton_->isChecked());
    const int rightPage = qBound(
        0, settings.value(QStringLiteral("CppGui/rightPanel"), 0).toInt(), 3);
    const QVector<RotatedButton *> rightButtons = {
        destinationButton_, renameButton_, jobCodeButton_, backupButton_};
    const bool rightVisible =
        settings.value(QStringLiteral("CppGui/rightPanelVisible"), true).toBool();
    for (int i = 0; i < rightButtons.size(); ++i)
        rightButtons.at(i)->setChecked(rightVisible && i == rightPage);
    rightStack_->setCurrentIndex(rightPage);
    rightStack_->setVisible(rightVisible);
    if (showCombo_)
        showCombo_->setCurrentIndex(
            qBound(0, settings.value(QStringLiteral("CppGui/showFilter"), 0).toInt(), 1));
    if (sortCombo_)
        sortCombo_->setCurrentIndex(
            settings.value(QStringLiteral("CppGui/sortColumn"), 0).toInt());
    if (sortOrderCombo_)
        sortOrderCombo_->setCurrentIndex(
            qBound(0, settings.value(QStringLiteral("CppGui/sortOrder"), 0).toInt(), 1));

    // Reconstruct download history from existing destination files if needed.
    {
        DownloadedSQL history;
        history.importExistingMedia(core_.prefs().photoDownloadFolder(),
                                    core_.prefs().videoDownloadFolder());
    }

    deviceTimer_ = new QTimer(this);
    deviceTimer_->setInterval(2500);
    connect(deviceTimer_, &QTimer::timeout, this, &MainWindow::refreshDevices);
    deviceTimer_->start();
    refreshDevices();

    // Restore "This Computer" state.
    const QString tcPath = core_.prefs().value(QStringLiteral("this_computer_path")).toString();
    sourcePanel_->setThisComputerPath(tcPath);
    sourcePanel_->setDevicesAutoDetection(core_.prefs().deviceAutodetection());
    if (core_.prefs().thisComputerSource() && QFileInfo(tcPath).isDir()) {
        sourcePanel_->setThisComputerChecked(true);
        onThisComputerToggled(true, tcPath);
    }

    progressLabel_->setText(tr("Ready"));
    updateSourceButtonLabel();
    updateSelectionSummary();

    // Startup dialogs mirroring raphodo/rapid.py: Tip of the Day, survey prompt, update check.
    if (core_.prefs().value(QStringLiteral("did_you_know_on_startup")).toBool()) {
        QTimer::singleShot(250, this, [this]() {
            if (!shuttingDown_)
                showDidYouKnow();
        });
    }
    scheduleSurveyPrompt();
    launchVersionCheck(true);
    QTimer::singleShot(350, this, [this]() {
        if (!shuttingDown_)
            checkMissingLibraries();
    });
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
    auto *vertical = new QVBoxLayout(central);
    vertical->setContentsMargins(0, 0, 0, 0);
    vertical->setSpacing(0);

    // ----- Top bar ---------------------------------------------------------
    auto *topBar = new QWidget(central);
    topBar->setFixedHeight(56);
    auto *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(0, 0, 8, 0);
    topLayout->setSpacing(8);

    sourceButton_ = new QPushButton(topBar);
    sourceButton_->setCheckable(true);
    sourceButton_->setChecked(true);
    sourceButton_->setFlat(true);
    sourceButton_->setCursor(Qt::PointingHandCursor);
    sourceButton_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Maximum);
    QFont sourceFont = sourceButton_->font();
    sourceFont.setPointSize(sourceFont.pointSize() + 8);
    sourceButton_->setFont(sourceFont);
    sourceButton_->setIconSize(QSize(sourceFont.pointSize() + 10, sourceFont.pointSize() + 10));
    sourceButton_->setText(tr(" Select Source"));
    topLayout->addWidget(sourceButton_, 0, Qt::AlignVCenter);
    topLayout->addStretch(1);

    downloadButton_ = new QPushButton(tr("Download"), topBar);
    downloadButton_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Maximum);
    downloadButton_->setCursor(Qt::PointingHandCursor);
    downloadButton_->setDefault(true);
    rpd::polishDownloadButton(downloadButton_);
    topLayout->addWidget(downloadButton_, 0, Qt::AlignVCenter);

    menuButton_ = new QToolButton(topBar);
    menuButton_->setPopupMode(QToolButton::InstantPopup);
    menuButton_->setAutoRaise(true);
    menuButton_->setCursor(Qt::PointingHandCursor);
    menuButton_->setFixedSize(24, 24);
    menuButton_->setIconSize(QSize(20, 20));
    topLayout->addWidget(menuButton_, 0, Qt::AlignVCenter);
    vertical->addWidget(topBar);

    // ----- Central row -----------------------------------------------------
    auto *centralLayout = new QHBoxLayout;
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(6);

    auto *leftBar = new QWidget(central);
    leftBar->setFixedWidth(29);
    auto *leftBarLayout = new QVBoxLayout(leftBar);
    leftBarLayout->setContentsMargins(0, 0, 0, 0);
    leftBarLayout->setSpacing(0);
    timelineButton_ = new RotatedButton(tr("Timeline"), RotatedButton::LeftSide, leftBar);
    timelineButton_->setChecked(true);
    leftBarLayout->addWidget(timelineButton_);
    leftBarLayout->addStretch(100);
    centralLayout->addWidget(leftBar);

    centerSplitter_ = new QSplitter(Qt::Horizontal, central);
    centerSplitter_->setHandleWidth(4);
    centerSplitter_->setChildrenCollapsible(false);

    auto *leftContainer = new QWidget(centerSplitter_);
    leftContainer->setMinimumWidth(232);
    auto *leftContainerLayout = new QVBoxLayout(leftContainer);
    leftContainerLayout->setContentsMargins(0, 0, 0, 0);
    leftContainerLayout->setSpacing(0);
    leftSplitter_ = new QSplitter(Qt::Vertical, leftContainer);
    leftSplitter_->setHandleWidth(4);
    leftSplitter_->setChildrenCollapsible(false);
    sourcePanel_ = new SourcePanel(leftSplitter_);
    timelinePanel_ = new TimelinePanel(core_.prefs(), leftSplitter_);
    leftSplitter_->addWidget(sourcePanel_);
    leftSplitter_->addWidget(timelinePanel_);
    leftSplitter_->setStretchFactor(0, 0);
    leftSplitter_->setStretchFactor(1, 1);
    leftSplitter_->setSizes({306, 326});
    leftContainerLayout->addWidget(leftSplitter_);
    centerSplitter_->addWidget(leftContainer);

    grid_ = new QListWidget(centerSplitter_);
    grid_->setObjectName(QStringLiteral("thumbnailView"));
    grid_->setViewMode(QListView::IconMode);
    grid_->setFlow(QListView::LeftToRight);
    grid_->setWrapping(true);
    grid_->setIconSize(QSize(160, 160));
    grid_->setGridSize(QSize(190, 209));
    grid_->setSpacing(0);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setMovement(QListView::Static);
    grid_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    grid_->setUniformItemSizes(true);
    grid_->setWordWrap(false);
    grid_->setFrameShape(QFrame::StyledPanel);
    grid_->setFrameShadow(QFrame::Plain);
    grid_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    grid_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    grid_->setItemDelegate(new ThumbnailDelegate(grid_));
    grid_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(grid_, &QListWidget::customContextMenuRequested, this,
            &MainWindow::onGridContextMenu);
    centerSplitter_->addWidget(grid_);

    rightStack_ = new QStackedWidget(centerSplitter_);
    rightStack_->setMinimumWidth(232);
    destinationPanel_ = new DestinationPanel(core_.prefs(), rightStack_);
    renamePanel_ = new RenamePanel(core_.prefs(), rightStack_);
    jobCodePanel_ = new JobCodePanel(core_.prefs(), rightStack_);
    backupPanel_ = new BackupPanel(core_.prefs(), rightStack_);
    auto makeScrollPage = [this](QWidget *page, bool verticalAlwaysOn = false) -> QScrollArea * {
        page->setAutoFillBackground(true);
        page->setBackgroundRole(QPalette::Window);
        auto *scroll = new QScrollArea(rightStack_);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        scroll->setVerticalScrollBarPolicy(verticalAlwaysOn ? Qt::ScrollBarAlwaysOn
                                                            : Qt::ScrollBarAsNeeded);
        scroll->horizontalScrollBar()->setFixedHeight(15);
        scroll->setWidget(page);
        return scroll;
    };
    rightStack_->addWidget(destinationPanel_);
    rightStack_->addWidget(makeScrollPage(renamePanel_));
    rightStack_->addWidget(makeScrollPage(jobCodePanel_));
    rightStack_->addWidget(makeScrollPage(backupPanel_, true));
    centerSplitter_->addWidget(rightStack_);

    centerSplitter_->setStretchFactor(0, 0);
    centerSplitter_->setStretchFactor(1, 1);
    centerSplitter_->setStretchFactor(2, 0);
    const int centerWidth = qMax(220, width() - 542);
    centerSplitter_->setSizes({232, centerWidth, 232});
    centralLayout->addWidget(centerSplitter_, 1);

    auto *rightBar = new QWidget(central);
    rightBar->setFixedWidth(29);
    auto *rightBarLayout = new QVBoxLayout(rightBar);
    rightBarLayout->setContentsMargins(0, 0, 0, 0);
    rightBarLayout->setSpacing(6);
    destinationButton_ = new RotatedButton(tr("Destination"), RotatedButton::RightSide, rightBar);
    renameButton_ = new RotatedButton(tr("Rename"), RotatedButton::RightSide, rightBar);
    jobCodeButton_ = new RotatedButton(tr("Job Code"), RotatedButton::RightSide, rightBar);
    backupButton_ = new RotatedButton(tr("Back Up"), RotatedButton::RightSide, rightBar);
    destinationButton_->setChecked(true);
    rightBarLayout->addWidget(destinationButton_);
    rightBarLayout->addWidget(renameButton_);
    rightBarLayout->addWidget(jobCodeButton_);
    rightBarLayout->addWidget(backupButton_);
    rightBarLayout->addStretch(100);
    centralLayout->addWidget(rightBar);

    vertical->addLayout(centralLayout, 1);

    // ----- Bottom thumbnail controls --------------------------------------
    auto *thumbControl = new QWidget(central);
    thumbControl->setFixedHeight(47);
    auto *controls = new QHBoxLayout(thumbControl);
    const int fontHeight = QFontMetrics(QFont()).height();
    const int hmargin = 29 + 6;
    const int vmargin = fontHeight / 2;
    controls->setContentsMargins(hmargin, vmargin + 2, hmargin, qMax(0, vmargin - 2));
    controls->setSpacing(6);
    QFont smallFont = QApplication::font();
    smallFont.setPointSize(qMax(5, smallFont.pointSize() - 2));

    auto makeSmallLabel = [&](const QString &text) {
        auto *label = new QLabel(text, thumbControl);
        label->setFont(smallFont);
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        return label;
    };
    QLabel *showLabel = makeSmallLabel(tr("Show:"));
    showCombo_ = new ChevronCombo(false, thumbControl);
    showCombo_->addItem(tr("All"));
    showCombo_->addItem(tr("New"));
    showCombo_->setFont(smallFont);
    QLabel *sortLabel = makeSmallLabel(tr("Sort:"));
    sortCombo_ = new ChevronCombo(false, thumbControl);
    sortCombo_->addItems({tr("Modification Time"), tr("Checked State"), tr("Filename"),
                          tr("Extension"), tr("File Type"), tr("Device")});
    sortCombo_->setFont(smallFont);
    sortOrderCombo_ = new ChevronCombo(false, thumbControl);
    sortOrderCombo_->addItems({tr("Ascending"), tr("Descending")});
    sortOrderCombo_->setFont(smallFont);
    controls->addWidget(showLabel);
    controls->addWidget(showCombo_);
    controls->addSpacing(fontHeight * 2);
    controls->addWidget(sortLabel);
    controls->addWidget(sortCombo_);
    controls->addWidget(sortOrderCombo_);
    controls->addStretch(1);

    QLabel *checkAllLabel = makeSmallLabel(tr("Select All:"));
    photosCheck_ = new QCheckBox(tr("Photos") + QStringLiteral(" "), thumbControl);
    videosCheck_ = new QCheckBox(tr("Videos"), thumbControl);
    const QString checkStyle = QStringLiteral("QCheckBox { border: none; outline: none; spacing: %1px; }")
                                   .arg(qMax(1, 6 / 2));
    photosCheck_->setStyleSheet(checkStyle);
    videosCheck_->setStyleSheet(checkStyle);
    photosCheck_->setFont(smallFont);
    videosCheck_->setFont(smallFont);
    controls->addWidget(checkAllLabel);
    controls->addWidget(photosCheck_);
    controls->addWidget(videosCheck_);
    vertical->addWidget(thumbControl);

    setCentralWidget(central);

    // ----- Status bar ------------------------------------------------------
    setStatusBar(new RpdStatusBar(this));
    statusBar()->setFixedHeight(30);
    errorButton_ = new QPushButton(tr("Errors: 0"), this);
    errorButton_->setFlat(true);
    errorButton_->setCursor(Qt::PointingHandCursor);
    errorButton_->setStyleSheet(
        QStringLiteral("QPushButton { border: none; background: transparent; padding: 1px 6px; }"));
    errorButton_->setToolTip(tr("Open the error log"));
    errorButton_->setVisible(false);
    connect(errorButton_, &QPushButton::clicked, this, &MainWindow::showErrorLog);
    statusBar()->addPermanentWidget(errorButton_);
    progressBar_ = new QProgressBar(this);
    progressBar_->setObjectName(QStringLiteral("statusProgress"));
    progressBar_->setMaximumWidth(fontHeight * 9);
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
    progressBar_->setFixedHeight(25);
    progressBar_->setTextVisible(false);
    statusBar()->addPermanentWidget(progressBar_, 1);
    if (auto *rpdBar = static_cast<RpdStatusBar *>(statusBar()))
        rpdBar->setProgressWidget(progressBar_);

    progressLabel_ = new QLabel(this);
    progressLabel_->hide();
    selectionLabel_ = new QLabel(this);
    selectionLabel_->hide();
    cancelButton_ = new QPushButton(tr("Cancel"), this);
    cancelButton_->hide();

    // Connections
    connect(sourceButton_, &QPushButton::toggled, this, [this](bool on) {
        if (sourcePanel_)
            sourcePanel_->setVisible(on);
    });
    connect(timelineButton_, &QPushButton::toggled, this, [this](bool on) {
        if (timelinePanel_)
            timelinePanel_->setVisible(on);
    });
    auto wireRightButton = [this](RotatedButton *button, int index) {
        connect(button, &QPushButton::clicked, this, [this, button, index](bool checked) {
            if (checked) {
                for (RotatedButton *other : {destinationButton_, renameButton_, jobCodeButton_,
                                             backupButton_}) {
                    if (other != button)
                        other->setChecked(false);
                }
                rightStack_->setCurrentIndex(index);
                rightStack_->setVisible(true);
            } else {
                rightStack_->setVisible(false);
            }
        });
    };
    wireRightButton(destinationButton_, 0);
    wireRightButton(renameButton_, 1);
    wireRightButton(jobCodeButton_, 2);
    wireRightButton(backupButton_, 3);

    connect(showCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { applyGridFilter(); });
    connect(sortCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { applyGridSort(); });
    connect(sortOrderCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { applyGridSort(); });
    connect(photosCheck_, &QCheckBox::toggled, this,
            [this](bool on) { selectAllType(FileKind::Photo, on); });
    connect(videosCheck_, &QCheckBox::toggled, this,
            [this](bool on) { selectAllType(FileKind::Video, on); });
    connect(downloadButton_, &QPushButton::clicked, this, &MainWindow::onDownloadButtonClicked);
    connect(cancelButton_, &QPushButton::clicked, this, &MainWindow::cancelDownload);
    connect(grid_, &QListWidget::itemChanged, this, [this](QListWidgetItem *) {
        if (!updatingGrid_) {
            updateSelectionSummary();
            updateFoldersPreview();
        }
    });
    connect(grid_, &QListWidget::itemSelectionChanged, this, [this]() {
        if (jobCodePanel_)
            jobCodePanel_->setFileSelectionAvailable(!grid_->selectedItems().isEmpty());
    });

    connect(destinationPanel_, &DestinationPanel::preferencesChanged, this,
            &MainWindow::onPreferencesChanged);
    connect(renamePanel_, &RenamePanel::preferencesChanged, this,
            &MainWindow::onPreferencesChanged);
    connect(backupPanel_, &BackupPanel::preferencesChanged, this,
            &MainWindow::onPreferencesChanged);
    connect(jobCodePanel_, &JobCodePanel::jobCodeChanged, this,
            [this](const QString &) { onPreferencesChanged(); });
    connect(sourcePanel_, &SourcePanel::deviceToggled, this, &MainWindow::onDeviceToggled);
    connect(sourcePanel_, &SourcePanel::thisComputerToggled, this,
            &MainWindow::onThisComputerToggled);
    connect(sourcePanel_, &SourcePanel::devicesAutoDetectionToggled, this, [this](bool on) {
        core_.prefs().setValue(QStringLiteral("device_autodetection"), on);
        core_.prefs().sync();
        refreshDevices();
    });
    connect(timelinePanel_, &TimelinePanel::filesSelected, this,
            &MainWindow::onTimelineFilesSelected);
    connect(sourcePanel_, &SourcePanel::deviceSelected, this, &MainWindow::onDeviceSelected);
    connect(sourcePanel_, &SourcePanel::showSystemFoldersToggled, this,
            &MainWindow::handleShowSystemFolders);
    connect(sourcePanel_, &SourcePanel::deviceIgnoreRequested, this,
            &MainWindow::handleDeviceIgnore);
    connect(sourcePanel_, &SourcePanel::deviceRescanRequested, this,
            &MainWindow::handleDeviceRescan);
    connect(destinationPanel_, &DestinationPanel::showSystemFoldersToggled, this,
            &MainWindow::handleShowSystemFolders);
    connect(jobCodePanel_, &JobCodePanel::jobCodeApplied, this,
            [this](const QString &code) {
                applyJobCodeToSelection(code);
                updateFoldersPreview();
                updateSelectionSummary();
            });
}

void MainWindow::setupMenus()
{
    auto *menu = new QMenu(this);
    QAction *downloadAct = menu->addAction(tr("Download"), this, &MainWindow::onDownloadButtonClicked);
    downloadAct->setObjectName(QStringLiteral("downloadAct"));
    downloadAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return));
    QAction *cancelAct = menu->addAction(tr("Cancel Download"), this, &MainWindow::cancelDownload);
    cancelAct->setObjectName(QStringLiteral("cancelDownloadAct"));
    cancelAct->setVisible(false);
    QAction *prefsAct = menu->addAction(tr("Preferences..."),
                                        QKeySequence(Qt::CTRL | Qt::Key_P), this,
                                        &MainWindow::showPreferences);
    prefsAct->setObjectName(QStringLiteral("preferencesAct"));
    if (Wsl::isWsl2()) {
        QAction *wslAct = menu->addAction(tr("Windows &Drives..."),
                                         QKeySequence(Qt::CTRL | Qt::Key_D), this,
                                         &MainWindow::showWslDrivesDialog);
        wslAct->setObjectName(QStringLiteral("wslDrivesAct"));
        wslDrivesAction_ = wslAct;
    }
    menu->addSeparator();
    menu->addAction(tr("Error Log..."), this, &MainWindow::showErrorLog);
    menu->addAction(tr("Clear Completed Downloads"), this, &MainWindow::clearCompletedDownloads);
    menu->addSeparator();
    menu->addAction(tr("Get Help Online..."), QKeySequence(Qt::Key_F1), this, &MainWindow::openHelp);
    menu->addAction(tr("Tip of the Day..."), this, &MainWindow::showDidYouKnow);
    menu->addAction(tr("Check for Updates..."), this, &MainWindow::checkForUpdates);
    menu->addAction(tr("Report a Problem..."), this, &MainWindow::reportProblem);
    menu->addAction(tr("Make a Donation..."), this, &MainWindow::openDonate);
    menu->addAction(tr("Translate this Application..."), this, &MainWindow::openTranslate);
    menu->addAction(tr("About"), this, &MainWindow::showAbout);
    menu->addSeparator();
    menu->addAction(tr("Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q), this, [this]() { close(); });
    for (QAction *action : menu->actions()) {
        if (!action->isSeparator())
            addAction(action);
    }
    if (menuButton_)
        menuButton_->setMenu(menu);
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
    if (downloading_ || shuttingDown_ || anyScanning())
        return;

#if defined(Q_OS_LINUX)
    if (core_.prefs().value(QStringLiteral("auto_mount")).toBool())
        autoMountRemovableVolumes();
    if (Wsl::isWsl2()
        && core_.prefs().value(QStringLiteral("wsl_automount_removable_drives")).toBool()) {
        autoMountWslDrives();
    }
#endif

    QVector<DeviceInfo> found =
        core_.prefs().deviceAutodetection() ? core_.discoverDevices() : QVector<DeviceInfo>{};
    {
        QVector<DeviceInfo> filtered;
        filtered.reserve(found.size());
        for (const DeviceInfo &info : found) {
            if (!temporarilyIgnoredUris_.contains(info.uri))
                filtered.push_back(info);
        }
        found = std::move(filtered);
    }
    for (DeviceInfo &info : found) {
        if (SourceEntry *s = findSource(info.uri)) {
            if (info.capacityBytes <= 0 && s->info.capacityBytes > 0) {
                info.capacityBytes = s->info.capacityBytes;
                info.freeBytes = s->info.freeBytes;
            }
        }
    }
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

    // Add new devices and automatically start scanning them, like the original app.
    QVector<QString> newUris;
    for (const DeviceInfo &info : found) {
        if (!sourceIndex_.contains(info.uri)) {
            SourceEntry entry;
            entry.info = info;
            entry.checked = true;
            sources_.append(entry);
            newUris.append(info.uri);
            sourcePanel_->setDeviceChecked(info.uri, true);
        } else {
            SourceEntry *s = findSource(info.uri);
            if (s)
                s->info = info;
        }
    }
    rebuildSourceIndex();
    sourcePanel_->setDevices(found);
    if (!newUris.isEmpty() && initialDeviceRefreshDone_)
        handleCompletedDownloadsOnNewDevice();
    // setDevices() resets card storage from discover() which lacks per-scan counts;
    // restore scanned file/count statistics for devices that have already been scanned.
    for (const SourceEntry &source : sources_) {
        if (source.info.uri == thisComputerUri_)
            continue;
        if (source.info.capacityBytes > 0 && source.scan.ok()
            && (source.scan.photoCount > 0 || source.scan.videoCount > 0)) {
            sourcePanel_->setDeviceStorage(source.info.uri, source.info.capacityBytes,
                                           source.info.freeBytes, source.scan.photoCount,
                                           source.scan.photoSize, source.scan.videoCount,
                                           source.scan.videoSize);
        }
    }
    for (const QString &uri : newUris) {
        if (SourceEntry *entry = findSource(uri))
            entry->checked = true;
        startScanForSource(uri);
    }
    updateSourceButtonLabel();
    updateSelectionSummary();
    initialDeviceRefreshDone_ = true;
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
        sourcePanel_->setDeviceBusy(uri, false);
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
            sourcePanel_->setThisComputerBusy(false);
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
    updateSourceButtonLabel();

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
    updateSourceButtonLabel();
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
    if (uri == thisComputerUri_)
        sourcePanel_->setThisComputerBusy(true);
    else {
        sourcePanel_->setDeviceStatus(uri, QString());
        sourcePanel_->setDeviceBusy(uri, true);
    }
    updateStatusAndProgress();

    const bool readMetadata = source->info.kind == DeviceKind::Volume
                              || source->info.uri.startsWith(QLatin1String("ios://"));
    QThread *thread = QThread::create([this, uri, opts, cancelFlag, readMetadata]() {
        AppCore workerCore(opts);
        ScanResult result = workerCore.scan(uri, readMetadata, *cancelFlag);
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
    if (uri == thisComputerUri_)
        sourcePanel_->setThisComputerBusy(false);
    else
        sourcePanel_->setDeviceBusy(uri, false);

    if (result.cancelled) {
        if (uri != thisComputerUri_)
            sourcePanel_->setDeviceStatus(uri, QString());
        updateStatusAndProgress();
        return;
    }
    if (!result.error.isEmpty()) {
        if (uri != thisComputerUri_)
            sourcePanel_->setDeviceStatus(uri, tr("Scan failed"));
        appendLog(tr("Scan failed for %1: %2").arg(source->info.displayName, result.error));
        updateStatusAndProgress();
        return;
    }

    for (const QString &path : result.unhandledFiles) {
        appendLog(tr("Encountered unhandled file %1. It will not be downloaded.").arg(path));
    }
    for (const QString &path : result.zeroLengthFiles) {
        appendLog(tr("Zero length file %1 will not be downloaded.").arg(path));
    }
    if (result.capacityBytes > 0) {
        source->info.capacityBytes = result.capacityBytes;
        source->info.freeBytes = result.freeBytes;
    }
    if (uri != thisComputerUri_) {
        if (result.capacityBytes > 0) {
            sourcePanel_->setDeviceStorage(uri, result.capacityBytes, result.freeBytes,
                                           result.photoCount, result.photoSize,
                                           result.videoCount, result.videoSize);
            sourcePanel_->setDeviceStatus(uri, QString());
        } else {
            sourcePanel_->setDeviceStatus(uri, tr("%1 photos, %2 videos")
                                                   .arg(result.photoCount)
                                                   .arg(result.videoCount));
        }
    } else {
        sourcePanel_->setDeviceStatus(uri, QString());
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

    // Mirror rapid.py scanFilesReceived(): use real scanned files for rename/subfolder examples.
    const ScannedFile *photoSample = nullptr;
    const ScannedFile *videoSample = nullptr;
    for (const ScannedFile &sf : scan.files) {
        if (sf.file.kind == FileKind::Video) {
            if (!videoSample)
                videoSample = &sf;
        } else if (!photoSample) {
            photoSample = &sf;
        }
        if (photoSample && videoSample)
            break;
    }
    if (photoSample) {
        const NameGenerator::Input sample = sampleInputFromScan(*photoSample, core_.prefs());
        if (renamePanel_)
            renamePanel_->setSample(FileKind::Photo, sample);
        if (destinationPanel_)
            destinationPanel_->setSample(FileKind::Photo, sample);
    }
    if (videoSample) {
        const NameGenerator::Input sample = sampleInputFromScan(*videoSample, core_.prefs());
        if (renamePanel_)
            renamePanel_->setSample(FileKind::Video, sample);
        if (destinationPanel_)
            destinationPanel_->setSample(FileKind::Video, sample);
    }

    updatingGrid_ = true;
    QVector<ThumbJob> jobs;
    const SourceEntry *scanSource = findSource(uri);
    const bool remoteSource = scanSource && scanSource->info.kind != DeviceKind::Volume;
    for (const ScannedFile &sf : scan.files) {
        GridEntry entry;
        entry.sourceUri = uri;
        entry.file = sf;
        entry.item = new QListWidgetItem(sf.file.name);
        entry.item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        entry.item->setSizeHint(QSize(182, 201));
        entry.item->setData(Qt::CheckStateRole,
                            sf.previouslyDownloaded ? Qt::Unchecked : Qt::Checked);
        const QString ext = extractExtension(sf.file.name);
        entry.item->setData(Qt::UserRole + 12, ext.toUpper());
        entry.item->setData(Qt::UserRole + 13,
                            static_cast<int>(extensionType(ext)));
        entry.item->setData(Qt::UserRole + 10, false);
        entry.item->setData(Qt::UserRole + 11, false);
        entry.item->setData(Qt::UserRole + 14, sf.previouslyDownloaded);
        entry.item->setData(rpd::JobCodeRole, sf.jobCode);
        entry.item->setData(rpd::AudioRole, sf.file.audio.has_value());
        const QString placeholder = sf.file.kind == FileKind::Video
                                        ? QStringLiteral(":/assets/thumbnail/video.svg")
                                        : QStringLiteral(":/assets/thumbnail/photo.svg");
        entry.item->setIcon(QIcon(placeholder));

        QStringList tip;
        tip << tr("Path: %1").arg(sf.file.sourcePath())
            << tr("Size: %1").arg(formatSize(sf.file.size))
            << tr("Captured: %1").arg(sf.dateTime.toString(Qt::ISODate));
        if (sf.metadata.cameraModel.size())
            tip << tr("Camera: %1").arg(sf.metadata.cameraModel);
        if (sf.previouslyDownloaded)
            tip << tr("Previously downloaded: %1").arg(sf.previousDownloadName);
        entry.item->setToolTip(tip.join(QLatin1Char('\n')));

        const int index = gridEntries_.size();
        gridEntries_.push_back(entry);
        gridIndexByKey_.insert(gridKey(uri, sf.file.sourcePath()), index);
        entry.item->setData(Qt::UserRole, index);
        grid_->addItem(entry.item);

        // Local files can be thumbnailed immediately; remote camera files fetch previews.
        if (QFileInfo::exists(sf.file.id)) {
            ThumbJob job;
            job.sourceUri = uri;
            job.sourcePath = sf.file.sourcePath();
            job.localPath = sf.file.id;
            job.kind = sf.file.kind;
            job.size = sf.file.size;
            job.mtime = sf.file.mtime;
            jobs.append(job);
        } else if (remoteSource && !sf.file.id.isEmpty()) {
            ThumbJob job;
            job.sourceUri = uri;
            job.sourcePath = sf.file.sourcePath();
            job.kind = sf.file.kind;
            job.size = sf.file.size;
            job.mtime = sf.file.mtime;
            job.remote = true;
            job.remoteFile = sf.file;
            jobs.append(job);
        }
    }
    updatingGrid_ = false;

    applyGridFilter();
    applyGridSort();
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
    if (jobs.isEmpty())
        return;
    const AppCore::Options opts = options_;
    std::shared_ptr<std::atomic_bool> shutdown = shutdownFlag_;

    for (const ThumbJob &job : jobs) {
        thumbTotalBySource_[job.sourceUri] += 1;
        if (!thumbDoneBySource_.contains(job.sourceUri))
            thumbDoneBySource_[job.sourceUri] = 0;
    }
    updateStatusAndProgress();

    QSet<QString> sourcesInBatch;
    for (const ThumbJob &job : jobs)
        sourcesInBatch.insert(job.sourceUri);

    const bool remoteBatch = jobs.first().remote;

    auto finishSources = [this, sourcesInBatch]() {
        for (const QString &uri : sourcesInBatch) {
            QMetaObject::invokeMethod(
                this, [this, uri]() { onThumbnailsFinished(uri); }, Qt::QueuedConnection);
        }
    };

    if (remoteBatch) {
        QThread *thread = QThread::create([this, jobs, opts, shutdown]() {
            const QString cacheDir =
                QDir(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation))
                    .filePath(QStringLiteral("rapid-photo-downloader/camera-thumbnails"));
            QDir().mkpath(cacheDir);
            auto cachePathFor = [&cacheDir](const ThumbJob &job) {
                // Use the stable device path rather than backend IDs (iOS pointer handles
                // and WPD object IDs can change between sessions).
                const QByteArray key =
                    (job.remoteFile.sourcePath() + QLatin1Char('|') + QString::number(job.size)
                     + QLatin1Char('|') + QString::number(job.mtime.toSecsSinceEpoch()))
                        .toUtf8();
                return QDir(cacheDir).filePath(
                    QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Md5)
                                            .toHex())
                    + QStringLiteral(".jpg"));
            };
            Result<std::unique_ptr<DeviceSource>> opened =
                openDevice(jobs.first().sourceUri);
            DeviceSource *device = opened.ok() ? opened.value->get() : nullptr;
            QVector<ThumbJob> resolvedJobs = jobs;
            if (device) {
                std::unique_ptr<Preferences> prefs =
                    opts.preferencesIni.isEmpty()
                        ? std::make_unique<Preferences>()
                        : std::make_unique<Preferences>(opts.preferencesIni);
                ScanOptions scanOptions = Scanner::scanOptionsFromPreferences(*prefs);
                scanOptions.ignoreOtherPhotoTypes = opts.ignoreOtherPhotoTypes;
                QVector<DeviceFile> remoteFiles;
                remoteFiles.reserve(resolvedJobs.size());
                for (const ThumbJob &job : resolvedJobs)
                    remoteFiles.push_back(job.remoteFile);
                auto relocated = device->relocateFiles(remoteFiles, scanOptions, *shutdown);
                if (relocated.ok()) {
                    for (qsizetype i = 0; i < resolvedJobs.size(); ++i)
                        resolvedJobs[i].remoteFile = relocated.value->at(i);
                }
            }
            for (const ThumbJob &job : resolvedJobs) {
                if (shutdown->load())
                    break;
                QImage image(cachePathFor(job));
                const QString cachePath = cachePathFor(job);
                if (image.isNull() && device) {
                    const Result<QByteArray> data =
                        device->thumbnailData(job.remoteFile, *shutdown);
                    if (data.ok() && !data.value->isEmpty())
                        image = QImage::fromData(*data.value);
                    if (!image.isNull()) {
                        if (image.width() > 160 || image.height() > 160)
                            image = image.scaled(QSize(160, 160), Qt::KeepAspectRatio,
                                                 Qt::SmoothTransformation);
                        image.save(cachePath, "JPG", 85);
                    }
                }
                if (!image.isNull()) {
                    QMetaObject::invokeMethod(
                        this,
                        [this, uri = job.sourceUri, path = job.sourcePath, image]() {
                            applyThumbnail(uri, path, image);
                        },
                        Qt::QueuedConnection);
                }
                QMetaObject::invokeMethod(
                    this, [this, uri = job.sourceUri]() { onThumbnailProgress(uri); },
                    Qt::QueuedConnection);
            }
        });
        connect(thread, &QThread::finished, this, [finishSources]() { finishSources(); });
        trackThread(thread);
        return;
    }

    auto runLocalSubset = [this, opts, shutdown](const QVector<ThumbJob> &subset) {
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
        to.forceExifTool = prefs->value(QStringLiteral("force_exiftool")).toBool();

        for (const ThumbJob &job : subset) {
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
            QMetaObject::invokeMethod(
                this, [this, uri = job.sourceUri]() { onThumbnailProgress(uri); },
                Qt::QueuedConnection);
        }
    };

    int configuredCores = qMax(1, core_.prefs().maxCpuCores());
    const int ideal = QThread::idealThreadCount();
    if (ideal > 0)
        configuredCores = qMin(configuredCores, ideal);
    const int workerCount = qBound(1, configuredCores, static_cast<int>(jobs.size()));
    if (workerCount <= 1) {
        QThread *thread = QThread::create([runLocalSubset, jobs, finishSources]() {
            runLocalSubset(jobs);
            finishSources();
        });
        trackThread(thread);
        return;
    }

    auto remaining = std::make_shared<std::atomic<int>>(workerCount);
    for (int worker = 0; worker < workerCount; ++worker) {
        QVector<ThumbJob> subset;
        for (int i = worker; i < jobs.size(); i += workerCount)
            subset.push_back(jobs.at(i));
        QThread *thread = QThread::create(
            [runLocalSubset, subset, remaining, finishSources]() {
                runLocalSubset(subset);
                if (remaining->fetch_sub(1, std::memory_order_acq_rel) == 1)
                    finishSources();
            });
        trackThread(thread);
    }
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
    QImage thumb = image;
    if (thumb.width() > 160 || thumb.height() > 160)
        thumb = thumb.scaled(QSize(160, 160), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    item->setIcon(QIcon(QPixmap::fromImage(thumb)));
}

void MainWindow::selectAll()
{
    updatingGrid_ = true;
    for (GridEntry &entry : gridEntries_) {
        if (!entry.item->isHidden() && !entry.downloaded)
            entry.item->setData(Qt::CheckStateRole, Qt::Checked);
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
            entry.item->setData(Qt::CheckStateRole, Qt::Unchecked);
    }
    updatingGrid_ = false;
    updateSelectionSummary();
    updateFoldersPreview();
}

void MainWindow::selectAllType(FileKind kind, bool select)
{
    bool changed = false;
    updatingGrid_ = true;
    for (GridEntry &entry : gridEntries_) {
        if (!entry.item || entry.item->isHidden() || entry.downloaded)
            continue;
        if (entry.file.file.kind != kind)
            continue;
        const Qt::CheckState wanted = select ? Qt::Checked : Qt::Unchecked;
        if (entry.item->data(Qt::CheckStateRole).toInt() != wanted) {
            entry.item->setData(Qt::CheckStateRole, wanted);
            changed = true;
        }
    }
    updatingGrid_ = false;
    if (changed) {
        updateSelectionSummary();
        updateFoldersPreview();
    }
}

void MainWindow::applyGridFilter()
{
    if (!showCombo_)
        return;
    const bool newOnly = showCombo_->currentIndex() == 1;
    const bool prev = updatingGrid_;
    updatingGrid_ = true;
    for (GridEntry &entry : gridEntries_) {
        if (!entry.item)
            continue;
        entry.item->setHidden(newOnly && entry.file.previouslyDownloaded);
    }
    updatingGrid_ = prev;
    updateSelectionSummary();
    updateFoldersPreview();
}

void MainWindow::applyGridSort()
{
    if (!sortCombo_ || !sortOrderCombo_ || !grid_)
        return;
    const int sortIndex = sortCombo_->currentIndex();
    const bool descending = sortOrderCombo_->currentIndex() == 1;
    if (gridEntries_.isEmpty())
        return;

    auto checkState = [](const GridEntry &e) {
        return e.item ? e.item->data(Qt::CheckStateRole).toInt() : 0;
    };
    auto less = [sortIndex, &checkState](const GridEntry &a, const GridEntry &b) {
        switch (sortIndex) {
        case 1: // Checked State
            return checkState(a) < checkState(b);
        case 2: // Filename
            return QString::compare(a.file.file.name, b.file.file.name, Qt::CaseInsensitive) < 0;
        case 3: // Extension
            return QString::compare(extractExtension(a.file.file.name),
                                    extractExtension(b.file.file.name),
                                    Qt::CaseInsensitive)
                   < 0;
        case 4: // File Type
            return static_cast<int>(a.file.file.kind) < static_cast<int>(b.file.file.kind);
        case 5: // Device
            return QString::compare(a.sourceUri, b.sourceUri, Qt::CaseInsensitive) < 0;
        default: // Modification Time
            return a.file.file.mtime < b.file.file.mtime;
        }
    };

    QVector<GridEntry> sorted = gridEntries_;
    std::stable_sort(sorted.begin(), sorted.end(), [&](const GridEntry &a, const GridEntry &b) {
        return descending ? less(b, a) : less(a, b);
    });

    const bool prev = updatingGrid_;
    updatingGrid_ = true;
    gridEntries_ = sorted;
    gridIndexByKey_.clear();
    for (int i = 0; i < gridEntries_.size(); ++i) {
        GridEntry &entry = gridEntries_[i];
        if (!entry.item)
            continue;
        entry.item->setData(Qt::UserRole, i);
        gridIndexByKey_.insert(gridKey(entry.sourceUri, entry.file.file.sourcePath()), i);
    }
    // Reorder items in the widget to match.
    while (grid_->count() > 0)
        grid_->takeItem(0);
    for (GridEntry &entry : gridEntries_) {
        if (entry.item)
            grid_->addItem(entry.item);
    }
    updatingGrid_ = prev;
}

void MainWindow::setStatusMessage(const QString &message, int timeout)
{
    if (auto *bar = static_cast<RpdStatusBar *>(statusBar()))
        bar->showMessage(message, timeout);
}

QString MainWindow::sourceDisplayName(const QString &uri)
{
    if (uri == thisComputerUri_) {
        const QString path = core_.prefs().value(QStringLiteral("this_computer_path")).toString();
        const QString name = QFileInfo(path).fileName();
        return name.isEmpty() ? tr("This Computer") : name;
    }
    for (const SourceEntry &source : sources_) {
        if (source.info.uri == uri && !source.info.displayName.isEmpty())
            return source.info.displayName;
    }
    return tr("device");
}

bool MainWindow::anyScanning() const
{
    for (const SourceEntry &source : sources_) {
        if (source.checked && source.scanning)
            return true;
    }
    return false;
}

void MainWindow::updateProgressIndicator()
{
    if (!progressBar_)
        return;
    if (downloading_) {
        progressBar_->setRange(0, 100);
        return;
    }
    int total = 0;
    int done = 0;
    for (auto it = thumbTotalBySource_.constBegin(); it != thumbTotalBySource_.constEnd(); ++it) {
        total += it.value();
        done += thumbDoneBySource_.value(it.key(), 0);
    }
    if (total > 0) {
        if (progressBar_->maximum() != total)
            progressBar_->setRange(0, total);
        progressBar_->setValue(qMin(done, total));
        return;
    }
    if (anyScanning()) {
        progressBar_->setRange(0, 0);
        return;
    }
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
}

void MainWindow::updateStatusAndProgress()
{
    if (downloading_) {
        updateProgressIndicator();
        return;
    }
    QStringList scanningNames;
    for (const SourceEntry &source : sources_) {
        if (source.checked && source.scanning)
            scanningNames.append(sourceDisplayName(source.info.uri));
    }
    QStringList thumbNames;
    for (auto it = thumbTotalBySource_.constBegin(); it != thumbTotalBySource_.constEnd(); ++it) {
        if (it.value() > 0)
            thumbNames.append(sourceDisplayName(it.key()));
    }
    if (!thumbNames.isEmpty())
        setStatusMessage(tr("Generating thumbnails for %1").arg(joinDeviceNames(thumbNames)));
    else if (!scanningNames.isEmpty())
        setStatusMessage(tr("Scanning %1").arg(joinDeviceNames(scanningNames)));
    else
        setStatusMessage(markedSummaryText_);
    updateProgressIndicator();
}

void MainWindow::onThumbnailProgress(const QString &uri)
{
    if (!thumbTotalBySource_.contains(uri))
        return;
    thumbDoneBySource_[uri] = qMin(thumbDoneBySource_.value(uri, 0) + 1,
                                   thumbTotalBySource_.value(uri));
    updateProgressIndicator();
}

void MainWindow::onThumbnailsFinished(const QString &uri)
{
    thumbTotalBySource_.remove(uri);
    thumbDoneBySource_.remove(uri);
    updateStatusAndProgress();
}

void MainWindow::updateSourceButtonLabel()
{
    if (!sourceButton_)
        return;
    struct ActiveDevice {
        QString name;
        DeviceKind kind;
    };
    QVector<ActiveDevice> devices;
    QString computerName;
    const QString path = core_.prefs().value(QStringLiteral("this_computer_path")).toString();
    const bool computerActive =
        sourcePanel_->thisComputerChecked() || !thisComputerUri_.isEmpty();
    if (computerActive) {
        const QFileInfo fi(path);
        computerName = fi.fileName().isEmpty() ? path : fi.fileName();
    }
    for (const SourceEntry &source : sources_) {
        if (source.checked && source.info.uri != thisComputerUri_)
            devices.append({source.info.displayName, source.info.kind});
    }
    QString label = tr("Select Source");
    QString iconRes = QStringLiteral(":/assets/icons/folder.svg");
    const int total = devices.size() + (computerName.isEmpty() ? 0 : 1);
    if (total == 0) {
        iconRes = QStringLiteral(":/assets/icons/computer.svg");
    } else if (total == 1) {
        if (!computerName.isEmpty()) {
            label = computerName;
            iconRes = QStringLiteral(":/assets/icons/folder.svg");
        } else {
            const ActiveDevice &d = devices.first();
            label = d.name;
            if (d.kind == DeviceKind::Camera)
                iconRes = QStringLiteral(":/assets/icons/camera.svg");
            else if (d.kind == DeviceKind::Phone)
                iconRes = QStringLiteral(":/assets/icons/smartphone.svg");
            else
                iconRes = QStringLiteral(":/assets/icons/drive-removable-media.svg");
        }
    } else {
        if (!computerName.isEmpty()) {
            if (devices.size() == 1)
                label = tr("%1 + %2").arg(devices.first().name, computerName);
            else
                label = tr("%1 Devices + %2").arg(devices.size()).arg(computerName);
            iconRes = QStringLiteral(":/assets/icons/computer.svg");
        } else {
            bool allCameras = true;
            for (const ActiveDevice &d : devices) {
                if (d.kind == DeviceKind::Volume) {
                    allCameras = false;
                    break;
                }
            }
            label = allCameras ? tr("%1 Cameras").arg(devices.size())
                               : tr("%1 Devices").arg(devices.size());
            iconRes = allCameras ? QStringLiteral(":/assets/icons/camera.svg")
                                 : QStringLiteral(":/assets/icons/computer.svg");
        }
    }
    sourceButton_->setText(QStringLiteral(" ") + label);
    sourceButton_->setIcon(rpd::icon(iconRes, sourceButton_->iconSize(), this, false));
}

void MainWindow::updateSelectionSummary()
{
    int checkedPhotos = 0;
    int checkedVideos = 0;
    int available = 0;
    int hidden = 0;
    qint64 photoBytes = 0;
    qint64 videoBytes = 0;
    for (const GridEntry &entry : gridEntries_) {
        if (!entry.item)
            continue;
        if (entry.downloaded)
            continue;
        if (entry.item->isHidden()) {
            hidden++;
            continue;
        }
        available++;
        if (entry.item->data(Qt::CheckStateRole).toInt() == Qt::Checked) {
            if (entry.file.file.kind == FileKind::Video) {
                checkedVideos++;
                videoBytes += qMax<qint64>(0, entry.file.file.size);
            } else {
                checkedPhotos++;
                photoBytes += qMax<qint64>(0, entry.file.file.size);
            }
        }
    }
    available += hidden;
    const int checkedTotal = checkedPhotos + checkedVideos;
    QString status = tr("%1 of %2 photos and videos marked for download")
                         .arg(checkedTotal)
                         .arg(available);
    if (hidden > 0)
        status += tr(" (%1 hidden)").arg(hidden);
    if (available == 0)
        status.clear();
    if (selectionLabel_)
        selectionLabel_->setText(status);
    markedSummaryText_ = status;
    updateStatusAndProgress();

    if (sourcePanel_)
        sourcePanel_->setMarkedStats(checkedPhotos, photoBytes, checkedVideos, videoBytes);
    if (destinationPanel_)
        destinationPanel_->setMarkedStats(checkedPhotos, photoBytes, checkedVideos, videoBytes);
    if (backupPanel_)
        backupPanel_->setMarkedStats(checkedPhotos, photoBytes, checkedVideos, videoBytes);

    bool destinationsGood = true;
    const QString photoDest = core_.prefs().photoDownloadFolder();
    const QString videoDest = core_.prefs().videoDownloadFolder();
    if (checkedPhotos > 0 || checkedVideos > 0) {
        const bool sameDest = !photoDest.isEmpty() && photoDest == videoDest;
        if (sameDest) {
            destinationsGood = folderIsWritable(photoDest, photoBytes + videoBytes);
        } else {
            if (checkedPhotos > 0)
                destinationsGood = folderIsWritable(photoDest, photoBytes);
            if (destinationsGood && checkedVideos > 0)
                destinationsGood = folderIsWritable(videoDest, videoBytes);
        }
    }
    bool backupGood = true;
    if (checkedTotal > 0 && core_.prefs().backupFiles()) {
        const QVector<BackupDestination> backupDests =
            BackupManager::destinationsFromPreferences(core_.prefs());
        for (const BackupDestination &dest : backupDests) {
            const qint64 required =
                (dest.photos ? photoBytes : 0) + (dest.videos ? videoBytes : 0);
            if (required > 0 && !folderIsWritable(dest.path, required)) {
                backupGood = false;
                break;
            }
        }
    }
    if (downloadButton_) {
        if (downloading_) {
            downloadButton_->setEnabled(!cancelButton_ || cancelButton_->isEnabled());
            downloadButton_->setText(downloadPaused_ ? tr("Resume Download") : tr("Pause"));
            if (auto *downloadAct = findChild<QAction *>(QStringLiteral("downloadAct")))
                downloadAct->setText(downloadPaused_ ? tr("Resume Download") : tr("Pause"));
        } else {
            if (auto *downloadAct = findChild<QAction *>(QStringLiteral("downloadAct")))
                downloadAct->setText(tr("Download"));
            const bool canDownload = checkedTotal > 0 && destinationsGood && backupGood
                                     && !anyScanning();
            downloadButton_->setEnabled(canDownload);
            if (auto *downloadAct = findChild<QAction *>(QStringLiteral("downloadAct")))
                downloadAct->setEnabled(canDownload);
            if (checkedTotal > 0) {
                const QString counts = formatFileTypeCounts(checkedPhotos, checkedVideos);
                downloadButton_->setText(tr("Download %1").arg(counts));
            } else {
                downloadButton_->setText(tr("Download"));
            }
        }
    }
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
            DownloadTask task;
            task.uri = uri;
            tasks.append(task);
        }
        tasks[index].files.append(entry.file.file);
        if (!entry.file.jobCode.isEmpty())
            tasks[index].fileJobCodes.insert(entry.file.file.sourcePath(), entry.file.jobCode);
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
    if (showCombo_)
        showCombo_->setEnabled(!busy);
    if (photosCheck_)
        photosCheck_->setEnabled(!busy);
    if (videosCheck_)
        videosCheck_->setEnabled(!busy);
    cancelButton_->setEnabled(busy);
    if (auto *cancelAct = findChild<QAction *>(QStringLiteral("cancelDownloadAct")))
        cancelAct->setVisible(busy);
    if (auto *prefsAct = findChild<QAction *>(QStringLiteral("preferencesAct")))
        prefsAct->setEnabled(!busy);
    updateSelectionSummary();
}

void MainWindow::onDownloadButtonClicked()
{
    if (downloading_) {
        togglePauseDownload();
        return;
    }
    startDownload();
}

void MainWindow::togglePauseDownload()
{
    if (!downloading_ || !downloadPauseFlag_)
        return;
    downloadPaused_ = !downloadPaused_;
    downloadPauseFlag_->store(downloadPaused_);
    if (downloadPaused_) {
        progressLabel_->setText(tr("Download paused"));
        setStatusMessage(tr("Download paused"));
    } else {
        progressLabel_->setText(tr("Downloading..."));
        setStatusMessage(tr("Downloading..."));
    }
    updateSelectionSummary();
}

void MainWindow::startDownload()
{
    if (downloading_)
        return;
    if (!confirmWarnDownloadingAll())
        return;
    bool needJobCode = false;
    for (const GridEntry &entry : gridEntries_) {
        if (!entry.item || entry.item->isHidden() || entry.downloaded)
            continue;
        if (entry.item->checkState() != Qt::Checked)
            continue;
        if (entry.file.jobCode.isEmpty()
            && core_.prefs().fileTypeUsesJobCode(
                entry.file.file.kind == FileKind::Video ? 1 : 0)) {
            needJobCode = true;
            break;
        }
    }
    QString jobCode = jobCodePanel_ ? jobCodePanel_->currentJobCode() : QString();
    if (jobCode.isEmpty())
        jobCode = core_.prefs().mostRecentJobCode();
    if (needJobCode) {
        if (!askJobCode(true, &jobCode))
            return;
        const bool remember =
            core_.prefs().value(QStringLiteral("remember_job_code")).toBool();
        for (GridEntry &entry : gridEntries_) {
            if (!entry.item || entry.item->isHidden() || entry.downloaded)
                continue;
            if (entry.item->checkState() != Qt::Checked || !entry.file.jobCode.isEmpty())
                continue;
            if (!core_.prefs().fileTypeUsesJobCode(
                    entry.file.file.kind == FileKind::Video ? 1 : 0)) {
                continue;
            }
            entry.file.jobCode = jobCode;
            entry.item->setData(rpd::JobCodeRole, jobCode);
        }
        if (remember && !jobCode.isEmpty()) {
            QStringList codes = core_.prefs().jobCodes();
            codes.removeAll(jobCode);
            codes.prepend(jobCode);
            core_.prefs().setValue(QStringLiteral("job_codes"), codes);
            core_.prefs().sync();
            if (jobCodePanel_)
                jobCodePanel_->refreshFromPrefs();
        }
    }

    const QVector<DownloadTask> tasks = selectedTasks();
    if (tasks.isEmpty())
        return;
    if (!validateDownloadFolders(tasks))
        return;
    if (!confirmBackupWarnings(tasks))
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
    downloadPaused_ = false;
    downloadPauseFlag_ = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> pauseFlag = downloadPauseFlag_;
    downloadSourceUris_.clear();
    for (const DownloadTask &task : tasks)
        downloadSourceUris_.insert(task.uri);

    setUiBusy(true);
    downloadTimer_.start();
    progressBar_->setValue(0);
    progressLabel_->setText(tr("Starting download..."));
    setStatusMessage(tr("Downloading %1 file(s)...").arg(progressByFile_.size()));

    const AppCore::Options opts = options_;
    QThread *thread = QThread::create([this, tasks, opts, cancelFlag, pauseFlag, jobCode]() {
        AppCore workerCore(opts);
        workerCore.setPauseFlag(pauseFlag.get());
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
                },
                task.fileJobCodes);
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
        if (remaining >= 0.5) {
            const int secs = static_cast<int>(remaining + 0.5);
            const bool detailed =
                core_.prefs().value(QStringLiteral("detailed_time_remaining")).toBool();
            etaText = tr(" — %1%2 remaining")
                          .arg(detailed ? QString() : tr("about "),
                               formatRemainingTime(secs, detailed));
        }
    }
    progressLabel_->setText(tr("Downloading %1%2").arg(fileName, etaText));
    setStatusMessage(tr("Downloading %1 (%2%)%3").arg(fileName).arg(percent).arg(etaText));
    if (core_.prefs().value(QStringLiteral("auto_scroll")).toBool()) {
        for (GridEntry &entry : gridEntries_) {
            if (entry.sourceUri == uri && entry.file.file.name == fileName && entry.item) {
                grid_->scrollToItem(entry.item, QAbstractItemView::PositionAtCenter);
                break;
            }
        }
    }
}

void MainWindow::onDownloadFinished(const QVector<FileOutcome> &outcomes, const QString &error,
                                    bool cancelled)
{
    downloadPaused_ = false;
    if (downloadPauseFlag_)
        downloadPauseFlag_->store(false);
    if (!error.isEmpty())
        appendLog(error);

    int downloaded = 0;
    int failed = 0;
    int warnings = 0;
    int backupsOk = 0;
    int backupsFailed = 0;
    QSet<QString> failedUris;
    struct SourceCounts {
        int photos = 0;
        int videos = 0;
        int failedPhotos = 0;
        int failedVideos = 0;
        int warnings = 0;
    };
    QHash<QString, SourceCounts> countsBySource;

    for (const FileOutcome &outcome : outcomes) {
        const DownloadResult &r = outcome.download;
        const auto it = gridIndexByKey_.constFind(gridKey(outcome.sourceUri, r.sourcePath));
        SourceCounts &sourceCounts = countsBySource[outcome.sourceUri];
        if (r.success) {
            downloaded++;
            if (r.kind == FileKind::Video)
                sourceCounts.videos++;
            else
                sourceCounts.photos++;
            if (r.warning) {
                warnings++;
                sourceCounts.warnings++;
            }
            if (it != gridIndexByKey_.constEnd() && it.value() >= 0
                && it.value() < gridEntries_.size()) {
                GridEntry &entry = gridEntries_[it.value()];
                entry.downloaded = true;
                entry.downloadedPath = r.finalPath;
                entry.item->setData(Qt::CheckStateRole, Qt::Unchecked);
                entry.item->setData(Qt::UserRole + 10, true);
                entry.item->setToolTip(entry.item->toolTip()
                                       + QLatin1Char('\n') + tr("Downloaded to %1").arg(r.finalPath));
            }
            for (const QString &w : r.warnings)
                appendLog(tr("%1: %2").arg(r.sourceName, w));
        } else {
            failed++;
            if (r.kind == FileKind::Video)
                sourceCounts.failedVideos++;
            else
                sourceCounts.failedPhotos++;
            failedUris.insert(outcome.sourceUri);
            appendLog(tr("Download failed: %1: %2").arg(r.sourceName, r.error));
            if (it != gridIndexByKey_.constEnd() && it.value() >= 0
                && it.value() < gridEntries_.size()) {
                GridEntry &entry = gridEntries_[it.value()];
                entry.item->setData(Qt::UserRole + 11, true);
                entry.item->setToolTip(entry.item->toolTip()
                                       + QLatin1Char('\n') + tr("Failed: %1").arg(r.error));
            }
        }

        for (const BackupResult &br : outcome.backups) {
            if (br.success) {
                backupsOk++;
                for (const QString &w : br.warnings) {
                    appendLog(tr("Backup warning: %1").arg(w));
                    sourceCounts.warnings++;
                }
            } else {
                backupsFailed++;
                appendLog(tr("Backup failed: %1: %2").arg(br.sourceName, br.error));
            }
        }
    }
    for (auto it = countsBySource.constBegin(); it != countsBySource.constEnd(); ++it) {
        const SourceCounts &c = it.value();
        if (c.photos + c.videos + c.failedPhotos + c.failedVideos == 0)
            continue;
        QString message;
        if (c.photos + c.videos > 0)
            message = formatFileTypeCounts(c.photos, c.videos) + tr(" downloaded");
        if (c.failedPhotos + c.failedVideos > 0) {
            if (!message.isEmpty())
                message += QLatin1Char('\n');
            message += formatFileTypeCounts(c.failedPhotos, c.failedVideos)
                       + tr(" failed to download");
        }
        if (c.warnings > 0) {
            if (!message.isEmpty())
                message += QLatin1Char('\n');
            message += tr("%1 warnings").arg(c.warnings);
        }
        sendDesktopNotification(sourceDisplayName(it.key()), message);
    }
    if (!cancelled && downloadSourceUris_.size() > 1) {
        const QString counts = formatFileTypeCounts(
            [&]() { int p = 0; for (const auto &c : countsBySource) p += c.photos; return p; }(),
            [&]() { int v = 0; for (const auto &c : countsBySource) v += c.videos; return v; }());
        sendDesktopNotification(tr("All downloads complete"),
                                counts.isEmpty() ? tr("Download complete")
                                                 : counts + tr(" downloaded"));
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
    setStatusMessage(summary);
    refreshPanelsFromPrefs();
    updateSelectionSummary();
    updateTimeline();
    updateFoldersPreview();
    updateErrorIndicator();

    if (core_.prefs().autoUnmount() && !cancelled) {
        QTimer::singleShot(0, this, [this, failedUris]() {
            if (!shuttingDown_)
                handleAutoUnmount(failedUris);
        });
    }
    if (promptSurveyAfterDownload_ && !downloading_) {
        promptSurveyAfterDownload_ = false;
        QTimer::singleShot(0, this, &MainWindow::promptForSurvey);
    }
    const bool autoExitForce = core_.prefs().value(QStringLiteral("auto_exit_force")).toBool();
    if (!cancelled && core_.prefs().autoExit()
        && (autoExitForce || (failed == 0 && warnings == 0))) {
        QTimer::singleShot(0, qApp, &QApplication::quit);
    }
}

void MainWindow::cancelDownload()
{
    if (downloadCancel_)
        downloadCancel_->store(true);
    if (downloadPauseFlag_)
        downloadPauseFlag_->store(false);
    downloadPaused_ = false;
    cancelButton_->setEnabled(false);
    progressLabel_->setText(tr("Cancelling..."));
    updateSelectionSummary();
}

void MainWindow::onPreferencesChanged()
{
    checkShowSystemFolders();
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
    sourcePanel_->setShowSystemFolders(core_.prefs().showSystemFolders());
    destinationPanel_->setShowSystemFolders(core_.prefs().showSystemFolders());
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
    connect(&dialog, &PreferencesDialog::scanPreferencesChanged, this, [this]() {
        rescanCheckedDevices();
        refreshDevices();
    });
    dialog.exec();
}

void MainWindow::appendLog(const QString &message)
{
    errorLog_.append(QStringLiteral("[%1] %2")
                         .arg(QDateTime::currentDateTime().toString(Qt::ISODate), message));
    if (errorReportDialog_)
        errorReportDialog_->setEntries(errorLog_);
    if (!message.trimmed().isEmpty())
        setStatusMessage(message, 5000);
    updateErrorIndicator();
}

void MainWindow::updateErrorIndicator()
{
    if (!errorButton_)
        return;
    const int count = errorLog_.size();
    errorButton_->setText(tr("Errors: %1").arg(count));
    errorButton_->setProperty("alert", count > 0);
    errorButton_->setVisible(count > 0);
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
    applyThemeStyles();
    updateErrorIndicator();
}

void MainWindow::applyThemeStyles()
{
    if (downloadButton_)
        rpd::polishDownloadButton(downloadButton_);
    if (sourceButton_) {
        sourceButton_->setStyleSheet(sourceButtonStyle(sourceButton_));
        updateSourceButtonLabel();
    }
    if (menuButton_) {
        menuButton_->setIcon(QIcon(rpd::iconPixmap(QStringLiteral(":/assets/icons/menu.svg"),
                                                   menuButton_->iconSize(), this, false)));
        menuButton_->setStyleSheet(menuButtonStyle(menuButton_));
    }
    if (grid_) {
        const QPalette appPal = QApplication::palette();
        const QColor bg = rpd::isDark(this) ? QColor(QStringLiteral("#2b2b2b"))
                                            : QColor(QStringLiteral("#5d5b59"));
        const QColor border = rpd::isDark(this) ? appPal.color(QPalette::Midlight)
                                                : appPal.color(QPalette::Mid);
        grid_->setStyleSheet(QStringLiteral(
                                 "QListWidget#thumbnailView { background-color: %1; "
                                 "border: 1px solid %2; }")
                                 .arg(bg.name(), border.name()));
    }
    if (photosCheck_ && videosCheck_) {
        const QString checkStyle =
            QStringLiteral("QCheckBox { border: none; outline: none; spacing: %1px; }")
                .arg(qMax(1, 6 / 2));
        photosCheck_->setStyleSheet(QString());
        videosCheck_->setStyleSheet(QString());
        photosCheck_->setStyleSheet(checkStyle);
        videosCheck_->setStyleSheet(checkStyle);
    }
    if (timelinePanel_)
        timelinePanel_->applyTheme();
    if (sourcePanel_)
        sourcePanel_->applyTheme();
    if (grid_)
        grid_->viewport()->update();
    if (errorButton_) {
        const QColor text = QApplication::palette().color(QPalette::WindowText);
        errorButton_->setStyleSheet(QStringLiteral(
            "QPushButton { border: none; background: transparent; padding: 1px 6px; color: %1; }")
                                        .arg(text.name()));
    }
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
        setStatusMessage(*result.value, 5000);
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
    if (!errorReportDialog_) {
        errorReportDialog_ = new ErrorReportDialog(this);
        errorReportDialog_->setAttribute(Qt::WA_DeleteOnClose);
        connect(errorReportDialog_, &ErrorReportDialog::logCleared, this, [this]() {
            errorLog_.clear();
            updateErrorIndicator();
        });
        errorReportDialog_->resize(760, 460);
    }
    errorReportDialog_->setEntries(errorLog_);
    errorReportDialog_->activate();
}

void MainWindow::showAbout()
{
    AboutDialog dialog(this);
    dialog.exec();
}

void MainWindow::handleShowSystemFolders(bool on)
{
    core_.prefs().setValue(QStringLiteral("show_system_folders"), on);
    core_.prefs().sync();
    if (sourcePanel_)
        sourcePanel_->setShowSystemFolders(on);
    if (destinationPanel_)
        destinationPanel_->setShowSystemFolders(on);
}

void MainWindow::applyJobCodeToSelection(const QString &jobCode)
{
    if (jobCode.isEmpty() || !grid_)
        return;
    bool changed = false;
    for (GridEntry &entry : gridEntries_) {
        if (!entry.item || !entry.item->isSelected())
            continue;
        entry.file.jobCode = jobCode;
        entry.item->setData(rpd::JobCodeRole, jobCode);
        QStringList tip = entry.item->toolTip().split(QLatin1Char('\n'));
        tip.erase(std::remove_if(tip.begin(), tip.end(), [](const QString &line) {
                      return line.startsWith(tr("Job Code:"));
                  }),
                  tip.end());
        tip << tr("Job Code: %1").arg(jobCode);
        entry.item->setToolTip(tip.join(QLatin1Char('\n')));
        changed = true;
    }
    if (changed)
        grid_->viewport()->update();
}

bool MainWindow::askJobCode(bool onDownload, QString *code)
{
    QDialog dialog(this);
    dialog.setWindowTitle(onDownload ? tr("Apply Job Code to Download") : tr("New Job Code"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *instruction = new QLabel(
        onDownload
            ? tr("<b>Enter a new Job Code, or select a previous one</b>")
            : tr("<b>Enter a new Job Code</b>"),
        &dialog);
    instruction->setTextFormat(Qt::RichText);
    layout->addWidget(instruction);
    auto *form = new QFormLayout;
    auto *combo = new QComboBox(&dialog);
    combo->setEditable(true);
    combo->addItems(core_.prefs().jobCodes());
    if (!onDownload)
        combo->setCurrentText(QString());
    else if (combo->count() == 0)
        combo->setCurrentText(QString());
    form->addRow(tr("Job Code:"), combo);
    layout->addLayout(form);
    auto *remember = new QCheckBox(tr("Remember this Job Code"), &dialog);
    remember->setChecked(core_.prefs().value(QStringLiteral("remember_job_code")).toBool());
    layout->addWidget(remember);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    const QString text = combo->currentText().trimmed();
    if (text.isEmpty())
        return false;
    core_.prefs().setValue(QStringLiteral("remember_job_code"), remember->isChecked());
    if (remember->isChecked()) {
        QStringList codes = core_.prefs().jobCodes();
        codes.removeAll(text);
        codes.prepend(text);
        core_.prefs().setValue(QStringLiteral("job_codes"), codes);
    }
    core_.prefs().sync();
    if (code)
        *code = text;
    return true;
}

void MainWindow::onGridContextMenu(const QPoint &pos)
{
    if (!grid_ || downloading_)
        return;
    QListWidgetItem *clicked = grid_->itemAt(pos);
    if (!clicked)
        return;
    QList<QListWidgetItem *> selected = grid_->selectedItems();
    if (!selected.contains(clicked)) {
        grid_->clearSelection();
        clicked->setSelected(true);
        selected = {clicked};
    }
    auto entryForItem = [this](QListWidgetItem *item) -> GridEntry * {
        const int idx = item ? item->data(Qt::UserRole).toInt() : -1;
        if (idx >= 0 && idx < gridEntries_.size())
            return &gridEntries_[idx];
        return nullptr;
    };
    GridEntry *clickedEntry = entryForItem(clicked);
    if (!clickedEntry)
        return;

    auto pathForEntry = [](const GridEntry &entry) -> QString {
        if (QFileInfo::exists(entry.downloadedPath))
            return entry.downloadedPath;
        if (QFileInfo::exists(entry.file.file.id))
            return entry.file.file.id;
        return entry.file.file.sourcePath();
    };
    const QString clickedPath = pathForEntry(*clickedEntry);
    const bool canOpen = QFileInfo(clickedPath).exists();

    QMenu menu(this);
    QAction *openAct = menu.addAction(tr("Open in File Browser..."));
    openAct->setEnabled(canOpen);
    QAction *copyAct = menu.addAction(tr("Copy Path"));
    copyAct->setEnabled(!clickedPath.isEmpty());
    menu.addSeparator();
    const bool plural = selected.size() > 1;
    QAction *markAct = menu.addAction(plural ? tr("Mark Files as Downloaded")
                                              : tr("Mark File as Downloaded"));
    bool canMark = false;
    for (QListWidgetItem *item : selected) {
        GridEntry *entry = entryForItem(item);
        if (entry && !entry->downloaded && !entry->file.previouslyDownloaded) {
            canMark = true;
            break;
        }
    }
    markAct->setEnabled(canMark);
    QAction *chosen = menu.exec(grid_->viewport()->mapToGlobal(pos));
    if (!chosen)
        return;
    if (chosen == openAct) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(clickedPath));
    } else if (chosen == copyAct) {
        QApplication::clipboard()->setText(clickedPath);
    } else if (chosen == markAct) {
        for (QListWidgetItem *item : selected) {
            GridEntry *entry = entryForItem(item);
            if (!entry || entry->downloaded)
                continue;
            entry->file.previouslyDownloaded = true;
            entry->file.previousDownloadName = tr("Marked as previously downloaded");
            if (DownloadedSQL *history = core_.history()) {
                const qint64 mtime = entry->file.file.mtime.isValid()
                                         ? entry->file.file.mtime.toMSecsSinceEpoch() / 1000
                                         : 0;
                history->addDownloadedFile(entry->file.file.name, entry->file.file.size,
                                           static_cast<double>(mtime),
                                           entry->file.previousDownloadName);
            }
            item->setData(rpd::PreviouslyDownloadedRole, true);
            item->setData(Qt::CheckStateRole, Qt::Unchecked);
            item->setToolTip(item->toolTip() + QLatin1Char('\n') + tr("Marked as downloaded"));
        }
        applyGridFilter();
        updateSelectionSummary();
        updateTimeline();
        updateFoldersPreview();
        grid_->viewport()->update();
    }
}

bool MainWindow::confirmWarnDownloadingAll()
{
    if (!core_.prefs().value(QStringLiteral("warn_downloading_all")).toBool())
        return true;
    bool hasHiddenChecked = false;
    for (const GridEntry &entry : gridEntries_) {
        if (!entry.item || entry.downloaded)
            continue;
        if (entry.item->isHidden()
            && entry.item->data(Qt::CheckStateRole).toInt() == Qt::Checked) {
            hasHiddenChecked = true;
            break;
        }
    }
    if (!hasHiddenChecked)
        return true;
    const RememberResult res = showRememberDialog(
        this, tr("Downloading all files"),
        tr("<b>Downloading all files</b><br><br>A download always includes all files "
           "that are marked for download, including those that are not currently "
           "displayed because the Timeline is being used or because only new files "
           "are being shown.<br><br>Do you want to proceed with the download?"),
        tr("&Don't ask me about this again"), true);
    if (res.remember) {
        core_.prefs().setValue(QStringLiteral("warn_downloading_all"), false);
        core_.prefs().sync();
    }
    return res.accepted;
}

bool MainWindow::validateDownloadFolders(const QVector<DownloadTask> &tasks)
{
    bool needPhotos = false;
    bool needVideos = false;
    for (const DownloadTask &task : tasks) {
        for (const DeviceFile &file : task.files) {
            if (file.kind == FileKind::Video)
                needVideos = true;
            else
                needPhotos = true;
        }
    }
    QStringList invalid;
    if (needPhotos) {
        const QString path = core_.prefs().photoDownloadFolder();
        if (!folderIsWritable(path))
            invalid.append(path.isEmpty() ? tr("(not specified)") : path);
    }
    if (needVideos) {
        const QString path = core_.prefs().videoDownloadFolder();
        if (!folderIsWritable(path))
            invalid.append(path.isEmpty() ? tr("(not specified)") : path);
    }
    invalid.removeDuplicates();
    if (invalid.isEmpty())
        return true;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Critical);
    box.setWindowTitle(tr("Download Failure"));
    box.setText(tr("The download cannot proceed."));
    box.setInformativeText(
        invalid.size() > 1
            ? tr("These download folders are invalid:\n%1").arg(invalid.join(QLatin1Char('\n')))
            : tr("This download folder is invalid:\n%1").arg(invalid.first()));
    box.exec();
    return false;
}

bool MainWindow::confirmBackupWarnings(const QVector<DownloadTask> &tasks)
{
    if (!core_.prefs().backupFiles())
        return true;
    bool hasPhotos = false;
    bool hasVideos = false;
    for (const DownloadTask &task : tasks) {
        for (const DeviceFile &file : task.files) {
            if (file.kind == FileKind::Video)
                hasVideos = true;
            else
                hasPhotos = true;
        }
    }
    const QVector<BackupDestination> destinations =
        BackupManager::destinationsFromPreferences(core_.prefs());
    bool photosOk = false;
    bool videosOk = false;
    for (const BackupDestination &dest : destinations) {
        if (dest.photos)
            photosOk = true;
        if (dest.videos)
            videosOk = true;
    }
    const bool missingPhotos = hasPhotos && !photosOk;
    const bool missingVideos = hasVideos && !videosOk;
    if (!missingPhotos && !missingVideos)
        return true;
    if (!core_.prefs().value(QStringLiteral("warn_backup_problem")).toBool())
        return true;

    const bool autoDetect = core_.prefs().backupDeviceAutodetection();
    QString message;
    if (autoDetect) {
        if (missingPhotos && missingVideos) {
            message = tr("Photos and videos will not be backed up because there is "
                         "nowhere to back them up. Do you still want to start the "
                         "download?");
        } else if (missingPhotos) {
            message = tr("No backup device exists for backing up photos. Do you still "
                         "want to start the download?");
        } else {
            message = tr("No backup device exists for backing up videos. Do you still "
                         "want to start the download?");
        }
    } else {
        if (missingPhotos && missingVideos) {
            message = tr("<b>The photo and video backup destinations do not exist or "
                         "cannot be written to.</b><br><br>Do you still want to start "
                         "the download?");
        } else if (missingPhotos) {
            message = tr("<b>The photo backup destination does not exist or cannot be "
                         "written to.</b><br><br>Do you still want to start the "
                         "download?");
        } else {
            message = tr("<b>The video backup destination does not exist or cannot be "
                         "written to.</b><br><br>Do you still want to start the "
                         "download?");
        }
    }
    const RememberResult res = showRememberDialog(
        this, tr("Backup problem"), message, tr("&Don't ask me about this again"), true);
    if (res.remember) {
        core_.prefs().setValue(QStringLiteral("warn_backup_problem"), false);
        core_.prefs().sync();
    }
    return res.accepted;
}

void MainWindow::handleCompletedDownloadsOnNewDevice()
{
    bool anyCompleted = false;
    for (const GridEntry &entry : gridEntries_) {
        if (entry.downloaded) {
            anyCompleted = true;
            break;
        }
    }
    if (!anyCompleted)
        return;
    const int pref = core_.prefs().value(QStringLiteral("completed_downloads")).toInt();
    if (pref == 1)
        return; // keep
    if (pref == 2) {
        clearCompletedDownloads();
        return;
    }
    const RememberResult res = showRememberDialog(
        this, tr("Completed Downloads Present"),
        tr("<b>Completed Downloads Present</b><br><br>Photos and/or videos whose "
           "downloads have completed are displayed.<br><br>Do you want to clear the "
           "completed downloads?"),
        tr("&Don't ask me about this again"), true);
    if (res.accepted)
        clearCompletedDownloads();
    if (res.remember) {
        core_.prefs().setValue(QStringLiteral("completed_downloads"), res.accepted ? 2 : 1);
        core_.prefs().sync();
    }
}

void MainWindow::checkShowSystemFolders()
{
    if (core_.prefs().showSystemFolders())
        return;
    auto isSystemFolder = [](const QString &path) {
        if (path.trimmed().isEmpty())
            return false;
        const QString canonical = QFileInfo(path).canonicalFilePath().isEmpty()
                                      ? QDir::cleanPath(QFileInfo(path).absoluteFilePath())
                                      : QFileInfo(path).canonicalFilePath();
        const QString root = QLatin1Char('/') + canonical.section(QLatin1Char('/'), 1, 1);
        return root != QLatin1String("/home") && root != QLatin1String("/media")
               && root != QLatin1String("/mnt") && root != QLatin1String("/run");
    };
    if (isSystemFolder(core_.prefs().photoDownloadFolder())
        || isSystemFolder(core_.prefs().videoDownloadFolder())
        || isSystemFolder(core_.prefs().value(QStringLiteral("this_computer_path")).toString())) {
        core_.prefs().setValue(QStringLiteral("show_system_folders"), true);
        core_.prefs().sync();
    }
}

void MainWindow::autoMountRemovableVolumes()
{
#if defined(Q_OS_LINUX)
    const QVector<UnmountedVolume> volumes = discoverUnmountedRemovableVolumes();
    for (const UnmountedVolume &volume : volumes) {
        if (autoMountAttempted_.contains(volume.path))
            continue;
        autoMountAttempted_.insert(volume.path);
        QString mountPoint;
        QString error;
        if (autoMountVolume(volume, &mountPoint, &error)) {
            setStatusMessage(tr("Mounted %1 at %2")
                                 .arg(volume.label.isEmpty() ? volume.name : volume.label,
                                      mountPoint),
                             5000);
        } else {
            qWarning("Could not automatically mount %s: %s", qPrintable(volume.path),
                     qPrintable(error));
        }
    }
#endif
}

void MainWindow::autoMountWslDrives()
{
#if defined(Q_OS_LINUX)
    if (!Wsl::isWsl2())
        return;
    const QVector<WslDrive> drives = Wsl::windowsDrives();
    const QVector<WslDrivePreference> saved = core_.prefs().getWslDrives();
    const bool automountAll =
        core_.prefs().value(QStringLiteral("wsl_automount_all_removable_drives")).toBool();
    bool mountedAny = false;
    for (const WslDrive &drive : drives) {
        if (!drive.mountPoint.isEmpty())
            continue;
        bool allowed = automountAll;
        if (!allowed) {
            for (const WslDrivePreference &pref : saved) {
                if (pref.driveLetter == drive.driveLetter && pref.autoMount) {
                    allowed = true;
                    break;
                }
            }
        }
        if (!allowed || wslMountAttempted_.contains(drive.driveLetter))
            continue;
        wslMountAttempted_.insert(drive.driveLetter);
        QString error;
        if (!Wsl::mountDrive(drive, Wsl::mountRoot(), QString(), &error)) {
            qWarning("Could not automatically mount Windows drive %s: %s",
                     qPrintable(drive.driveLetter), qPrintable(error));
            continue;
        }
        mountedAny = true;
        setStatusMessage(tr("Mounted Windows drive %1 (%2:)")
                             .arg(drive.label, drive.driveLetter),
                         5000);
    }
    if (mountedAny)
        Wsl::clearDriveCache();
#endif
}

void MainWindow::showWslDrivesDialog()
{
    WslDriveDialog dialog(core_.prefs(), this);
    connect(&dialog, &WslDriveDialog::drivesChanged, this, [this]() {
        Wsl::clearDriveCache();
        refreshDevices();
    });
    dialog.exec();
    Wsl::clearDriveCache();
    refreshDevices();
}

void MainWindow::unmountWslDrivesAtExit()
{
#if defined(Q_OS_LINUX)
    if (!Wsl::isWsl2())
        return;
    if (!core_.prefs().value(QStringLiteral("wsl_automount_removable_drives")).toBool())
        return;
    const bool automountAll =
        core_.prefs().value(QStringLiteral("wsl_automount_all_removable_drives")).toBool();
    const QVector<WslDrivePreference> saved = core_.prefs().getWslDrives();
    for (const WslDrive &drive : Wsl::windowsDrives()) {
        if (drive.mountPoint.isEmpty() || drive.systemMounted)
            continue;
        bool shouldUnmount = automountAll;
        if (!shouldUnmount) {
            for (const WslDrivePreference &pref : saved) {
                if (pref.driveLetter == drive.driveLetter && pref.autoUnmount) {
                    shouldUnmount = true;
                    break;
                }
            }
        }
        if (!shouldUnmount)
            continue;
        QString error;
        if (!Wsl::unmountDrive(drive, QString(), &error))
            qWarning("Could not unmount Windows drive %s at exit: %s",
                     qPrintable(drive.driveLetter), qPrintable(error));
    }
#endif
}

void MainWindow::checkMissingLibraries()
{
    if (!core_.prefs().value(QStringLiteral("warn_broken_or_missing_libraries")).toBool())
        return;
    QStringList problems;
    if (ExifToolProcess::version().isEmpty()) {
        problems.append(tr("ExifTool is missing or broken. Metadata and video thumbnails "
                           "will not be read correctly from some file formats."));
    }
#ifndef RPD_HAS_MEDIAINFO
    problems.append(tr("libmediainfo is missing or broken. Video metadata and thumbnails "
                       "will not be read correctly from some file formats."));
#endif
    if (problems.isEmpty())
        return;
    const RememberResult res = showRememberDialog(
        this, tr("Missing or Broken Libraries"),
        tr("<b>Missing or broken program libraries</b><br><br>%1")
            .arg(problems.join(QStringLiteral("<br><br>"))),
        tr("&Don't warn me again about missing or broken program libraries"), false);
    if (res.remember) {
        core_.prefs().setValue(QStringLiteral("warn_broken_or_missing_libraries"), false);
        core_.prefs().sync();
    }
}

void MainWindow::handleDeviceIgnore(const QString &uri, bool permanently)
{
    SourceEntry *source = findSource(uri);
    if (!source)
        return;
    if (permanently) {
        const QString key = source->info.kind == DeviceKind::Volume
                                ? QStringLiteral("volume_blacklist")
                                : QStringLiteral("camera_blacklist");
        QStringList list = core_.prefs().value(key).toStringList();
        list.removeAll(QString());
        if (!list.contains(source->info.displayName))
            list.append(source->info.displayName);
        core_.prefs().setValue(key, list);
        core_.prefs().sync();
    } else {
        temporarilyIgnoredUris_.insert(uri);
    }
    if (source->cancel)
        source->cancel->store(true);
    removeSource(uri);
    QVector<DeviceInfo> remaining;
    for (const SourceEntry &entry : sources_) {
        if (entry.info.uri != thisComputerUri_)
            remaining.append(entry.info);
    }
    sourcePanel_->setDevices(remaining);
    updateSourceButtonLabel();
    updateSelectionSummary();
    updateStatusAndProgress();
}

void MainWindow::handleDeviceRescan(const QString &uri)
{
    SourceEntry *source = findSource(uri);
    if (!source)
        return;
    if (!source->checked) {
        source->checked = true;
        sourcePanel_->setDeviceChecked(uri, true);
    }
    if (source->cancel)
        source->cancel->store(true);
    source->scanning = false;
    startScanForSource(uri);
}

void MainWindow::scheduleSurveyPrompt()
{
    const bool forced = !qEnvironmentVariable("RPDSURVEY").isEmpty();
    if (!forced
        && (core_.prefs().value(QStringLiteral("never_prompt_for_survey")).toBool()
            || core_.prefs().value(QStringLiteral("survey_taken")).toInt() != 0)) {
        return;
    }
    int countdown = core_.prefs().value(QStringLiteral("survey_countdown")).toInt();
    if (!forced) {
        if (countdown > 0) {
            --countdown;
            core_.prefs().setValue(QStringLiteral("survey_countdown"), countdown);
            core_.prefs().sync();
        }
        if (countdown != 0)
            return;
    }
    const int delay = forced ? 500 : 10000;
    QTimer::singleShot(delay, this, &MainWindow::promptForSurvey);
}

void MainWindow::promptForSurvey()
{
    const bool forced = !qEnvironmentVariable("RPDSURVEY").isEmpty();
    if (!forced
        && (core_.prefs().value(QStringLiteral("never_prompt_for_survey")).toBool()
            || core_.prefs().value(QStringLiteral("survey_taken")).toInt() != 0)) {
        return;
    }
    if (downloading_) {
        promptSurveyAfterDownload_ = true;
        return;
    }
    if (QApplication::activeModalWidget()
        || (errorReportDialog_ && errorReportDialog_->isVisible())
        || (tipDialog_ && tipDialog_->isVisible())) {
        QTimer::singleShot(forced ? 10000 : 180000, this, &MainWindow::promptForSurvey);
        return;
    }

    QMessageBox box(this);
    box.setWindowTitle(tr("Survey"));
    box.setTextFormat(Qt::RichText);
    box.setText(tr("<p>Rapid Photo Downloader is made for you. You can help improve it by "
                   "participating in a web survey.</p>"
                   "<p>Because this program does not collect analytics, the survey makes "
                   "a real difference to the program's future.</p>"));
    box.setInformativeText(tr("Do you want to take the survey?"));
    QPushButton *later = box.addButton(tr("Ask me later"), QMessageBox::RejectRole);
    QPushButton *yes = box.addButton(tr("Yes"), QMessageBox::AcceptRole);
    QPushButton *already = box.addButton(tr("I already took it"), QMessageBox::NoRole);
    QPushButton *never = box.addButton(tr("Never ask me about any survey"),
                                       QMessageBox::DestructiveRole);
    box.setDefaultButton(yes);
    box.exec();
    QAbstractButton *clicked = box.clickedButton();
    if (clicked == yes) {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://survey.rapidphotodownloader.com/")));
        if (!forced)
            core_.prefs().setValue(QStringLiteral("survey_taken"),
                                   QDate::currentDate().year());
    } else if (clicked == already) {
        if (!forced)
            core_.prefs().setValue(QStringLiteral("survey_taken"),
                                   QDate::currentDate().year());
    } else if (clicked == later) {
        core_.prefs().setValue(QStringLiteral("survey_countdown"), 10);
    } else if (clicked == never) {
        if (!forced)
            core_.prefs().setValue(QStringLiteral("never_prompt_for_survey"), true);
    }
    core_.prefs().sync();
}

void MainWindow::launchVersionCheck(bool silent)
{
    if (silent
        && !core_.prefs().value(QStringLiteral("check_for_new_versions")).toBool()) {
        return;
    }
    // Implemented in dialogs.cpp (uses GitHub releases API asynchronously).
    extern void checkForNewVersion(QWidget *parent, const Preferences &prefs, bool silent);
    checkForNewVersion(this, core_.prefs(), silent);
}

void MainWindow::checkForUpdates()
{
    launchVersionCheck(false);
}

void MainWindow::handleAutoUnmount(const QSet<QString> &failedUris)
{
    for (const QString &uri : downloadSourceUris_) {
        if (failedUris.contains(uri))
            continue;
        SourceEntry *source = findSource(uri);
        if (!source)
            continue;
        if (source->info.uri.startsWith(QLatin1String("ios://"))) {
            const QString udid = QString::fromUtf8(
                QByteArray::fromPercentEncoding(source->info.uri.mid(6).toUtf8()));
            const Result<QString> result = iosUnmountDevice(udid);
            if (result.ok())
                appendLog(*result.value);
            else
                appendLog(result.error);
            continue;
        }
        if (source->info.kind != DeviceKind::Volume)
            continue;
        if (uri == thisComputerUri_)
            continue;
        const QString localPath = QUrl(source->info.uri).toLocalFile();
        if (Wsl::isWsl2() && !localPath.isEmpty()
            && localPath.startsWith(Wsl::mountRoot() + QLatin1Char('/'))) {
            QString error;
            if (Wsl::unmountMountPoint(localPath, QString(), &error))
                appendLog(tr("Unmounted %1").arg(source->info.displayName));
            else
                appendLog(tr("Could not unmount %1: %2").arg(source->info.displayName, error));
            continue;
        }
        const Result<QString> result = unmountOrEjectDevice(source->info);
        if (result.ok()) {
            setStatusMessage(*result.value, 5000);
            appendLog(*result.value);
        } else {
            appendLog(result.error);
        }
    }
    downloadSourceUris_.clear();
    refreshDevices();
}

void MainWindow::showDidYouKnow()
{
    if (tipDialog_) {
        tipDialog_->activate();
        return;
    }
    tipDialog_ = new DidYouKnowDialog(core_.prefs(), this);
    tipDialog_->setAttribute(Qt::WA_DeleteOnClose);
    tipDialog_->activate();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    shuttingDown_ = true;
    shutdownFlag_->store(true);
    iosUnmountAllDevices();
    unmountWslDrivesAtExit();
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

    {
        ThumbnailCacheSql cache(false);
        cache.cleanupCache(core_.prefs().keepThumbnailsDays());
    }
    QSettings settings(QStringLiteral("Rapid Photo Downloader"),
                       QStringLiteral("Rapid Photo Downloader"));
    settings.setValue(QStringLiteral("CppGui/mainWindowGeometryV2"), saveGeometry());
    if (centerSplitter_)
        settings.setValue(QStringLiteral("CppGui/centerSplitterState"),
                          centerSplitter_->saveState());
    if (leftSplitter_)
        settings.setValue(QStringLiteral("CppGui/leftSplitterState"),
                          leftSplitter_->saveState());
    if (sourceButton_)
        settings.setValue(QStringLiteral("CppGui/sourcePanelVisible"),
                          sourceButton_->isChecked());
    if (timelineButton_)
        settings.setValue(QStringLiteral("CppGui/timelinePanelVisible"),
                          timelineButton_->isChecked());
    if (rightStack_)
        settings.setValue(QStringLiteral("CppGui/rightPanel"), rightStack_->currentIndex());
    if (rightStack_)
        settings.setValue(QStringLiteral("CppGui/rightPanelVisible"),
                          rightStack_->isVisible());
    if (showCombo_)
        settings.setValue(QStringLiteral("CppGui/showFilter"), showCombo_->currentIndex());
    if (sortCombo_)
        settings.setValue(QStringLiteral("CppGui/sortColumn"), sortCombo_->currentIndex());
    if (sortOrderCombo_)
        settings.setValue(QStringLiteral("CppGui/sortOrder"),
                          sortOrderCombo_->currentIndex());
    settings.sync();
    core_.prefs().sync();
    event->accept();
}
