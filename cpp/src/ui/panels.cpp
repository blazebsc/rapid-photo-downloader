#include "ui/panels.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QSet>
#include <QPushButton>
#include <QSpinBox>
#include <QStorageInfo>
#include <QStyle>
#include <QStyleOptionButton>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

#include "core/downloader.h"
#include "core/namegenerator.h"
#include "core/preferences.h"
#include "ui/nameeditor.h"
#include "ui/originalwidgets.h"

namespace {

struct StorageStats {
    qint64 bytesTotal = 0;
    qint64 bytesFree = 0;
    qint64 existingBytes = 0;
    int photoCount = 0;
    qint64 photoBytes = 0;
    int videoCount = 0;
    qint64 videoBytes = 0;
};

QString formatSizeUser(qint64 bytes, int maxDecimals = 2, const QString &zeroString = QString())
{
    if (bytes == 0)
        return zeroString;
    static const char *const suffixes[] = {"B", "KB", "MB", "GB", "TB", "PB", "EB"};
    double size = static_cast<double>(bytes);
    int unit = 0;
    while (size >= 1000.0 && unit < 6) {
        size /= 1000.0;
        ++unit;
    }
    QString s;
    if (maxDecimals > 0)
        s = QString::number(size, 'f', maxDecimals);
    else
        s = QString::number(size, 'f', 0);
    if (maxDecimals > 0) {
        while (s.endsWith(QLatin1Char('0')))
            s.chop(1);
        if (s.endsWith(QLatin1Char('.')))
            s.chop(1);
    }
    return s + QLatin1Char(' ') + QString::fromLatin1(suffixes[unit]);
}

void fillSegment(QPainter *p, const QRectF &rect, const QColor &color)
{
    if (rect.width() <= 0)
        return;
    QLinearGradient g(rect.topLeft(), rect.bottomLeft());
    g.setColorAt(0.2, color.lighter(104));
    g.setColorAt(0.8, color.darker(104));
    p->fillRect(rect, QBrush(g));
}

void paintStorageBody(QPainter *p, const QRect &area, const StorageStats &s, bool destination,
                      const QWidget *widget)
{
    p->save();
    p->setClipRect(area);
    const QPalette pal = widget->palette();
    const bool dark = rpd::isDark(widget);
    p->fillRect(area, pal.color(QPalette::Base));
    p->setRenderHint(QPainter::Antialiasing, false);

    QFont small = QApplication::font();
    small.setPointSize(qMax(5, small.pointSize() - 2));
    p->setFont(small);
    const QFontMetrics fm(small);
    const QColor textColor = pal.color(QPalette::Text);
    const QColor borderColor = dark ? pal.color(QPalette::Midlight) : QColor(QStringLiteral("#bcbcbc"));
    const QColor emptyColor = dark ? pal.color(QPalette::Window) : QColor(QStringLiteral("#f2f2f2"));

    const int x = area.x() + 6;
    const int width = area.width() - 12;
    const int topPad = destination ? 12 : 11;
    const int y = area.y() + topPad;

    p->setPen(textColor);
    const QRect textRect(x, y, width, fm.height());
    if (destination) {
        QString topText;
        if (s.bytesTotal > 0) {
            const qint64 projectedFree =
                qMax<qint64>(0, s.bytesFree - s.photoBytes - s.videoBytes);
            topText = formatSizeUser(projectedFree, 1) + QStringLiteral(" free of ");
            // Total for destination uses no decimals, matching make_body_details().
            double total = static_cast<double>(s.bytesTotal);
            static const char *const suffixes[] = {"B", "KB", "MB", "GB", "TB", "PB", "EB"};
            int unit = 0;
            while (total >= 1000.0 && unit < 6) {
                total /= 1000.0;
                ++unit;
            }
            topText += QString::number(total, 'f', 0) + QLatin1Char(' ')
                       + QString::fromLatin1(suffixes[unit]);
        } else {
            topText = QObject::tr("Device size unknown");
        }
        p->drawText(textRect, Qt::AlignLeft | Qt::AlignBottom, topText);
    } else {
        p->drawText(textRect, Qt::AlignLeft | Qt::AlignBottom,
                    formatSizeUser(s.bytesTotal, 0));
        if (s.bytesTotal > 0) {
            const int percent = qRound(100.0 * static_cast<double>(s.existingBytes)
                                       / static_cast<double>(s.bytesTotal));
            p->drawText(textRect, Qt::AlignRight | Qt::AlignBottom,
                        QObject::tr("%1% full").arg(percent));
        }
    }

    const QRect barRect(x, textRect.bottom() + 6, width, 17);
    p->fillRect(barRect, emptyColor);

    if (s.bytesTotal > 0) {
        const double total = static_cast<double>(s.bytesTotal);
        const QRectF inner(barRect.x() + 1, barRect.y() + 1, barRect.width() - 2,
                           barRect.height() - 2);
        double pos = 0.0;
        auto drawPart = [&](double bytes, const QColor &color) {
            if (bytes <= 0)
                return;
            const double w = bytes / total * inner.width();
            const double avail = qMax(0.0, inner.right() - (inner.x() + pos));
            const double drawW = qMin(w, avail);
            if (drawW > 0.0)
                fillSegment(p, QRectF(inner.x() + pos, inner.y(), drawW, inner.height()), color);
            pos += w;
        };
        if (destination) {
            drawPart(static_cast<double>(s.existingBytes), rpd::orange());
            drawPart(static_cast<double>(s.photoBytes), rpd::green());
            drawPart(static_cast<double>(s.videoBytes), rpd::red());
            const qint64 marked = s.photoBytes + s.videoBytes;
            if (marked > s.bytesFree) {
                const double excess = static_cast<double>(marked - s.bytesFree);
                const double w = qMin(inner.width(), excess / total * inner.width());
                fillSegment(p, QRectF(inner.right() - w, inner.y(), w, inner.height()),
                            QColor(QStringLiteral("#6d7e90")));
            }
        } else {
            drawPart(static_cast<double>(s.photoBytes), rpd::green());
            drawPart(static_cast<double>(s.videoBytes), rpd::red());
            drawPart(static_cast<double>(s.existingBytes), rpd::orange());
        }
    }
    p->setPen(borderColor);
    p->setBrush(Qt::NoBrush);
    p->drawRect(barRect);

    const int detailsY = barRect.bottom() + 10;
    const int detailsHeight = fm.height() * 2 + 2;

    const QString photoText = QStringLiteral("%1 Photos").arg(s.photoCount);
    const QString photoSize = formatSizeUser(s.photoBytes);
    const QString videoText = QStringLiteral("%1 Videos").arg(s.videoCount);
    const QString videoSize = formatSizeUser(s.videoBytes);
    const QString thirdText = destination ? QObject::tr("Used") : QObject::tr("Other");
    const QString thirdSize = formatSizeUser(s.existingBytes);

    const int samplePhotos = fm.boundingRect(QStringLiteral("9,999 Photos")).width() - 3;
    const int sampleVideos = fm.boundingRect(QStringLiteral("9,999 Videos")).width() - 3;
    const int sampleThird = fm.boundingRect(QStringLiteral("261.78 MB")).width();
    const int photosW = qMax(samplePhotos,
                             qMax(fm.boundingRect(photoText).width(),
                                  fm.boundingRect(photoSize).width()));
    const int videosW = qMax(sampleVideos,
                             qMax(fm.boundingRect(videoText).width(),
                                  fm.boundingRect(videoSize).width()));
    const int thirdW = qMax(sampleThird,
                            qMax(fm.boundingRect(thirdText).width(),
                                 fm.boundingRect(thirdSize).width()));

    struct Comp {
        QString top;
        QString bottom;
        QColor color;
        int width;
    };
    const QVector<Comp> comps = {
        {photoText, photoSize, rpd::green(), photosW},
        {videoText, videoSize, rpd::red(), videosW},
        {thirdText, thirdSize, rpd::orange(), thirdW},
    };

    int cx = x;
    const int barWidth = 10;
    const int spacer = 3;
    const int inter = 10;
    p->setPen(textColor);
    for (const Comp &comp : comps) {
        const QRectF cBar(cx, detailsY, barWidth, detailsHeight);
        fillSegment(p, cBar, comp.color);
        p->setPen(borderColor);
        p->drawRect(cBar);
        p->setPen(textColor);
        const QRectF cText(cx + barWidth + spacer, detailsY, comp.width, detailsHeight);
        p->drawText(cText, Qt::AlignLeft | Qt::AlignTop, comp.top);
        p->drawText(cText, Qt::AlignLeft | Qt::AlignBottom, comp.bottom);
        cx += barWidth + spacer + comp.width + inter;
    }
    p->restore();
}

QWidget *whiteWidget(QWidget *parent = nullptr)
{
    auto *w = new QWidget(parent);
    w->setBackgroundRole(QPalette::Base);
    w->setAutoFillBackground(true);
    return w;
}

QIcon selectedTintIcon(const QString &resource, const QSize &size, const QWidget *widget,
                       bool soften)
{
    QIcon ic = rpd::icon(resource, size, widget, soften);
    ic.addPixmap(rpd::tintedPixmap(resource, size, Qt::white), QIcon::Selected);
    return ic;
}

QString presetLabelForPrefs(const QVector<PrefPreset> &presets, const QStringList &prefs)
{
    for (const PrefPreset &p : presets) {
        if (p.prefs == prefs)
            return p.name;
    }
    return {};
}

QVector<PrefPreset> allPresetsFor(const Preferences &prefs, FileKind kind, bool subfolder)
{
    QVector<PrefPreset> presets = builtinPresetsFor(kind, !subfolder);
    const PresetPrefType type =
        subfolder
            ? (kind == FileKind::Video ? PresetPrefType::presetVideoSubfolder
                                       : PresetPrefType::presetPhotoSubfolder)
            : (kind == FileKind::Video ? PresetPrefType::presetVideoRename
                                       : PresetPrefType::presetPhotoRename);
    const QStringList names = prefs.getCustomPresetNames(type);
    const QVector<QStringList> lists = prefs.getCustomPresetPrefLists(type);
    for (int i = 0; i < qMin(names.size(), lists.size()); ++i)
        presets.append({names.at(i), lists.at(i)});
    return presets;
}

NameGenerator::Input exampleInput(FileKind kind)
{
    NameGenerator::Input in;
    in.originalName = kind == FileKind::Video ? QStringLiteral("MVI_1234.MOV")
                                              : QStringLiteral("IMG_0001.JPG");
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
// Small painted widgets
// ---------------------------------------------------------------------------

class HeaderStrip : public QWidget
{
public:
    explicit HeaderStrip(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setFixedHeight(36);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), rpd::nameHighlight(this));
    }
};

