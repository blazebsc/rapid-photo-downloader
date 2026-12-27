#include "ui/panels.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStorageInfo>
#include <QStyle>
#include <QTimeEdit>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "core/downloader.h"
#include "core/namegenerator.h"
#include "core/preferences.h"
#include "ui/nameeditor.h"

namespace {
QString presetLabelForPrefs(const QVector<PrefPreset> &presets, const QStringList &prefs)
{
    for (const PrefPreset &p : presets) {
        if (p.prefs == prefs)
            return p.name;
    }
    return {};
}

QString formatBytes(qint64 bytes)
{
    const double gb = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    if (gb >= 1.0)
        return QString::number(gb, 'f', 1) + QStringLiteral(" GB");
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    return QString::number(mb, 'f', 0) + QStringLiteral(" MB");
}

PresetPrefType presetTypeFor(FileKind kind, bool subfolder)
{
    if (kind == FileKind::Video)
        return subfolder ? PresetPrefType::presetVideoSubfolder : PresetPrefType::presetVideoRename;
    return subfolder ? PresetPrefType::presetPhotoSubfolder : PresetPrefType::presetPhotoRename;
}

QVector<PrefPreset> allPresetsFor(const Preferences &prefs, FileKind kind, bool subfolder)
{
    QVector<PrefPreset> presets = builtinPresetsFor(kind, !subfolder);
    const PresetPrefType type = presetTypeFor(kind, subfolder);
    const QStringList names = prefs.getCustomPresetNames(type);
    const QVector<QStringList> lists = prefs.getCustomPresetPrefLists(type);
    for (int i = 0; i < qMin(names.size(), lists.size()); ++i)
        presets.append({names.at(i), lists.at(i)});
    return presets;
}

void setComboData(QComboBox *combo, const QVector<PrefPreset> &presets, const QStringList &current,
                  const QString &customLabel)
{
    combo->blockSignals(true);
    combo->clear();
    for (const PrefPreset &p : presets)
        combo->addItem(p.name);
    combo->addItem(customLabel);
    const QString label = presetLabelForPrefs(presets, current);
    const int index = label.isEmpty() ? combo->count() - 1 : combo->findText(label);
    combo->setCurrentIndex(index >= 0 ? index : 0);
    combo->blockSignals(false);
}

NameGenerator::Input exampleInput(FileKind kind)
{
    NameGenerator::Input in;
    in.originalName = kind == FileKind::Video ? QStringLiteral("MVI_1234.MP4")
                                              : QStringLiteral("IMG_1234.CR2");
    in.metadata.dateTime = QDateTime::currentDateTime();
    in.metadata.cameraModel = QStringLiteral("Canon EOS 5D Mark II");
    in.metadata.cameraMake = QStringLiteral("Canon");
    in.metadata.iso = QStringLiteral("100");
    in.metadata.aperture = 2.8;
    in.metadata.exposureTime = {1, 4000, true};
    in.metadata.focalLength = 50.0;
    in.metadata.width = QStringLiteral("1920");
    in.metadata.height = QStringLiteral("1080");
    in.modificationTime = QDateTime::currentDateTime();
    in.creationTime = in.modificationTime;
    in.downloadStartTime = in.modificationTime;
    in.sequences = {1, 0, 1, 1};
    in.jobCode = QStringLiteral("Job Code");
    in.extensionCase = NamePrefs::Lowercase;
    in.stripCharacters = true;
    return in;
}
} // namespace

// ---------------------------------------------------------------------------
// SourcePanel
// ---------------------------------------------------------------------------

