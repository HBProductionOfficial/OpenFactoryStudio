#pragma once

#include "core/code/CodeReference.h"
#include "engines/mugen/MugenValues.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

class QTextBlock;
class QTextDocument;

namespace OFS::Mugen {

// The first word of the header ("State", "Statedef", "BG"), the whole header and its type parameter's value.
struct CodeSection
{
    QString name;
    QString header;
    QString type;
};

CodeSection sectionOf(const QTextBlock& block);

// Positions are in the line, plus `offset`.
QList<CodeReference> lineReferences(const QString& line, const CodeSection& section, int offset = 0);
CodeReference referenceAt(const QTextDocument& document, int position);

struct TextReference
{
    int line = 0; // 0-based
    CodeReference reference;
};
// Positions are in the line.
QList<TextReference> textReferences(const QString& text);
// The frame sprites textReferences leaves out. Positions are in the line.
QList<TextReference> frameSprites(const QString& text);
struct UnknownValue
{
    CodeReference::Kind kind = CodeReference::Kind::State;
    int line = 0; // 0-based
    QString text;
};
// The 10 of anim + 10: it names `offset` more than any animation or state the character plays.
struct RelativeValue
{
    CodeReference::Kind kind = CodeReference::Kind::State;
    int offset = 0;
};
// A sound or sprite whose group is worked out has the index -1, for any index. No positions.
// A value counted from the one that plays goes to `relatives`, and one that can't be worked out to `unknowns`.
QList<CodeReference> possibleReferences(const QString& text, const VariableValues* variables = nullptr,
                                        QList<UnknownValue>* unknowns = nullptr,
                                        QList<RelativeValue>* relatives = nullptr);

// The number is -1 when it is worked out, and `unknown` becomes true when the group is worked out too.
QList<std::pair<int, int>> remapPalettes(const QString& text, bool* unknown);

// The 0-based line of [Statedef state], or -1. `name` gets the comment line above it.
int findStatedef(const QString& text, int state, QString* name = nullptr);
// The 0-based line, or -1. `keys` gets its command = value and `name` the comment line above the section.
int findCommand(const QString& text, const QString& command, QString* keys = nullptr, QString* name = nullptr);
// The 0-based line of a ZSS [Function name(...)], or -1. `name` gets the comment line above it.
int findFunction(const QString& text, const QString& function, QString* name = nullptr);

QSet<int> actionNumbers(const QString& text);

QList<CodeColor> lineColors(const QString& line, const CodeSection& section);
QList<CodeColor> blockColors(const QTextBlock& block);

} // namespace OFS::Mugen
