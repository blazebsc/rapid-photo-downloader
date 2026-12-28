#include "ui/nameeditor.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/preferences.h"

namespace {

bool isVideoTarget(NameTarget target)
{
    return target == NameTarget::VideoFile || target == NameTarget::VideoSubfolder;
}

bool isSubfolderTarget(NameTarget target)
{
    return target == NameTarget::PhotoSubfolder || target == NameTarget::VideoSubfolder;
}

QStringList level1Options(const QString &l0, NameTarget target)
{
    const bool video = isVideoTarget(target);
    if (l0 == NamePrefs::DateTime) {
        return video
                   ? QStringList{NamePrefs::VideoDate, NamePrefs::Today, NamePrefs::Yesterday,
                                 NamePrefs::DownloadTime}
                   : QStringList{NamePrefs::ImageDate, NamePrefs::Today, NamePrefs::Yesterday,
                                 NamePrefs::DownloadTime};
    }
    if (l0 == NamePrefs::Filename) {
        QStringList options{NamePrefs::Name, NamePrefs::Extension};
        options.append(video ? NamePrefs::VideoNumber : NamePrefs::ImageNumber);
        return options;
    }
    if (l0 == NamePrefs::Metadata) {
        if (video)
            return {NamePrefs::Codec, NamePrefs::Width, NamePrefs::Height, NamePrefs::Fps,
                    NamePrefs::Length};
        return {NamePrefs::Aperture, NamePrefs::Iso, NamePrefs::ExposureTime,
                NamePrefs::FocalLength, NamePrefs::CameraMake, NamePrefs::CameraModel,
                NamePrefs::ShortCameraModel, NamePrefs::ShortCameraModelHyphen,
                NamePrefs::SerialNumber, NamePrefs::ShutterCount, NamePrefs::FileNumber,
                NamePrefs::OwnerName, NamePrefs::Copyright, NamePrefs::Artist};
    }
    if (l0 == NamePrefs::Sequences) {
        return {NamePrefs::DownloadSeqNumber, NamePrefs::SessionSeqNumber,
                NamePrefs::StoredSeqNumber, NamePrefs::SequenceLetter};
    }
    if (l0 == NamePrefs::Text)
        return {QStringLiteral("(text)")};
    return {QString()};
}

QStringList level2Options(const QString &l0, const QString &l1)
{
    if (l0 == NamePrefs::DateTime) {
        if (l1 == NamePrefs::ImageDate || l1 == NamePrefs::VideoDate) {
            QStringList options = NamePrefs::dateTimeL2();
            options.append(NamePrefs::Subseconds);
            return options;
        }
        return NamePrefs::dateTimeL2();
    }
    if (l0 == NamePrefs::Filename) {
        if (l1 == NamePrefs::ImageNumber || l1 == NamePrefs::VideoNumber) {
            return {NamePrefs::ImageNumberAll, NamePrefs::ImageNumber1, NamePrefs::ImageNumber2,
                    NamePrefs::ImageNumber3, NamePrefs::ImageNumber4};
        }
        return {NamePrefs::OriginalCase, NamePrefs::Uppercase, NamePrefs::Lowercase};
    }
    if (l0 == NamePrefs::Metadata) {
        if (l1 == NamePrefs::CameraMake || l1 == NamePrefs::CameraModel
            || l1 == NamePrefs::ShortCameraModel || l1 == NamePrefs::ShortCameraModelHyphen
            || l1 == NamePrefs::OwnerName || l1 == NamePrefs::Copyright
            || l1 == NamePrefs::Artist || l1 == NamePrefs::Codec) {
            return {NamePrefs::OriginalCase, NamePrefs::Uppercase, NamePrefs::Lowercase};
        }
        if (l1 == NamePrefs::ShutterCount)
            return NamePrefs::shutterCountL2();
        if (l1 == NamePrefs::FileNumber)
            return {NamePrefs::FileNumberFolder, NamePrefs::FileNumberAll};
        return {QString()};
    }
    if (l0 == NamePrefs::Sequences) {
        if (l1 == NamePrefs::SequenceLetter)
            return {NamePrefs::Uppercase, NamePrefs::Lowercase};
        return NamePrefs::sequenceNumbersL2();
    }
    return {QString()};
}

bool runComponentDialog(QWidget *parent, NameTarget target, const bool isNew,
                        const QStringList &existing, QStringList &result)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(isNew ? QObject::tr("Add Component") : QObject::tr("Edit Component"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;

    auto *l0Combo = new QComboBox;
    if (isNew) {
        l0Combo->addItems({NamePrefs::DateTime, NamePrefs::Text, NamePrefs::Filename,
                           NamePrefs::Metadata, NamePrefs::Sequences, NamePrefs::JobCode});
        if (isSubfolderTarget(target))
            l0Combo->addItem(NamePrefs::Separator);
    } else {
        l0Combo->addItem(existing.value(0));
        l0Combo->setEnabled(false);
    }
    auto *textEdit = new QLineEdit;
    auto *l1Combo = new QComboBox;
    auto *l2Combo = new QComboBox;
    form->addRow(QObject::tr("Category:"), l0Combo);
    form->addRow(QObject::tr("Text:"), textEdit);
    form->addRow(QObject::tr("Value:"), l1Combo);
    form->addRow(QObject::tr("Format:"), l2Combo);
    layout->addLayout(form);

    auto updateL2 = [&]() {
        const QString l0 = l0Combo->currentText();
        const QString l1 = l0 == NamePrefs::Text ? textEdit->text() : l1Combo->currentText();
        const QStringList l2s = level2Options(l0, l1);
        const QString previous = l2Combo->currentText();
        l2Combo->blockSignals(true);
        l2Combo->clear();
        l2Combo->addItems(l2s);
        const int idx = l2s.indexOf(previous);
        if (idx >= 0)
            l2Combo->setCurrentIndex(idx);
        l2Combo->setEnabled(l2s.size() > 1 || (!l2s.isEmpty() && !l2s.first().isEmpty()));
        l2Combo->blockSignals(false);
    };
    auto updateL1 = [&]() {
        const QString l0 = l0Combo->currentText();
        const QString previous = l1Combo->currentText();
        const bool isText = l0 == NamePrefs::Text;
        textEdit->setVisible(isText);
        form->labelForField(textEdit)->setVisible(isText);
        l1Combo->setEnabled(!isText && l0 != NamePrefs::JobCode && l0 != NamePrefs::Separator);
        l1Combo->blockSignals(true);
        l1Combo->clear();
        if (!isText) {
            const QStringList l1s = level1Options(l0, target);
            l1Combo->addItems(l1s);
            const int idx = l1s.indexOf(previous);
            if (idx >= 0)
                l1Combo->setCurrentIndex(idx);
        }
        l1Combo->blockSignals(false);
        updateL2();
    };

    QObject::connect(l0Combo, &QComboBox::currentTextChanged, &dialog, [&]() { updateL1(); });
    QObject::connect(l1Combo, &QComboBox::currentTextChanged, &dialog, [&]() { updateL2(); });
    QObject::connect(textEdit, &QLineEdit::textChanged, &dialog, [&]() { updateL2(); });

    if (!isNew) {
        const QString l0 = existing.value(0);
        const QString l1 = existing.value(1);
        const QString l2 = existing.value(2);
        l0Combo->setCurrentText(l0);
        if (l0 == NamePrefs::Text) {
            textEdit->setText(l1);
        } else {
            updateL1();
            if (l1Combo->findText(l1) >= 0)
                l1Combo->setCurrentText(l1);
        }
        updateL2();
        if (l2Combo->findText(l2) >= 0)
            l2Combo->setCurrentText(l2);
        else if (l2.isEmpty())
            l2Combo->setEditText(QString());
    } else {
        updateL1();
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted)
        return false;

    const QString l0 = l0Combo->currentText();
    if (l0 == NamePrefs::Separator) {
        result = {NamePrefs::Separator, QString(), QString()};
    } else if (l0 == NamePrefs::Text) {
        result = {NamePrefs::Text, textEdit->text(), QString()};
    } else if (l0 == NamePrefs::JobCode) {
        result = {NamePrefs::JobCode, QString(), QString()};
    } else {
        result = {l0, l1Combo->currentText(), l2Combo->currentText()};
    }
    return true;
}

} // namespace

NameEditorDialog::NameEditorDialog(const QStringList &prefList, NameTarget target, QWidget *parent,
                                   Preferences *prefs,
                                   std::optional<NameGenerator::Input> sample)
    : QDialog(parent)
    , prefs_(prefList)
    , target_(target)
    , settings_(prefs)
    , sample_(std::move(sample))
{
    setWindowTitle(isSubfolderTarget(target) ? tr("Edit Subfolder Generation")
                                             : tr("Edit Filename Generation"));
    resize(620, 460);

    auto *layout = new QVBoxLayout(this);
    auto *info = new QLabel(isSubfolderTarget(target)
                                ? tr("Build the subfolder path from components. "
                                     "The separator creates nested folders.")
                                : tr("Build the filename from components. "
                                     "The file extension is added automatically."));
    info->setWordWrap(true);
    layout->addWidget(info);

    list_ = new QListWidget;
    layout->addWidget(list_, 1);

    auto *row = new QHBoxLayout;
    auto *addButton = new QPushButton(tr("Add..."));
    editButton_ = new QPushButton(tr("Edit..."));
    removeButton_ = new QPushButton(tr("Remove"));
    upButton_ = new QPushButton(tr("Move Up"));
    downButton_ = new QPushButton(tr("Move Down"));
    row->addWidget(addButton);
    row->addWidget(editButton_);
    row->addWidget(removeButton_);
    row->addStretch();
    row->addWidget(upButton_);
    row->addWidget(downButton_);
    layout->addLayout(row);

    preview_ = new QLabel;
    preview_->setTextFormat(Qt::RichText);
    preview_->setWordWrap(true);
    layout->addWidget(preview_);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    if (settings_) {
        auto *savePresetButton = buttons->addButton(tr("Save as Preset..."),
                                                    QDialogButtonBox::ActionRole);
        connect(savePresetButton, &QPushButton::clicked, this, &NameEditorDialog::saveAsPreset);
    }
    layout->addWidget(buttons);

    connect(addButton, &QPushButton::clicked, this, &NameEditorDialog::addComponent);
    connect(editButton_, &QPushButton::clicked, this, &NameEditorDialog::editComponent);
    connect(removeButton_, &QPushButton::clicked, this, &NameEditorDialog::removeComponent);
    connect(upButton_, &QPushButton::clicked, this, &NameEditorDialog::moveUp);
    connect(downButton_, &QPushButton::clicked, this, &NameEditorDialog::moveDown);
    connect(list_, &QListWidget::itemDoubleClicked, this, [this]() { editComponent(); });
    connect(list_, &QListWidget::currentRowChanged, this, [this](int) {
        const bool has = selectedIndex() >= 0;
        editButton_->setEnabled(has);
        removeButton_->setEnabled(has);
        upButton_->setEnabled(has);
        downButton_->setEnabled(has);
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    refreshList();
}

int NameEditorDialog::selectedIndex() const
{
    return list_->currentRow();
}

QString NameEditorDialog::componentLabel(const QStringList &triple) const
{
    const QString l0 = triple.value(0);
    const QString l1 = triple.value(1);
    const QString l2 = triple.value(2);
    if (l0 == NamePrefs::Separator)
        return tr("Separator (/)");
    if (l0 == NamePrefs::JobCode)
        return tr("Job code");
    if (l0 == NamePrefs::Text)
        return tr("Text: \"%1\"").arg(l1);
    QString s = l0 + QStringLiteral(": ") + l1;
    if (!l2.isEmpty())
        s += QStringLiteral("  [") + l2 + QLatin1Char(']');
    return s;
}

void NameEditorDialog::refreshList()
{
    const int selected = list_->currentRow();
    list_->clear();
    for (qsizetype i = 0; i + 2 < prefs_.size(); i += 3)
        list_->addItem(componentLabel({prefs_.at(i), prefs_.at(i + 1), prefs_.at(i + 2)}));
    if (list_->count() > 0) {
        list_->setCurrentRow(qBound(0, selected, list_->count() - 1));
    } else {
        list_->setCurrentRow(-1);
    }
    updatePreview();
}

void NameEditorDialog::updatePreview()
{
    NameGenerator generator(prefs_, target_, false);
    const bool video = isVideoTarget(target_);
    NameGenerator::Input in;
    if (sample_.has_value()) {
        in = *sample_;
    } else {
        in.originalName = video ? QStringLiteral("MVI_1234.MP4") : QStringLiteral("IMG_1234.CR2");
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
    }
    in.jobCode = QStringLiteral("Job Code");
    in.extensionCase = NamePrefs::Lowercase;
    in.stripCharacters = true;
    in.sequences = {1, 0, 1, 1};
    if (settings_) {
        if (in.originalName.isEmpty())
            in.originalName = video ? QStringLiteral("MVI_1234.MP4") : QStringLiteral("IMG_1234.CR2");
        in.jobCode = settings_->mostRecentJobCode();
        if (in.jobCode.isEmpty())
            in.jobCode = QStringLiteral("Job Code");
        in.extensionCase = video ? settings_->videoExtension() : settings_->photoExtension();
        in.stripCharacters = settings_->stripCharacters();
        DownloadsTodayTracker tracker = settings_->downloadsTodayTracker();
        in.sequences.downloadsToday = qMax(0, tracker.getOrResetDownloadsToday()) + 1;
        in.sequences.storedSequenceNo = settings_->storedSequenceNo() + 1;
    }
    GenerationProblem problem;
    const QString example = generator.generate(in, &problem);
    const QString shown = example.isEmpty() ? tr("(empty — will fail)") : example;
    preview_->setText(tr("<b>Example:</b> %1").arg(shown.toHtmlEscaped()));
}

void NameEditorDialog::addComponent()
{
    QStringList triple;
    if (!runComponentDialog(this, target_, true, {}, triple))
        return;
    prefs_.append(triple);
    refreshList();
    list_->setCurrentRow(list_->count() - 1);
}

void NameEditorDialog::editComponent()
{
    const int row = selectedIndex();
    if (row < 0)
        return;
    const QStringList existing = {prefs_.at(row * 3), prefs_.at(row * 3 + 1),
                                  prefs_.at(row * 3 + 2)};
    QStringList triple;
    if (!runComponentDialog(this, target_, false, existing, triple))
        return;
    prefs_[row * 3] = triple.value(0);
    prefs_[row * 3 + 1] = triple.value(1);
    prefs_[row * 3 + 2] = triple.value(2);
    refreshList();
    list_->setCurrentRow(row);
}

void NameEditorDialog::removeComponent()
{
    const int row = selectedIndex();
    if (row < 0)
        return;
    prefs_.remove(row * 3, 3);
    refreshList();
}

void NameEditorDialog::moveUp()
{
    const int row = selectedIndex();
    if (row <= 0)
        return;
    for (int i = 0; i < 3; ++i)
        prefs_.swapItemsAt(row * 3 + i, (row - 1) * 3 + i);
    refreshList();
    list_->setCurrentRow(row - 1);
}

void NameEditorDialog::moveDown()
{
    const int row = selectedIndex();
    if (row < 0 || (row + 1) * 3 >= prefs_.size())
        return;
    for (int i = 0; i < 3; ++i)
        prefs_.swapItemsAt(row * 3 + i, (row + 1) * 3 + i);
    refreshList();
    list_->setCurrentRow(row + 1);
}

void NameEditorDialog::saveAsPreset()
{
    if (!settings_)
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Save Preset"), tr("Preset name:"),
                                               QLineEdit::Normal, QString(), &ok)
                             .trimmed();
    if (!ok || name.isEmpty())
        return;

    PresetPrefType type = PresetPrefType::presetPhotoRename;
    if (target_ == NameTarget::PhotoSubfolder)
        type = PresetPrefType::presetPhotoSubfolder;
    else if (target_ == NameTarget::VideoSubfolder)
        type = PresetPrefType::presetVideoSubfolder;
    else if (target_ == NameTarget::VideoFile)
        type = PresetPrefType::presetVideoRename;

    QStringList names = settings_->getCustomPresetNames(type);
    QVector<QStringList> lists = settings_->getCustomPresetPrefLists(type);
    const int existing = names.indexOf(name);
    if (existing >= 0) {
        lists[existing] = prefs_;
    } else {
        names.append(name);
        lists.append(prefs_);
    }
    settings_->setCustomPresets(type, names, lists);
    settings_->sync();
}