class EmulatedHeaderRow : public QWidget
{
public:
    explicit EmulatedHeaderRow(const QString &text, QWidget *parent = nullptr)
        : QWidget(parent)
        , text_(text)
    {
        setFixedHeight(36);
        setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), rpd::nameHighlight(this));
        QFont f = font();
        f.setItalic(true);
        p.setFont(f);
        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(rect().adjusted(6, 0, -6, 0), Qt::AlignLeft | Qt::AlignVCenter, text_);
    }

private:
    QString text_;
};

class DeviceDisplayWidget : public QWidget
{
    Q_OBJECT
public:
    explicit DeviceDisplayWidget(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
        setFixedHeight(kHeaderHeight);
        setCursor(Qt::PointingHandCursor);
    }

    void setName(const QString &name)
    {
        if (name_ == name)
            return;
        name_ = name;
        update();
    }
    void setIconResource(const QString &resource)
    {
        if (iconResource_ == resource)
            return;
        iconResource_ = resource;
        update();
    }
    void setShowCheckbox(bool show)
    {
        showCheckbox_ = show;
        update();
    }
    void setChecked(bool checked)
    {
        if (checked_ == checked)
            return;
        checked_ = checked;
        update();
    }
    bool isChecked() const { return checked_; }
    void setUri(const QString &uri) { uri_ = uri; }
    QString uri() const { return uri_; }
    void setStatus(const QString &status)
    {
        if (status_ == status)
            return;
        status_ = status;
        update();
    }
    void setStorage(const StorageStats &stats)
    {
        stats_ = stats;
        hasStorage_ = true;
        setFixedHeight(kHeaderHeight + kBodyHeight);
        update();
    }
    void clearStorage()
    {
        hasStorage_ = false;
        setFixedHeight(kHeaderHeight);
        update();
    }

signals:
    void checkToggled(bool checked);
    void clicked();

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QColor header = rpd::nameHighlight(this);
        p.fillRect(QRect(0, 0, width(), kHeaderHeight), header);

        if (showCheckbox_) {
            QStyleOptionButton opt;
            opt.initFrom(this);
            opt.state = QStyle::State_Enabled;
            opt.state |= checked_ ? QStyle::State_On : QStyle::State_Off;
            opt.rect = QRect(6, 9, 18, 18);
            style()->drawControl(QStyle::CE_CheckBox, &opt, &p, this);
        }

        const int iconX = showCheckbox_ ? 36 : 6;
        const int iconSize = 20;
        if (!iconResource_.isEmpty()) {
            const QPixmap pm = rpd::iconPixmap(iconResource_, QSize(iconSize, iconSize), this, true);
            p.drawPixmap(iconX, (kHeaderHeight - iconSize) / 2, pm);
        }
        const int textX = iconX + iconSize + 8;
        p.setPen(palette().color(QPalette::WindowText));
        p.setFont(font());
        const int statusWidth = status_.isEmpty()
                                    ? 0
                                    : QFontMetrics(QFont()).horizontalAdvance(status_) + 10;
        QRect nameRect(textX, 0, width() - textX - statusWidth - 6, kHeaderHeight);
        p.drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(font()).elidedText(name_, Qt::ElideMiddle, nameRect.width()));
        if (!status_.isEmpty()) {
            QFont small = font();
            small.setPointSize(qMax(5, small.pointSize() - 2));
            p.setFont(small);
            p.drawText(QRect(textX, 0, width() - textX - 6, kHeaderHeight),
                       Qt::AlignRight | Qt::AlignVCenter, status_);
        }

        if (hasStorage_) {
            const QRect body(0, kHeaderHeight, width(), kBodyHeight);
            paintStorageBody(&p, body, stats_, false, this);
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        if (showCheckbox_) {
            const QRect checkRect(0, 0, 34, kHeaderHeight);
            if (checkRect.contains(event->pos())) {
                checked_ = !checked_;
                update();
                emit checkToggled(checked_);
                return;
            }
        }
        emit clicked();
    }

private:
    static constexpr int kHeaderHeight = 36;
    static constexpr int kBodyHeight = 86;
    QString name_;
    QString iconResource_;
    QString status_;
    QString uri_;
    bool showCheckbox_ = true;
    bool checked_ = false;
    bool hasStorage_ = false;
    StorageStats stats_;
};

class StorageDisplayWidget : public QWidget
{
    Q_OBJECT
public:
    explicit StorageDisplayWidget(bool destination, QWidget *parent = nullptr)
        : QWidget(parent)
        , destination_(destination)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        setFixedHeight(96);
    }
    void setStats(const StorageStats &stats)
    {
        stats_ = stats;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        paintStorageBody(&p, rect(), stats_, destination_, this);
    }

private:
    bool destination_;
    StorageStats stats_;
};

