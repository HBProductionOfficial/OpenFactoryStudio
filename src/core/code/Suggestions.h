#pragma once

#include "core/CoreExport.h"

#include <QString>
#include <QStringList>

class QTextDocument;

namespace OFS {

// Letter case doesn't matter. Empty when nothing is close enough, or when two names are equally close.
OFS_CORE_EXPORT QString closestName(const QString& word, const QStringList& names);

// 0-based line and column, as one undo step. False when the text there is no longer `expected`.
OFS_CORE_EXPORT bool applyFix(QTextDocument& document, int line, int column, int length, const QString& expected,
                              const QString& fix);

} // namespace OFS
