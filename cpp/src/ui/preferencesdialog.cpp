#include "ui/preferencesdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include "core/cache.h"
#include "core/downloader.h"
#include "core/history.h"
#include "core/preferences.h"

namespace {
QCheckBox *addCheck(QFormLayout *form, const QString &label, const QString &key,
                    QVector<QPair<QString, QCheckBox *>> &fields)
{
    auto *cb = new QCheckBox;
    form->addRow(label, cb);
    fields.append({key, cb});
    return cb;
}

QLineEdit *addLine(QFormLayout *form, const QString &label, const QString &key,
                   const QString &placeholder,
                   QVector<QPair<QString, QLineEdit *>> &fields)
{
    auto *edit = new QLineEdit;
    edit->setPlaceholderText(placeholder);
    form->addRow(label, edit);
    fields.append({key, edit});
    return edit;
}

QStringList splitList(const QString &text)
{
    QStringList out;
    for (const QString &part : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
        out.append(part.trimmed());
    if (out.isEmpty())
        out.append(QString());
    return out;
}
} // namespace

PreferencesDialog::PreferencesDialog(Preferences &prefs, QWidget *parent)
    : QDialog(parent)
    , prefs_(prefs)
{
    setWindowTitle(tr("Preferences"));
    resize(680, 560);

    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget;
    layout->addWidget(tabs, 1);

    // Display tab
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Warn when downloading all files"), QStringLiteral("warn_downloading_all"),
                 boolFields_);
        addCheck(form, tr("Warn about backup problems"), QStringLiteral("warn_backup_problem"),
                 boolFields_);
        addCheck(form, tr("Warn about missing libraries"), QStringLiteral("warn_broken_or_missing_libraries"),
                 boolFields_);
        addCheck(form, tr("Warn about filesystem metadata errors"), QStringLiteral("warn_fs_metadata_error"),
                 boolFields_);
        addCheck(form, tr("Warn about unhandled files"), QStringLiteral("warn_unhandled_files"),
                 boolFields_);
        addLine(form, tr("Ignored unhandled extensions:"), QStringLiteral("ignore_unhandled_file_exts"),
                QStringLiteral("TMP, DAT"), listFields_);
        addCheck(form, tr("Auto scroll during download"), QStringLiteral("auto_scroll"), boolFields_);
        addCheck(form, tr("Show system folders"), QStringLiteral("show_system_folders"), boolFields_);
        addCheck(form, tr("Show 'Did you know?' at startup"), QStringLiteral("did_you_know_on_startup"),
                 boolFields_);
        addCheck(form, tr("Never prompt for survey"), QStringLiteral("never_prompt_for_survey"),
                 boolFields_);
        theme_ = new QComboBox;
        theme_->addItem(tr("System default"), QStringLiteral("system"));
        theme_->addItem(tr("Light"), QStringLiteral("light"));
        theme_->addItem(tr("Dark"), QStringLiteral("dark"));
        form->addRow(tr("Theme:"), theme_);
        language_ = new QComboBox;
        language_->addItem(tr("System default"), QString());
        QStringList langs;
        const QStringList dirs = {
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations")),
            QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("../share/rapid-photo-downloader/translations")),
        };
        for (const QString &dir : dirs) {
            for (const QFileInfo &fi :
                 QDir(dir).entryInfoList({QStringLiteral("*.qm")}, QDir::Files)) {
                const QString code = fi.completeBaseName();
                if (!langs.contains(code))
                    langs.append(code);
            }
        }
        langs.sort();
        for (const QString &code : langs)
            language_->addItem(code, code);
        form->addRow(tr("Language (restart required):"), language_);
        tabs->addTab(page, tr("Display"));
    }

    // Devices tab
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Automatic device detection"), QStringLiteral("device_autodetection"), boolFields_);
        addCheck(form, tr("Only external mounts"), QStringLiteral("only_external_mounts"), boolFields_);
        addCheck(form, tr("Scan specific folders"), QStringLiteral("scan_specific_folders"), boolFields_);
        addLine(form, tr("Folders to scan:"), QStringLiteral("folders_to_scan"),
                QStringLiteral("DCIM, PRIVATE, MP_ROOT"), listFields_);
        addLine(form, tr("Ignored paths:"), QStringLiteral("ignored_paths"),
                QStringLiteral(".Trash, .thumbnails, THMBNL, __MACOSX, Screenshots"), listFields_);
        addCheck(form, tr("Use regular expressions for ignored paths"),
                 QStringLiteral("use_re_ignored_paths"), boolFields_);
        addLine(form, tr("Volume whitelist:"), QStringLiteral("volume_whitelist"), QString(), listFields_);
        addLine(form, tr("Volume blacklist:"), QStringLiteral("volume_blacklist"), QString(), listFields_);
        addLine(form, tr("Camera blacklist:"), QStringLiteral("camera_blacklist"), QString(), listFields_);
        tabs->addTab(page, tr("Devices"));
    }

    // Automation tab
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Download at startup"), QStringLiteral("auto_download_at_startup"), boolFields_);
        addCheck(form, tr("Download when device inserted"), QStringLiteral("auto_download_upon_device_insertion"),
                 boolFields_);
        addCheck(form, tr("Unmount device after download"), QStringLiteral("auto_unmount"), boolFields_);
        addCheck(form, tr("Exit when download completes"), QStringLiteral("auto_exit"), boolFields_);
        addCheck(form, tr("Move source files (TODO: not yet acted on)"), QStringLiteral("move"), boolFields_);
        addCheck(form, tr("Verify file checksums (MD5)"), QStringLiteral("verify_file"), boolFields_);
        addCheck(form, tr("Mount devices automatically"), QStringLiteral("auto_mount"), boolFields_);
        tabs->addTab(page, tr("Automation"));
    }

    // Performance tab
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Generate thumbnails"), QStringLiteral("generate_thumbnails"), boolFields_);
        addCheck(form, tr("Use thumbnail cache"), QStringLiteral("use_thumbnail_cache"), boolFields_);
        addCheck(form, tr("Save freedesktop.org thumbnails"), QStringLiteral("save_fdo_thumbnails"), boolFields_);
        auto *maxCores = new QSpinBox;
        maxCores->setRange(1, 64);
        form->addRow(tr("Max thumbnail CPU cores:"), maxCores);
        intFields_.append({QStringLiteral("max_cpu_cores"), maxCores});
        auto *keepDays = new QSpinBox;
        keepDays->setRange(1, 3650);
        form->addRow(tr("Keep thumbnails (days):"), keepDays);
        intFields_.append({QStringLiteral("keep_thumbnails_days"), keepDays});
        auto *maintenanceRow = new QHBoxLayout;
        auto *clearCacheButton = new QPushButton(tr("Delete Thumbnail Cache"));
        auto *optimizeButton = new QPushButton(tr("Optimize Cache"));
        auto *forgetButton = new QPushButton(tr("Forget Remembered Files"));
        maintenanceRow->addWidget(clearCacheButton);
        maintenanceRow->addWidget(optimizeButton);
        maintenanceRow->addWidget(forgetButton);
        form->addRow(tr("Maintenance:"), maintenanceRow);
        connect(clearCacheButton, &QPushButton::clicked, this, [this]() {
            if (QMessageBox::question(this, tr("Delete Thumbnail Cache"),
                                      tr("Delete all thumbnails in the thumbnail cache?"))
                != QMessageBox::Yes) {
                return;
            }
            ThumbnailCacheSql cache(true);
            const int count = cache.count();
            cache.clear();
            QMessageBox::information(this, tr("Delete Thumbnail Cache"),
                                     tr("Deleted %n thumbnail(s).", nullptr, count));
        });
        connect(optimizeButton, &QPushButton::clicked, this, [this]() {
            ThumbnailCacheSql cache(true);
            const auto result = cache.optimize();
            QMessageBox::information(
                this, tr("Optimize Cache"),
                tr("Removed %1 database row(s), %2 file(s); reclaimed %3 bytes.")
                    .arg(result.dbRowsRemoved)
                    .arg(result.fsFilesRemoved)
                    .arg(result.bytesReclaimed));
        });
        connect(forgetButton, &QPushButton::clicked, this, [this]() {
            if (QMessageBox::question(this, tr("Forget Remembered Files"),
                                      tr("Forget which files have been downloaded before?"))
                != QMessageBox::Yes) {
                return;
            }
            DownloadedSQL history;
            const int count = history.count();
            history.updateTable(true);
            QMessageBox::information(this, tr("Forget Remembered Files"),
                                     tr("Forgot %n file(s).", nullptr, count));
        });
        tabs->addTab(page, tr("Performance"));
    }

    // Error handling tab
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        conflictResolution_ = new QComboBox;
        conflictResolution_->addItem(tr("Skip file"), static_cast<int>(ConflictResolution::Skip));
        conflictResolution_->addItem(tr("Add unique identifier"), static_cast<int>(ConflictResolution::AddIdentifier));
        form->addRow(tr("When destination file already exists:"), conflictResolution_);
        addCheck(form, tr("Overwrite existing backup files"), QStringLiteral("backup_duplicate_overwrite"),
                 boolFields_);
        tabs->addTab(page, tr("Error Handling"));
    }

    // Metadata tab
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Force ExifTool for photos"), QStringLiteral("force_exiftool"), boolFields_);
        addCheck(form, tr("Force ExifTool for videos"), QStringLiteral("force_exiftool_video"), boolFields_);
        addCheck(form, tr("Ignore time zone changes"), QStringLiteral("ignore_time_zone_changes"), boolFields_);
        timeZoneResolution_ = new QComboBox;
        timeZoneResolution_->addItem(QStringLiteral("60"), 60);
        timeZoneResolution_->addItem(QStringLiteral("30"), 30);
        timeZoneResolution_->addItem(QStringLiteral("15"), 15);
        form->addRow(tr("Time zone offset resolution (minutes):"), timeZoneResolution_);
        tabs->addTab(page, tr("Metadata"));
    }

    // Version checking tab
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Check for new versions"), QStringLiteral("check_for_new_versions"), boolFields_);
        addCheck(form, tr("Include development releases"), QStringLiteral("include_development_release"),
                 boolFields_);
        tabs->addTab(page, tr("Version Checking"));
    }

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &PreferencesDialog::acceptChanges);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this,
            &PreferencesDialog::resetDefaults);

    reload();
}

