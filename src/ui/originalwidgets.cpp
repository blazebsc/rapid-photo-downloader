#include "ui/originalwidgets.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QEvent>
#include <QItemSelectionModel>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <cmath>
#include <QStyle>
#include <QStyleOptionButton>
#include <QVBoxLayout>

#include "core/filetypes.h"

namespace rpd {

bool isDark(const QWidget *widget)
{
    if (const auto *app = qobject_cast<QApplication *>(QCoreApplication::instance())) {
        const QVariant mode = app->property("rpdThemeDark");
        if (mode.isValid())
            return mode.toBool();
    }
    const QPalette pal = widget ? widget->palette() : QApplication::palette();
    return pal.color(QPalette::WindowText).value() > pal.color(QPalette::Window).value();
}

QColor headerBackground(const QWidget *widget)
{
    return isDark(widget) ? QColor(QStringLiteral("#2b2b2b"))
                          : QColor(QStringLiteral("#5d5b59"));
}

QColor nameHighlight(const QWidget *widget)
{
    if (isDark(widget))
        return QColor(QStringLiteral("#393939"));
    const QPalette pal = widget ? widget->palette() : QApplication::palette();
    return pal.color(QPalette::AlternateBase).darker(105);
}

QColor green() { return QColor(QStringLiteral("#7a9c38")); }
QColor red() { return QColor(QStringLiteral("#cb493f")); }
QColor orange() { return QColor(QStringLiteral("#d17109")); }
QColor blue() { return QColor(QStringLiteral("#4D8CDC")); }
QColor purple() { return QColor(QStringLiteral("#5f6bfe")); }
QColor paleGray() { return QColor(QStringLiteral("#d7d6d5")); }
QColor darkGray() { return QColor(QStringLiteral("#35322f")); }

QPixmap tintedPixmap(const QString &resource, const QSize &size, const QColor &color)
{
    QPixmap pixmap = QIcon(resource).pixmap(size);
    if (pixmap.isNull())
        return pixmap;
    QPainter painter(&pixmap);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(pixmap.rect(), color);
    return pixmap;
}

QPixmap iconPixmap(const QString &resource, const QSize &size, const QWidget *widget, bool soften)
{
    if (isDark(widget)) {
        return tintedPixmap(resource, size,
                            QApplication::palette().color(QPalette::WindowText));
    }
    if (soften)
        return tintedPixmap(resource, size, headerBackground(widget));
    return QIcon(resource).pixmap(size);
}

QIcon icon(const QString &resource, const QSize &size, const QWidget *widget, bool soften)
{
    return QIcon(iconPixmap(resource, size, widget, soften));
}

QString downloadButtonStyle(const QWidget *widget)
{
    const QPalette palette = QApplication::palette();
    const QFontMetrics fm(QApplication::font());
    int fontHeight = fm.tightBoundingRect(QStringLiteral("Download 8 Photos and 10 Videos")).height();
    if (fontHeight < 8)
        fontHeight = fm.height();
    const int height = qMax(24, (fontHeight / 2) * 6 + 2);
    const int padding = qMax(12, static_cast<int>(fontHeight * 1.7 + 0.5));

    const QColor primary = palette.color(QPalette::Highlight);
    const QColor border = primary.darker(105);
    const QColor hover = primary.darker(106);
    const QColor hoverBorder = hover.darker(105);
    const QColor text = palette.color(QPalette::HighlightedText);
    QColor disabled;
    QColor disabledBorder;
    if (isDark(widget)) {
        disabled = palette.color(QPalette::Window).lighter(130);
        disabledBorder = disabled.lighter(115);
    } else {
        disabled = palette.color(QPalette::Window).darker(120);
        disabledBorder = disabled.darker(105);
    }
    return QStringLiteral(R"(
        QPushButton {
            background-color: %1;
            outline: none;
            padding-left: %2px;
            padding-right: %2px;
            border-radius: %3px;
            border: 1px solid %4;
            height: %5px;
            color: %6;
        }
        QPushButton:hover {
            background-color: %7;
            border: 1px solid %8;
        }
        QPushButton:disabled {
            background-color: %9;
            color: %6;
            border: 1px solid %10;
        }
    )")
        .arg(primary.name(), QString::number(padding), QString::number(height / 2), border.name(),
             QString::number(height), text.name(), hover.name(), hoverBorder.name(),
             disabled.name(), disabledBorder.name());
}

void polishDownloadButton(QPushButton *button)
{
    if (!button)
        return;
    const QFontMetrics fm(QApplication::font());
    int fontHeight = fm.tightBoundingRect(QStringLiteral("Download 8 Photos and 10 Videos")).height();
    if (fontHeight < 8)
        fontHeight = fm.height();
    button->setFixedHeight(qMax(24, (fontHeight / 2) * 6 + 2));
    button->setStyleSheet(downloadButtonStyle(button));
}

} // namespace rpd