SourcePanel::SourcePanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(8);

    auto *heading = new QLabel(tr("<b>Devices</b>"));
    layout->addWidget(heading);

    tree_ = new QTreeWidget;
    tree_->setHeaderLabels({tr("Source"), tr("Status")});
    tree_->setRootIsDecorated(false);
    tree_->setAlternatingRowColors(true);
    tree_->setSelectionMode(QAbstractItemView::SingleSelection);
    tree_->setColumnWidth(0, 170);
    layout->addWidget(tree_, 1);

    connect(tree_, &QTreeWidget::itemChanged, this, &SourcePanel::onItemChanged);
    connect(tree_, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem *current, QTreeWidgetItem *) {
                if (current)
                    emit deviceSelected(current->data(0, Qt::UserRole).toString());
            });

    auto *thisComputerGroup = new QGroupBox;
    auto *groupLayout = new QVBoxLayout(thisComputerGroup);
    thisComputerCheck_ = new QCheckBox(tr("This Computer"));
    thisComputerPath_ = new QLineEdit;
    thisComputerPath_->setPlaceholderText(tr("Folder path"));
    thisComputerBrowse_ = new QPushButton(tr("Browse..."));
    auto *row = new QHBoxLayout;
    row->addWidget(thisComputerPath_, 1);
    row->addWidget(thisComputerBrowse_);
    groupLayout->addWidget(thisComputerCheck_);
    groupLayout->addLayout(row);
    layout->addWidget(thisComputerGroup);

    connect(thisComputerCheck_, &QCheckBox::checkStateChanged, this,
            &SourcePanel::onThisComputerCheckChanged);
    connect(thisComputerPath_, &QLineEdit::editingFinished, this,
            &SourcePanel::onThisComputerPathEdited);
    connect(thisComputerBrowse_, &QPushButton::clicked, this,
            &SourcePanel::onBrowseThisComputer);
}

void SourcePanel::setDevices(const QVector<DeviceInfo> &devices)
{
    updating_ = true;
    QSet<QString> present;
    for (const DeviceInfo &info : devices) {
        present.insert(info.uri);
        QTreeWidgetItem *item = items_.value(info.uri);
        if (!item) {
            item = new QTreeWidgetItem(tree_);
            item->setData(0, Qt::UserRole, info.uri);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(0, Qt::Unchecked);
            items_.insert(info.uri, item);
        }
        item->setText(0, info.displayName);
        item->setToolTip(0, info.uri);
        if (info.kind == DeviceKind::Camera || info.kind == DeviceKind::Phone)
            item->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
        else
            item->setIcon(0, style()->standardIcon(QStyle::SP_DriveHDIcon));
    }
    const auto keys = items_.keys();
    for (const QString &uri : keys) {
        if (!present.contains(uri)) {
            delete items_.take(uri);
        }
    }
    updating_ = false;
}

void SourcePanel::setDeviceStatus(const QString &uri, const QString &status)
{
    if (QTreeWidgetItem *item = items_.value(uri))
        item->setText(1, status);
}

void SourcePanel::setDeviceChecked(const QString &uri, bool checked)
{
    QTreeWidgetItem *item = items_.value(uri);
    if (!item)
        return;
    updating_ = true;
    item->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
    updating_ = false;
}

void SourcePanel::onItemChanged(QTreeWidgetItem *item, int column)
{
    if (updating_ || column != 0)
        return;
    const QString uri = item->data(0, Qt::UserRole).toString();
    emit deviceToggled(uri, item->checkState(0) == Qt::Checked);
}

void SourcePanel::setThisComputerPath(const QString &path)
{
    thisComputerPath_->blockSignals(true);
    thisComputerPath_->setText(path);
    thisComputerPath_->blockSignals(false);
}

void SourcePanel::setThisComputerChecked(bool checked)
{
    thisComputerCheck_->blockSignals(true);
    thisComputerCheck_->setChecked(checked);
    thisComputerCheck_->blockSignals(false);
}

QString SourcePanel::thisComputerPath() const
{
    return thisComputerPath_->text();
}

bool SourcePanel::thisComputerChecked() const
{
    return thisComputerCheck_->isChecked();
}

void SourcePanel::onBrowseThisComputer()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Select Folder"),
                                                          thisComputerPath_->text());
    if (dir.isEmpty())
        return;
    thisComputerPath_->setText(dir);
    onThisComputerPathEdited();
}

void SourcePanel::onThisComputerPathEdited()
{
    if (thisComputerCheck_->isChecked() && QFileInfo(thisComputerPath_->text()).isDir())
        emit thisComputerToggled(true, thisComputerPath_->text());
}

void SourcePanel::onThisComputerCheckChanged(Qt::CheckState state)
{
    if (updating_)
        return;
    emit thisComputerToggled(state == Qt::Checked, thisComputerPath_->text());
}

// ---------------------------------------------------------------------------
// DestinationPanel
// ---------------------------------------------------------------------------