void PreferencesDialog::reload()
{
    for (const auto &[key, cb] : boolFields_)
        cb->setChecked(prefs_.value(key).toBool());
    for (const auto &[key, spin] : intFields_)
        spin->setValue(prefs_.value(key).toInt());
    for (const auto &[key, edit] : listFields_)
        edit->setText(prefs_.value(key).toStringList().join(QStringLiteral(", ")));
    const int cr = prefs_.conflictResolution();
    const int crIndex = conflictResolution_->findData(cr);
    conflictResolution_->setCurrentIndex(crIndex >= 0 ? crIndex : 0);
    const int tzIndex = timeZoneResolution_->findData(prefs_.timeZoneOffsetResolution());
    timeZoneResolution_->setCurrentIndex(tzIndex >= 0 ? tzIndex : 0);
    if (theme_) {
        const int themeIndex = theme_->findData(prefs_.value(QStringLiteral("theme")).toString());
        theme_->setCurrentIndex(themeIndex >= 0 ? themeIndex : 0);
    }
    if (language_) {
        const int langIndex = language_->findData(prefs_.value(QStringLiteral("language")).toString());
        language_->setCurrentIndex(langIndex >= 0 ? langIndex : 0);
    }
}

void PreferencesDialog::acceptChanges()
{
    for (const auto &[key, cb] : boolFields_)
        prefs_.setValue(key, cb->isChecked());
    for (const auto &[key, spin] : intFields_)
        prefs_.setValue(key, spin->value());
    for (const auto &[key, edit] : listFields_)
        prefs_.setValue(key, splitList(edit->text()));
    prefs_.setValue(QStringLiteral("conflict_resolution"), conflictResolution_->currentData().toInt());
    prefs_.setValue(QStringLiteral("time_zone_offset_resolution"),
                    timeZoneResolution_->currentData().toInt());
    if (theme_)
        prefs_.setValue(QStringLiteral("theme"), theme_->currentData().toString());
    if (language_)
        prefs_.setValue(QStringLiteral("language"), language_->currentData().toString());
    prefs_.sync();
    emit preferencesChanged();
    accept();
}

void PreferencesDialog::resetDefaults()
{
    prefs_.reset();
    reload();
}
