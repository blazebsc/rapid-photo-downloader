#include "ui/dialogs.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QDate>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStackedWidget>
#include <QHeaderView>
#include <QInputDialog>
#include <QRadioButton>
#include <QTableWidget>
#include <QSettings>
#include <QStyle>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#include "core/preferences.h"
#include "core/wslutils.h"

namespace {

struct TipPart {
    QString text;
    QString image;
};
struct Tip {
    QVector<TipPart> parts;
};

#include "ui/tips_data.inc"

QString tipHtml(const Tip &tip)
{
    QString html;
    for (const TipPart &part : tip.parts) {
        if (!part.text.isEmpty()) {
            if (part.text.startsWith(QLatin1String("<p>")))
                html += part.text + QStringLiteral("<p></p>");
            else
                html += QStringLiteral("<p>") + part.text + QStringLiteral("</p><p></p>");
        }
        if (!part.image.isEmpty()) {
            html += QStringLiteral("<img src=\":/assets/%1\">").arg(part.image);
        }
    }
    return html;
}

QString escapeHtml(const QString &text)
{
    return text.toHtmlEscaped();
}

struct VersionParts {
    int major = 0;
    int minor = 0;
    int patch = 0;
    QString suffix;
};

VersionParts parseVersion(QString version)
{
    version = version.trimmed();
    if (version.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
        version = version.mid(1);
    static const QRegularExpression re(QStringLiteral("^(\\d+)(?:\\.(\\d+))?(?:\\.(\\d+))?(.*)$"));
    const QRegularExpressionMatch m = re.match(version);
    if (!m.hasMatch())
        return {0, 0, 0, version};
    VersionParts v;
    v.major = m.captured(1).toInt();
    v.minor = m.captured(2).toInt();
    v.patch = m.captured(3).toInt();
    v.suffix = m.captured(4);
    return v;
}

int compareVersions(const QString &a, const QString &b)
{
    const VersionParts va = parseVersion(a);
    const VersionParts vb = parseVersion(b);
    if (va.major != vb.major)
        return va.major < vb.major ? -1 : 1;
    if (va.minor != vb.minor)
        return va.minor < vb.minor ? -1 : 1;
    if (va.patch != vb.patch)
        return va.patch < vb.patch ? -1 : 1;
    if (va.suffix.isEmpty() && !vb.suffix.isEmpty())
        return 1;
    if (!va.suffix.isEmpty() && vb.suffix.isEmpty())
        return -1;
    return va.suffix.compare(vb.suffix, Qt::CaseInsensitive);
}

QString extractVersionFromTag(const QString &tag)
{
    static const QRegularExpression re(QStringLiteral("v?(\\d+\\.\\d+(?:\\.\\d+)?[A-Za-z0-9.+-]*)"));
    const QRegularExpressionMatch m = re.match(tag);
    return m.hasMatch() ? m.captured(1) : QString();
}

} // namespace

// ---------------------------------------------------------------------------
// DidYouKnowDialog
// ---------------------------------------------------------------------------

DidYouKnowDialog::DidYouKnowDialog(Preferences &prefs, QWidget *parent)
    : QDialog(parent)
    , prefs_(prefs)
{
    setWindowTitle(tr("Tip of the Day"));
    setSizeGripEnabled(true);

    index_ = prefs_.value(QStringLiteral("did_you_know_index")).toInt();
    if (index_ < 0 || index_ >= tipsData().size())
        index_ = 0;

    auto *layout = new QVBoxLayout(this);
    QFont titleFont = font();
    titleFont.setPointSize(titleFont.pointSize() + 3);
    const int pixSize = qMax(24, static_cast<int>(QFontMetrics(QFont()).height() * 1.75));
    auto *titleLayout = new QHBoxLayout;
    auto *icon = new QLabel(this);
    const QPixmap iconPix = QIcon(QStringLiteral(":/assets/tips/did-you-know.svg"))
                                .pixmap(QSize(pixSize, pixSize));
    icon->setPixmap(iconPix);
    auto *title = new QLabel(tr("Did you know...?"), this);
    title->setFont(titleFont);
    titleLayout->addWidget(icon);
    titleLayout->addWidget(title);
    titleLayout->addStretch();
    layout->addLayout(titleLayout);

    text_ = new QTextBrowser(this);
    text_->setOpenExternalLinks(true);
    text_->document()->setDocumentMargin(10);
    text_->setStyleSheet(QStringLiteral("QTextEdit { background: palette(base); }"));
    text_->document()->setDefaultStyleSheet(QStringLiteral(
        "b { color: grey; } tt { color: darkRed; font-weight: bold; }"));
    layout->addWidget(text_, 1);

    showTips_ = new QCheckBox(tr("Show tips on startup"), this);
    showTips_->setChecked(prefs_.value(QStringLiteral("did_you_know_on_startup")).toBool());
    connect(showTips_, &QCheckBox::toggled, this, [this](bool on) {
        prefs_.setValue(QStringLiteral("did_you_know_on_startup"), on);
        prefs_.sync();
    });
    layout->addWidget(showTips_);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto *previousButton = new QPushButton(tr("&Previous"), this);
    auto *nextButton = new QPushButton(tr("&Next"), this);
    buttons->addButton(previousButton, QDialogButtonBox::ActionRole);
    buttons->addButton(nextButton, QDialogButtonBox::ActionRole);
    connect(previousButton, &QPushButton::clicked, this, [this]() {
        decrementTip();
        showTip();
    });
    connect(nextButton, &QPushButton::clicked, this, [this]() {
        incrementTip();
        showTip();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    layout->addWidget(buttons);

    QSettings settings(QStringLiteral("Rapid Photo Downloader"),
                       QStringLiteral("Rapid Photo Downloader"));
    settings.beginGroup(QStringLiteral("DidYouKnowWindow"));
    const QSize size = settings.value(QStringLiteral("windowSize"), QSize(570, 350)).toSize();
    settings.endGroup();
    resize(size);

    showTip();
}

void DidYouKnowDialog::showTip()
{
    const auto &tips = tipsData();
    if (tips.isEmpty()) {
        text_->setHtml(QStringLiteral("<p>No tips available.</p>"));
        return;
    }
    if (index_ < 0 || index_ >= tips.size())
        index_ = 0;
    text_->setHtml(tipHtml(tips.at(index_)));
    text_->moveCursor(QTextCursor::Start);
}

void DidYouKnowDialog::incrementTip()
{
    const int count = qMax(1, static_cast<int>(tipsData().size()));
    index_ = (index_ + 1) % count;
    prefs_.setValue(QStringLiteral("did_you_know_index"), index_);
    prefs_.sync();
}

void DidYouKnowDialog::decrementTip()
{
    const int count = qMax(1, static_cast<int>(tipsData().size()));
    index_ = (index_ - 1 + count) % count;
    prefs_.setValue(QStringLiteral("did_you_know_index"), index_);
    prefs_.sync();
}

void DidYouKnowDialog::activate()
{
    showTip();
    show();
    raise();
    activateWindow();
}

void DidYouKnowDialog::closeEvent(QCloseEvent *event)
{
    incrementTip();
    QSettings settings(QStringLiteral("Rapid Photo Downloader"),
                       QStringLiteral("Rapid Photo Downloader"));
    settings.beginGroup(QStringLiteral("DidYouKnowWindow"));
    settings.setValue(QStringLiteral("windowSize"), size());
    settings.endGroup();
    event->accept();
    QDialog::closeEvent(event);
}

// ---------------------------------------------------------------------------
// WslDriveDialog
// ---------------------------------------------------------------------------

namespace {
int wslTableDriveRole()
{
    return Qt::UserRole + 1;
}
} // namespace

WslDriveDialog::WslDriveDialog(Preferences &prefs, QWidget *parent)
    : QDialog(parent)
    , prefs_(prefs)
{
    setWindowTitle(tr("Windows Drives"));
    resize(760, 420);

    auto *layout = new QVBoxLayout(this);
    autoMount_ = new QCheckBox(tr("Enable automatic mounting of Windows drives"), this);
    autoMount_->setChecked(
        prefs_.value(QStringLiteral("wsl_automount_removable_drives")).toBool());
    layout->addWidget(autoMount_);

    autoAll_ = new QRadioButton(tr("Automatically mount all Windows drives"), this);
    autoManual_ = new QRadioButton(
        tr("Only automatically mount Windows drives that are configured below"), this);
    autoAll_->setChecked(
        prefs_.value(QStringLiteral("wsl_automount_all_removable_drives")).toBool());
    autoManual_->setChecked(!autoAll_->isChecked());
    auto *radioLayout = new QVBoxLayout;
    radioLayout->setContentsMargins(20, 0, 0, 8);
    radioLayout->addWidget(autoAll_);
    radioLayout->addWidget(autoManual_);
    layout->addLayout(radioLayout);

    table_ = new QTableWidget(this);
    table_->setColumnCount(5);
    table_->setHorizontalHeaderLabels({tr("Drive"), tr("Mount Point"), tr("Mounted"),
                                       tr("Auto Mount"), tr("Auto Unmount")});
    table_->verticalHeader()->setVisible(false);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_, 1);

    auto *pendingTitle = new QLabel(tr("Pending Operations:"), this);
    layout->addWidget(pendingTitle);
    pendingLabel_ = new QLabel(this);
    pendingLabel_->setWordWrap(true);
    pendingLabel_->setMinimumHeight(40);
    pendingLabel_->setTextFormat(Qt::RichText);
    layout->addWidget(pendingLabel_);

    auto *hint = new QLabel(
        tr("Select the drives to mount or unmount, then click Apply Pending Operations. "
           "Automatic mount and unmount preferences are saved automatically."),
        this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    applyButton_ = buttons->addButton(tr("&Apply Pending Operations"),
                                      QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(applyButton_, &QPushButton::clicked, this, &WslDriveDialog::applyChanges);
    layout->addWidget(buttons);

    connect(autoMount_, &QCheckBox::toggled, this, [this](bool on) {
        if (updating_)
            return;
        prefs_.setValue(QStringLiteral("wsl_automount_removable_drives"), on);
        prefs_.sync();
        autoAll_->setEnabled(on);
        autoManual_->setEnabled(on);
        for (int row = 0; row < table_->rowCount(); ++row) {
            for (int col : {2, 3, 4}) {
                if (auto *item = table_->item(row, col)) {
                    bool enabled = on;
                    if (col == 2 && item->data(Qt::UserRole).toBool())
                        enabled = false;
                    item->setFlags(enabled ? (item->flags() | Qt::ItemIsEnabled)
                                                 | Qt::ItemIsUserCheckable
                                           : item->flags() & ~Qt::ItemIsEnabled);
                }
            }
        }
    });
    auto onModeChanged = [this]() {
        if (updating_)
            return;
        prefs_.setValue(QStringLiteral("wsl_automount_all_removable_drives"),
                        autoAll_->isChecked());
        prefs_.sync();
        table_->setEnabled(!autoAll_->isChecked());
    };
    connect(autoAll_, &QRadioButton::toggled, this, onModeChanged);
    connect(autoManual_, &QRadioButton::toggled, this, onModeChanged);
    connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *) {
        if (!updating_)
            updatePendingLabel();
    });

    rebuildTable();
}

void WslDriveDialog::updatePendingLabel()
{
    if (!pendingLabel_)
        return;
    QStringList operations;
    const QVector<WslDrive> drives = Wsl::windowsDrives();
    for (int row = 0; row < table_->rowCount() && row < drives.size(); ++row) {
        const WslDrive &drive = drives.at(row);
        const auto *mountedItem = table_->item(row, 2);
        if (!mountedItem)
            continue;
        const bool wantMounted = mountedItem->checkState() == Qt::Checked;
        const bool isMounted = !drive.mountPoint.isEmpty();
        if (wantMounted && !isMounted) {
            operations.append(tr("Mount <b>%1:</b> to %2")
                                  .arg(drive.driveLetter,
                                       Wsl::standardMountPoint(Wsl::mountRoot(),
                                                               drive.driveLetter)));
        } else if (!wantMounted && isMounted && !drive.systemMounted) {
            operations.append(tr("Unmount <b>%1:</b>").arg(drive.driveLetter));
        }
    }
    if (operations.isEmpty())
        pendingLabel_->setText(tr("None"));
    else
        pendingLabel_->setText(operations.join(QStringLiteral("<br>")));
}

void WslDriveDialog::rebuildTable()
{
    updating_ = true;
    Wsl::clearDriveCache();
    const QVector<WslDrive> drives = Wsl::windowsDrives();
    const QVector<WslDrivePreference> saved = prefs_.getWslDrives();
    table_->setRowCount(drives.size());
    const bool enabled = autoMount_->isChecked();
    for (int row = 0; row < drives.size(); ++row) {
        WslDrive drive = drives.at(row);
        for (const WslDrivePreference &pref : saved) {
            if (pref.driveLetter == drive.driveLetter) {
                drive.autoMount = pref.autoMount;
                drive.autoUnmount = pref.autoUnmount;
                break;
            }
        }
        auto *driveItem = new QTableWidgetItem(
            QStringLiteral("%1 (%2:)").arg(drive.label, drive.driveLetter));
        driveItem->setData(wslTableDriveRole(), QVariant::fromValue(drive.driveLetter));
        table_->setItem(row, 0, driveItem);
        auto *mountItem = new QTableWidgetItem(
            drive.mountPoint.isEmpty() ? tr("Not mounted") : drive.mountPoint);
        table_->setItem(row, 1, mountItem);

        auto *mountedItem = new QTableWidgetItem;
        mountedItem->setFlags((enabled ? (mountedItem->flags() | Qt::ItemIsEnabled)
                                       : mountedItem->flags() & ~Qt::ItemIsEnabled)
                              | Qt::ItemIsUserCheckable);
        mountedItem->setCheckState(drive.mountPoint.isEmpty() ? Qt::Unchecked : Qt::Checked);
        mountedItem->setData(Qt::UserRole, drive.systemMounted);
        if (drive.systemMounted)
            mountedItem->setFlags(mountedItem->flags() & ~Qt::ItemIsEnabled);
        table_->setItem(row, 2, mountedItem);

        auto *autoMountItem = new QTableWidgetItem;
        autoMountItem->setFlags((enabled ? (autoMountItem->flags() | Qt::ItemIsEnabled)
                                         : autoMountItem->flags() & ~Qt::ItemIsEnabled)
                                | Qt::ItemIsUserCheckable);
        autoMountItem->setCheckState(drive.autoMount ? Qt::Checked : Qt::Unchecked);
        table_->setItem(row, 3, autoMountItem);

        auto *autoUnmountItem = new QTableWidgetItem;
        autoUnmountItem->setFlags((enabled ? (autoUnmountItem->flags() | Qt::ItemIsEnabled)
                                           : autoUnmountItem->flags() & ~Qt::ItemIsEnabled)
                                  | Qt::ItemIsUserCheckable);
        autoUnmountItem->setCheckState(drive.autoUnmount ? Qt::Checked : Qt::Unchecked);
        table_->setItem(row, 4, autoUnmountItem);
    }
    table_->resizeColumnsToContents();
    table_->setEnabled(!autoAll_->isChecked());
    applyButton_->setEnabled(!drives.isEmpty());
    updating_ = false;
    updatePendingLabel();
}

bool WslDriveDialog::runWithPasswordPrompt(
    const std::function<bool(const QString &, QString *)> &operation, QString *error)
{
    QString err;
    if (operation(QString(), &err))
        return true;
    if (!err.contains(QStringLiteral("password"), Qt::CaseInsensitive)
        && !err.contains(QStringLiteral("terminal is required"), Qt::CaseInsensitive)
        && !err.contains(QStringLiteral("no tty present"), Qt::CaseInsensitive)
        && !err.contains(QStringLiteral("a password is required"), Qt::CaseInsensitive)
        && !err.contains(QStringLiteral("incorrect password"), Qt::CaseInsensitive)) {
        if (error)
            *error = err;
        return false;
    }
    bool ok = false;
    const QString password = QInputDialog::getText(this, tr("Mount Windows Drives"),
                                                   tr("Enter your sudo password:"),
                                                   QLineEdit::Password, QString(), &ok);
    if (!ok)
        return false;
    if (operation(password, &err))
        return true;
    if (error)
        *error = err;
    return false;
}

void WslDriveDialog::applyChanges()
{
    const QVector<WslDrive> drives = Wsl::windowsDrives();
    QVector<WslDrivePreference> prefs;
    QStringList failures;
    for (int row = 0; row < table_->rowCount() && row < drives.size(); ++row) {
        WslDrive drive = drives.at(row);
        const auto *mountedItem = table_->item(row, 2);
        const auto *autoMountItem = table_->item(row, 3);
        const auto *autoUnmountItem = table_->item(row, 4);
        if (!mountedItem || !autoMountItem || !autoUnmountItem)
            continue;
        WslDrivePreference pref;
        pref.driveLetter = drive.driveLetter;
        pref.label = drive.label;
        pref.autoMount = autoMountItem->checkState() == Qt::Checked;
        pref.autoUnmount = autoUnmountItem->checkState() == Qt::Checked;
        if (pref.autoMount || pref.autoUnmount)
            prefs.push_back(pref);
        const bool wantMounted = mountedItem->checkState() == Qt::Checked;
        const bool isMounted = !drive.mountPoint.isEmpty();
        if (wantMounted && !isMounted) {
            QString error;
            const bool ok = runWithPasswordPrompt(
                [&drive](const QString &password, QString *err) {
                    return Wsl::mountDrive(drive, Wsl::mountRoot(), password, err);
                },
                &error);
            if (!ok && !error.isEmpty())
                failures.append(tr("Mount %1:: %2").arg(drive.driveLetter, error));
        } else if (!wantMounted && isMounted && !drive.systemMounted) {
            QString error;
            const bool ok = runWithPasswordPrompt(
                [&drive](const QString &password, QString *err) {
                    return Wsl::unmountDrive(drive, password, err);
                },
                &error);
            if (!ok && !error.isEmpty())
                failures.append(tr("Unmount %1:: %2").arg(drive.driveLetter, error));
        }
    }
    prefs_.setWslDrives(prefs);
    prefs_.sync();
    rebuildTable();
    if (!failures.isEmpty()) {
        QMessageBox::warning(this, tr("Windows Drives"), failures.join(QLatin1Char('\n')));
    }
    emit drivesChanged();
}

// ---------------------------------------------------------------------------
// AboutDialog
// ---------------------------------------------------------------------------

AboutDialog::AboutDialog(QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("AboutDialog"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setStyleSheet(QStringLiteral("QDialog#AboutDialog { background-image: url(:/assets/splashscreen.png); }"));
    setFixedSize(600, 400);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    auto *version = new QLabel(QStringLiteral("0.9.38a1.dev1"), this);
    version->setFixedHeight(35);
    version->setStyleSheet(QStringLiteral("QLabel { padding-left: 16px; color: black; }"));
    mainLayout->addSpacing(45);
    mainLayout->addWidget(version);

    stack_ = new QStackedWidget(this);
    stack_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    const QString linkStyle = QStringLiteral("style=\"color: white;\"");
    auto *aboutPage = new QWidget;
    auto *aboutLayout = new QVBoxLayout(aboutPage);
    aboutLayout->setContentsMargins(0, 0, 0, 0);
    aboutLayout->addSpacing(65);
    auto *aboutLabel = new QLabel(
        QStringLiteral("<div style=\"color: white; background-color: rgba(0,0,0,130); "
                       "padding: 6px 6px 6px 16px;\">"
                       "Copyright &copy; 2007-2026 Damon Lynch.<br><br>"
                       "<a href=\"https://damonlynch.net/rapid\" %1>damonlynch.net/rapid</a>"
                       "<br><br>This program comes with absolutely no warranty.<br>"
                       "See the <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\" %1>"
                       "GNU General Public License, version 3 or later</a> for details.</div>")
            .arg(linkStyle));
    aboutLabel->setOpenExternalLinks(true);
    aboutLabel->setTextFormat(Qt::RichText);
    aboutLayout->addWidget(aboutLabel, 0, Qt::AlignLeft);
    aboutLayout->addStretch(1);
    stack_->addWidget(aboutPage);

    auto makeScrollPage = [&](const QString &html) {
        auto *scroll = new QScrollArea(this);
        scroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background-color: rgba(0,0,0,130); border: 0px; }"));
        auto *label = new QLabel(html);
        label->setTextFormat(Qt::RichText);
        label->setOpenExternalLinks(true);
        label->setWordWrap(true);
        label->setStyleSheet(QStringLiteral(
            "QLabel { color: white; padding: 6px 6px 6px 16px; background: transparent; }"));
        QFont f = font();
        f.setPointSize(qMax(6, f.pointSize() - 2));
        label->setFont(f);
        scroll->setWidget(label);
        return scroll;
    };
    auto *creditsPage = makeScrollPage(
        QStringLiteral("<div style=\"background-color: rgba(0,0,0,130); padding: 10px 10px 10px 16px;\">"
                       "Rapid Photo Downloader C++/Qt6 port.<br><br>"
                       "Credits: Damon Lynch (original author), contributors, translators, "
                       "and the open source libraries Exiv2, ExifTool, MediaInfo, libheif, "
                       "LibRaw, libgphoto2 and Qt.<br><br>"
                       "Icons and artwork: Vincent Le Moign, The Pictographers, Enes Dal, "
                       "Icons Solid, Icon Coon, Dmitriy Bunin, Pixel perfect.</div>"));
    stack_->addWidget(creditsPage);
    auto *translatorsPage = makeScrollPage(
        QStringLiteral("<div style=\"background-color: rgba(0,0,0,130); padding: 10px 10px 10px 16px;\">"
                       "Rapid Photo Downloader is translated into many languages by "
                       "community volunteers. See the project's translation files for "
                       "the full list of translators.</div>"));
    stack_->addWidget(translatorsPage);
    mainLayout->addWidget(stack_, 1);

    auto *buttonRow = new QWidget(this);
    auto *buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(16, 16, 16, 16);
    auto *buttons = new QDialogButtonBox(buttonRow);
    QPushButton *closeButton = buttons->addButton(QDialogButtonBox::Close);
    creditsButton_ = buttons->addButton(QObject::tr("Credits"), QDialogButtonBox::HelpRole);
    translatorsButton_ = buttons->addButton(QObject::tr("Translators"), QDialogButtonBox::ResetRole);
    creditsButton_->setCheckable(true);
    translatorsButton_->setCheckable(true);
    closeButton->setDefault(true);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(creditsButton_, &QPushButton::clicked, this, [this]() {
        translatorsButton_->setChecked(false);
        showPage(creditsButton_->isChecked() ? 1 : 0);
    });
    connect(translatorsButton_, &QPushButton::clicked, this, [this]() {
        creditsButton_->setChecked(false);
        showPage(translatorsButton_->isChecked() ? 2 : 0);
    });
    buttonLayout->addWidget(buttons);
    mainLayout->addWidget(buttonRow);
}

void AboutDialog::showPage(int index)
{
    if (!stack_)
        return;
    stack_->setCurrentIndex(index);
}

// ---------------------------------------------------------------------------
// ErrorReportDialog
// ---------------------------------------------------------------------------

ErrorReportDialog::ErrorReportDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Error Reports - Rapid Photo Downloader"));
    setModal(false);
    setSizeGripEnabled(true);

    auto *layout = new QVBoxLayout(this);
    log_ = new QTextBrowser(this);
    log_->setReadOnly(true);
    log_->setOpenLinks(false);
    log_->document()->setDefaultStyleSheet(QStringLiteral("h1 { font-size: large; font-weight: bold; }"));
    QFont logFont = log_->font();
    logFont.setPointSize(qMax(6, QFont().pointSize() - 1));
    log_->setFont(logFont);
    layout->addWidget(log_, 1);

    auto *findLayout = new QHBoxLayout;
    find_ = new QLineEdit(this);
    find_->setPlaceholderText(tr("Find in reports"));
    find_->setClearButtonEnabled(true);
    up_ = new QPushButton(this);
    up_->setIcon(QIcon(QStringLiteral(":/assets/icons/up.svg")));
    up_->setToolTip(tr("Find the previous occurrence of the phrase"));
    down_ = new QPushButton(this);
    down_->setIcon(QIcon(QStringLiteral(":/assets/icons/down.svg")));
    down_->setToolTip(tr("Find the next occurrence of the phrase"));
    highlightAll_ = new QPushButton(tr("&Highlight All"), this);
    highlightAll_->setCheckable(true);
    highlightAll_->setFlat(true);
    matchCase_ = new QPushButton(tr("&Match Case"), this);
    matchCase_->setCheckable(true);
    matchCase_->setFlat(true);
    wholeWords_ = new QPushButton(tr("&Whole Words"), this);
    wholeWords_->setCheckable(true);
    wholeWords_->setFlat(true);
    findResults_ = new QLabel(this);
    findResults_->setMinimumWidth(QFontMetrics(font()).horizontalAdvance(
                                      tr("%1 of %2 matches").arg(1000).arg(1000))
                                  + 16);
    findLayout->addWidget(find_);
    findLayout->addWidget(up_);
    findLayout->addWidget(down_);
    findLayout->addSpacing(8);
    findLayout->addWidget(highlightAll_);
    findLayout->addSpacing(8);
    findLayout->addWidget(matchCase_);
    findLayout->addSpacing(8);
    findLayout->addWidget(wholeWords_);
    findLayout->addSpacing(8);
    findLayout->addWidget(findResults_);
    layout->addLayout(findLayout);
    layout->addSpacing(6);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    clearButton_ = buttons->addButton(tr("Clear"), QDialogButtonBox::ActionRole);
    clearButton_->setEnabled(false);
    connect(clearButton_, &QPushButton::clicked, this, [this]() {
        entries_.clear();
        log_->clear();
        clearButton_->setEnabled(false);
        emit logCleared();
        clearSearch();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    layout->addWidget(buttons);

    connect(find_, &QLineEdit::textChanged, this, [this](const QString &) { doFind(true); });
    connect(matchCase_, &QPushButton::toggled, this, [this](bool) { doFind(false); });
    connect(wholeWords_, &QPushButton::toggled, this, [this](bool) { doFind(false); });
    connect(highlightAll_, &QPushButton::toggled, this, [this](bool) { doFind(false); });
    connect(down_, &QPushButton::clicked, this, [this]() {
        if (!findCursors_.isEmpty() && currentFindIndex_ >= 0)
            goToMatch((currentFindIndex_ + 1) % findCursors_.size());
    });
    connect(up_, &QPushButton::clicked, this, [this]() {
        if (!findCursors_.isEmpty() && currentFindIndex_ >= 0)
            goToMatch((currentFindIndex_ - 1 + findCursors_.size()) % findCursors_.size());
    });

    doFind(true);
}

QString ErrorReportDialog::htmlForEntries(const QStringList &entries) const
{
    if (entries.isEmpty())
        return QString();
    QString html = QStringLiteral("<table cellspacing=\"0\" cellpadding=\"2\">");
    for (const QString &raw : entries) {
        QString line = raw;
        static const QRegularExpression ts(QStringLiteral("^\\[[^\\]]+\\]\\s*"));
        line.remove(ts);
        const QString lower = line.toLower();
        const bool warning = line.contains(QStringLiteral("warning"), Qt::CaseInsensitive)
                             || line.startsWith(QStringLiteral("Backup warning"));
        const bool critical = lower.contains(QStringLiteral("critical"))
                              || lower.contains(QStringLiteral("fatal"));
        const bool error = !warning
                           && (lower.contains(QStringLiteral("failed"))
                               || lower.contains(QStringLiteral("error"))
                               || lower.contains(QStringLiteral("cannot"))
                               || lower.contains(QStringLiteral("could not")));
        QString icon = QStringLiteral(":/assets/report/warning.svg");
        if (critical)
            icon = QStringLiteral(":/assets/report/critical.svg");
        else if (error && !warning)
            icon = QStringLiteral(":/assets/report/error.svg");
        html += QStringLiteral("<tr><td width=\"32\" align=\"center\"><img src=\"%1\" "
                               "height=\"16\" width=\"16\"></td><td style=\"padding-bottom: "
                               "6px;\">%2</td></tr>")
                    .arg(icon, escapeHtml(line));
    }
    html += QStringLiteral("</table><p></p>");
    return html;
}

void ErrorReportDialog::setEntries(const QStringList &entries)
{
    entries_ = entries;
    clearButton_->setEnabled(!entries_.isEmpty());
    if (entries_.isEmpty()) {
        log_->clear();
    } else {
        log_->setHtml(htmlForEntries(entries_));
    }
    doFind(true);
}

void ErrorReportDialog::activate()
{
    show();
    raise();
    activateWindow();
}

void ErrorReportDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Find)) {
        find_->setFocus();
        find_->selectAll();
        return;
    }
    QDialog::keyPressEvent(event);
}

