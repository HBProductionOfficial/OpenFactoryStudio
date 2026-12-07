#include "engines/mugen/MugenValues.h"

#include <QRegularExpression>

#include <algorithm>

namespace OFS::Mugen {

namespace Values {

const QRegularExpression& variablePattern()
{
    static const QRegularExpression pattern(
        QStringLiteral("(?<![\\w.])(var|fvar|sysvar|sysfvar)\\s*\\(\\s*(\\d+)\\s*\\)"),
        QRegularExpression::CaseInsensitiveOption);
    return pattern;
}

QString variableKey(const QString& name, int number)
{
    return QStringLiteral("%1(%2)").arg(name.toLower()).arg(number);
}

QList<int> numbersIn(const QString& text)
{
    static const QRegularExpression number(QStringLiteral("(?<![\\w.])(\\d+)(?![\\w.])"));
    QList<int> out;
    for (auto it = number.globalMatch(text); it.hasNext();)
        out << it.next().captured(1).toInt();
    return out;
}

QString expressionAt(const QString& text, qsizetype from)
{
    int depth = 0;
    qsizetype i = from;
    for (; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('(') || c == QLatin1Char('[')) {
            ++depth;
        } else if (c == QLatin1Char(')') || c == QLatin1Char(']')) {
            if (depth == 0)
                break;
            --depth;
        } else if (depth == 0 && (c == QLatin1Char(',') || ((c == QLatin1Char('&') || c == QLatin1Char('|')) &&
                                                            i + 1 < text.size() && text.at(i + 1) == c))) {
            break;
        }
    }
    return text.mid(from, i - from);
}

namespace {

// An offset is like the 10 of Anim + 10, and 0 for Anim itself.
struct Value
{
    bool known = true;
    QSet<int> numbers;
    QSet<int> animationOffsets;
    QSet<int> stateOffsets; // from StateNo outside a known state, or PrevStateNo

    bool current() const { return !animationOffsets.isEmpty() || !stateOffsets.isEmpty(); }
    static Value unknown()
    {
        Value value;
        value.known = false;
        return value;
    }
    static Value number(int n)
    {
        Value value;
        value.numbers.insert(n);
        return value;
    }
    static Value boolean()
    {
        Value value;
        value.numbers = {0, 1};
        return value;
    }
    static Value animation()
    {
        Value value;
        value.animationOffsets.insert(0);
        return value;
    }
    static Value state()
    {
        Value value;
        value.stateOffsets.insert(0);
        return value;
    }
};

Value either(const Value& a, const Value& b)
{
    Value out;
    out.known = a.known && b.known;
    out.numbers = a.numbers;
    out.numbers.unite(b.numbers);
    out.animationOffsets = a.animationOffsets;
    out.animationOffsets.unite(b.animationOffsets);
    out.stateOffsets = a.stateOffsets;
    out.stateOffsets.unite(b.stateOffsets);
    if (out.numbers.size() > MaxValues || out.animationOffsets.size() > MaxValues ||
        out.stateOffsets.size() > MaxValues)
        out.known = false;
    return out;
}

// Each number of `a` with each of `b`, or nothing when there are too many or one is too large.
std::optional<QSet<int>> arithmetic(const QSet<int>& a, const QSet<int>& b, QChar c)
{
    QSet<int> out;
    for (int x : a) {
        for (int y : b) {
            if ((c == QLatin1Char('/') || c == QLatin1Char('%')) && y == 0)
                continue;
            const qint64 value = c == QLatin1Char('+')   ? qint64(x) + y
                                 : c == QLatin1Char('-') ? qint64(x) - y
                                 : c == QLatin1Char('*') ? qint64(x) * y
                                 : c == QLatin1Char('/') ? qint64(x) / y
                                 : c == QLatin1Char('%') ? qint64(x) % y
                                 : c == QLatin1Char('&') ? qint64(x & y)
                                 : c == QLatin1Char('|') ? qint64(x | y)
                                                         : qint64(x ^ y);
            if (value <= qint64(INT_MIN) + 16 || value > INT_MAX)
                return std::nullopt;
            out.insert(int(value));
            if (out.size() > MaxValues)
                return std::nullopt;
        }
    }
    return out;
}

// A redirection to another player, whose numbers are its own. Parent, root and the helpers are the same character.
bool otherPlayer(const QString& name)
{
    static const QSet<QString> words{
        QStringLiteral("target"),     QStringLiteral("partner"),     QStringLiteral("enemy"),
        QStringLiteral("enemynear"),  QStringLiteral("playerid"),    QStringLiteral("p2"),
        QStringLiteral("stateowner"), QStringLiteral("playerindex"), QStringLiteral("player")};
    return words.contains(name);
}

bool samePlayer(const QString& name)
{
    return name == QLatin1String("parent") || name == QLatin1String("root") || name == QLatin1String("helper") ||
           name == QLatin1String("helperindex");
}

// A part it can't work out makes what depends on it unknown, except in a comparison, which is 0 or 1 all the same.
class ValueReader
{
public:
    ValueReader(const QString& text, const Context& context)
        : m_text(text)
        , m_context(context)
    {}

