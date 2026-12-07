#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <climits>
#include <optional>

class QRegularExpression;

namespace OFS::Mugen {

// Keys are like "var(42)", "fvar(3)" or "sysvar(1)", and "*" stands for any variable.
using VariableValues = QHash<QString, QSet<int>>;

namespace Values {

constexpr int Any = INT_MIN;                  // a number that can't be followed, like a counter
constexpr int CurrentAnimation = INT_MIN + 1; // the animation that plays, or the one before
constexpr int CurrentState = INT_MIN + 2;     // the state, or the one before
constexpr int MaxValues = 1024;

enum class Kind
{
    Other,
    Animation,
    State,
};

struct Context
{
    const VariableValues* variables = nullptr;
    int state = -1; // the [Statedef] of the expression; -1 for none, or for -1 to -3, which run in every state
    Kind kind = Kind::Other;
};

// Nothing when a part can't be worked out, like Anim * 2 or a variable the code counts with.
// The 10 of Anim + 10 goes to `offsets`; without `offsets` the expression can't be worked out.
std::optional<QSet<int>> of(const QString& expression, const Context& context, QSet<int>* offsets = nullptr);

// CurrentAnimation or CurrentState for Anim or StateNo.
// Any with the numbers written in it when it can't be worked out.
QSet<int> held(const QString& expression, const VariableValues& variables, int state);

const QRegularExpression& variablePattern();
QString variableKey(const QString& name, int number);
QList<int> numbersIn(const QString& text);
// Up to a comma, && or || outside brackets, or the bracket that closes around it.
QString expressionAt(const QString& text, qsizetype from);

} // namespace Values

// Values::Any marks a variable the code adds to or sets from what it can't follow.
void addVariableValues(const QString& text, VariableValues& values);
// The texts are read again until nothing changes; a variable that still grows holds Values::Any.
VariableValues variableValues(const QStringList& texts);

} // namespace OFS::Mugen
