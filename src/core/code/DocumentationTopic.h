#pragma once

#include "core/CoreExport.h"
#include "core/docs/Documentation.h"

#include <QSet>

class QTextDocument;

namespace OFS {

class SyntaxDatabase;

OFS_CORE_EXPORT DocTopic documentationTopicAt(const QTextDocument& document, int position, const SyntaxDatabase& syntax,
                                              const QString& fileType);

// The [Statedef] parameters that Elecbyte documents one by one, in lower case.
OFS_CORE_EXPORT const QSet<QString>& documentedStatedefParams();

} // namespace OFS