DestinationPanel::DestinationPanel(Preferences &prefs, QWidget *parent)
    : QGroupBox(tr("Destination"), parent)
    , prefs_(prefs)
{
    auto *layout = new QGridLayout(this);
    layout->addWidget(new QLabel(tr("Photos:")), 0, 0);
    photoPath_ = new QLineEdit;
    photoBrowse_ = new QPushButton(tr("Browse..."));
    photoSpace_ = new QLabel;
    photoPreview_ = new QLabel;
    photoPreview_->setWordWrap(true);
    layout->addWidget(photoPath_, 0, 1);
    layout->addWidget(photoBrowse_, 0, 2);
    layout->addWidget(photoSpace_, 1, 1, 1, 2);
    layout->addWidget(photoPreview_, 2, 1, 1, 2);

    layout->addWidget(new QLabel(tr("Videos:")), 3, 0);
    videoPath_ = new QLineEdit;
    videoBrowse_ = new QPushButton(tr("Browse..."));
    videoSpace_ = new QLabel;
    videoPreview_ = new QLabel;
    videoPreview_->setWordWrap(true);
    layout->addWidget(videoPath_, 3, 1);
    layout->addWidget(videoBrowse_, 3, 2);
    layout->addWidget(videoSpace_, 4, 1, 1, 2);
    layout->addWidget(videoPreview_, 5, 1, 1, 2);
    layout->setColumnStretch(1, 1);

    connect(photoBrowse_, &QPushButton::clicked, this, &DestinationPanel::browsePhoto);
    connect(videoBrowse_, &QPushButton::clicked, this, &DestinationPanel::browseVideo);
    connect(photoPath_, &QLineEdit::editingFinished, this, &DestinationPanel::commit);
    connect(videoPath_, &QLineEdit::editingFinished, this, &DestinationPanel::commit);

    refreshFromPrefs();
}

void DestinationPanel::refreshFromPrefs()
{
    photoPath_->setText(prefs_.photoDownloadFolder());
    videoPath_->setText(prefs_.videoDownloadFolder());
    updateSpace();
}

void DestinationPanel::updateSpace()
{
    auto describe = [](const QString &path) -> QString {
        QStorageInfo storage(path);
        if (!storage.isValid() || !storage.isReady())
            return tr("Folder does not exist yet");
        return tr("Free: %1 of %2").arg(formatBytes(storage.bytesAvailable()),
                                        formatBytes(storage.bytesTotal()));
    };
    photoSpace_->setText(describe(photoPath_->text()));
    videoSpace_->setText(describe(videoPath_->text()));
}

void DestinationPanel::setSubfolderPreview(const QStringList &photoSubfolders,
                                           const QStringList &videoSubfolders)
{
    auto describe = [this](const QStringList &subs) -> QString {
        if (subs.isEmpty())
            return tr("Subfolders: (none)");
        if (subs.size() <= 3)
            return tr("Subfolders: %1").arg(subs.join(QStringLiteral(", ")));
        return tr("Subfolders: %1 (+%2 more)").arg(subs.mid(0, 3).join(QStringLiteral(", ")))
            .arg(subs.size() - 3);
    };
    photoPreview_->setText(describe(photoSubfolders));
    photoPreview_->setToolTip(photoSubfolders.join(QLatin1Char('\n')));
    videoPreview_->setText(describe(videoSubfolders));
    videoPreview_->setToolTip(videoSubfolders.join(QLatin1Char('\n')));
}

void DestinationPanel::browsePhoto()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Photo Destination"),
                                                          photoPath_->text());
    if (dir.isEmpty())
        return;
    photoPath_->setText(dir);
    commit();
}

void DestinationPanel::browseVideo()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Video Destination"),
                                                          videoPath_->text());
    if (dir.isEmpty())
        return;
    videoPath_->setText(dir);
    commit();
}

void DestinationPanel::commit()
{
    prefs_.setPhotoDownloadFolder(photoPath_->text());
    prefs_.setVideoDownloadFolder(videoPath_->text());
    prefs_.sync();
    updateSpace();
    emit preferencesChanged();
}

// ---------------------------------------------------------------------------
// RenamePanel
// ---------------------------------------------------------------------------