// ---------------------------------------------------------------------------
// PanelView
// ---------------------------------------------------------------------------

PanelView::PanelView(const QString &label, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    header_ = new QWidget(this);
    header_->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
    header_->setAutoFillBackground(true);
    headerLayout_ = new QHBoxLayout(header_);
    headerLayout_->setContentsMargins(5, 2, 5, 2);
    label_ = new QLabel(label.toUpper(), header_);
    QPalette lp = label_->palette();
    lp.setColor(QPalette::WindowText, Qt::white);
    label_->setPalette(lp);
    headerLayout_->addWidget(label_);
    headerLayout_->addStretch();
    layout->addWidget(header_);
    changeEvent(nullptr);
}

void PanelView::setContent(QWidget *widget)
{
    if (content_) {
        layout()->removeWidget(content_);
        content_->deleteLater();
    }
    content_ = widget;
    if (content_) {
        content_->setParent(this);
        static_cast<QVBoxLayout *>(layout())->addWidget(content_);
    }
}

void PanelView::setHeaderWidget(QWidget *widget)
{
    if (headerWidget_) {
        headerLayout_->removeWidget(headerWidget_);
        headerWidget_->deleteLater();
    }
    headerWidget_ = widget;
    if (widget) {
        widget->setParent(header_);
        headerLayout_->addWidget(widget);
    }
}

void PanelView::changeEvent(QEvent *event)
{
    if (event && event->type() != QEvent::PaletteChange && event->type() != QEvent::Polish)
        QWidget::changeEvent(event);
    QPalette hp = header_->palette();
    hp.setColor(QPalette::Window, rpd::headerBackground(this));
    header_->setPalette(hp);
    QPalette lp = label_->palette();
    lp.setColor(QPalette::WindowText, Qt::white);
    label_->setPalette(lp);
}

// ---------------------------------------------------------------------------
// ToggleSwitch
// ---------------------------------------------------------------------------

ToggleSwitch::ToggleSwitch(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(32, 22);
    setCursor(Qt::PointingHandCursor);
}

QSize ToggleSwitch::sizeHint() const { return QSize(32, 22); }

void ToggleSwitch::setOn(bool on)
{
    if (on_ == on)
        return;
    on_ = on;
    update();
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QPalette pal = palette();
    const QRectF groove(0.5, 3.5, width() - 1.0, 15.0);
    const qreal radius = groove.height() / 2.0;

    if (on_) {
        const QColor highlight = pal.color(QPalette::Highlight);
        QLinearGradient g(groove.topLeft(), groove.bottomRight());
        g.setColorAt(0.0, highlight.darker(130));
        g.setColorAt(1.0, highlight.lighter(110));
        p.setBrush(g);
        p.setPen(QColor(QStringLiteral("#777")));
        p.drawRoundedRect(groove, radius, radius);
    } else {
        QLinearGradient g(groove.topLeft(), groove.bottomRight());
        g.setColorAt(0.0, pal.color(QPalette::Window).darker(108));
        g.setColorAt(1.0, pal.color(QPalette::Window).darker(102));
        p.setBrush(g);
        p.setPen(QColor(QStringLiteral("#777")));
        p.drawRoundedRect(groove, radius, radius);
    }

    const qreal knobSize = 14.0;
    const QRectF knob(on_ ? groove.right() - knobSize : groove.left(), groove.top() + 1.0,
                      knobSize, knobSize);
    QLinearGradient kg(knob.topLeft(), knob.bottomRight());
    kg.setColorAt(0.0, pal.color(QPalette::Light));
    kg.setColorAt(1.0, pal.color(QPalette::Dark));
    p.setBrush(kg);
    p.setPen(QColor(QStringLiteral("#777")));
    p.drawEllipse(knob);
}

void ToggleSwitch::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        pressed_ = true;
}

void ToggleSwitch::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && pressed_) {
        pressed_ = false;
        if (rect().contains(event->pos())) {
            const bool newValue = !on_;
            setOn(newValue);
            emit toggled(newValue);
        }
    }
}

// ---------------------------------------------------------------------------
// ToggleView
// ---------------------------------------------------------------------------