    Value read()
    {
        Value value = expression(0);
        space();
        return m_failed || m_at != m_text.size() ? Value::unknown() : value;
    }

private:
    static constexpr int Levels = 11;
    static constexpr int MaxDepth = 64; // brackets and signs inside each other

    void space()
    {
        while (m_at < m_text.size() && m_text.at(m_at).isSpace())
            ++m_at;
    }
    bool startsWith(const char* text)
    {
        space();
        return QStringView(m_text).mid(m_at).startsWith(QLatin1String(text));
    }
    bool take(QChar c)
    {
        space();
        if (m_at >= m_text.size() || m_text.at(m_at) != c)
            return false;
        ++m_at;
        return true;
    }

    QLatin1String operatorAt(int level)
    {
        const auto first = [this](std::initializer_list<const char*> ops) {
            for (const char* op : ops) {
                if (startsWith(op))
                    return QLatin1String(op);
            }
            return QLatin1String();
        };
        switch (level) {
        case 0:
            return first({"||"});
        case 1:
            return first({"^^"});
        case 2:
            return first({"&&"});
        case 3:
            return startsWith("||") ? QLatin1String() : first({"|"});
        case 4:
            return startsWith("^^") ? QLatin1String() : first({"^"});
        case 5:
            return startsWith("&&") ? QLatin1String() : first({"&"});
        case 6:
            return first({"!=", "="});
        case 7:
            return first({"<=", ">=", "<", ">"});
        case 8:
            return first({"+", "-"});
        case 9:
            return startsWith("**") ? QLatin1String() : first({"*", "/", "%"});
        default:
            return first({"**"});
        }
    }

    Value expression(int level)
    {
        if (level >= Levels)
            return unary();
        Value value = expression(level + 1);
        for (QLatin1String op = operatorAt(level); !op.isEmpty() && !m_failed; op = operatorAt(level)) {
            m_at += op.size();
            if (level == 6 && skipRange()) {
                value = Value::boolean(); // anim = [10, 20]
                continue;
            }
            const Value right = expression(level + 1);
            value = combine(value, right, op, level);
        }
        return value;
    }

    static Value combine(const Value& a, const Value& b, QLatin1String op, int level)
    {
        if (level <= 2 || level == 6 || level == 7)
            return Value::boolean();
        const QChar c = op.front();
        // time % 10 or anim % 10 is between -9 and 9, whatever time or the animation is.
        if (c == QLatin1Char('%') && (!a.known || a.current()) && b.known && !b.current()) {
            qint64 bound = 0;
            for (int y : std::as_const(b.numbers))
                bound = std::max(bound, y < 0 ? -qint64(y) : qint64(y));
            if (bound <= 0 || 2 * bound - 1 > MaxValues)
                return Value::unknown();
            Value out;
            for (qint64 n = 1 - bound; n < bound; ++n)
                out.numbers.insert(int(n));
            return out;
        }
        if (!a.known || !b.known || op == QLatin1String("**"))
            return Value::unknown();
        const std::optional<QSet<int>> numbers = arithmetic(a.numbers, b.numbers, c);
        if (!numbers)
            return Value::unknown();
        Value out;
        out.numbers = *numbers;
        if (!a.current() && !b.current())
            return out;
        // Anim + 10 is 10 more than an animation that plays. Anything else done with it can't be followed.
        if ((c != QLatin1Char('+') && c != QLatin1Char('-')) || (a.current() && b.current()) ||
            (b.current() && c == QLatin1Char('-')))
            return Value::unknown();
        const Value& counted = a.current() ? a : b;
        const QSet<int>& by = a.current() ? b.numbers : a.numbers;
        const auto animations = arithmetic(counted.animationOffsets, by, c);
        const auto states = arithmetic(counted.stateOffsets, by, c);
        if (!animations || !states)
            return Value::unknown();
        out.animationOffsets = *animations;
        out.stateOffsets = *states;
        return out;
    }