RenamePanel::RenamePanel(Preferences &prefs, QWidget *parent)
    : QWidget(parent)
    , prefs_(prefs)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);

    photo_.kind = FileKind::Photo;
    video_.kind = FileKind::Video;
    buildSection(this, layout, photo_, tr("Photo Names"));
    buildSection(this, layout, video_, tr("Video Names"));

    auto *optionsGroup = new QGroupBox(tr("Options"));
    auto *form = new QFormLayout(optionsGroup);

    dayStart_ = new QTimeEdit;
    dayStart_->setDisplayFormat(QStringLiteral("HH:mm"));
    form->addRow(tr("Start of day:"), dayStart_);

    downloadsToday_ = new QSpinBox;
    downloadsToday_->setRange(0, 999999);
    form->addRow(tr("Downloads today:"), downloadsToday_);

    storedNumber_ = new QSpinBox;
    storedNumber_->setRange(0, 2147483647);
    form->addRow(tr("Stored number:"), storedNumber_);

    syncRawJpg_ = new QCheckBox(tr("Synchronize RAW + JPEG"));
    form->addRow(QString(), syncRawJpg_);

    stripCharacters_ = new QCheckBox(tr("Strip invalid characters"));
    form->addRow(QString(), stripCharacters_);
    layout->addWidget(optionsGroup);
    layout->addStretch();

    connect(dayStart_, &QTimeEdit::timeChanged, this, [this](const QTime &) { commitOptions(); });
    connect(downloadsToday_, qOverload<int>(&QSpinBox::valueChanged), this,
            [this](int) { commitOptions(); });
    connect(storedNumber_, qOverload<int>(&QSpinBox::valueChanged), this,
            [this](int) { commitOptions(); });
    connect(syncRawJpg_, &QCheckBox::toggled, this, [this](bool) { commitOptions(); });
    connect(stripCharacters_, &QCheckBox::toggled, this, [this](bool) { commitOptions(); });

    refreshFromPrefs();
}

void RenamePanel::buildSection(QWidget *parent, QVBoxLayout *layout, Section &section,
                               const QString &title)
{
    auto *group = new QGroupBox(title, parent);
    auto *form = new QFormLayout(group);

    section.subfolderPreset = new QComboBox;
    section.editSubfolder = new QPushButton(tr("Edit..."));
    auto *subRow = new QHBoxLayout;
    subRow->addWidget(section.subfolderPreset, 1);
    subRow->addWidget(section.editSubfolder);
    form->addRow(tr("Subfolder:"), subRow);

    section.renamePreset = new QComboBox;
    section.editFilename = new QPushButton(tr("Edit..."));
    auto *nameRow = new QHBoxLayout;
    nameRow->addWidget(section.renamePreset, 1);
    nameRow->addWidget(section.editFilename);
    form->addRow(tr("Filename:"), nameRow);

    section.extensionCase = new QComboBox;
    section.extensionCase->addItems(
        {NamePrefs::OriginalCase, NamePrefs::Uppercase, NamePrefs::Lowercase});
    form->addRow(tr("Extension:"), section.extensionCase);

    section.example = new QLabel;
    section.example->setWordWrap(true);
    form->addRow(tr("Example:"), section.example);

    layout->addWidget(group);

    connect(section.subfolderPreset, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this, &section](int index) { onSubfolderPresetChanged(section, index); });
    connect(section.renamePreset, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this, &section](int index) { onRenamePresetChanged(section, index); });
    connect(section.editSubfolder, &QPushButton::clicked, this,
            [this, &section]() { editPrefList(section, true); });
    connect(section.editFilename, &QPushButton::clicked, this,
            [this, &section]() { editPrefList(section, false); });
    connect(section.extensionCase, &QComboBox::currentTextChanged, this, [this, &section](const QString &text) {
        if (updating_)
            return;
        if (section.kind == FileKind::Video)
            prefs_.setValue(QStringLiteral("video_extension"), text);
        else
            prefs_.setValue(QStringLiteral("photo_extension"), text);
        prefs_.sync();
        updateExample(section);
        emit preferencesChanged();
    });
}

