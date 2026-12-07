#pragma once

#include "core/engine/Engine.h"

#include <QString>
#include <QStringList>

namespace OFS {
class Project;
}

namespace OFS::Mugen {

enum class EngineKind
{
    Mugen, // M.U.G.E.N 1.x of a version it doesn't say
    Mugen10,
    Mugen11,
    WinMugen, // WinMUGEN and the other betas
    Ikemen,
};

// It reads the program file, so it is worked out once for a run.
EngineKind engineKindOf(const QString& executable);

QStringList runProblems(const Project& project, const RunCopy& copy, const QString& executable, EngineKind kind);

QStringList opponentProblems(const RunPlan& plan, const QString& copyName, const QString& executable, EngineKind kind);

} // namespace OFS::Mugen
