#pragma once

#include <QDialog>
#include <QTextCursor>
#include <QStringList>
#include <QVector>

class Preferences;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTextBrowser;
class QWidget;

// Port of raphodo/ui/didyouknow.py (Tip of the Day window with images).
class DidYouKnowDialog : public QDialog
{
    Q_OBJECT
public:
    explicit DidYouKnowDialog(Preferences &prefs, QWidget *parent = nullptr);
    void activate();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void showTip();
    void incrementTip();
    void decrementTip();

    Preferences &prefs_;
    QTextBrowser *text_ = nullptr;
    QCheckBox *showTips_ = nullptr;
    int index_ = 0;
};

// Port of raphodo/ui/aboutdialog.py (splash-screen styled About window).
class AboutDialog : public QDialog
{
    Q_OBJECT
public:
    explicit AboutDialog(QWidget *parent = nullptr);

private:
    void showPage(int index);
    class QStackedWidget *stack_ = nullptr;
    class QPushButton *creditsButton_ = nullptr;
    class QPushButton *translatorsButton_ = nullptr;
};

// Port of raphodo/errorlog.py (Error Reports window with HTML log and find bar).
class ErrorReportDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ErrorReportDialog(QWidget *parent = nullptr);
    void setEntries(const QStringList &entries);
    void activate();

signals:
    void logCleared();

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    void doFind(bool resetPosition = false);
    void clearSearch();
    void goToMatch(int index);
    QString htmlForEntries(const QStringList &entries) const;

    QTextBrowser *log_ = nullptr;
    QLineEdit *find_ = nullptr;
    QPushButton *up_ = nullptr;
    QPushButton *down_ = nullptr;
    QPushButton *highlightAll_ = nullptr;
    QPushButton *matchCase_ = nullptr;
    QPushButton *wholeWords_ = nullptr;
    QLabel *findResults_ = nullptr;
    QPushButton *clearButton_ = nullptr;
    QStringList entries_;
    QVector<QTextCursor> findCursors_;
    int currentFindIndex_ = -1;
};

// Checks GitHub releases for a newer version; silent=false reports result/errors.
void checkForNewVersion(QWidget *parent, const Preferences &prefs, bool silent);

struct RememberResult {
    bool accepted = false;
    bool remember = false;
};

// Port of raphodo/ui/rememberthisdialog.py: Yes/No (or OK) prompt with a remember checkbox.
RememberResult showRememberDialog(QWidget *parent, const QString &title,
                                  const QString &message, const QString &rememberText,
                                  bool yesNo = true,
                                  const QString &iconResource =
                                      QStringLiteral(":/assets/rapid-photo-downloader.svg"));