void RenamePanel::rebuildPresetCombos(Section &section)
{
    const bool video = section.kind == FileKind::Video;
    setComboData(section.subfolderPreset, allPresetsFor(prefs_, section.kind, true),
                 video ? prefs_.videoSubfolder() : prefs_.photoSubfolder(), tr("Custom..."));
    setComboData(section.renamePreset, allPresetsFor(prefs_, section.kind, false),
                 video ? prefs_.videoRename() : prefs_.photoRename(), tr("Custom..."));
}

void RenamePanel::refreshFromPrefs()
{
    updating_ = true;
    rebuildPresetCombos(photo_);
    rebuildPresetCombos(video_);

    const QString photoExt = prefs_.photoExtension();
    const QString videoExt = prefs_.videoExtension();
    photo_.extensionCase->setCurrentText(photoExt.isEmpty() ? NamePrefs::Lowercase : photoExt);
    video_.extensionCase->setCurrentText(videoExt.isEmpty() ? NamePrefs::Lowercase : videoExt);

    const QStringList ds = prefs_.dayStart().split(QLatin1Char(':'));
    if (ds.size() == 2)
        dayStart_->setTime(QTime(ds[0].toInt(), ds[1].toInt()));
    DownloadsTodayTracker tracker = prefs_.downloadsTodayTracker();
    downloadsToday_->setValue(qMax(0, tracker.value));
    storedNumber_->setValue(prefs_.storedSequenceNo());
    syncRawJpg_->setChecked(prefs_.synchronizeRawJpg());
    stripCharacters_->setChecked(prefs_.stripCharacters());
    updating_ = false;
    updateExample(photo_);
    updateExample(video_);
}

void RenamePanel::onSubfolderPresetChanged(Section &section, int index)
{
    if (updating_ || index < 0)
        return;
    const QVector<PrefPreset> presets = allPresetsFor(prefs_, section.kind, true);
    if (index >= presets.size()) {
        editPrefList(section, true);
        return;
    }
    if (section.kind == FileKind::Video)
        prefs_.setValue(QStringLiteral("video_subfolder"), presets[index].prefs);
    else
        prefs_.setValue(QStringLiteral("photo_subfolder"), presets[index].prefs);
    prefs_.sync();
    updateExample(section);
    emit preferencesChanged();
}

void RenamePanel::onRenamePresetChanged(Section &section, int index)
{
    if (updating_ || index < 0)
        return;
    const QVector<PrefPreset> presets = allPresetsFor(prefs_, section.kind, false);
    if (index >= presets.size()) {
        editPrefList(section, false);
        return;
    }
    if (section.kind == FileKind::Video)
        prefs_.setValue(QStringLiteral("video_rename"), presets[index].prefs);
    else
        prefs_.setValue(QStringLiteral("photo_rename"), presets[index].prefs);
    prefs_.sync();
    updateExample(section);
    emit preferencesChanged();
}

void RenamePanel::editPrefList(Section &section, bool subfolder)
{
    const bool video = section.kind == FileKind::Video;
    const QStringList key = subfolder
                                ? (video ? prefs_.videoSubfolder() : prefs_.photoSubfolder())
                                : (video ? prefs_.videoRename() : prefs_.photoRename());
    const NameTarget target = subfolder
                                  ? (video ? NameTarget::VideoSubfolder : NameTarget::PhotoSubfolder)
                                  : (video ? NameTarget::VideoFile : NameTarget::PhotoFile);
    NameEditorDialog dialog(key, target, this, &prefs_);
    if (dialog.exec() != QDialog::Accepted) {
        rebuildPresetCombos(section);
        return;
    }
    const QStringList edited = dialog.prefList();
    if (subfolder) {
        if (video)
            prefs_.setValue(QStringLiteral("video_subfolder"), edited);
        else
            prefs_.setValue(QStringLiteral("photo_subfolder"), edited);
    } else {
        if (video)
            prefs_.setValue(QStringLiteral("video_rename"), edited);
        else
            prefs_.setValue(QStringLiteral("photo_rename"), edited);
    }
    prefs_.sync();
    updating_ = true;
    rebuildPresetCombos(section);
    updating_ = false;
    updateExample(section);
    emit preferencesChanged();
}