void ErrorReportDialog::clearSearch()
{
    QTextCursor cursor = log_->textCursor();
    if (cursor.hasSelection()) {
        cursor.clearSelection();
        log_->setTextCursor(cursor);
    }
    findCursors_.clear();
    currentFindIndex_ = -1;
    log_->setExtraSelections({});
}

void ErrorReportDialog::doFind(bool resetPosition)
{
    const bool hasQuery = !find_->text().isEmpty();
    up_->setEnabled(hasQuery);
    down_->setEnabled(hasQuery);
    const QString query = find_->text();
    if (query.isEmpty()) {
        clearSearch();
        findResults_->clear();
        return;
    }

    QTextDocument::FindFlags flags;
    if (matchCase_->isChecked())
        flags |= QTextDocument::FindCaseSensitively;
    if (wholeWords_->isChecked())
        flags |= QTextDocument::FindWholeWords;

    const int initialPosition = resetPosition
                                    ? 0
                                    : log_->textCursor().selectionStart();
    findCursors_.clear();
    QTextCursor cursor(log_->document());
    cursor.movePosition(QTextCursor::Start);
    QList<QTextEdit::ExtraSelection> extras;
    while (true) {
        cursor = log_->document()->find(query, cursor, flags);
        if (cursor.isNull())
            break;
        findCursors_.append(cursor);
        if (highlightAll_->isChecked()) {
            QTextEdit::ExtraSelection extra;
            extra.cursor = cursor;
            extra.format.setBackground(QColor(QStringLiteral("#cb1dfa")));
            extra.format.setForeground(Qt::white);
            extras.append(extra);
        }
    }
    log_->setExtraSelections(extras);

    if (findCursors_.isEmpty()) {
        currentFindIndex_ = -1;
        findResults_->setText(tr("Phrase not found"));
        return;
    }
    int match = 0;
    for (int i = 0; i < findCursors_.size(); ++i) {
        if (findCursors_.at(i).selectionStart() >= initialPosition) {
            match = i;
            break;
        }
    }
    goToMatch(match);
}

