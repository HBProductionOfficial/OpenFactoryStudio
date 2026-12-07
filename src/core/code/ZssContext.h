#pragma once

#include "core/CoreExport.h"

#include <QString>
#include <QStringList>

class QTextDocument;

namespace OFS {

struct OFS_CORE_EXPORT ZssContext
{
    enum class Kind
    {
        None,       // a comment or a string
        Statement,  // where a statement starts: a controller name, a keyword or an assignment
        Controller, // inside posAdd{...}
        Header,     // inside [StateDef ...] or [Function ...]
        Expression, // a condition, an assignment or the value of let
    };
    Kind kind = Kind::None;
    QString name;       // Controller: the controller's name. Header: "StateDef" or "Function"
    bool atKey = false; // Controller and Header: on a parameter name, before its ":"
    QString key;        // Controller and Header after the ":": the parameter whose value it is
};

OFS_CORE_EXPORT ZssContext zssContextAt(const QTextDocument& document, int position);

OFS_CORE_EXPORT bool isZssKeyword(const QString& word);
OFS_CORE_EXPORT const QStringList& zssKeywords();

} // namespace OFS