void RenamePanel::updateExample(Section &section)
{
    const bool video = section.kind == FileKind::Video;
    const QStringList subPrefs = video ? prefs_.videoSubfolder() : prefs_.photoSubfolder();
    const QStringList namePrefs = video ? prefs_.videoRename() : prefs_.photoRename();
    const NameGenerator::Input in = exampleInput(section.kind);
    NameGenerator subGen(subPrefs, video ? NameTarget::VideoSubfolder : NameTarget::PhotoSubfolder);
    NameGenerator nameGen(namePrefs, video ? NameTarget::VideoFile : NameTarget::PhotoFile);
    GenerationProblem p1, p2;
    QString sub = subGen.generate(in, &p1);
    QString name = nameGen.generate(in, &p2);
    if (sub.isEmpty())
        sub = tr("(empty)");
    if (name.isEmpty())
        name = tr("(empty)");
    section.example->setText(sub + QLatin1Char('/') + name);
}

void RenamePanel::commitOptions()
{
    if (updating_)
        return;
    prefs_.setValue(QStringLiteral("day_start"),
                    dayStart_->time().toString(QStringLiteral("HH:mm")));
    DownloadsTodayTracker tracker = prefs_.downloadsTodayTracker();
    // Setting the value without resetting the date: use the active tracker date when valid,
    // otherwise let resetDownloadsToday pick the appropriate download-day date.
    if (tracker.getDownloadsToday() < 0) {
        tracker.resetDownloadsToday(downloadsToday_->value());
    } else {
        tracker.value = downloadsToday_->value();
    }
    prefs_.saveDownloadsTodayTracker(tracker);
    prefs_.setStoredSequenceNo(storedNumber_->value());
    prefs_.setValue(QStringLiteral("synchronize_raw_jpg"), syncRawJpg_->isChecked());
    prefs_.setValue(QStringLiteral("strip_characters"), stripCharacters_->isChecked());
    prefs_.sync();
    updateExample(photo_);
    updateExample(video_);
    emit preferencesChanged();
}

// ---------------------------------------------------------------------------
// BackupPanel
// ---------------------------------------------------------------------------

BackupPanel::BackupPanel(Preferences &prefs, QWidget *parent)
    : QGroupBox(tr("Backup"), parent)
    , prefs_(prefs)
{
    auto *layout = new QGridLayout(this);
    backupFiles_ = new QCheckBox(tr("Back up files while downloading"));
    layout->addWidget(backupFiles_, 0, 0, 1, 3);
    autoDetect_ = new QCheckBox(tr("Automatically detect backup devices"));
    layout->addWidget(autoDetect_, 1, 0, 1, 3);

    layout->addWidget(new QLabel(tr("Photo location:")), 2, 0);
    photoLocation_ = new QLineEdit;
    photoBrowse_ = new QPushButton(tr("Browse..."));
    layout->addWidget(photoLocation_, 2, 1);
    layout->addWidget(photoBrowse_, 2, 2);

    layout->addWidget(new QLabel(tr("Video location:")), 3, 0);
    videoLocation_ = new QLineEdit;
    videoBrowse_ = new QPushButton(tr("Browse..."));
    layout->addWidget(videoLocation_, 3, 1);
    layout->addWidget(videoBrowse_, 3, 2);

    layout->addWidget(new QLabel(tr("Photo identifier folder:")), 4, 0);
    photoIdentifier_ = new QLineEdit;
    layout->addWidget(photoIdentifier_, 4, 1, 1, 2);
    layout->addWidget(new QLabel(tr("Video identifier folder:")), 5, 0);
    videoIdentifier_ = new QLineEdit;
    layout->addWidget(videoIdentifier_, 5, 1, 1, 2);

    overwriteDuplicates_ = new QCheckBox(tr("Overwrite existing backup files"));
    layout->addWidget(overwriteDuplicates_, 6, 0, 1, 3);
    layout->setColumnStretch(1, 1);

    connect(photoBrowse_, &QPushButton::clicked, this, &BackupPanel::browsePhoto);
    connect(videoBrowse_, &QPushButton::clicked, this, &BackupPanel::browseVideo);
    connect(backupFiles_, &QCheckBox::toggled, this, [this](bool) { commit(); });
    connect(autoDetect_, &QCheckBox::toggled, this, [this](bool) { commit(); });
    connect(overwriteDuplicates_, &QCheckBox::toggled, this, [this](bool) { commit(); });
    connect(photoLocation_, &QLineEdit::editingFinished, this, &BackupPanel::commit);
    connect(videoLocation_, &QLineEdit::editingFinished, this, &BackupPanel::commit);
    connect(photoIdentifier_, &QLineEdit::editingFinished, this, &BackupPanel::commit);
    connect(videoIdentifier_, &QLineEdit::editingFinished, this, &BackupPanel::commit);

    refreshFromPrefs();
}

