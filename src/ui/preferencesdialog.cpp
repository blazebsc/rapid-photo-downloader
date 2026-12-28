#include "ui/preferencesdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QRegularExpression>
#include <QTabWidget>
#include <QThread>
#include <QUrl>
#include <QVBoxLayout>

#include "core/cache.h"
#include "core/downloader.h"
#include "core/history.h"
#include "core/preferences.h"

namespace {
QCheckBox *addCheck(QFormLayout *form, const QString &label, const QString &key,
                    QVector<QPair<QString, QCheckBox *>> &fields, const QString &tip = {})
{
    auto *cb = new QCheckBox;
    if (!tip.isEmpty())
        cb->setToolTip(tip);
    form->addRow(label, cb);
    fields.append({key, cb});
    return cb;
}

QLineEdit *addLine(QFormLayout *form, const QString &label, const QString &key,
                   const QString &placeholder,
                   QVector<QPair<QString, QLineEdit *>> &fields, const QString &tip = {})
{
    auto *edit = new QLineEdit;
    edit->setPlaceholderText(placeholder);
    if (!tip.isEmpty())
        edit->setToolTip(tip);
    form->addRow(label, edit);
    fields.append({key, edit});
    return edit;
}

QSpinBox *addSpin(QFormLayout *form, const QString &label, const QString &key, int min, int max,
                  QVector<QPair<QString, QSpinBox *>> &fields, const QString &tip = {})
{
    auto *spin = new QSpinBox;
    spin->setRange(min, max);
    if (!tip.isEmpty())
        spin->setToolTip(tip);
    form->addRow(label, spin);
    fields.append({key, spin});
    return spin;
}

QComboBox *addCombo(QFormLayout *form, const QString &label, const QString &key,
                    const QVector<QPair<QString, QVariant>> &items,
                    QVector<PreferencesDialog::ComboField> &fields, const QString &tip = {})
{
    auto *combo = new QComboBox;
    for (const auto &item : items)
        combo->addItem(item.first, item.second);
    if (!tip.isEmpty())
        combo->setToolTip(tip);
    form->addRow(label, combo);
    fields.append({key, combo});
    return combo;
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
    resize(720, 640);

    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget;
    layout->addWidget(tabs, 1);

    // ----- Display / Warnings / Completed Downloads / Consolidation ----------------
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);

        QVector<QPair<QString, QVariant>> themes = {
            {tr("System default"), QStringLiteral("system")},
            {tr("Light"), QStringLiteral("light")},
            {tr("Dark"), QStringLiteral("dark")},
        };
        addCombo(form, tr("Theme:"), QStringLiteral("theme"), themes, comboFields_);

        auto *language = new QComboBox;
        language->addItem(tr("System default"), QString());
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
            language->addItem(code, code);
        form->addRow(tr("Language (restart required):"), language);
        comboFields_.append({QStringLiteral("language"), language});

        addCheck(form, tr("Show system folders"), QStringLiteral("show_system_folders"), boolFields_);
        addCheck(form, tr("Auto scroll during download"), QStringLiteral("auto_scroll"), boolFields_);
        addCheck(form, tr("Show detailed time remaining"), QStringLiteral("detailed_time_remaining"),
                 boolFields_);
        addCheck(form, tr("Show 'Did you know?' at startup"),
                 QStringLiteral("did_you_know_on_startup"), boolFields_);
        addCheck(form, tr("Never prompt for survey"), QStringLiteral("never_prompt_for_survey"),
                 boolFields_);

        form->addRow(new QLabel(tr("<b>Program Warnings</b>")));
        addCheck(form, tr("Warn when downloading files currently not displayed"),
                 QStringLiteral("warn_downloading_all"), boolFields_);
        addCheck(form, tr("Warn about backup problems"), QStringLiteral("warn_backup_problem"),
                 boolFields_);
        addCheck(form, tr("Warn about missing libraries"),
                 QStringLiteral("warn_broken_or_missing_libraries"), boolFields_);
        addCheck(form, tr("Warn about filesystem metadata errors"),
                 QStringLiteral("warn_fs_metadata_error"), boolFields_);
        addCheck(form, tr("Warn about unhandled files"), QStringLiteral("warn_unhandled_files"),
                 boolFields_);
        addLine(form, tr("Ignored unhandled extensions:"), QStringLiteral("ignore_unhandled_file_exts"),
                QStringLiteral("TMP, DAT"), listFields_);

