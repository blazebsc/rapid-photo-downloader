#pragma once

#include <QDialog>
#include <QStringList>
#include <optional>

#include "core/namegenerator.h"

class Preferences;
class QListWidget;
class QLabel;
class QPushButton;

// Token-based editor for photo/video subfolder and filename preference lists.
class NameEditorDialog : public QDialog
{
    Q_OBJECT
public:
    explicit NameEditorDialog(const QStringList &prefList, NameTarget target,
                              QWidget *parent = nullptr, Preferences *prefs = nullptr,
                              std::optional<NameGenerator::Input> sample = std::nullopt);

    QStringList prefList() const { return prefs_; }

private slots:
    void addComponent();
    void editComponent();
    void removeComponent();
    void moveUp();
    void moveDown();
    void saveAsPreset();

private:
    QString componentLabel(const QStringList &triple) const;
    void refreshList();
    void updatePreview();
    int selectedIndex() const;

    QStringList prefs_;
    NameTarget target_;
    Preferences *settings_ = nullptr;
    std::optional<NameGenerator::Input> sample_;
    QListWidget *list_;
    QLabel *preview_;
    QPushButton *editButton_;
    QPushButton *removeButton_;
    QPushButton *upButton_;
    QPushButton *downButton_;
};