class FileSystemTree : public QTreeWidget
{
    Q_OBJECT
public:
    explicit FileSystemTree(QWidget *parent = nullptr)
        : QTreeWidget(parent)
    {
        setColumnCount(1);
        setHeaderHidden(true);
        setFrameShape(QFrame::NoFrame);
        setSelectionBehavior(QAbstractItemView::SelectRows);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
        setIconSize(QSize(16, 16));
        setUniformRowHeights(true);
        setIndentation(20);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setTextElideMode(Qt::ElideRight);
        populateRoot();
        connect(this, &QTreeWidget::itemExpanded, this,
                [this](QTreeWidgetItem *item) { populateChildren(item); });
        connect(this, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int) {
            if (!item)
                return;
            const QString path = item->data(0, Qt::UserRole).toString();
            if (!path.isEmpty() && !isDummy(item))
                emit folderChosen(path);
        });
    }

signals:
    void folderChosen(const QString &path);

private:
    static constexpr int kDummyRole = Qt::UserRole + 21;

    bool isDummy(QTreeWidgetItem *item) const
    {
        return item && item->data(0, kDummyRole).toBool();
    }

    QIcon folderIcon() const
    {
        return rpd::icon(QStringLiteral(":/assets/icons/folder.svg"), QSize(16, 16), this, true);
    }

    void addDummy(QTreeWidgetItem *item)
    {
        auto *dummy = new QTreeWidgetItem(item);
        dummy->setData(0, kDummyRole, true);
        dummy->setFlags(Qt::NoItemFlags);
    }

    static bool hasSubdirs(const QString &path)
    {
        const QFileInfoList entries = QDir(path).entryInfoList(
            QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
        return !entries.isEmpty();
    }

    void populateChildren(QTreeWidgetItem *item)
    {
        if (!item || item->isExpanded() == false)
            return;
        if (item->childCount() == 1 && isDummy(item->child(0))) {
            delete item->takeChild(0);
            const QString path = item->data(0, Qt::UserRole).toString();
            if (path.isEmpty())
                return;
            const QFileInfoList entries = QDir(path).entryInfoList(
                QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
            for (const QFileInfo &fi : entries) {
                auto *child = new QTreeWidgetItem(item);
                child->setText(0, fi.fileName());
                child->setData(0, Qt::UserRole, fi.absoluteFilePath());
                child->setIcon(0, folderIcon());
                if (hasSubdirs(fi.absoluteFilePath()))
                    addDummy(child);
            }
        }
    }

    void populateRoot()
    {
        const QFileInfoList entries = QDir(QStringLiteral("/"))
                                          .entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot,
                                                         QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo &fi : entries) {
            auto *item = new QTreeWidgetItem(this);
            item->setText(0, fi.fileName());
            item->setData(0, Qt::UserRole, fi.absoluteFilePath());
            item->setIcon(0, folderIcon());
            if (hasSubdirs(fi.absoluteFilePath()))
                addDummy(item);
        }
    }
};

class DestinationFolderWidget : public QWidget
{
    Q_OBJECT
public:
    explicit DestinationFolderWidget(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(1, 0, 1, 0);
        layout->setSpacing(0);

        header_ = new HeaderStrip(this);
        auto *hl = new QHBoxLayout(header_);
        hl->setContentsMargins(6, 0, 6, 0);
        hl->setSpacing(8);
        iconLabel_ = new QLabel(header_);
        iconLabel_->setFixedSize(20, 20);
        nameLabel_ = new QLabel(header_);
        gear_ = new QToolButton(header_);
        gear_->setAutoRaise(true);
        gear_->setCursor(Qt::PointingHandCursor);
        gear_->setIconSize(QSize(20, 20));
        gear_->setStyleSheet(
            QStringLiteral("QToolButton { border: none; background: transparent; }"));
        gear_->setToolTip(tr("Destination folder options"));
        hl->addWidget(iconLabel_);
        hl->addWidget(nameLabel_, 1);
        hl->addWidget(gear_);
        layout->addWidget(header_);
        layout->addSpacing(6);

        tree_ = new QTreeWidget(this);
        tree_->setColumnCount(1);
        tree_->setHeaderHidden(true);
        tree_->setFrameShape(QFrame::NoFrame);
        tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
        tree_->setSelectionMode(QAbstractItemView::SingleSelection);
        tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tree_->setIconSize(QSize(16, 16));
        tree_->setUniformRowHeights(true);
        tree_->setIndentation(20);
        tree_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tree_->setTextElideMode(Qt::ElideRight);
        layout->addWidget(tree_, 1);

        connect(gear_, &QToolButton::clicked, this, [this]() {
            QMenu menu;
            QAction *choose = menu.addAction(tr("Select Folder..."));
            QAction *edit = menu.addAction(tr("Edit Subfolder Preset..."));
            QAction *chosen = menu.exec(gear_->mapToGlobal(QPoint(0, gear_->height())));
            if (chosen == choose)
                emit chooseFolderRequested();
            else if (chosen == edit)
                emit editPresetRequested();
        });
        connect(tree_, &QTreeWidget::itemExpanded, this,
                [this](QTreeWidgetItem *item) { populateChildren(item); });
    }

    void setFolder(const QString &path, const QString &fallbackTitle)
    {
        path_ = path;
        fallbackTitle_ = fallbackTitle;
        updateHeader();
        rebuildTree();
    }

    void setPreviewSubfolders(const QStringList &previews)
    {
        preview_ = previews;
        rebuildTree();
    }

    QString folder() const { return path_; }

signals:
    void chooseFolderRequested();
    void editPresetRequested();

private:
    static constexpr int kDummyRole = Qt::UserRole + 31;
    static constexpr int kPreviewRole = Qt::UserRole + 32;

    static QString elide(const QFontMetrics &fm, const QString &text, int width)
    {
        return fm.elidedText(text, Qt::ElideRight, qMax(20, width));
    }

    void updateHeader()
    {
        const QPixmap pm = rpd::iconPixmap(QStringLiteral(":/assets/icons/folder.svg"),
                                           QSize(20, 20), this, true);
        iconLabel_->setPixmap(pm);
        const QPixmap gearPm = rpd::iconPixmap(QStringLiteral(":/assets/icons/settings.svg"),
                                               QSize(20, 20), this, true);
        gear_->setIcon(QIcon(gearPm));
        QString name;
        if (!path_.isEmpty()) {
            name = QFileInfo(path_).fileName();
            if (name.isEmpty())
                name = path_;
        } else {
            name = fallbackTitle_;
        }
        nameLabel_->setText(elide(nameLabel_->fontMetrics(), name,
                                  qMax(60, width() - 90)));
        nameLabel_->setToolTip(path_);
        header_->setToolTip(path_);
    }

    QIcon treeFolderIcon(bool filled) const
    {
        const QString res = filled ? QStringLiteral(":/assets/icons/folder-filled.svg")
                                   : QStringLiteral(":/assets/icons/folder.svg");
        return selectedTintIcon(res, QSize(16, 16), this, !filled);
    }

    bool isDummy(QTreeWidgetItem *item) const
    {
        return item && item->data(0, kDummyRole).toBool();
    }

    void addDummy(QTreeWidgetItem *item)
    {
        auto *dummy = new QTreeWidgetItem(item);
        dummy->setData(0, kDummyRole, true);
        dummy->setFlags(Qt::NoItemFlags);
    }

