#pragma once

#include "core/syntax/Issue.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace OFS {
class SyntaxDatabase;
}

namespace OFS::Mugen::Zss {

// Goes by the first line that tells ZSS and CNS apart. An empty text is CNS.
bool isZss(const QString& text);

struct Span
{
    int line = -1; // 0-based
    int start = 0; // in the line
    int length = 0;
    int end() const { return start + length; }
};

struct Param
{
    QString key;
    Span keySpan;
    QString value;          // as written, the lines of a long value joined with spaces
    QList<Span> valueSpans; // one per line
};

struct Header
{
    enum class Kind
    {
        StateDef,
        Function,
        Other
    };
    Kind kind = Kind::Other;
    Span word;
    QString id;            // "200", "const(MyState)", or the name of the function
    Span idSpan;           // on the header's first line
    QList<Param> params;   // of a [StateDef]: type: S; anim: 0;
    QStringList arguments; // of a [Function]
    int line = 0;          // of the "["
};

struct Controller
{
    QString name;
    Span nameSpan;
    QList<Param> params;
    int header = -1; // the [StateDef] or [Function] it's under
};

struct Expression
{
    enum class Kind
    {
        Condition,  // after if, while or switch, and in persistent(...)
        Assignment, // var(1) := 2;
        Case,       // case 10; 20:
        Loop,       // for 0; 10; 1 (after the variable a for may declare)
        Values,     // let a, b = 1, 2; and the arguments of call
    };
    Kind kind = Kind::Condition;
    QList<Span> spans; // one per line
};

struct Script
{
    QList<Header> headers;
    QList<Controller> controllers;
    QList<Span> calls; // the names in "call Name(...)"
    QList<Expression> expressions;
    QList<Span> variables;    // every $name, without the $
    QList<Span> declarations; // the names let and for declare
};

Script parse(const QString& text);

bool isKeyword(const QString& word);

IssueList validate(const SyntaxDatabase& syntax, const QString& text,
                   const QString& version = QStringLiteral("ikemen"));

// Triggers, persistent and ignorehitpause go, since ZSS writes them around the controller.
QString fromCnsController(const QString& cns);

} // namespace OFS::Mugen::Zss