void BackupPanel::refreshFromPrefs()
{
    updating_ = true;
    backupFiles_->setChecked(prefs_.backupFiles());
    autoDetect_->setChecked(prefs_.backupDeviceAutodetection());
    photoLocation_->setText(prefs_.backupPhotoLocation());
    videoLocation_->setText(prefs_.backupVideoLocation());
    photoIdentifier_->setText(prefs_.photoBackupIdentifier());
    videoIdentifier_->setText(prefs_.videoBackupIdentifier());
    overwriteDuplicates_->setChecked(prefs_.backupDuplicateOverwrite());
    updating_ = false;
}

void BackupPanel::browsePhoto()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Photo Backup Location"),
                                                          photoLocation_->text());
    if (dir.isEmpty())
        return;
    photoLocation_->setText(dir);
    commit();
}

void BackupPanel::browseVideo()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Video Backup Location"),
                                                          videoLocation_->text());
    if (dir.isEmpty())
        return;
    videoLocation_->setText(dir);
    commit();
}

void BackupPanel::commit()
{
    if (updating_)
        return;
    prefs_.setValue(QStringLiteral("backup_files"), backupFiles_->isChecked());
    prefs_.setValue(QStringLiteral("backup_device_autodetection"), autoDetect_->isChecked());
    prefs_.setValue(QStringLiteral("backup_photo_location"), photoLocation_->text());
    prefs_.setValue(QStringLiteral("backup_video_location"), videoLocation_->text());
    prefs_.setValue(QStringLiteral("photo_backup_identifier"), photoIdentifier_->text());
    prefs_.setValue(QStringLiteral("video_backup_identifier"), videoIdentifier_->text());
    prefs_.setValue(QStringLiteral("backup_duplicate_overwrite"), overwriteDuplicates_->isChecked());
    prefs_.sync();
    emit preferencesChanged();
}

// ---------------------------------------------------------------------------
// JobCodePanel
// ---------------------------------------------------------------------------

JobCodePanel::JobCodePanel(Preferences &prefs, QWidget *parent)
    : QGroupBox(tr("Job Code"), parent)
    , prefs_(prefs)
{
    auto *layout = new QHBoxLayout(this);
    combo_ = new QComboBox;
    combo_->setEditable(true);
    combo_->setInsertPolicy(QComboBox::NoInsert);
    layout->addWidget(combo_, 1);
    connect(combo_, qOverload<int>(&QComboBox::activated), this, [this](int) {
        if (!updating_)
            commit();
    });
    if (combo_->lineEdit()) {
        connect(combo_->lineEdit(), &QLineEdit::editingFinished, this, [this]() {
            if (!updating_)
                commit();
        });
    }
    refreshFromPrefs();
}

void JobCodePanel::refreshFromPrefs()
{
    updating_ = true;
    combo_->clear();
    combo_->addItems(prefs_.jobCodes());
    combo_->setCurrentIndex(0);
    updating_ = false;
}

QString JobCodePanel::currentJobCode() const
{
    const QString text = combo_->currentText().trimmed();
    if (!text.isEmpty())
        return text;
    return prefs_.mostRecentJobCode();
}

void JobCodePanel::commit()
{
    const QString code = combo_->currentText().trimmed();
    if (code.isEmpty())
        return;
    QStringList codes = prefs_.jobCodes();
    if (!codes.contains(code)) {
        codes.prepend(code);
        prefs_.setValue(QStringLiteral("job_codes"), codes);
        updating_ = true;
        combo_->insertItem(0, code);
        combo_->setCurrentIndex(0);
        updating_ = false;
    } else if (codes.first() != code) {
        // Move most recently used code to the top (matches Python behaviour).
        codes.removeAll(code);
        codes.prepend(code);
        prefs_.setValue(QStringLiteral("job_codes"), codes);
    }
    prefs_.sync();
    emit jobCodeChanged(code);
}