    static bool hasSubdirs(const QString &path)
    {
        return !QDir(path)
                    .entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot,
                                   QDir::Name | QDir::IgnoreCase)
                    .isEmpty();
    }

    QTreeWidgetItem *ensurePreviewNode(QTreeWidgetItem *parent, const QString &segment,
                                       const QString &fullPath, bool isRoot)
    {
        for (int i = 0; i < parent->childCount(); ++i) {
            QTreeWidgetItem *child = parent->child(i);
            if (child->data(0, kPreviewRole).toBool() && child->text(0) == segment)
                return child;
        }
        auto *item = new QTreeWidgetItem(parent);
        item->setText(0, segment);
        item->setData(0, kPreviewRole, true);
        item->setData(0, Qt::UserRole, fullPath);
        item->setIcon(0, treeFolderIcon(true));
        QFont f = item->font(0);
        f.setItalic(true);
        item->setFont(0, f);
        if (!isRoot)
            item->setExpanded(true);
        return item;
    }

    void rebuildTree()
    {
        tree_->clear();
        targetItem_ = nullptr;
        const QString cleaned = path_.isEmpty() ? QString() : QDir::cleanPath(path_);
        const QStringList parts = cleaned.isEmpty()
                                      ? QStringList()
                                      : cleaned.split(QLatin1Char('/'), Qt::SkipEmptyParts);

        QTreeWidgetItem *parent = nullptr;
        auto addChainItem = [&](const QString &label, const QString &fullPath,
                                bool isTarget) -> QTreeWidgetItem * {
            QTreeWidgetItem *item = nullptr;
            if (parent) {
                item = new QTreeWidgetItem(parent);
            } else {
                item = new QTreeWidgetItem(tree_);
                tree_->addTopLevelItem(item);
            }
            item->setText(0, label);
            item->setToolTip(0, fullPath);
            item->setData(0, Qt::UserRole, fullPath);
            item->setIcon(0, treeFolderIcon(isTarget));
            parent = item;
            if (isTarget)
                targetItem_ = item;
            return item;
        };

        if (parts.isEmpty()) {
            QTreeWidgetItem *root = addChainItem(fallbackTitle_, QString(), true);
            root->setIcon(0, treeFolderIcon(false));
        } else {
            QString full;
            for (int i = 0; i < parts.size(); ++i) {
                const bool target = i == parts.size() - 1;
                full += QLatin1Char('/') + parts.at(i);
                QTreeWidgetItem *item = addChainItem(parts.at(i), full, target);
                if (!target)
                    item->setExpanded(true);
            }
        }

        QTreeWidgetItem *root = targetItem_;
        if (!root)
            return;
        root->setExpanded(true);

        // Insert provisional preview folder chains first.
        QSet<QString> previewTopNames;
        if (!cleaned.isEmpty()) {
            for (const QString &rel : preview_) {
                const QStringList previewParts = rel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
                if (previewParts.isEmpty())
                    continue;
                previewTopNames.insert(previewParts.first());
                QTreeWidgetItem *nodeParent = root;
                QString full = cleaned;
                for (const QString &part : previewParts) {
                    full = QDir(full).filePath(part);
                    nodeParent = ensurePreviewNode(nodeParent, part, full, nodeParent == root);
                }
            }
        }

        // Populate real subdirectories under the destination folder.
        if (!cleaned.isEmpty() && QFileInfo(cleaned).isDir()) {
            const QFileInfoList entries = QDir(cleaned).entryInfoList(
                QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
            for (const QFileInfo &fi : entries) {
                if (previewTopNames.contains(fi.fileName()))
                    continue;
                auto *child = new QTreeWidgetItem(root);
                child->setText(0, fi.fileName());
                child->setData(0, Qt::UserRole, fi.absoluteFilePath());
                child->setIcon(0, treeFolderIcon(false));
                if (hasSubdirs(fi.absoluteFilePath()))
                    addDummy(child);
            }
        }

        std::function<void(QTreeWidgetItem *)> expandPreview = [&](QTreeWidgetItem *item) {
            for (int i = 0; i < item->childCount(); ++i) {
                QTreeWidgetItem *child = item->child(i);
                if (child->data(0, kPreviewRole).toBool()) {
                    child->setExpanded(true);
                    expandPreview(child);
                }
            }
        };
        expandPreview(root);
        tree_->setCurrentItem(root);
        root->setSelected(true);
        QTreeWidgetItem *target = root;
        QTimer::singleShot(0, this, [this, target]() {
            if (targetItem_ == target)
                tree_->scrollToItem(target, QAbstractItemView::PositionAtTop);
        });
    }

    void populateChildren(QTreeWidgetItem *item)
    {
        if (!item || item->isExpanded() == false)
            return;
        if (item->data(0, kPreviewRole).toBool())
            return;
        if (item->childCount() == 1 && isDummy(item->child(0))) {
            delete item->takeChild(0);
            const QString path = item->data(0, Qt::UserRole).toString();
            if (path.isEmpty())
                return;
            const QFileInfoList entries = QDir(path).entryInfoList(
                QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
            for (const QFileInfo &fi : entries) {
                auto *child = new QTreeWidgetItem(item);
                child->setText(0, fi.fileName());
                child->setData(0, Qt::UserRole, fi.absoluteFilePath());
                child->setIcon(0, treeFolderIcon(false));
                if (hasSubdirs(fi.absoluteFilePath()))
                    addDummy(child);
            }
        }
    }

    HeaderStrip *header_ = nullptr;
    QLabel *iconLabel_ = nullptr;
    QLabel *nameLabel_ = nullptr;
    QToolButton *gear_ = nullptr;
    QTreeWidget *tree_ = nullptr;
    QTreeWidgetItem *targetItem_ = nullptr;
    QString path_;
    QString fallbackTitle_;
    QStringList preview_;
};

#include "panels.moc"

// ---------------------------------------------------------------------------
// SourcePanel
// ---------------------------------------------------------------------------

SourcePanel::SourcePanel(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    devicesToggle_ = new ToggleView(tr("Devices"), true, this);
    deviceList_ = whiteWidget(this);
    deviceList_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    deviceListLayout_ = new QVBoxLayout(deviceList_);
    deviceListLayout_->setContentsMargins(0, 0, 0, 0);
    deviceListLayout_->setSpacing(0);
    devicesToggle_->setContent(deviceList_);
    connect(devicesToggle_, &ToggleView::toggled, this,
            [this](bool on) { emit devicesAutoDetectionToggled(on); });
    layout->addWidget(devicesToggle_);

    thisComputerToggle_ = new ToggleView(tr("This Computer"), false, this);
    auto *emulated = new EmulatedHeaderRow(tr("Select a source folder"), this);
    thisComputerToggle_->setAlternateWidget(emulated);

    auto *content = whiteWidget(this);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(1, 0, 0, 0);
    contentLayout->setSpacing(0);
    thisComputerCard_ = new DeviceDisplayWidget(content);
    thisComputerCard_->setName(tr("Select a source folder"));
    thisComputerCard_->setIconResource(QStringLiteral(":/assets/icons/folder.svg"));
    thisComputerCard_->setShowCheckbox(true);
    thisComputerCard_->setChecked(false);
    contentLayout->addWidget(thisComputerCard_);
    contentLayout->addSpacing(16);
    fileTree_ = new FileSystemTree(content);
    fileTree_->setMinimumHeight(120);
    contentLayout->addWidget(fileTree_, 1);
    thisComputerToggle_->setContent(content);
    layout->addWidget(thisComputerToggle_, 1);

    connect(thisComputerToggle_, &ToggleView::toggled, this, &SourcePanel::onThisComputerSwitch);
    connect(thisComputerCard_, &DeviceDisplayWidget::checkToggled, this,
            &SourcePanel::onThisComputerCardToggled);
    connect(fileTree_, &FileSystemTree::folderChosen, this,
            &SourcePanel::onFileTreeFolderChosen);
}

void SourcePanel::onThisComputerSwitch(bool on)
{
    if (updating_)
        return;
    thisComputerChecked_ = on;
    thisComputerCard_->setChecked(on);
    emit thisComputerToggled(on, thisComputerPath_);
}

void SourcePanel::onThisComputerCardToggled(bool checked)
{
    if (updating_)
        return;
    thisComputerChecked_ = checked;
    emit thisComputerToggled(checked, thisComputerPath_);
}

void SourcePanel::onFileTreeFolderChosen(const QString &path)
{
    if (path.isEmpty())
        return;
    thisComputerPath_ = path;
    thisComputerChecked_ = true;
    updating_ = true;
    thisComputerCard_->setChecked(true);
    thisComputerToggle_->setOn(true);
    updating_ = false;
    updateThisComputerDisplay();
    emit thisComputerToggled(true, path);
}

void SourcePanel::updateThisComputerDisplay()
{
    QString name = tr("Select a source folder");
    StorageStats stats;
    bool hasStorage = false;
    if (!thisComputerPath_.isEmpty()) {
        const QFileInfo fi(thisComputerPath_);
        if (fi.exists()) {
            name = fi.fileName().isEmpty() ? thisComputerPath_ : fi.fileName();
            const QStorageInfo storage(thisComputerPath_);
            if (storage.isValid() && storage.isReady() && storage.bytesTotal() > 0) {
                stats.bytesTotal = storage.bytesTotal();
                stats.bytesFree = storage.bytesAvailable();
                stats.existingBytes = qMax<qint64>(0, stats.bytesTotal - stats.bytesFree);
                stats.photoCount = markedPhotos_;
                stats.photoBytes = markedPhotoBytes_;
                stats.videoCount = markedVideos_;
                stats.videoBytes = markedVideoBytes_;
                stats.existingBytes = qMax<qint64>(
                    0, stats.bytesTotal - stats.bytesFree - stats.photoBytes - stats.videoBytes);
                hasStorage = true;
            }
        } else {
            name = tr("Select a source folder");
        }
    }
    thisComputerCard_->setName(name);
    thisComputerCard_->setToolTip(thisComputerPath_);
    if (hasStorage)
        thisComputerCard_->setStorage(stats);
    else
        thisComputerCard_->clearStorage();
    thisComputerCard_->setChecked(thisComputerChecked_);
}

void SourcePanel::setDevices(const QVector<DeviceInfo> &devices)
{
    for (DeviceDisplayWidget *card : deviceCards_) {
        if (card) {
            deviceChecked_[card->uri()] = card->isChecked();
            deviceListLayout_->removeWidget(card);
            card->deleteLater();
        }
    }
    deviceCards_.clear();
    QSet<QString> present;
    int totalHeight = 0;
    for (const DeviceInfo &info : devices) {
        present.insert(info.uri);
        auto *card = new DeviceDisplayWidget(deviceList_);
        card->setUri(info.uri);
        card->setName(info.displayName);
        QString iconRes = QStringLiteral(":/assets/icons/drive-removable-media.svg");
        if (info.kind == DeviceKind::Camera)
            iconRes = QStringLiteral(":/assets/icons/camera.svg");
        else if (info.kind == DeviceKind::Phone)
            iconRes = QStringLiteral(":/assets/icons/smartphone.svg");
        card->setIconResource(iconRes);
        card->setShowCheckbox(true);
        const bool checked = deviceChecked_.value(info.uri, false);
        card->setChecked(checked);
        if (info.capacityBytes > 0) {
            StorageStats stats;
            stats.bytesTotal = info.capacityBytes;
            stats.bytesFree = qMax<qint64>(0, info.freeBytes);
            stats.existingBytes = qMax<qint64>(0, stats.bytesTotal - stats.bytesFree);
            card->setStorage(stats);
        }
        totalHeight += card->height();
        deviceListLayout_->addWidget(card);
        deviceCards_.insert(info.uri, card);
        connect(card, &DeviceDisplayWidget::checkToggled, this, [this, uri = info.uri](bool on) {
            deviceChecked_[uri] = on;
            emit deviceToggled(uri, on);
        });
        connect(card, &DeviceDisplayWidget::clicked, this,
                [this, uri = info.uri]() { emit deviceSelected(uri); });
    }
    const auto keys = deviceChecked_.keys();
    for (const QString &uri : keys) {
        if (!present.contains(uri))
            deviceChecked_.remove(uri);
    }
    deviceList_->setFixedHeight(totalHeight);
    deviceList_->setVisible(totalHeight > 0);
}

void SourcePanel::setDeviceStatus(const QString &uri, const QString &status)
{
    if (DeviceDisplayWidget *card = deviceCards_.value(uri))
        card->setStatus(status);
}

void SourcePanel::setDeviceChecked(const QString &uri, bool checked)
{
    deviceChecked_[uri] = checked;
    if (DeviceDisplayWidget *card = deviceCards_.value(uri))
        card->setChecked(checked);
}

void SourcePanel::setThisComputerPath(const QString &path)
{
    thisComputerPath_ = path;
    updateThisComputerDisplay();
}

void SourcePanel::setDevicesAutoDetection(bool on)
{
    updating_ = true;
    devicesToggle_->setOn(on);
    updating_ = false;
}

void SourcePanel::setThisComputerChecked(bool checked)
{
    thisComputerChecked_ = checked;
    updating_ = true;
    thisComputerCard_->setChecked(checked);
    thisComputerToggle_->setOn(checked);
    updating_ = false;
    updateThisComputerDisplay();
}

void SourcePanel::setMarkedStats(int photos, qint64 photoBytes, int videos, qint64 videoBytes)
{
    markedPhotos_ = photos;
    markedPhotoBytes_ = photoBytes;
    markedVideos_ = videos;
    markedVideoBytes_ = videoBytes;
    updateThisComputerDisplay();
}

QString SourcePanel::thisComputerPath() const
{
    return thisComputerPath_;
}

bool SourcePanel::thisComputerChecked() const
{
    return thisComputerChecked_;
}

// ---------------------------------------------------------------------------
// DestinationPanel
// ---------------------------------------------------------------------------

DestinationPanel::DestinationPanel(Preferences &prefs, QWidget *parent)
    : QWidget(parent)
    , prefs_(prefs)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    storagePanel_ = new PanelView(tr("Projected Storage Use"), this);
    storageDisplay_ = new StorageDisplayWidget(true, storagePanel_);
    storagePanel_->setContent(storageDisplay_);
    layout->addWidget(storagePanel_);

    auto *photoPanel = new PanelView(tr("Photos"), this);
    photoWidget_ = new DestinationFolderWidget(photoPanel);
    photoWidget_->setMinimumHeight(150);
    photoPanel->setContent(photoWidget_);
    layout->addWidget(photoPanel, 129);

    auto *videoPanel = new PanelView(tr("Videos"), this);
    videoWidget_ = new DestinationFolderWidget(videoPanel);
    videoWidget_->setMinimumHeight(150);
    videoPanel->setContent(videoWidget_);
    layout->addWidget(videoPanel, 127);

    connect(photoWidget_, &DestinationFolderWidget::chooseFolderRequested, this,
            &DestinationPanel::browsePhoto);
    connect(videoWidget_, &DestinationFolderWidget::chooseFolderRequested, this,
            &DestinationPanel::browseVideo);
    connect(photoWidget_, &DestinationFolderWidget::editPresetRequested, this,
            &DestinationPanel::editPhotoSubfolder);
    connect(videoWidget_, &DestinationFolderWidget::editPresetRequested, this,
            &DestinationPanel::editVideoSubfolder);

    refreshFromPrefs();
}