ToggleView::ToggleView(const QString &label, bool on, QWidget *parent)
    : PanelView(label, parent)
{
    if (auto *hl = qobject_cast<QHBoxLayout *>(header_->layout()))
        hl->setContentsMargins(5, 0, 5, 0);
    switch_ = new ToggleSwitch(header_);
    switch_->setOn(on);
    setHeaderWidget(switch_);
    connect(switch_, &ToggleSwitch::toggled, this, [this](bool on) {
        updateVisibility();
        emit toggled(on);
    });
}

bool ToggleView::isOn() const { return switch_ && switch_->isOn(); }

void ToggleView::setOn(bool on)
{
    if (switch_ && switch_->isOn() != on) {
        switch_->setOn(on);
        updateVisibility();
    }
}

void ToggleView::setAlternateWidget(QWidget *widget)
{
    alternate_ = widget;
    if (alternate_) {
        alternate_->setParent(this);
        static_cast<QVBoxLayout *>(layout())->addWidget(alternate_);
    }
    updateVisibility();
}

void ToggleView::setContent(QWidget *widget)
{
    PanelView::setContent(widget);
    hasContent_ = true;
    updateVisibility();
}

void ToggleView::updateVisibility()
{
    const bool on = isOn();
    if (content_)
        content_->setVisible(on);
    if (alternate_)
        alternate_->setVisible(!on);
    updateGeometry();
}

// ---------------------------------------------------------------------------
// RotatedButton
// ---------------------------------------------------------------------------

RotatedButton::RotatedButton(const QString &text, Side side, QWidget *parent)
    : QPushButton(text, parent)
    , side_(side)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setAttribute(Qt::WA_Hover, true);
}

QSize RotatedButton::sizeHint() const
{
    const QFontMetrics fm(fontMetrics());
    const int thickness = fm.height() + 12;
    const int length = fm.horizontalAdvance(text()) + 14;
    return QSize(thickness, qMax(thickness, length));
}

QSize RotatedButton::minimumSizeHint() const { return sizeHint(); }

void RotatedButton::enterEvent(QEnterEvent *event)
{
    hover_ = true;
    update();
    QPushButton::enterEvent(event);
}

void RotatedButton::leaveEvent(QEvent *event)
{
    hover_ = false;
    update();
    QPushButton::leaveEvent(event);
}

void RotatedButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QPalette pal = palette();
    QColor bg = pal.color(QPalette::Window);
    const bool dark = rpd::isDark(this);
    if (isChecked()) {
        bg = dark ? pal.color(QPalette::Light) : bg.darker(125);
    } else if (hover_) {
        bg = dark ? pal.color(QPalette::Highlight) : pal.color(QPalette::Window).darker(110);
    }
    p.fillRect(rect(), bg);

    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setPen(pal.color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText));
    p.setFont(font());
    p.rotate(static_cast<int>(side_));
    if (side_ == LeftSide)
        p.translate(-height(), 0);
    else
        p.translate(0, -width());
    p.drawText(QRectF(0, 0, height(), width()), Qt::AlignCenter, text());
}

// ---------------------------------------------------------------------------
// ChevronCombo
// ---------------------------------------------------------------------------

ChevronCombo::ChevronCombo(bool inPanel, QWidget *parent)
    : QComboBox(parent)
    , inPanel_(inPanel)
{
    Q_UNUSED(inPanel_);
    setFrame(false);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize ChevronCombo::sizeHint() const
{
    const QFontMetrics fm(fontMetrics());
    int maxWidth = 0;
    for (int i = 0; i < count(); ++i)
        maxWidth = qMax(maxWidth, fm.horizontalAdvance(itemText(i)));
    const int chevron = static_cast<int>(fm.height() * 2.0 / 3.0) + 6;
    return QSize(maxWidth + chevron + 12, fm.height() + 2);
}

void ChevronCombo::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QFontMetrics fm(fontMetrics());
    const int w = qMax(8, static_cast<int>(QFontMetrics(QFont()).height() * 2.0 / 3.0));
    const QPixmap chevron = rpd::iconPixmap(QStringLiteral(":/assets/icons/chevron-down.svg"),
                                            QSize(w, w), this, false);
    const int x = rect().width() - w - 6;
    const int y = rect().center().y() - w / 2;
    if (!chevron.isNull())
        p.drawPixmap(x, y, chevron);
    p.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                             QPalette::WindowText));
    p.drawText(rect(), Qt::AlignVCenter | Qt::AlignLeft, currentText());
}

// ---------------------------------------------------------------------------
// ThumbnailDelegate
// ---------------------------------------------------------------------------