void ErrorReportDialog::goToMatch(int index)
{
    if (index < 0 || index >= findCursors_.size())
        return;
    currentFindIndex_ = index;
    log_->setTextCursor(findCursors_.at(index));
    log_->ensureCursorVisible();
    findResults_->setText(tr("%1 of %2 matches").arg(index + 1).arg(findCursors_.size()));
}

// ---------------------------------------------------------------------------
// Update check
// ---------------------------------------------------------------------------

void checkForNewVersion(QWidget *parent, const Preferences &prefs, bool silent)
{
    if (silent && !prefs.value(QStringLiteral("check_for_new_versions")).toBool())
        return;

    auto *nam = new QNetworkAccessManager(parent);
    QNetworkRequest request(
        QUrl(QStringLiteral("https://api.github.com/repos/blazebsc/rapid-photo-downloader/releases?per_page=20")));
    request.setRawHeader("User-Agent",
                         QByteArray("RapidPhotoDownloader/")
                             + QCoreApplication::applicationVersion().toUtf8());
    request.setRawHeader("Accept", "application/vnd.github+json");

    QNetworkReply *reply = nam->get(request);
    QTimer::singleShot(15000, reply, [reply]() {
        if (reply->isRunning())
            reply->abort();
    });
    const Preferences *prefsPtr = &prefs;
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, nam, parent, prefsPtr, silent]() {
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        const QString netError = reply->error() == QNetworkReply::NoError
                                     ? QString()
                                     : reply->errorString();
        reply->deleteLater();
        nam->deleteLater();

        if (!netError.isEmpty() || status != 200) {
            if (!silent && parent) {
                QMessageBox::warning(parent, QObject::tr("Check for Updates"),
                                     QObject::tr("Could not check for updates: %1")
                                         .arg(netError.isEmpty()
                                                  ? QStringLiteral("HTTP %1").arg(status)
                                                  : netError));
            }
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(data);
        if (!doc.isArray()) {
            if (!silent && parent) {
                QMessageBox::warning(parent, QObject::tr("Check for Updates"),
                                     QObject::tr("Could not parse the update information."));
            }
            return;
        }

        const QString current = QCoreApplication::applicationVersion();
        const bool includePrerelease =
            prefsPtr->value(QStringLiteral("include_development_release")).toBool();
        const QStringList ignored =
            prefsPtr->value(QStringLiteral("ignore_versions")).toStringList();

        QString bestVersion;
        QString bestUrl;
        QString bestName;
        for (const QJsonValue &value : doc.array()) {
            const QJsonObject obj = value.toObject();
            if (obj.value(QStringLiteral("draft")).toBool())
                continue;
            if (!includePrerelease && obj.value(QStringLiteral("prerelease")).toBool())
                continue;
            const QString tag = obj.value(QStringLiteral("tag_name")).toString();
            const QString version = extractVersionFromTag(tag);
            if (version.isEmpty())
                continue;
            if (ignored.contains(tag) || ignored.contains(version)
                || ignored.contains(QStringLiteral("v") + version)) {
                continue;
            }
            if (compareVersions(version, current) <= 0)
                continue;
            if (bestVersion.isEmpty() || compareVersions(version, bestVersion) > 0) {
                bestVersion = version;
                bestUrl = obj.value(QStringLiteral("html_url")).toString();
                bestName = obj.value(QStringLiteral("name")).toString();
            }
        }

        if (!bestVersion.isEmpty()) {
            if (!parent)
                return;
            QMessageBox box(parent);
            box.setWindowTitle(QObject::tr("Update Available"));
            box.setIcon(QMessageBox::Information);
            box.setText(QObject::tr("A newer version of Rapid Photo Downloader is available: %1")
                            .arg(bestVersion));
            box.setInformativeText(
                QObject::tr("You are currently using version %1.%2")
                    .arg(current, bestName.isEmpty() ? QString()
                                                     : QLatin1Char('\n') + bestName));
            QPushButton *open = box.addButton(QObject::tr("Open Download Page"),
                                              QMessageBox::AcceptRole);
            box.addButton(QMessageBox::Close);
            box.exec();
            if (box.clickedButton() == open && !bestUrl.isEmpty())
                QDesktopServices::openUrl(QUrl(bestUrl));
        } else if (!silent && parent) {
            QMessageBox::information(parent, QObject::tr("Check for Updates"),
                                     QObject::tr("You are using the latest version (%1).")
                                         .arg(current));
        }
    });
}