void DestinationPanel::refreshFromPrefs()
{
    photoWidget_->setFolder(prefs_.photoDownloadFolder(), tr("Select a destination folder"));
    videoWidget_->setFolder(prefs_.videoDownloadFolder(), tr("Select a destination folder"));
    photoWidget_->setPreviewSubfolders(photoPreview_);
    videoWidget_->setPreviewSubfolders(videoPreview_);
    updateStorage();
}

void DestinationPanel::setSubfolderPreview(const QStringList &photoSubfolders,
                                           const QStringList &videoSubfolders)
{
    photoPreview_ = photoSubfolders;
    videoPreview_ = videoSubfolders;
    photoWidget_->setPreviewSubfolders(photoPreview_);
    videoWidget_->setPreviewSubfolders(videoPreview_);
    updateStorage();
}

void DestinationPanel::setMarkedStats(int photos, qint64 photoBytes, int videos,
                                      qint64 videoBytes)
{
    markedPhotos_ = photos;
    markedPhotoBytes_ = photoBytes;
    markedVideos_ = videos;
    markedVideoBytes_ = videoBytes;
    updateStorage();
}

void DestinationPanel::updateStorage()
{
    StorageStats stats;
    stats.photoCount = markedPhotos_;
    stats.photoBytes = markedPhotoBytes_;
    stats.videoCount = markedVideos_;
    stats.videoBytes = markedVideoBytes_;
    QString path = prefs_.photoDownloadFolder();
    if (path.isEmpty() || !QFileInfo(path).isDir())
        path = prefs_.videoDownloadFolder();
    // Walk up until an existing directory is found so storage info is available
    // while the user is typing a new destination.
    while (!path.isEmpty() && !QFileInfo(path).isDir()) {
        const QString parent = QFileInfo(path).absolutePath();
        if (parent == path)
            break;
        path = parent;
    }
    if (!path.isEmpty() && QFileInfo(path).isDir()) {
        const QStorageInfo storage(path);
        if (storage.isValid() && storage.isReady() && storage.bytesTotal() > 0) {
            stats.bytesTotal = storage.bytesTotal();
            stats.bytesFree = storage.bytesAvailable();
            stats.existingBytes = qMax<qint64>(0, stats.bytesTotal - stats.bytesFree);
        }
    }
    storageDisplay_->setStats(stats);
}

