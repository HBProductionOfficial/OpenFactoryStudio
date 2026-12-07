#pragma once

#include "core/engine/Engine.h"

namespace OFS {

class Project;

// Makes what Tools > Optimize project found, one undo step per file.
namespace OptimizeApply {

QString editorOf(const Project& project, const OptimizeItem& item);
void openFiles(Project& project, const QList<OptimizeItem>& items);
void apply(Project& project, const QList<OptimizeItem>& items);

} // namespace OptimizeApply

} // namespace OFS