RememberResult showRememberDialog(QWidget *parent, const QString &title,
                                  const QString &message, const QString &rememberText,
                                  bool yesNo, const QString &iconResource)
{
    RememberResult result;
    QDialog dialog(parent);
    dialog.setWindowTitle(title.isEmpty() ? QObject::tr("Rapid Photo Downloader") : title);

    auto *grid = new QGridLayout(&dialog);
    grid->setSpacing(11);
    grid->setContentsMargins(11, 11, 11, 11);

    auto *iconLabel = new QLabel(&dialog);
    const QPixmap pixmap = QIcon(iconResource).pixmap(QSize(48, 48));
    iconLabel->setPixmap(pixmap);
    iconLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    auto *messageLabel = new QLabel(message, &dialog);
    messageLabel->setWordWrap(true);
    messageLabel->setTextFormat(message.contains(QLatin1String("<")) ? Qt::RichText
                                                                     : Qt::PlainText);
    messageLabel->setOpenExternalLinks(true);
    messageLabel->setMinimumWidth(360);

    QCheckBox *remember = nullptr;
    if (!rememberText.isEmpty()) {
        remember = new QCheckBox(rememberText, &dialog);
        remember->setChecked(false);
    }

    auto *buttons = new QDialogButtonBox(&dialog);
    if (yesNo) {
        buttons->addButton(QDialogButtonBox::Yes);
        buttons->addButton(QDialogButtonBox::No);
        if (QPushButton *no = buttons->button(QDialogButtonBox::No))
            no->setDefault(true);
    } else {
        buttons->addButton(QDialogButtonBox::Ok);
        if (QPushButton *ok = buttons->button(QDialogButtonBox::Ok))
            ok->setDefault(true);
    }

    grid->addWidget(iconLabel, 0, 0, 2, 1);
    grid->addWidget(messageLabel, 0, 1, 1, 1);
    if (remember)
        grid->addWidget(remember, 1, 1, 1, 1);
    grid->addWidget(buttons, 2, 0, 1, 2);

    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    result.accepted = dialog.exec() == QDialog::Accepted;
    result.remember = remember && remember->isChecked();
    return result;
}
