#pragma once

#include <QString>
#include <QStringList>

class QApplication;

// Theme modes stored in Preferences under Display/theme.
QStringList themeModes();
bool isDarkTheme(const QString &mode);
// Applies Fusion style with a polished light or dark palette and stylesheet.
void applyTheme(QApplication &app, const QString &mode);
QString currentThemeMode(const QApplication &app);