        form->addRow(new QLabel(tr("<b>Job Codes / Consolidation</b>")));
        QVector<QPair<QString, QVariant>> sortKeys = {
            {tr("Last Used"), 0},
            {tr("Job Code"), 1},
        };
        addCombo(form, tr("Job Code sort:"), QStringLiteral("job_code_sort_key"), sortKeys,
                 comboFields_);
        QVector<QPair<QString, QVariant>> sortOrders = {
            {tr("Ascending"), 0},
            {tr("Descending"), 1},
        };
        addCombo(form, tr("Job Code sort order:"), QStringLiteral("job_code_sort_order"),
                 sortOrders, comboFields_);
        addCheck(form, tr("Consolidate files across devices and downloads"),
                 QStringLiteral("consolidate_identical"), boolFields_);
        QVector<QPair<QString, QVariant>> treatRaw = {
            {tr("One photo"), 1},
            {tr("Two photos"), 2},
        };
        addCombo(form, tr("Treat matching RAW and JPEG files as:"),
                 QStringLiteral("treat_raw_jpeg"), treatRaw, comboFields_);
        QVector<QPair<QString, QVariant>> markRaw = {
            {tr("Do not mark JPEG for download"), 1},
            {tr("Do not mark RAW for download"), 2},
            {tr("Mark both for download"), 3},
        };
        addCombo(form, tr("With matching RAW and JPEG photos:"),
                 QStringLiteral("mark_raw_jpeg"), markRaw, comboFields_);
        QVector<QPair<QString, QVariant>> completed = {
            {tr("Keep displaying completed downloads"), 1},
            {tr("Clear completed downloads"), 2},
            {tr("Prompt for what to do"), 3},
        };
        addCombo(form, tr("When a device is inserted while completed downloads are displayed:"),
                 QStringLiteral("completed_downloads"), completed, comboFields_);
        tabs->addTab(page, tr("Display"));
    }

    // ----- Devices ----------------------------------------------------------------
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Automatic device detection"), QStringLiteral("device_autodetection"),
                 boolFields_);
        addCheck(form, tr("Only external mounts"), QStringLiteral("only_external_mounts"),
                 boolFields_);
        addCheck(form, tr("Scan specific folders"), QStringLiteral("scan_specific_folders"),
                 boolFields_);
        addLine(form, tr("Folders to scan:"), QStringLiteral("folders_to_scan"),
                QStringLiteral("DCIM, PRIVATE, MP_ROOT"), listFields_);
        addLine(form, tr("Ignored paths:"), QStringLiteral("ignored_paths"),
                QStringLiteral(".Trash, .thumbnails, THMBNL, __MACOSX, Screenshots"),
                listFields_);
        addCheck(form, tr("Use regular expressions for ignored paths"),
                 QStringLiteral("use_re_ignored_paths"), boolFields_);
        addLine(form, tr("Volume whitelist:"), QStringLiteral("volume_whitelist"), QString(),
                listFields_);
        addLine(form, tr("Volume blacklist:"), QStringLiteral("volume_blacklist"), QString(),
                listFields_);
        addLine(form, tr("Camera blacklist:"), QStringLiteral("camera_blacklist"), QString(),
                listFields_);
        form->addRow(new QLabel(tr("<b>Windows Subsystem for Linux</b>")));
        addCheck(form, tr("Automatically mount removable drives"),
                 QStringLiteral("wsl_automount_removable_drives"), boolFields_);
        addCheck(form, tr("Automatically mount all removable drives"),
                 QStringLiteral("wsl_automount_all_removable_drives"), boolFields_);
        tabs->addTab(page, tr("Devices"));
    }

    // ----- Automation -------------------------------------------------------------
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Mount devices automatically"), QStringLiteral("auto_mount"),
                 boolFields_);
        addCheck(form, tr("Download at startup"), QStringLiteral("auto_download_at_startup"),
                 boolFields_);
        addCheck(form, tr("Download when device inserted"),
                 QStringLiteral("auto_download_upon_device_insertion"), boolFields_);
        addCheck(form, tr("Unmount device after download"), QStringLiteral("auto_unmount"),
                 boolFields_);
        addCheck(form, tr("Exit when download completes"), QStringLiteral("auto_exit"),
                 boolFields_);
        addCheck(form, tr("Exit even if download had warnings or errors"),
                 QStringLiteral("auto_exit_force"), boolFields_);
        addCheck(form, tr("Move source files (delete from source after successful download)"),
                 QStringLiteral("move"), boolFields_,
                 tr("Delete files from the source device after they have been successfully "
                    "downloaded and backed up."));
        addCheck(form, tr("Verify file checksums (MD5)"), QStringLiteral("verify_file"),
                 boolFields_);
        tabs->addTab(page, tr("Automation"));
    }

    // ----- Performance ------------------------------------------------------------
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Generate thumbnails"), QStringLiteral("generate_thumbnails"),
                 boolFields_);
        addCheck(form, tr("Use thumbnail cache"), QStringLiteral("use_thumbnail_cache"),
                 boolFields_);
        addCheck(form, tr("Save freedesktop.org thumbnails"),
                 QStringLiteral("save_fdo_thumbnails"), boolFields_);
        addSpin(form, tr("Max thumbnail CPU cores:"), QStringLiteral("max_cpu_cores"), 1, 64,
                intFields_);
        addSpin(form, tr("Keep thumbnails (days):"), QStringLiteral("keep_thumbnails_days"), 1,
                3650, intFields_);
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

    // ----- Destinations / Rename --------------------------------------------------
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addLine(form, tr("Photo destination folder:"), QStringLiteral("photo_download_folder"),
                QString(), stringFields_);
        addLine(form, tr("Video destination folder:"), QStringLiteral("video_download_folder"),
                QString(), stringFields_);
        const QVector<QPair<QString, QVariant>> extensionCases = {
            {tr("Lowercase"), NamePrefs::Lowercase},
            {tr("Uppercase"), NamePrefs::Uppercase},
            {tr("Original Case"), NamePrefs::OriginalCase},
        };
        addCombo(form, tr("Photo extension case:"), QStringLiteral("photo_extension"),
                 extensionCases, comboFields_);
        addCombo(form, tr("Video extension case:"), QStringLiteral("video_extension"),
                 extensionCases, comboFields_);
        addLine(form, tr("Day start (HH:MM):"), QStringLiteral("day_start"),
                QStringLiteral("03:00"), stringFields_);
        addCheck(form, tr("Strip incompatible characters"), QStringLiteral("strip_characters"),
                 boolFields_);
        addCheck(form, tr("Synchronize RAW + JPEG"), QStringLiteral("synchronize_raw_jpg"),
                 boolFields_);
        addCheck(form, tr("Remember Job Codes"), QStringLiteral("remember_job_code"),
                 boolFields_);
        addSpin(form, tr("Timeline threshold (seconds):"), QStringLiteral("proximity_seconds"),
                5, 86400, intFields_);
        tabs->addTab(page, tr("Destinations"));
    }

    // ----- Backup -----------------------------------------------------------------
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Back up photos and videos when downloading"),
                 QStringLiteral("backup_files"), boolFields_);
        addCheck(form, tr("Automatically detect backup devices"),
                 QStringLiteral("backup_device_autodetection"), boolFields_);
        addLine(form, tr("Photo folder identifier:"), QStringLiteral("photo_backup_identifier"),
                QStringLiteral("Pictures"), stringFields_);
        addLine(form, tr("Video folder identifier:"), QStringLiteral("video_backup_identifier"),
                QStringLiteral("Videos"), stringFields_);
        addLine(form, tr("Photo backup location:"), QStringLiteral("backup_photo_location"),
                QString(), stringFields_);
        addLine(form, tr("Video backup location:"), QStringLiteral("backup_video_location"),
                QString(), stringFields_);
        addLine(form, tr("Photo backup destinations:"),
                QStringLiteral("photo_backup_destinations"), QString(), listFields_);
        addLine(form, tr("Video backup destinations:"),
                QStringLiteral("video_backup_destinations"), QString(), listFields_);
        tabs->addTab(page, tr("Backup"));
    }

    // ----- Error handling / Metadata / Version ------------------------------------
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        QVector<QPair<QString, QVariant>> crs = {
            {tr("Skip file"), static_cast<int>(ConflictResolution::Skip)},
            {tr("Add unique identifier"),
             static_cast<int>(ConflictResolution::AddIdentifier)},
        };
        addCombo(form, tr("When destination file already exists:"),
                 QStringLiteral("conflict_resolution"), crs, comboFields_);
        addCheck(form, tr("Overwrite existing backup files"),
                 QStringLiteral("backup_duplicate_overwrite"), boolFields_);
        addCheck(form, tr("Force ExifTool for photos"), QStringLiteral("force_exiftool"),
                 boolFields_);
        addCheck(form, tr("Force ExifTool for videos"),
                 QStringLiteral("force_exiftool_video"), boolFields_);
        addCheck(form, tr("Ignore DNG date/time metadata on MTP devices"),
                 QStringLiteral("ignore_mdatatime_for_mtp_dng"), boolFields_);
        addCheck(form, tr("Ignore time zone changes"),
                 QStringLiteral("ignore_time_zone_changes"), boolFields_);
        QVector<QPair<QString, QVariant>> tzs = {
            {QStringLiteral("60"), 60},
            {QStringLiteral("30"), 30},
            {QStringLiteral("15"), 15},
        };
        addCombo(form, tr("Time zone offset resolution (minutes):"),
                 QStringLiteral("time_zone_offset_resolution"), tzs, comboFields_);
        tabs->addTab(page, tr("Metadata"));
    }

    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        addCheck(form, tr("Check for new versions"),
                 QStringLiteral("check_for_new_versions"), boolFields_);
        addCheck(form, tr("Include development releases"),
                 QStringLiteral("include_development_release"), boolFields_);
        addLine(form, tr("Ignored versions:"), QStringLiteral("ignore_versions"), QString(),
                listFields_);
        tabs->addTab(page, tr("Version Checking"));
    }

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults
        | QDialogButtonBox::Help);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &PreferencesDialog::acceptChanges);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this,
            &PreferencesDialog::resetDefaults);
    connect(buttons->button(QDialogButtonBox::Help), &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://damonlynch.net/rapid/help.html")));
    });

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
    for (const auto &[key, edit] : stringFields_)
        edit->setText(prefs_.value(key).toString());
    for (const ComboField &field : comboFields_) {
        const QVariant value = prefs_.value(field.key);
        int idx = field.combo->findData(value);
        if (idx < 0) {
            // QSettings may deserialize numbers as qlonglong depending on backend.
            if (value.canConvert<int>())
                idx = field.combo->findData(value.toInt());
        }
        if (idx < 0 && value.canConvert<QString>())
            idx = field.combo->findData(value.toString());
        field.combo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
}