    Value unary()
    {
        if (++m_depth > MaxDepth) {
            m_failed = true;
            return Value::unknown();
        }
        Value value;
        space();
        const QChar c = m_at < m_text.size() ? m_text.at(m_at) : QChar();
        if (c == QLatin1Char('!') && !startsWith("!=")) {
            ++m_at;
            unary();
            value = Value::boolean();
        } else if (c == QLatin1Char('-') || c == QLatin1Char('~') || c == QLatin1Char('+')) {
            ++m_at;
            const Value inner = unary();
            if (!inner.known || inner.current()) {
                value = Value::unknown();
            } else {
                for (int x : inner.numbers)
                    value.numbers.insert(c == QLatin1Char('-') ? -x : c == QLatin1Char('~') ? ~x : x);
            }
        } else {
            value = primary();
        }
        --m_depth;
        return value;
    }

    bool skipBrackets()
    {
        space();
        int depth = 0;
        for (; m_at < m_text.size(); ++m_at) {
            const QChar c = m_text.at(m_at);
            if (c == QLatin1Char('"')) {
                const qsizetype close = m_text.indexOf(QLatin1Char('"'), m_at + 1);
                if (close < 0)
                    break;
                m_at = close;
            } else if (c == QLatin1Char('(') || c == QLatin1Char('[')) {
                ++depth;
            } else if (c == QLatin1Char(')') || c == QLatin1Char(']')) {
                if (--depth == 0) {
                    ++m_at;
                    return true;
                }
            }
        }
        m_failed = true;
        return false;
    }

    // A range after = or !=, like [10, 20] or (10, 20]: brackets with a comma right inside them.
    bool skipRange()
    {
        space();
        if (m_at >= m_text.size() || (m_text.at(m_at) != QLatin1Char('[') && m_text.at(m_at) != QLatin1Char('(')))
            return false;
        int depth = 0;
        for (qsizetype i = m_at; i < m_text.size(); ++i) {
            const QChar c = m_text.at(i);
            if (c == QLatin1Char('(') || c == QLatin1Char('[')) {
                ++depth;
            } else if (c == QLatin1Char(')') || c == QLatin1Char(']')) {
                if (--depth == 0)
                    return false;
            } else if (c == QLatin1Char(',') && depth == 1) {
                return skipBrackets();
            }
        }
        return false;
    }

    QString name()
    {
        const qsizetype from = m_at;
        while (m_at < m_text.size() && (m_text.at(m_at).isLetterOrNumber() || m_text.at(m_at) == QLatin1Char('_')))
            ++m_at;
        return m_text.mid(from, m_at - from).toLower();
    }

    Value number()
    {
        const qsizetype from = m_at;
        while (m_at < m_text.size() && m_text.at(m_at).isDigit())
            ++m_at;
        bool ok = false;
        const int whole = m_text.mid(from, m_at - from).toInt(&ok);
        bool fraction = false;
        if (m_at < m_text.size() && m_text.at(m_at) == QLatin1Char('.')) {
            ++m_at;
            for (; m_at < m_text.size() && m_text.at(m_at).isDigit(); ++m_at)
                fraction = fraction || m_text.at(m_at) != QLatin1Char('0');
        }
        if (!ok || fraction)
            return Value::unknown();
        return Value::number(whole);
    }