void DestinationPanel::browsePhoto()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Photo Destination Folder"), prefs_.photoDownloadFolder());
    if (dir.isEmpty())
        return;
    setFolder(prefs_, false, dir);
    commitFolders();
}

void DestinationPanel::browseVideo()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Video Destination Folder"), prefs_.videoDownloadFolder());
    if (dir.isEmpty())
        return;
    setFolder(prefs_, true, dir);
    commitFolders();
}

void DestinationPanel::setFolder(Preferences &prefs, bool video, const QString &dir)
{
    if (video)
        prefs.setVideoDownloadFolder(dir);
    else
        prefs.setPhotoDownloadFolder(dir);
}

void DestinationPanel::commitFolders()
{
    prefs_.sync();
    refreshFromPrefs();
    emit preferencesChanged();
}

void DestinationPanel::editPhotoSubfolder()
{
    NameEditorDialog dialog(prefs_.photoSubfolder(), NameTarget::PhotoSubfolder, this, &prefs_);
    if (dialog.exec() != QDialog::Accepted)
        return;
    prefs_.setValue(QStringLiteral("photo_subfolder"), dialog.prefList());
    prefs_.sync();
    emit preferencesChanged();
}

void DestinationPanel::editVideoSubfolder()
{
    NameEditorDialog dialog(prefs_.videoSubfolder(), NameTarget::VideoSubfolder, this, &prefs_);
    if (dialog.exec() != QDialog::Accepted)
        return;
    prefs_.setValue(QStringLiteral("video_subfolder"), dialog.prefList());
    prefs_.sync();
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
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    photo_.kind = FileKind::Photo;
    video_.kind = FileKind::Video;
    buildSection(photo_, tr("Photo Renaming"));
    buildSection(video_, tr("Video Renaming"));

    auto *optionsPanel = new PanelView(tr("Renaming Options"), this);
    auto *optionsContent = whiteWidget(optionsPanel);
    auto *optionsLayout = new QVBoxLayout(optionsContent);
    optionsLayout->setContentsMargins(9, 10, 9, 9);
    optionsLayout->setSpacing(19);

    auto *sequences = new QGroupBox(tr("Sequence Numbers"), optionsContent);
    auto *seqForm = new QFormLayout(sequences);
    storedNumber_ = new QSpinBox(sequences);
    storedNumber_->setRange(0, 2147483647);
    storedNumber_->setMaximumWidth(108);
    downloadsToday_ = new QSpinBox(sequences);
    downloadsToday_->setRange(0, 999999);
    downloadsToday_->setMaximumWidth(108);
    dayStart_ = new QTimeEdit(sequences);
    dayStart_->setDisplayFormat(QStringLiteral("h:mm AP"));
    dayStart_->setMaximumWidth(108);
    syncRawJpg_ = new QCheckBox(tr("Synchronize RAW + JPEG"), sequences);
    seqForm->addRow(tr("Stored number:"), storedNumber_);
    seqForm->addRow(tr("Downloads today:"), downloadsToday_);
    seqForm->addRow(tr("Day start:"), dayStart_);
    seqForm->addRow(syncRawJpg_);
    optionsLayout->addWidget(sequences);

    auto *compat = new QGroupBox(tr("Compatibility"), optionsContent);
    auto *compatLayout = new QVBoxLayout(compat);
    stripCharacters_ = new QCheckBox(tr("Strip incompatible characters"), compat);
    compatLayout->addWidget(stripCharacters_);
    optionsLayout->addWidget(compat);
    optionsLayout->addStretch();
    optionsPanel->setContent(optionsContent);
    layout->addWidget(optionsPanel, 1);

    connect(dayStart_, &QTimeEdit::timeChanged, this, [this](const QTime &) { commitOptions(); });
    connect(downloadsToday_, qOverload<int>(&QSpinBox::valueChanged), this,
            [this](int) { commitOptions(); });
    connect(storedNumber_, qOverload<int>(&QSpinBox::valueChanged), this,
            [this](int) { commitOptions(); });
    connect(syncRawJpg_, &QCheckBox::toggled, this, [this](bool) { commitOptions(); });
    connect(stripCharacters_, &QCheckBox::toggled, this, [this](bool) { commitOptions(); });

    refreshFromPrefs();
}

void RenamePanel::buildSection(Section &section, const QString &title)
{
    auto *panel = new PanelView(title, this);
    auto *content = whiteWidget(panel);
    auto *form = new QFormLayout(content);
    form->setContentsMargins(6, 9, 6, 9);
    form->setHorizontalSpacing(6);
    form->setVerticalSpacing(6);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    section.renamePreset = new QComboBox(content);
    section.extensionCase = new QComboBox(content);
    section.extensionCase->addItems(
        {NamePrefs::OriginalCase, NamePrefs::Uppercase, NamePrefs::Lowercase});
    section.example = new QLabel(content);

    form->addRow(tr("Preset:"), section.renamePreset);
    form->addRow(tr("Extension:"), section.extensionCase);
    form->addRow(tr("Example:"), section.example);
    panel->setContent(content);
    static_cast<QVBoxLayout *>(layout())->addWidget(panel);

    connect(section.renamePreset, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this, &section](int index) { onRenamePresetChanged(section, index); });
    connect(section.extensionCase, &QComboBox::currentTextChanged, this,
            [this, &section](const QString &text) {
                if (updating_)
                    return;
                prefs_.setValue(section.kind == FileKind::Video
                                    ? QStringLiteral("video_extension")
                                    : QStringLiteral("photo_extension"),
                                text);
                prefs_.sync();
                updateExample(section);
                emit preferencesChanged();
            });
}

void RenamePanel::rebuildPresetCombo(Section &section)
{
    const QVector<PrefPreset> presets = allPresetsFor(prefs_, section.kind, false);
    section.renamePreset->blockSignals(true);
    section.renamePreset->clear();
    for (const PrefPreset &p : presets)
        section.renamePreset->addItem(p.name);
    section.renamePreset->addItem(tr("Custom..."));
    const QStringList current = section.kind == FileKind::Video ? prefs_.videoRename()
                                                                : prefs_.photoRename();
    const QString label = presetLabelForPrefs(presets, current);
    const int index = label.isEmpty() ? section.renamePreset->count() - 1
                                      : section.renamePreset->findText(label);
    section.renamePreset->setCurrentIndex(index >= 0 ? index : 0);
    section.renamePreset->blockSignals(false);
}