namespace {
constexpr int kDownloadedRole = rpd::DownloadedRole;
constexpr int kFailedRole = rpd::FailedRole;
constexpr int kExtensionRole = rpd::ExtensionRole;
constexpr int kExtTypeRole = rpd::ExtTypeRole;
} // namespace

ThumbnailDelegate::ThumbnailDelegate(QWidget *parent)
    : QStyledItemDelegate(parent)
{
}

QSize ThumbnailDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return QSize(182, 201);
}

QRect ThumbnailDelegate::checkboxRect(const QRect &itemRect) const
{
    const QRect card(itemRect.x() + 4, itemRect.y() + 8, 180, 199);
    return QRect(card.x() + 10, card.y() + 174, 14, 14);
}

static QColor extensionBadgeColor(ExtensionType type)
{
    switch (type) {
    case ExtensionType::Raw:
        return rpd::green();
    case ExtensionType::Video:
        return rpd::red();
    case ExtensionType::Jpeg:
        return rpd::blue();
    case ExtensionType::Heif:
    case ExtensionType::OtherPhoto:
        return rpd::purple();
    default:
        return QColor(120, 120, 120);
    }
}

void ThumbnailDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const
{
    if (!index.isValid())
        return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);

    const QRect cell = option.rect;
    const QRect card(cell.x() + 4, cell.y() + 8, 180, 199);
    const QRect shadow(card.x() + 2, card.y() + 2, card.width(), card.height());
    const QColor darkGray = rpd::darkGray();
    painter->setPen(darkGray);
    painter->fillRect(shadow, darkGray);
    painter->drawRect(shadow);
    painter->fillRect(card, rpd::paleGray());

    const bool selected = option.state & QStyle::State_Selected;
    if (selected) {
        QPen pen(option.palette.color(QPalette::Highlight));
        pen.setWidth(3);
        pen.setJoinStyle(Qt::MiterJoin);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(card.adjusted(2, 2, -3, -3));
    }

    const bool previouslyDownloaded = index.data(Qt::UserRole + 14).toBool();
    const Qt::CheckState checkState =
        static_cast<Qt::CheckState>(index.data(Qt::CheckStateRole).toInt());
    const bool checked = checkState == Qt::Checked;

    const QRectF imageArea(card.x() + 10, card.y() + 10, 160, 160);
    const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
    if (!icon.isNull()) {
        QPixmap pm = icon.pixmap(QSize(160, 160));
        if (!pm.isNull()) {
            const qreal dpr = pm.devicePixelRatio();
            const qreal w = pm.width() / dpr;
            const qreal h = pm.height() / dpr;
            const qreal x = imageArea.x() + (imageArea.width() - w) / 2.0;
            const qreal y = imageArea.y() + (imageArea.height() - h) / 2.0;
            painter->save();
            if (previouslyDownloaded && !checked)
                painter->setOpacity(0.5);
            painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
            painter->drawPixmap(QRectF(x, y, w, h), pm, QRectF(0, 0, pm.width(), pm.height()));
            painter->restore();
        }
    }

    // Job Code badge near the top of the image square, as in thumbnaildisplay.py.
    const QString jobCode = index.data(rpd::JobCodeRole).toString();
    if (!jobCode.isEmpty()) {
        QFont jobFont = QFont();
        jobFont.setPointSize(qMax(4, jobFont.pointSize() - 2));
        painter->setFont(jobFont);
        const QFontMetricsF jfm(jobFont);
        const qreal pad = jfm.height() / 4.0;
        const qreal jobHeight = jfm.height() + pad * 2.0;
        const QRectF jobRect(card.x() + 10, card.y() + 10, 160, jobHeight);
        painter->save();
        if (selected) {
            painter->setOpacity(1.0);
            painter->fillRect(jobRect, option.palette.color(QPalette::Highlight));
        } else {
            painter->setOpacity(previouslyDownloaded && !checked ? 0.5 : 0.75);
            painter->fillRect(jobRect, QColor(QStringLiteral("#1e1b18")));
        }
        painter->setOpacity(previouslyDownloaded && !checked ? 0.5 : 1.0);
        painter->setPen(Qt::white);
        const QString elided =
            jfm.elidedText(jobCode, Qt::ElideRight, jobRect.width() - pad * 2.0);
        painter->drawText(jobRect, Qt::AlignCenter, elided);
        painter->restore();
    }

    // Audio sidecar icon in the footer (as in thumbnaildisplay.py).
    if (index.data(rpd::AudioRole).toBool()) {
        const QPixmap audioPm =
            rpd::iconPixmap(QStringLiteral(":/assets/thumbnail/audio.svg"), QSize(16, 16),
                            option.widget ? option.widget : nullptr, false);
        if (!audioPm.isNull()) {
            painter->save();
            if (previouslyDownloaded && !checked)
                painter->setOpacity(0.5);
            painter->drawPixmap(card.x() + (180 - 16) / 2, card.y() + 173, audioPm);
            painter->restore();
        }
    }

    // Extension badge at the bottom right of the card.
    const QString extension = index.data(kExtensionRole).toString().toUpper();
    if (!extension.isEmpty()) {
        QFont emblemFont = QFont();
        emblemFont.setPointSize(qMax(4, emblemFont.pointSize() - 3));
        painter->setFont(emblemFont);
        const QFontMetricsF fm(emblemFont);
        const QRectF tbr = fm.tightBoundingRect(extension);
        const qreal pad = qMax(2.0, std::ceil(tbr.height() / 3.0));
        const qreal emblemHeight = tbr.height() + pad * 2 + 2;
        const qreal emblemWidth = tbr.width() + pad * 2 - 1;
        const QRectF emblemRect(card.x() + 180 - 10 - emblemWidth, card.y() + 174,
                                emblemWidth, emblemHeight);
        const ExtensionType type =
            static_cast<ExtensionType>(index.data(kExtTypeRole).toInt());
        painter->fillRect(emblemRect, extensionBadgeColor(type));
        painter->setPen(Qt::white);
        painter->drawText(emblemRect, Qt::AlignCenter, extension);
    }

    const bool downloaded = index.data(kDownloadedRole).toBool();
    const bool failed = index.data(kFailedRole).toBool();
    const QRect indicator = checkboxRect(cell);
    if (downloaded || failed) {
        const QSize iconSize(16, 16);
        const QString res = failed ? QStringLiteral(":/assets/thumbnail/downloaded-with-error.svg")
                                   : QStringLiteral(":/assets/thumbnail/downloaded.svg");
        painter->drawPixmap(indicator.topLeft(),
                            rpd::iconPixmap(res, iconSize, option.widget ? option.widget : nullptr,
                                            false));
    } else {
        QStyleOptionButton opt;
        opt.rect = indicator;
        opt.palette = QApplication::palette();
        opt.state = QStyle::State_Enabled;
        opt.state |= checked ? QStyle::State_On : QStyle::State_Off;
        QApplication::style()->drawControl(QStyle::CE_CheckBox, &opt, painter);
    }

    painter->restore();
}

