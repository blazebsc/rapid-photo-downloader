#include "ui/theme.h"

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPolygonF>
#include <QStyleFactory>
#include <QStyleHints>

#include "core/preferences.h"

namespace {
struct ThemeColors {
    QString window;
    QString base;
    QString alt;
    QString surface;
    QString card;
    QString input;
    QString button;
    QString buttonHover;
    QString buttonPressed;
    QString border;
    QString text;
    QString muted;
    QString disabled;
    QString accent;
    QString accentHover;
    QString accentPressed;
    QString selection;
    QString hover;
    QString danger;
    QString success;
};

ThemeColors darkColors()
{
    return {
        QStringLiteral("#16181d"), // window
        QStringLiteral("#1b1e25"), // base
        QStringLiteral("#20242d"), // alt
        QStringLiteral("#1d2028"), // surface
        QStringLiteral("#20232b"), // card
        QStringLiteral("#222631"), // input
        QStringLiteral("#2a2f3c"), // button
        QStringLiteral("#343b4d"), // buttonHover
        QStringLiteral("#232836"), // buttonPressed
        QStringLiteral("#343a4a"), // border
        QStringLiteral("#e6e9ef"), // text
        QStringLiteral("#98a2b8"), // muted
        QStringLiteral("#5a6378"), // disabled
        QStringLiteral("#5b8def"), // accent
        QStringLiteral("#74a1f7"), // accentHover
        QStringLiteral("#3f74d6"), // accentPressed
        QStringLiteral("#2a3a5c"), // selection
        QStringLiteral("#252b38"), // hover
        QStringLiteral("#f87171"), // danger
        QStringLiteral("#3fb950"), // success
    };
}

ThemeColors lightColors()
{
    return {
        QStringLiteral("#f3f5f9"), // window
        QStringLiteral("#ffffff"), // base
        QStringLiteral("#f7f9fc"), // alt
        QStringLiteral("#eef2f8"), // surface
        QStringLiteral("#ffffff"), // card
        QStringLiteral("#f8fafc"), // input
        QStringLiteral("#f1f5f9"), // button
        QStringLiteral("#e2e8f0"), // buttonHover
        QStringLiteral("#cbd5e1"), // buttonPressed
        QStringLiteral("#d7deea"), // border
        QStringLiteral("#1f2633"), // text
        QStringLiteral("#5b6578"), // muted
        QStringLiteral("#9aa3b2"), // disabled
        QStringLiteral("#2563eb"), // accent
        QStringLiteral("#3b82f6"), // accentHover
        QStringLiteral("#1d4ed8"), // accentPressed
        QStringLiteral("#dbeafe"), // selection
        QStringLiteral("#eaf1fb"), // hover
        QStringLiteral("#dc2626"), // danger
        QStringLiteral("#16a34a"), // success
    };
}

QPalette paletteFor(const ThemeColors &c, bool dark)
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(c.window));
    p.setColor(QPalette::WindowText, QColor(c.text));
    p.setColor(QPalette::Base, QColor(c.base));
    p.setColor(QPalette::AlternateBase, QColor(c.alt));
    p.setColor(QPalette::ToolTipBase, QColor(c.card));
    p.setColor(QPalette::ToolTipText, QColor(c.text));
    p.setColor(QPalette::Text, QColor(c.text));
    p.setColor(QPalette::Button, QColor(c.button));
    p.setColor(QPalette::ButtonText, QColor(c.text));
    p.setColor(QPalette::BrightText, QColor("#ffffff"));
    p.setColor(QPalette::Highlight, QColor(c.accent));
    p.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    p.setColor(QPalette::PlaceholderText, QColor(c.muted));
    p.setColor(QPalette::Link, QColor(c.accent));
    p.setColor(QPalette::LinkVisited, QColor(c.accentHover));
    p.setColor(QPalette::Light, QColor(dark ? "#3a4152" : "#ffffff"));
    p.setColor(QPalette::Midlight, QColor(c.border));
    p.setColor(QPalette::Mid, QColor(c.border));
    p.setColor(QPalette::Dark, QColor(dark ? "#0f1116" : "#c3ccdb"));
    p.setColor(QPalette::Shadow, QColor("#000000"));
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(c.disabled));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(c.disabled));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(c.disabled));
    p.setColor(QPalette::Disabled, QPalette::Base, QColor(dark ? "#1b1e25" : "#f3f4f6"));
    p.setColor(QPalette::Disabled, QPalette::Button, QColor(dark ? "#252a35" : "#eef1f5"));
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(dark ? "#323948" : "#cbd5e1"));
    return p;
}

