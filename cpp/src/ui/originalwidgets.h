#pragma once

#include <QColor>
#include <QComboBox>
#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QWidget>

class QHBoxLayout;
class QVBoxLayout;
class QToolButton;

namespace rpd {

inline constexpr int JobCodeRole = Qt::UserRole + 15;
inline constexpr int DownloadedRole = Qt::UserRole + 10;
inline constexpr int FailedRole = Qt::UserRole + 11;
inline constexpr int ExtensionRole = Qt::UserRole + 12;
inline constexpr int ExtTypeRole = Qt::UserRole + 13;
inline constexpr int PreviouslyDownloadedRole = Qt::UserRole + 14;
inline constexpr int AudioRole = Qt::UserRole + 16;

// Palette helpers mirroring raphodo/ui/viewutils.py.
bool isDark(const QWidget *widget = nullptr);
QColor headerBackground(const QWidget *widget = nullptr);
QColor nameHighlight(const QWidget *widget = nullptr);
QColor green();
QColor red();
QColor orange();
QColor blue();
QColor purple();
QColor paleGray();
QColor darkGray();

QPixmap tintedPixmap(const QString &resource, const QSize &size, const QColor &color);
QPixmap iconPixmap(const QString &resource, const QSize &size, const QWidget *widget = nullptr,
                   bool soften = false);
QIcon icon(const QString &resource, const QSize &size, const QWidget *widget = nullptr,
           bool soften = false);

QString downloadButtonStyle(const QWidget *widget);
void polishDownloadButton(QPushButton *button);

} // namespace rpd

// Dark header bar with uppercase white label, matching QPanelView.
class PanelView : public QWidget
{
    Q_OBJECT
public:
    explicit PanelView(const QString &label, QWidget *parent = nullptr);

    void setContent(QWidget *widget);
    void setHeaderWidget(QWidget *widget);
    QWidget *content() const { return content_; }
    QLabel *label() const { return label_; }

protected:
    void changeEvent(QEvent *event) override;

protected:
    QWidget *header_ = nullptr;
    QHBoxLayout *headerLayout_ = nullptr;
    QLabel *label_ = nullptr;
    QWidget *content_ = nullptr;
    QWidget *headerWidget_ = nullptr;
};

// Android-style toggle switch matching raphodo/ui/toggleswitch.py.
class ToggleSwitch : public QWidget
{
    Q_OBJECT
public:
    explicit ToggleSwitch(QWidget *parent = nullptr);
    bool isOn() const { return on_; }
    void setOn(bool on);
    QSize sizeHint() const override;

signals:
    void toggled(bool on);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    bool on_ = false;
    bool pressed_ = false;
};

// QToggleView: PanelView with a ToggleSwitch in the header and collapsible content.
class ToggleView : public PanelView
{
    Q_OBJECT
public:
    explicit ToggleView(const QString &label, bool on, QWidget *parent = nullptr);
    bool isOn() const;
    void setOn(bool on);
    void setAlternateWidget(QWidget *widget);
    void setContent(QWidget *widget);

signals:
    void toggled(bool on);

private:
    ToggleSwitch *switch_ = nullptr;
    QWidget *alternate_ = nullptr;
    bool hasContent_ = false;
    void updateVisibility();
};

// Vertical text button for the left and right bars.
class RotatedButton : public QPushButton
{
    Q_OBJECT
public:
    enum Side { LeftSide = 270, RightSide = 90 };
    explicit RotatedButton(const QString &text, Side side, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    Side side_;
    bool hover_ = false;
};

// Frameless combo box with a chevron on the right (raphodo/ui/chevroncombo.py).
class ChevronCombo : public QComboBox
{
    Q_OBJECT
public:
    explicit ChevronCombo(bool inPanel = false, QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    bool inPanel_ = false;
};

// Paints the original pale-gray thumbnail card, checkbox, and extension badge.
class ThumbnailDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    explicit ThumbnailDelegate(QWidget *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    QRect checkboxRect(const QRect &itemRect) const;
};
