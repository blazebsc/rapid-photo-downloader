#include "ui/theme.h"

#include <QApplication>
#include <QColor>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QStyleOptionButton>

namespace {

void setAllGroups(QPalette &p, QPalette::ColorRole role, const QColor &active,
                  const QColor &inactive, const QColor &disabled)
{
    p.setColor(QPalette::Active, role, active);
    p.setColor(QPalette::Inactive, role, inactive);
    p.setColor(QPalette::Disabled, role, disabled);
}

// Palette from raphodo/ui/gnomepalette.py standardPalette().
QPalette lightPalette()
{
    QPalette p;
    setAllGroups(p, QPalette::Window, QColor("#efefef"), QColor("#efefef"), QColor("#efefef"));
    setAllGroups(p, QPalette::WindowText, QColor("#000000"), QColor("#000000"), QColor("#bebebe"));
    setAllGroups(p, QPalette::Base, QColor("#ffffff"), QColor("#ffffff"), QColor("#efefef"));
    setAllGroups(p, QPalette::AlternateBase, QColor("#f7f7f7"), QColor("#f7f7f7"), QColor("#f7f7f7"));
    setAllGroups(p, QPalette::ToolTipBase, QColor("#ffffdc"), QColor("#ffffdc"), QColor("#ffffdc"));
    setAllGroups(p, QPalette::ToolTipText, QColor("#000000"), QColor("#000000"), QColor("#000000"));
    setAllGroups(p, QPalette::Text, QColor("#000000"), QColor("#000000"), QColor("#bebebe"));
    setAllGroups(p, QPalette::Button, QColor("#efefef"), QColor("#efefef"), QColor("#efefef"));
    setAllGroups(p, QPalette::ButtonText, QColor("#000000"), QColor("#000000"), QColor("#bebebe"));
    setAllGroups(p, QPalette::BrightText, QColor("#ffffff"), QColor("#ffffff"), QColor("#ffffff"));
    setAllGroups(p, QPalette::Highlight, QColor("#308cc6"), QColor("#308cc6"), QColor("#919191"));
    setAllGroups(p, QPalette::HighlightedText, QColor("#ffffff"), QColor("#ffffff"), QColor("#ffffff"));
    setAllGroups(p, QPalette::Link, QColor("#0000ff"), QColor("#0000ff"), QColor("#0000ff"));
    setAllGroups(p, QPalette::LinkVisited, QColor("#ff00ff"), QColor("#ff00ff"), QColor("#ff00ff"));
    setAllGroups(p, QPalette::Light, QColor("#ffffff"), QColor("#ffffff"), QColor("#ffffff"));
    setAllGroups(p, QPalette::Midlight, QColor("#cacaca"), QColor("#cacaca"), QColor("#cacaca"));
    setAllGroups(p, QPalette::Dark, QColor("#9f9f9f"), QColor("#9f9f9f"), QColor("#bebebe"));
    setAllGroups(p, QPalette::Mid, QColor("#b8b8b8"), QColor("#b8b8b8"), QColor("#b8b8b8"));
    setAllGroups(p, QPalette::Shadow, QColor("#767676"), QColor("#767676"), QColor("#b1b1b1"));
    setAllGroups(p, QPalette::PlaceholderText, QColor("#000000"), QColor("#000000"), QColor("#000000"));
    return p;
}

// Palette from raphodo/ui/gnomepalette.py darkPalette() (KDE Plasma dark).
QPalette darkPalette()
{
    QPalette p;
    setAllGroups(p, QPalette::Window, QColor("#202326"), QColor("#202326"), QColor("#1f2124"));
    setAllGroups(p, QPalette::WindowText, QColor("#fcfcfc"), QColor("#fcfcfc"), QColor("#686a6c"));
    setAllGroups(p, QPalette::Base, QColor("#141618"), QColor("#141618"), QColor("#131517"));
    setAllGroups(p, QPalette::AlternateBase, QColor("#1d1f22"), QColor("#1d1f22"), QColor("#1c1e20"));
    setAllGroups(p, QPalette::ToolTipBase, QColor("#292c30"), QColor("#292c30"), QColor("#292c30"));
    setAllGroups(p, QPalette::ToolTipText, QColor("#fcfcfc"), QColor("#fcfcfc"), QColor("#fcfcfc"));
    setAllGroups(p, QPalette::Text, QColor("#fcfcfc"), QColor("#fcfcfc"), QColor("#606263"));
    setAllGroups(p, QPalette::Button, QColor("#292c30"), QColor("#292c30"), QColor("#272a2e"));
    setAllGroups(p, QPalette::ButtonText, QColor("#fcfcfc"), QColor("#fcfcfc"), QColor("#6d6f72"));
    setAllGroups(p, QPalette::BrightText, QColor("#ffffff"), QColor("#ffffff"), QColor("#ffffff"));
    setAllGroups(p, QPalette::Highlight, QColor("#3daee9"), QColor("#1b4155"), QColor("#1f2124"));
    setAllGroups(p, QPalette::HighlightedText, QColor("#fcfcfc"), QColor("#fcfcfc"), QColor("#686a6c"));
    setAllGroups(p, QPalette::Link, QColor("#1d99f3"), QColor("#1d99f3"), QColor("#164160"));
    setAllGroups(p, QPalette::LinkVisited, QColor("#9b59b6"), QColor("#9b59b6"), QColor("#402b4c"));
    setAllGroups(p, QPalette::Light, QColor("#40464c"), QColor("#40464c"), QColor("#3f454b"));
    setAllGroups(p, QPalette::Midlight, QColor("#33383c"), QColor("#33383c"), QColor("#32363b"));
    setAllGroups(p, QPalette::Dark, QColor("#101112"), QColor("#101112"), QColor("#0f1012"));
    setAllGroups(p, QPalette::Mid, QColor("#1c1e21"), QColor("#1c1e21"), QColor("#1a1d1f"));
    setAllGroups(p, QPalette::Shadow, QColor("#0b0c0d"), QColor("#0b0c0d"), QColor("#0b0c0d"));
    setAllGroups(p, QPalette::PlaceholderText, QColor("#fcfcfc"), QColor("#fcfcfc"), QColor("#fcfcfc"));
    return p;
}

QPalette systemBasePalette(const QApplication &app)
{
    const QVariant stored = app.property("rpdBasePalette");
    if (stored.canConvert<QPalette>())
        return stored.value<QPalette>();
    return app.palette();
}


// Mirrors raphodo/ui/darkfusion.py: keep Fusion checkboxes visible in dark mode.
class DarkModeQuirkCheckBoxStyle : public QProxyStyle
{
public:
    explicit DarkModeQuirkCheckBoxStyle(QStyle *style)
        : QProxyStyle(style)
    {
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                       QPainter *painter, const QWidget *widget = nullptr) const override
    {
        if (element == PE_IndicatorCheckBox && option) {
            QStyleOptionButton opt;
            if (const auto *button = qstyleoption_cast<const QStyleOptionButton *>(option)) {
                opt = *button;
            } else {
                opt.rect = option->rect;
                opt.state = option->state;
                opt.palette = option->palette;
                opt.direction = option->direction;
                opt.fontMetrics = option->fontMetrics;
                opt.styleObject = option->styleObject;
            }
            const QColor highlight = opt.palette.color(QPalette::Highlight);
            if (opt.state & State_On) {
                opt.palette.setColor(QPalette::Base, highlight.darker(262));
                opt.palette.setColor(QPalette::Window, highlight);
            } else {
                opt.palette.setColor(QPalette::Base, opt.palette.color(QPalette::Button));
                opt.palette.setColor(QPalette::Window, opt.palette.color(QPalette::Light));
            }
            QProxyStyle::drawPrimitive(element, &opt, painter, widget);
            return;
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
};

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
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme == Qt::ColorScheme::Dark)
        return true;
    if (scheme == Qt::ColorScheme::Light)
        return false;
#endif
    if (auto *app = qobject_cast<QApplication *>(QCoreApplication::instance())) {
        const QPalette base = systemBasePalette(*app);
        return base.color(QPalette::WindowText).value() > base.color(QPalette::Window).value();
    }
    return false;
}

void applyTheme(QApplication &app, const QString &mode)
{
    if (!app.property("rpdBasePalette").isValid())
        app.setProperty("rpdBasePalette", app.palette());

    const QString normalized = themeModes().contains(mode) ? mode : QStringLiteral("system");
    const bool dark = isDarkTheme(normalized);

    app.setProperty("rpdThemeDark", dark);
    QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion"));
    if (dark)
        app.setStyle(new DarkModeQuirkCheckBoxStyle(fusion));
    else
        app.setStyle(fusion);
    app.setPalette(dark ? darkPalette() : lightPalette());
    app.setStyleSheet(QString());
    app.setProperty("rpdThemeMode", normalized);
}
