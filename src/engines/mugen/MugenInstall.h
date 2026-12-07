#pragma once

#include "core/engine/Engine.h"

#include <QString>

namespace OFS::Mugen {

// A character's whole folder goes to chars/. `source` is its .def file, or an archive Ikemen GO reads.
RunInstall planCharacterInstall(const QString& source, const QString& engineDir);

// A stage's .def goes to stages/, with the sprite file and music it names. Files the engine folder already has stay
// as they are.
RunInstall planStageInstall(const QString& source, const QString& engineDir);

} // namespace OFS::Mugen
