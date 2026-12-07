#pragma once

#include "core/CoreExport.h"

#include <QString>

#include <functional>

class QPainter;
class QWidget;

namespace OFS {

class Config;

// Renderer of the graphic workspaces (Options > Graphics > Renderer, read once at startup).
namespace Rendering {

enum class Backend
{
    Native,
    OpenGL,
};

// Picks the backend from the settings. If the last OpenGL start crashed before its first frame,
// this start uses Native.
OFS_CORE_EXPORT void choose(const Config& config, const QString& userDir);
// Call on a normal exit, so the next start knows OpenGL did not crash.
OFS_CORE_EXPORT void finish();
OFS_CORE_EXPORT Backend backend();
// True when choose() found OpenGL missing or that the last start with it crashed. Then nothing should draw with it.
OFS_CORE_EXPORT bool openGLFailed();
OFS_CORE_EXPORT QString backendName();

// With OpenGL, covers `owner` with a surface that draws through `paint`. Returns nullptr with Native.
OFS_CORE_EXPORT QWidget* attachSurface(QWidget* owner, std::function<void(QPainter&)> paint);
OFS_CORE_EXPORT void update(QWidget* surface);
// With OpenGL, call before a window is first shown. Qt draws a window holding an OpenGL surface
// differently, and switching a shown window over recreates it, so it vanishes and comes back.
OFS_CORE_EXPORT void prepareWindow(QWidget* window);

} // namespace Rendering

} // namespace OFS