    Value variable(const QString& kind)
    {
        space();
        const qsizetype open = m_at;
        if (!take(QLatin1Char('('))) {
            m_failed = true;
            return Value::unknown();
        }
        space();
        int index = -1;
        if (m_at < m_text.size() && m_text.at(m_at).isDigit()) {
            const QString digits = name();
            index = digits.toInt();
            if (!take(QLatin1Char(')'))) {
                m_failed = true;
                return Value::unknown();
            }
        } else {
            m_at = open; // var(var(1)): which variable is worked out
            skipBrackets();
        }
        if (startsWith(":=")) { // var(1) := 5 is worth 5
            m_at += 2;
            return expression(0);
        }
        const VariableValues* variables = m_context.variables;
        if (index < 0 || !variables || variables->value(QStringLiteral("*")).contains(Any))
            return Value::unknown();
        const auto found = variables->constFind(variableKey(kind, index));
        // A variable the code never sets stays 0, as every variable starts.
        if (found == variables->cend())
            return Value::number(0);
        if (found->contains(Any))
            return Value::unknown();
        Value value;
        value.numbers.insert(0); // what it holds before the code sets it
        for (int n : *found) {
            if (n == CurrentAnimation)
                value.animationOffsets.insert(0);
            else if (n == CurrentState)
                value.stateOffsets.insert(0);
            else
                value.numbers.insert(n);
        }
        return value;
    }

    // GetHitVar(animtype) is 0 to 5, groundtype and airtype 0 to 3; the others can't be followed.
    Value hitVariable()
    {
        space();
        const qsizetype open = m_at;
        if (!skipBrackets())
            return Value::unknown();
        const QString name = m_text.mid(open + 1, m_at - open - 2).trimmed().toLower();
        const int last = name == QLatin1String("animtype")                                         ? 5
                         : name == QLatin1String("groundtype") || name == QLatin1String("airtype") ? 3
                                                                                                   : -1;
        if (last < 0)
            return Value::unknown();
        Value value;
        for (int n = 0; n <= last; ++n)
            value.numbers.insert(n);
        return value;
    }

    // Floor and ceil of what the whole numbers make, which may have been a fraction: one more or one less too.
    Value rounded(const QString& word)
    {
        if (!take(QLatin1Char('('))) {
            m_failed = true;
            return Value::unknown();
        }
        const Value inner = expression(0);
        if (!take(QLatin1Char(')')))
            m_failed = true;
        if (!inner.known || inner.current())
            return Value::unknown();
        Value value;
        for (int n : inner.numbers) {
            if (word == QLatin1String("abs")) {
                value.numbers.insert(n < 0 && n > INT_MIN ? -n : n);
            } else {
                value.numbers.insert(n);
                const int near = word == QLatin1String("floor") ? n - 1 : n + 1;
                if (n > INT_MIN + 16 && n < INT_MAX)
                    value.numbers.insert(near);
            }
        }
        return value.numbers.size() > MaxValues ? Value::unknown() : value;
    }