bool ThumbnailDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                    const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (!index.isValid())
        return false;
    bool toggle = false;
    if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() != Qt::LeftButton)
            return false;
        if (!checkboxRect(option.rect).contains(me->pos()))
            return false;
        toggle = true;
    } else if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Space || ke->key() == Qt::Key_Select)
            toggle = true;
    }
    if (!toggle)
        return false;
    if (index.data(rpd::DownloadedRole).toBool() || index.data(rpd::FailedRole).toBool())
        return false;

    const Qt::CheckState current =
        static_cast<Qt::CheckState>(model->data(index, Qt::CheckStateRole).toInt());
    const Qt::CheckState newState = current == Qt::Checked ? Qt::Unchecked : Qt::Checked;

    // Mirror the original setModelData(): if the clicked file is part of a multi-selection,
    // apply the new state to every selected file; otherwise select only the clicked file.
    const QAbstractItemView *constView = qobject_cast<const QAbstractItemView *>(option.widget);
    if (!constView && option.widget)
        constView = qobject_cast<const QAbstractItemView *>(option.widget->parentWidget());
    QAbstractItemView *view = const_cast<QAbstractItemView *>(constView);
    if (view && view->selectionModel()) {
        const QModelIndexList selected = view->selectionModel()->selectedIndexes();
        if (!selected.isEmpty()) {
            if (selected.contains(index)) {
                for (const QModelIndex &idx : selected)
                    model->setData(idx, newState, Qt::CheckStateRole);
                return true;
            }
            view->selectionModel()->select(
                index, QItemSelectionModel::ClearAndSelect);
        } else {
            view->selectionModel()->select(index, QItemSelectionModel::Select);
        }
    }
    model->setData(index, newState, Qt::CheckStateRole);
    return true;
}

bool ThumbnailDelegate::eventFilter(QObject *object, QEvent *event)
{
    return QStyledItemDelegate::eventFilter(object, event);
}