void PreferencesDialog::acceptChanges()
{
    const QStringList scanKeys = {
        QStringLiteral("only_external_mounts"),
        QStringLiteral("device_autodetection"),
        QStringLiteral("scan_specific_folders"),
        QStringLiteral("folders_to_scan"),
        QStringLiteral("ignored_paths"),
        QStringLiteral("use_re_ignored_paths"),
        QStringLiteral("volume_whitelist"),
        QStringLiteral("volume_blacklist"),
        QStringLiteral("camera_blacklist"),
        QStringLiteral("warn_unhandled_files"),
        QStringLiteral("ignore_unhandled_file_exts"),
        QStringLiteral("force_exiftool"),
        QStringLiteral("force_exiftool_video"),
        QStringLiteral("ignore_time_zone_changes"),
        QStringLiteral("time_zone_offset_resolution"),
    };
    QHash<QString, QVariant> oldScanValues;
    for (const QString &key : scanKeys)
        oldScanValues.insert(key, prefs_.value(key));

    for (const auto &[key, cb] : boolFields_)
        prefs_.setValue(key, cb->isChecked());
    for (const auto &[key, spin] : intFields_)
        prefs_.setValue(key, spin->value());
    for (const auto &[key, edit] : listFields_) {
        QStringList values = splitList(edit->text());
        if (key == QLatin1String("ignore_unhandled_file_exts")) {
            QStringList normalized;
            for (QString ext : values) {
                ext = ext.trimmed().toUpper();
                while (ext.startsWith(QLatin1Char('.')))
                    ext.remove(0, 1);
                if (!ext.isEmpty() && !normalized.contains(ext))
                    normalized.append(ext);
            }
            if (normalized.isEmpty())
                normalized.append(QString());
            values = normalized;
        } else if (key == QLatin1String("ignored_paths") && prefs_.value(QStringLiteral("use_re_ignored_paths")).toBool()) {
            QStringList invalid;
            for (const QString &pattern : values) {
                if (!pattern.isEmpty() && !QRegularExpression(pattern).isValid())
                    invalid.append(pattern);
            }
            if (!invalid.isEmpty()) {
                QMessageBox::warning(this, tr("Invalid Regular Expression"),
                                     tr("Invalid regular expression(s):\n%1")
                                         .arg(invalid.join(QLatin1Char('\n'))));
                return;
            }
        }
        prefs_.setValue(key, values);
    }
    for (const auto &[key, edit] : stringFields_)
        prefs_.setValue(key, edit->text());
    for (const ComboField &field : comboFields_)
        prefs_.setValue(field.key, field.combo->currentData());
    const int cores = QThread::idealThreadCount();
    if (cores > 0 && prefs_.maxCpuCores() > cores)
        prefs_.setValue(QStringLiteral("max_cpu_cores"), cores);
    prefs_.sync();
    bool scanChanged = false;
    for (const QString &key : scanKeys) {
        if (oldScanValues.value(key) != prefs_.value(key)) {
            scanChanged = true;
            break;
        }
    }
    if (scanChanged)
        emit scanPreferencesChanged();
    emit preferencesChanged();
    accept();
}

void PreferencesDialog::resetDefaults()
{
    prefs_.reset();
    reload();
}
