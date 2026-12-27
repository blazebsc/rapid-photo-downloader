#pragma once

#include <QString>
#include <QVector>

#include "core/filetypes.h"

struct PrefPreset {
    QString name;
    QStringList prefs;
};

// Built-in naming presets ported from generatenameconfig.py.
QVector<PrefPreset> photoSubfolderPresets();
QVector<PrefPreset> videoSubfolderPresets();
QVector<PrefPreset> photoRenamePresets();
QVector<PrefPreset> videoRenamePresets();
QVector<PrefPreset> builtinPresetsFor(FileKind kind, bool rename);