void RenamePanel::refreshFromPrefs()
{
    updating_ = true;
    rebuildPresetCombo(photo_);
    rebuildPresetCombo(video_);
    photo_.extensionCase->setCurrentText(prefs_.photoExtension().isEmpty()
                                             ? NamePrefs::Lowercase
                                             : prefs_.photoExtension());
    video_.extensionCase->setCurrentText(prefs_.videoExtension().isEmpty()
                                             ? NamePrefs::Lowercase
                                             : prefs_.videoExtension());

    const QStringList ds = prefs_.dayStart().split(QLatin1Char(':'));
    if (ds.size() == 2)
        dayStart_->setTime(QTime(ds[0].toInt(), ds[1].toInt()));
    DownloadsTodayTracker tracker = prefs_.downloadsTodayTracker();
    downloadsToday_->setValue(qMax(0, tracker.value));
    storedNumber_->setValue(qMax(0, prefs_.storedSequenceNo() + 1));
    syncRawJpg_->setChecked(prefs_.synchronizeRawJpg());
    stripCharacters_->setChecked(prefs_.stripCharacters());
    updating_ = false;
    updateExample(photo_);
    updateExample(video_);
}

void RenamePanel::onRenamePresetChanged(Section &section, int index)
{
    if (updating_ || index < 0)
        return;
    const QVector<PrefPreset> presets = allPresetsFor(prefs_, section.kind, false);
    if (index >= presets.size()) {
        const QStringList key = section.kind == FileKind::Video ? prefs_.videoRename()
                                                                : prefs_.photoRename();
        const NameTarget target = section.kind == FileKind::Video ? NameTarget::VideoFile
                                                                  : NameTarget::PhotoFile;
        NameEditorDialog dialog(key, target, this, &prefs_);
        if (dialog.exec() == QDialog::Accepted) {
            prefs_.setValue(section.kind == FileKind::Video
                                ? QStringLiteral("video_rename")
                                : QStringLiteral("photo_rename"),
                            dialog.prefList());
            prefs_.sync();
        }
        updating_ = true;
        rebuildPresetCombo(section);
        updating_ = false;
        updateExample(section);
        emit preferencesChanged();
        return;
    }
    prefs_.setValue(section.kind == FileKind::Video ? QStringLiteral("video_rename")
                                                    : QStringLiteral("photo_rename"),
                    presets[index].prefs);
    prefs_.sync();
    updateExample(section);
    emit preferencesChanged();
}

void RenamePanel::updateExample(Section &section)
{
    const bool video = section.kind == FileKind::Video;
    const QStringList namePrefs = video ? prefs_.videoRename() : prefs_.photoRename();
    NameGenerator::Input in = exampleInput(section.kind);
    in.extensionCase = section.extensionCase->currentText();
    in.stripCharacters = prefs_.stripCharacters();
    in.jobCode = prefs_.mostRecentJobCode();
    if (in.jobCode.isEmpty())
        in.jobCode = tr("Job Code");
    NameGenerator generator(namePrefs,
                            video ? NameTarget::VideoFile : NameTarget::PhotoFile);
    GenerationProblem problem;
    QString name = generator.generate(in, &problem);
    if (name.isEmpty())
        name = tr("(empty)");
    section.example->setText(name);
}

void RenamePanel::commitOptions()
{
    if (updating_)
        return;
    prefs_.setValue(QStringLiteral("day_start"),
                    dayStart_->time().toString(QStringLiteral("HH:mm")));
    DownloadsTodayTracker tracker = prefs_.downloadsTodayTracker();
    if (tracker.getDownloadsToday() < 0)
        tracker.resetDownloadsToday(downloadsToday_->value());
    else
        tracker.value = downloadsToday_->value();
    prefs_.saveDownloadsTodayTracker(tracker);
    prefs_.setStoredSequenceNo(qMax(0, storedNumber_->value() - 1));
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
    : QWidget(parent)
    , prefs_(prefs)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto *storagePanel = new PanelView(tr("Projected Backup Storage Use"), this);
    auto *storageContent = whiteWidget(storagePanel);
    auto *storageLayout = new QVBoxLayout(storageContent);
    storageLayout->setContentsMargins(8, 8, 8, 8);
    spaceLabel_ = new QLabel(storageContent);
    spaceLabel_->setWordWrap(true);
    storageLayout->addWidget(spaceLabel_);
    storagePanel->setContent(storageContent);
    layout->addWidget(storagePanel);

    auto *optionsPanel = new PanelView(tr("Backup Options"), this);
    auto *content = whiteWidget(optionsPanel);
    auto *options = new QVBoxLayout(content);
    options->setContentsMargins(6, 6, 6, 6);
    options->setSpacing(4);

    backupFiles_ = new QCheckBox(tr("Back up photos and videos when downloading"), content);
    autoDetect_ = new QCheckBox(tr("Automatically detect backup devices"), content);
    options->addWidget(backupFiles_);
    options->addWidget(autoDetect_);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(4);
    grid->setColumnStretch(1, 1);

    photoLocation_ = new QLineEdit(content);
    videoLocation_ = new QLineEdit(content);
    photoIdentifier_ = new QLineEdit(content);
    videoIdentifier_ = new QLineEdit(content);
    auto *photoBrowse = new QPushButton(QStringLiteral("..."), content);
    photoBrowse->setFixedWidth(28);
    auto *videoBrowse = new QPushButton(QStringLiteral("..."), content);
    videoBrowse->setFixedWidth(28);

    grid->addWidget(new QLabel(tr("Photo backup location:"), content), 0, 0);
    grid->addWidget(photoLocation_, 0, 1);
    grid->addWidget(photoBrowse, 0, 2);
    grid->addWidget(new QLabel(tr("Video backup location:"), content), 1, 0);
    grid->addWidget(videoLocation_, 1, 1);
    grid->addWidget(videoBrowse, 1, 2);
    grid->addWidget(new QLabel(tr("Photo folder name:"), content), 2, 0);
    grid->addWidget(photoIdentifier_, 2, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Video folder name:"), content), 3, 0);
    grid->addWidget(videoIdentifier_, 3, 1, 1, 2);
    options->addLayout(grid);

    overwriteDuplicates_ = new QCheckBox(tr("Overwrite existing backup files"), content);
    options->addWidget(overwriteDuplicates_);
    options->addStretch();
    optionsPanel->setContent(content);
    layout->addWidget(optionsPanel, 1);

    connect(photoBrowse, &QPushButton::clicked, this, &BackupPanel::browsePhoto);
    connect(videoBrowse, &QPushButton::clicked, this, &BackupPanel::browseVideo);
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
    updateSpaceText();
}

void BackupPanel::updateSpaceText()
{
    if (!spaceLabel_)
        return;
    if (!backupFiles_->isChecked()) {
        spaceLabel_->setText(tr("Backups are not configured"));
        return;
    }
    if (autoDetect_->isChecked()) {
        spaceLabel_->setText(tr("No backup devices detected"));
        return;
    }
    QStringList lines;
    const QString photo = photoLocation_->text();
    const QString video = videoLocation_->text();
    auto describe = [](const QString &path) -> QString {
        if (path.isEmpty())
            return QObject::tr("not set");
        const QStorageInfo st(path);
        if (!st.isValid() || !st.isReady())
            return QObject::tr("invalid location");
        return QStringLiteral("%1 free of %2").arg(formatSizeUser(st.bytesAvailable(), 1),
                                                   formatSizeUser(st.bytesTotal(), 0));
    };
    lines << tr("Photo backup: %1").arg(describe(photo));
    lines << tr("Video backup: %1").arg(describe(video));
    spaceLabel_->setText(lines.join(QLatin1Char('\n')));
}

void BackupPanel::browsePhoto()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Photo Backup Location"), photoLocation_->text());
    if (dir.isEmpty())
        return;
    photoLocation_->setText(dir);
    commit();
}

