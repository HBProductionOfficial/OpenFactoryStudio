#pragma once

#include "core/engine/Engine.h"

#include <QString>
#include <QStringList>

namespace OFS::Mugen {

// -p1 to -p8 and the first two plain arguments name characters, -s names a stage and -r a screenpack.
RunPlan planRunArguments(const QString& projectType, const QString& copyName, const QString& executable,
                         const QString& parameters);

// A name like "kfm" (chars/kfm/kfm.def) or "kfm/kfm720.def".
bool hasCharacter(const QString& engineDir, const QString& name);
// The character's .def file (or the archive Ikemen GO reads it from), or nothing when the folder doesn't have it.
QString characterFile(const QString& engineDir, const QString& name);

// Run copies (ofs_0, ...) and .def files that aren't characters are left out. Ikemen GO's archives count.
QStringList engineCharacters(const QString& engineDir);

// A name like "stage0" (stages/stage0.def), "sub/temple" or "stages/stage0.def" as Ikemen GO takes it.
QString stageFile(const QString& engineDir, const QString& name);
bool hasStage(const QString& engineDir, const QString& name);
// The stages in stages/ and its folders, as -s names them. Run copies are left out.
QStringList engineStages(const QString& engineDir);

bool isCharacterDef(const QString& path);
bool isStageDef(const QString& path);

// Ikemen GO keeps its menus in external/script/main.lua, which no M.U.G.E.N has.
bool isIkemenFolder(const QString& engineDir);

// What a stage may bring into the engine folder, so a downloaded one can't put a program next to the engine.
bool isStageSpriteFile(const QString& path);
bool isStageMusicFile(const QString& path);

} // namespace OFS::Mugen