    Value primary()
    {
        space();
        if (m_at >= m_text.size()) {
            m_failed = true;
            return Value::unknown();
        }
        const QChar c = m_text.at(m_at);
        if (c.isDigit() || c == QLatin1Char('.'))
            return number();
        if (c == QLatin1Char('"')) {
            const qsizetype close = m_text.indexOf(QLatin1Char('"'), m_at + 1);
            m_failed = m_failed || close < 0;
            m_at = close < 0 ? m_text.size() : close + 1;
            return Value::unknown();
        }
        if (c == QLatin1Char('(')) {
            ++m_at;
            const Value value = expression(0);
            if (!take(QLatin1Char(')')))
                m_failed = true;
            return value;
        }
        if (!c.isLetter() && c != QLatin1Char('_')) {
            m_failed = true;
            return Value::unknown();
        }
        const QString word = name();
        if (word == QLatin1String("ifelse") || word == QLatin1String("cond") || word == QLatin1String("sifelse")) {
            if (!take(QLatin1Char('('))) {
                m_failed = true;
                return Value::unknown();
            }
            expression(0); // the condition: either branch may be taken
            Value value;
            for (int branch = 0; branch < 2 && !m_failed; ++branch) {
                if (!take(QLatin1Char(','))) {
                    m_failed = true;
                    break;
                }
                value = branch == 0 ? expression(0) : either(value, expression(0));
            }
            if (!take(QLatin1Char(')')))
                m_failed = true;
            return value;
        }
        if (word == QLatin1String("var") || word == QLatin1String("fvar") || word == QLatin1String("sysvar") ||
            word == QLatin1String("sysfvar"))
            return variable(word);
        if (word == QLatin1String("random")) {
            Value value;
            for (int n = 0; n < 1000; ++n)
                value.numbers.insert(n);
            return value;
        }
        // In a redirection the state is the other helper's.
        if (word == QLatin1String("stateno") && m_context.state >= 0 && !m_redirected)
            return Value::number(m_context.state);
        if (word == QLatin1String("stateno") || word == QLatin1String("prevstateno"))
            return Value::state();
        if (word == QLatin1String("anim") || word == QLatin1String("prevanim"))
            return Value::animation();
        if (word == QLatin1String("gethitvar"))
            return hitVariable();
        if (word == QLatin1String("floor") || word == QLatin1String("ceil") || word == QLatin1String("abs"))
            return rounded(word);
        // S7010 is 7010 of the character's own, F7010 one of the fight data.
        static const QRegularExpression prefixed(QStringLiteral("^[sf]\\d+$"));
        if (prefixed.match(word).hasMatch())
            return word.front() == QLatin1Char('s') ? Value::number(word.mid(1).toInt()) : Value();
        space();
        if (m_at < m_text.size() && m_text.at(m_at) == QLatin1Char('('))
            skipBrackets();
        if ((samePlayer(word) || otherPlayer(word)) && take(QLatin1Char(','))) {
            const bool redirected = m_redirected;
            m_redirected = true;
            const Value value = primary();
            m_redirected = redirected;
            return samePlayer(word) ? value : Value::unknown();
        }
        // vel x, pos y
        space();
        const qsizetype before = m_at;
        const QString axis = name();
        if (axis != QLatin1String("x") && axis != QLatin1String("y") && axis != QLatin1String("z"))
            m_at = before;
        return Value::unknown();
    }

    const QString& m_text;
    const Context& m_context;
    qsizetype m_at = 0;
    int m_depth = 0;
    bool m_failed = false;
    bool m_redirected = false;
};

Value valueOf(const QString& text, const Context& context)
{
    return ValueReader(text, context).read();
}

} // namespace

std::optional<QSet<int>> of(const QString& expression, const Context& context, QSet<int>* offsets)
{
    const Value value = valueOf(expression, context);
    if (!value.known)
        return std::nullopt;
    // Anim + 10 counts from an animation, so it can't be a state number. Anim alone names one that already plays.
    const QSet<int>& mine = context.kind == Kind::Animation ? value.animationOffsets : value.stateOffsets;
    const QSet<int>& other = context.kind == Kind::Animation ? value.stateOffsets : value.animationOffsets;
    if (!other.isEmpty() || (context.kind == Kind::Other && value.current()))
        return std::nullopt;
    QSet<int> counted = mine;
    counted.remove(0);
    if (!counted.isEmpty()) {
        if (!offsets)
            return std::nullopt;
        *offsets = counted;
    }
    return value.numbers;
}

QSet<int> held(const QString& expression, const VariableValues& variables, int state)
{
    const Value value = valueOf(expression, {&variables, state, Kind::Other});
    // A variable that holds Anim + 10 can't be followed.
    const auto counted = [](const QSet<int>& offsets) {
        return offsets.size() > 1 || (offsets.size() == 1 && !offsets.contains(0));
    };
    QSet<int> out;
    if (!value.known || counted(value.animationOffsets) || counted(value.stateOffsets)) {
        out.insert(Any);
        // The numbers written in it may still be what it holds, like the 200 of "200 + anim".
        for (int number : numbersIn(expression))
            out.insert(number);
        return out;
    }
    out = value.numbers;
    if (value.animationOffsets.contains(0))
        out.insert(CurrentAnimation);
    if (value.stateOffsets.contains(0))
        out.insert(CurrentState);
    return out;
}

} // namespace Values

} // namespace OFS::Mugen