void BackupPanel::browseVideo()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Video Backup Location"), videoLocation_->text());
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
    prefs_.setValue(QStringLiteral("backup_duplicate_overwrite"),
                    overwriteDuplicates_->isChecked());
    prefs_.sync();
    updateSpaceText();
    emit preferencesChanged();
}

// ---------------------------------------------------------------------------
// JobCodePanel
// ---------------------------------------------------------------------------

JobCodePanel::JobCodePanel(Preferences &prefs, QWidget *parent)
    : QWidget(parent)
    , prefs_(prefs)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *panel = new PanelView(tr("Job Codes"), this);
    auto *content = whiteWidget(panel);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    list_ = new QListWidget(content);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setFrameShape(QFrame::StyledPanel);
    contentLayout->addWidget(list_, 1);

    auto *footer = new QWidget(content);
    auto *footerLayout = new QVBoxLayout(footer);
    footerLayout->setContentsMargins(10, 6, 10, 9);
    footerLayout->setSpacing(6);

    QFont smallFont = font();
    smallFont.setPointSize(qMax(5, smallFont.pointSize() - 2));
    auto *sortRow = new QHBoxLayout;
    sortRow->setContentsMargins(0, 0, 0, 0);
    sortRow->setSpacing(2);
    auto *sortLabel = new QLabel(tr("Job Code Sort:"), footer);
    sortLabel->setFont(smallFont);
    sortCombo_ = new ChevronCombo(true, footer);
    sortCombo_->setFont(smallFont);
    sortCombo_->addItem(tr("Last Used"));
    sortCombo_->addItem(tr("Job Code"));
    orderCombo_ = new ChevronCombo(true, footer);
    orderCombo_->setFont(smallFont);
    orderCombo_->addItem(tr("Ascending"));
    orderCombo_->addItem(tr("Descending"));
    sortRow->addWidget(sortLabel);
    sortRow->addWidget(sortCombo_);
    sortRow->addWidget(orderCombo_);
    sortRow->addStretch();
    footerLayout->addLayout(sortRow);

    auto *hint = new QLabel(
        tr("<i><b>Hint:</b> If you want to use Job Codes, configure file renaming or "
           "destination subfolder names to use them.</i>"),
        footer);
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::RichText);
    hint->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    footerLayout->addWidget(hint);
    footerLayout->addSpacing(16);

    auto *buttons = new QGridLayout;
    buttons->setHorizontalSpacing(6);
    buttons->setVerticalSpacing(6);
    auto *newButton = new QPushButton(tr("New..."), footer);
    applyButton_ = new QPushButton(tr("Apply"), footer);
    auto *removeButton = new QPushButton(tr("Remove"), footer);
    auto *removeAllButton = new QPushButton(tr("Remove All"), footer);
    buttons->addWidget(newButton, 0, 0);
    buttons->addWidget(applyButton_, 0, 1);
    buttons->addWidget(removeButton, 1, 0);
    buttons->addWidget(removeAllButton, 1, 1);
    footerLayout->addLayout(buttons);
    contentLayout->addWidget(footer);

    panel->setContent(content);
    layout->addWidget(panel, 1);

    connect(list_, &QListWidget::currentRowChanged, this, [this](int) {
        if (!updating_ && applyButton_)
            applyButton_->setEnabled(fileSelected_ && list_->currentItem() != nullptr);
    });
    connect(list_, &QListWidget::itemDoubleClicked, this, &JobCodePanel::applyJobCode);
    connect(sortCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (!updating_)
            rebuildList();
    });
    connect(orderCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (!updating_)
            rebuildList();
    });
    connect(newButton, &QPushButton::clicked, this, &JobCodePanel::newJobCode);
    connect(applyButton_, &QPushButton::clicked, this, &JobCodePanel::applyJobCode);
    connect(removeButton, &QPushButton::clicked, this, &JobCodePanel::removeJobCode);
    connect(removeAllButton, &QPushButton::clicked, this, &JobCodePanel::removeAllJobCodes);

    refreshFromPrefs();
}

void JobCodePanel::rebuildList(const QString &select)
{
    updating_ = true;
    QString wanted = select;
    if (wanted.isEmpty() && list_->currentItem())
        wanted = list_->currentItem()->text();
    list_->clear();
    QStringList codes = prefs_.jobCodes();
    if (sortCombo_ && sortCombo_->currentIndex() == 1)
        std::sort(codes.begin(), codes.end(),
                  [](const QString &a, const QString &b) {
                      return a.compare(b, Qt::CaseInsensitive) < 0;
                  });
    if (orderCombo_ && orderCombo_->currentIndex() == 1)
        std::reverse(codes.begin(), codes.end());
    list_->addItems(codes);
    if (!wanted.isEmpty()) {
        const QList<QListWidgetItem *> matches = list_->findItems(wanted, Qt::MatchExactly);
        if (!matches.isEmpty())
            list_->setCurrentItem(matches.first());
    }
    if (!list_->currentItem() && list_->count() > 0)
        list_->setCurrentRow(0);
    updating_ = false;
    if (applyButton_)
        applyButton_->setEnabled(fileSelected_ && list_->currentItem() != nullptr);
}

void JobCodePanel::setFileSelectionAvailable(bool selected)
{
    fileSelected_ = selected;
    if (applyButton_)
        applyButton_->setEnabled(fileSelected_ && list_->currentItem() != nullptr);
}

void JobCodePanel::refreshFromPrefs()
{
    rebuildList();
}

QString JobCodePanel::currentJobCode() const
{
    if (list_ && list_->currentItem())
        return list_->currentItem()->text();
    return prefs_.mostRecentJobCode();
}

void JobCodePanel::newJobCode()
{
    bool ok = false;
    const QString code = QInputDialog::getText(this, tr("New Job Code"),
                                               tr("Enter a new Job Code:"), QLineEdit::Normal,
                                               QString(), &ok)
                             .trimmed();
    if (!ok || code.isEmpty())
        return;
    QStringList codes = prefs_.jobCodes();
    if (!codes.contains(code)) {
        if (orderCombo_ && orderCombo_->currentIndex() == 1)
            codes.append(code);
        else
            codes.prepend(code);
        prefs_.setValue(QStringLiteral("job_codes"), codes);
        prefs_.sync();
    }
    rebuildList(code);
    emit jobCodeChanged(currentJobCode());
}

void JobCodePanel::applyJobCode()
{
    const QString code = currentJobCode();
    if (code.isEmpty())
        return;
    QStringList codes = prefs_.jobCodes();
    if (codes.contains(code) && codes.first() != code) {
        codes.removeAll(code);
        codes.prepend(code);
        prefs_.setValue(QStringLiteral("job_codes"), codes);
        prefs_.sync();
    }
    rebuildList(code);
    emit jobCodeChanged(code);
}

void JobCodePanel::removeJobCode()
{
    if (!list_->currentItem())
        return;
    const QString code = list_->currentItem()->text();
    QStringList codes = prefs_.jobCodes();
    codes.removeAll(code);
    prefs_.setValue(QStringLiteral("job_codes"), codes);
    prefs_.sync();
    rebuildList();
    emit jobCodeChanged(currentJobCode());
}

void JobCodePanel::removeAllJobCodes()
{
    prefs_.setValue(QStringLiteral("job_codes"), QStringList());
    prefs_.sync();
    rebuildList();
    emit jobCodeChanged(QString());
}
