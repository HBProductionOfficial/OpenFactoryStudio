#pragma once

#include "core/engine/EngineWorkspace.h"

#include <QString>

namespace OFS::MainWindowParts {

inline const QString kWelcomeTab = QStringLiteral("welcome");

inline QString workspaceToolBarName(WorkspaceType type)
{
    switch (type) {
    case WorkspaceType::Code:
        return QStringLiteral("code");
    case WorkspaceType::Sound:
        return QStringLiteral("sound");
    case WorkspaceType::Graphics:
    case WorkspaceType::Emulator:
        return QStringLiteral("graphics");
    }
    return {};
}

} // namespace OFS::MainWindowParts