QString stylesheetFor(const ThemeColors &c)
{
    QString style = QStringLiteral(R"(
* {
    outline: 0;
}
QMainWindow, QDialog {
    background-color: @window;
}
QWidget {
    color: @text;
}
QToolTip {
    background-color: @surface;
    color: @text;
    border: 1px solid @border;
    padding: 5px 8px;
    border-radius: 6px;
}
QMenuBar {
    background-color: @surface;
    border-bottom: 1px solid @border;
    padding: 3px 6px;
    spacing: 2px;
}
QMenuBar::item {
    background: transparent;
    padding: 6px 10px;
    border-radius: 6px;
}
QMenuBar::item:selected, QMenuBar::item:pressed {
    background-color: @hover;
}
QMenu {
    background-color: @surface;
    border: 1px solid @border;
    border-radius: 8px;
    padding: 6px;
}
QMenu::item {
    padding: 6px 26px 6px 12px;
    border-radius: 5px;
}
QMenu::item:selected {
    background-color: @accent;
    color: #ffffff;
}
QMenu::item:disabled {
    color: @disabled;
}
QMenu::separator {
    height: 1px;
    background: @border;
    margin: 6px 8px;
}
QMenu::indicator {
    width: 14px;
    height: 14px;
    margin-left: 6px;
}
QGroupBox {
    background-color: @card;
    border: 1px solid @border;
    border-radius: 10px;
    margin-top: 12px;
    padding: 14px 10px 10px 10px;
    font-weight: 600;
}
QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    left: 12px;
    top: 2px;
    padding: 0 4px;
    color: @muted;
    background-color: @card;
}
QLineEdit, QComboBox, QSpinBox, QTimeEdit {
    background-color: @input;
    color: @text;
    border: 1px solid @border;
    border-radius: 7px;
    padding: 5px 8px;
    min-height: 20px;
    selection-background-color: @accent;
    selection-color: #ffffff;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QTimeEdit:focus {
    border: 1px solid @accent;
}
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QTimeEdit:disabled {
    color: @disabled;
    background-color: @buttonPressed;
}
QPlainTextEdit, QTextEdit, QTextBrowser {
    background-color: @input;
    color: @text;
    border: 1px solid @border;
    border-radius: 8px;
    padding: 6px;
    selection-background-color: @accent;
    selection-color: #ffffff;
}
QComboBox QAbstractItemView {
    background-color: @surface;
    color: @text;
    border: 1px solid @border;
    border-radius: 6px;
    padding: 4px;
    selection-background-color: @accent;
    selection-color: #ffffff;
    outline: 0;
}
QPushButton {
    background-color: @button;
    color: @text;
    border: 1px solid @border;
    border-radius: 8px;
    padding: 6px 14px;
    min-height: 20px;
    font-weight: 500;
}
QPushButton:hover {
    background-color: @buttonHover;
    border-color: @accent;
}
QPushButton:pressed {
    background-color: @buttonPressed;
}
QPushButton:disabled {
    color: @disabled;
    background-color: @buttonPressed;
    border-color: @border;
}
QPushButton#primaryButton {
    background-color: @accent;
    color: #ffffff;
    border: 1px solid @accent;
    font-weight: 700;
    padding: 8px 22px;
}
QPushButton#primaryButton:hover {
    background-color: @accentHover;
    border-color: @accentHover;
}
QPushButton#primaryButton:pressed {
    background-color: @accentPressed;
}
QPushButton#primaryButton:disabled {
    background-color: @buttonPressed;
    color: @disabled;
    border-color: @border;
}
QPushButton#dangerButton {
    color: @danger;
}
QPushButton#dangerButton:hover {
    border-color: @danger;
}
QPushButton#errorButton {
    background: transparent;
    border: none;
    color: @muted;
    padding: 2px 8px;
    font-weight: 500;
}
QPushButton#errorButton:hover {
    color: @text;
    background-color: @hover;
}
QPushButton#errorButton[alert="true"] {
    color: @danger;
    font-weight: 700;
}
QLabel#selectionLabel {
    color: @muted;
    font-weight: 500;
    padding-left: 4px;
}
QLabel#progressLabel {
    color: @muted;
    padding-left: 6px;
}
QListWidget {
    background-color: @base;
    border: 1px solid @border;
    border-radius: 12px;
    padding: 8px;
    outline: 0;
}
QListWidget::item {
    background-color: @card;
    border: 1px solid transparent;
    border-radius: 10px;
    color: @text;
}
QListWidget::item:hover {
    background-color: @hover;
    border-color: @border;
}
QListWidget::item:selected {
    background-color: @selection;
    border: 1px solid @accent;
    color: @text;
}
QTreeWidget {
    background-color: @base;
    alternate-background-color: @alt;
    border: 1px solid @border;
    border-radius: 10px;
    outline: 0;
}
QTreeWidget::item {
    padding: 4px 3px;
}
QTreeWidget::item:hover {
    background-color: @hover;
}
QTreeWidget::item:selected {
    background-color: @selection;
    color: @text;
}
QHeaderView::section {
    background-color: @surface;
    color: @muted;
    padding: 6px 8px;
    border: none;
    border-bottom: 1px solid @border;
    font-weight: 600;
}
QProgressBar {
    background-color: @input;
    border: 1px solid @border;
    border-radius: 8px;
    text-align: center;
    color: @text;
    min-height: 20px;
    max-height: 20px;
}
QProgressBar::chunk {
    background-color: @accent;
    border-radius: 7px;
    margin: 1px;
}
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: @border;
    border-radius: 4px;
    min-height: 28px;
}
QScrollBar::handle:vertical:hover {
    background: @accent;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: transparent;
}
QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 2px;
}
QScrollBar::handle:horizontal {
    background: @border;
    border-radius: 4px;
    min-width: 28px;
}
QScrollBar::handle:horizontal:hover {
    background: @accent;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0px;
}
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: transparent;
}
QSplitter::handle {
    background-color: transparent;
}
QSplitter::handle:hover {
    background-color: @accent;
}
QSplitter::handle:horizontal {
    width: 4px;
}
QSplitter::handle:vertical {
    height: 4px;
}
QScrollArea {
    border: none;
    background: transparent;
}
QScrollArea > QWidget > QWidget {
    background: transparent;
}
QStatusBar {
    background-color: @surface;
    border-top: 1px solid @border;
    color: @muted;
}
QStatusBar::item {
    border: none;
}
QTabWidget::pane {
    border: 1px solid @border;
    border-radius: 8px;
    background-color: @card;
    top: -1px;
}
QTabBar::tab {
    background: transparent;
    color: @muted;
    padding: 8px 14px;
    border-radius: 7px;
    margin-right: 4px;
}
QTabBar::tab:hover {
    background: @hover;
    color: @text;
}
QTabBar::tab:selected {
    background: @selection;
    color: @text;
    font-weight: 600;
}
QCheckBox {
    spacing: 7px;
    color: @text;
}
)");

    const QList<QPair<QString, QString>> tokens = {
        {QStringLiteral("@window"), c.window},
        {QStringLiteral("@base"), c.base},
        {QStringLiteral("@alt"), c.alt},
        {QStringLiteral("@surface"), c.surface},
        {QStringLiteral("@card"), c.card},
        {QStringLiteral("@input"), c.input},
        {QStringLiteral("@buttonHover"), c.buttonHover},
        {QStringLiteral("@buttonPressed"), c.buttonPressed},
        {QStringLiteral("@button"), c.button},
        {QStringLiteral("@border"), c.border},
        {QStringLiteral("@text"), c.text},
        {QStringLiteral("@muted"), c.muted},
        {QStringLiteral("@disabled"), c.disabled},
        {QStringLiteral("@accentHover"), c.accentHover},
        {QStringLiteral("@accentPressed"), c.accentPressed},
        {QStringLiteral("@accent"), c.accent},
        {QStringLiteral("@selection"), c.selection},
        {QStringLiteral("@hover"), c.hover},
        {QStringLiteral("@danger"), c.danger},
        {QStringLiteral("@success"), c.success},
    };
    for (const auto &token : tokens)
        style.replace(token.first, token.second);
    return style;
}
} // namespace

QStringList themeModes()
{
    return {QStringLiteral("system"), QStringLiteral("light"), QStringLiteral("dark")};
}

QString currentThemeMode(const QApplication &app)
{
    return app.property("rpdThemeMode").toString();
}

bool isDarkTheme(const QString &mode)
{
    if (mode == QLatin1String("dark"))
        return true;
    if (mode == QLatin1String("light"))
        return false;
    // System mode: prefer Qt's color scheme hint, fall back to palette lightness.
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme == Qt::ColorScheme::Dark)
        return true;
    if (scheme == Qt::ColorScheme::Light)
        return false;
    return QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
}

void applyTheme(QApplication &app, const QString &mode)
{
    const QString normalized = themeModes().contains(mode) ? mode : QStringLiteral("system");
    const bool dark = isDarkTheme(normalized);
    const ThemeColors colors = dark ? darkColors() : lightColors();

    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setPalette(paletteFor(colors, dark));
    app.setStyleSheet(stylesheetFor(colors));
    app.setProperty("rpdThemeMode", normalized);
}
