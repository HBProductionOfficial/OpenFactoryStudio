#pragma once

#include "core/CoreExport.h"

#include <QChar>
#include <QList>
#include <QString>
#include <QStringList>

namespace OFS {

// Lines are compared by comparableLine, and lines that end up empty are left out.
struct LineDiff
{
    QList<bool> leftChanged;
    QList<bool> rightChanged;
    int changes = 0; // lines without a match, on the side that has more of them

    bool same() const { return changes == 0; }
};

// A line of code without its comment (from `comment`, outside quotes) and spaces, in lowercase outside quotes.
OFS_CORE_EXPORT QString comparableLine(const QString& line, QChar comment);
OFS_CORE_EXPORT LineDiff diffLines(const QStringList& left, const QStringList& right, QChar comment);

} // namespace OFS
