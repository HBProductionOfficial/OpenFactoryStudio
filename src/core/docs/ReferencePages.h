#pragma once

#include "core/CoreExport.h"
#include "core/docs/Documentation.h"

#include <QString>
#include <QStringList>

namespace OFS {

class SyntaxDatabase;

namespace ReferencePages {

// The names a topic's page may have, best first, without ".html", such as "sctrl.hitdef".
OFS_CORE_EXPORT QStringList stems(const DocTopic& topic, const SyntaxDatabase* syntax);

OFS_CORE_EXPORT QString paramOf(const DocTopic& topic);

// A row is marked <a name="param-...">, and "trigger3" also finds "param-triggern".
struct Row
{
    QString anchor;
    QString summary;
};
OFS_CORE_EXPORT bool findRow(const QString& html, const QString& param, Row* row = nullptr);

// The text of the page's first <h2>, or nothing.
OFS_CORE_EXPORT QString pageTitle(const QString& html);

// Invalid when the syntax database doesn't know the block.
OFS_CORE_EXPORT DocPage generated(const SyntaxDatabase& syntax, const QString& fileType, const QString& blockName,
                                  const QString& param);

} // namespace ReferencePages

} // namespace OFS
