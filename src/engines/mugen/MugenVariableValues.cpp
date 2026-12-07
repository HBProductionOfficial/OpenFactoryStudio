#include "engines/mugen/MugenValues.h"

#include "core/code/CodeLine.h"
#include "engines/mugen/Zss.h"

#include <QRegularExpression>

#include <algorithm>

namespace OFS::Mugen {

namespace {

using namespace Values;

void setValues(VariableValues& values, const QString& key, const QString& expression, int state)
{
    bool itself = false;
    for (auto it = variablePattern().globalMatch(expression); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        itself = itself || variableKey(m.captured(1), m.captured(2).toInt()) == key;
    }
    // var(1) := var(1) + 1 counts, so var(1) may hold any number.
    const QSet<int> more = itself ? QSet<int>{Any} : held(expression, values, state);
    values[key].unite(more);
}

struct Setter
{
    QString type;
    QList<std::pair<QString, QString>> params;
    int state = -1;
};

int stateOf(int number)
{
    return number >= 0 ? number : -1;
}

QList<Setter> settersIn(const QString& text, const QStringList& lines, bool zss)
{
    QList<Setter> out;
    if (zss) {
        const Zss::Script script = Zss::parse(text);
        for (const Zss::Controller& controller : script.controllers) {
            Setter mine;
            mine.type = controller.name.trimmed().toLower();
            if (controller.header >= 0 && controller.header < script.headers.size()) {
                bool ok = false;
                const int number = script.headers.at(controller.header).id.toInt(&ok);
                mine.state = ok ? stateOf(number) : -1;
            }
            for (const Zss::Param& param : controller.params)
                mine.params.append({param.key.trimmed().toLower(), param.value.trimmed()});
            out << mine;
        }
        return out;
    }
    static const QRegularExpression statedef(QStringLiteral("^\\s*statedef\\s+(-?\\d+)"),
                                             QRegularExpression::CaseInsensitiveOption);
    Setter current;
    bool open = false;
    int state = -1;
    for (const QString& full : lines) {
        const QString line = full.section(QLatin1Char(';'), 0, 0);
        const CodeLine parsed = CodeLine::parse(line);
        if (parsed.kind == CodeLine::Kind::Section) {
            if (open)
                out << current;
            if (const QRegularExpressionMatch m = statedef.match(parsed.header); m.hasMatch())
                state = stateOf(m.captured(1).toInt());
            else if (!parsed.header.trimmed().startsWith(QLatin1String("state"), Qt::CaseInsensitive))
                state = -1;
            current = {};
            current.state = state;
            open = true;
            continue;
        }
        if (!open || parsed.kind != CodeLine::Kind::KeyValue)
            continue;
        // All of it: CodeLine reads var(11) as the key var with the index 11.
        const QString key = line.mid(parsed.keyStart, parsed.separator - parsed.keyStart).trimmed().toLower();
        const QString value = line.mid(parsed.valueStart).trimmed();
        if (key == QLatin1String("type"))
            current.type = value.toLower();
        current.params.append({key, value});
    }
    if (open)
        out << current;
    return out;
}

void readSetter(const Setter& controller, VariableValues& values)
{
    static const QRegularExpression setter(QStringLiteral("^(?:parent|root)?var(set|add)$"));
    const QRegularExpressionMatch set = setter.match(controller.type);
    const bool random = controller.type == QLatin1String("varrandom");
    const bool rangeSet = controller.type == QLatin1String("varrangeset");
    if (!set.hasMatch() && !random && !rangeSet)
        return;
    QString variable;
    bool picked = false; // v = var(1): the code picks the variable
    QString value;
    QString floatValue;
    QString range;
    QString first;
    QString last;
    for (const auto& [key, text] : controller.params) {
        if (key == QLatin1String("v") || key == QLatin1String("fv")) {
            bool ok = false;
            const int number = text.toInt(&ok);
            if (ok)
                variable =
                    variableKey(key == QLatin1String("v") ? QStringLiteral("var") : QStringLiteral("fvar"), number);
            picked = !ok;
        } else if (key == QLatin1String("value")) {
            value = text;
        } else if (key == QLatin1String("fvalue")) {
            floatValue = text;
        } else if (key == QLatin1String("range")) {
            range = text;
        } else if (key == QLatin1String("first")) {
            first = text;
        } else if (key == QLatin1String("last")) {
            last = text;
        } else if (const QRegularExpressionMatch m = variablePattern().match(key);
                   m.hasMatch() && m.capturedStart() == 0) {
            variable = variableKey(m.captured(1), m.captured(2).toInt());
            value = text;
        }
    }
    if (rangeSet) {
        const bool floats = !floatValue.isEmpty();
        bool fromOk = true;
        bool toOk = true;
        const int from = first.isEmpty() ? 0 : first.toInt(&fromOk);
        const int to = last.isEmpty() ? (floats ? 39 : 59) : last.toInt(&toOk);
        if (!fromOk || !toOk) {
            values[QStringLiteral("*")].insert(Any); // which variables it sets is worked out
            return;
        }
        for (int n = std::max(from, 0); n <= std::min(to, 59); ++n)
            setValues(values, variableKey(floats ? QStringLiteral("fvar") : QStringLiteral("var"), n),
                      floats ? floatValue : value, controller.state);
        return;
    }
    if (picked) {
        values[QStringLiteral("*")].insert(Any);
        return;
    }
    if (variable.isEmpty())
        return;
    if (set.hasMatch() && set.captured(1) == QLatin1String("set")) {
        setValues(values, variable, value, controller.state);
        return;
    }
    if (set.hasMatch()) {
        values[variable].insert(Any);
        return;
    }
    // VarRandom: from 0 to 1000, range = high or range = low, high.
    const QStringList bounds = range.split(QLatin1Char(','));
    bool lowOk = true;
    bool highOk = true;
    const int low = range.isEmpty() || bounds.size() < 2 ? 0 : bounds.first().trimmed().toInt(&lowOk);
    const int high = range.isEmpty() ? 1000 : bounds.last().trimmed().toInt(&highOk);
    QSet<int>& held = values[variable];
    if (!lowOk || !highOk || high < low || qint64(high) - low >= MaxValues) {
        held.insert(Any);
        return;
    }
    for (qint64 n = low; n <= high; ++n)
        held.insert(int(n));
}

} // namespace

void addVariableValues(const QString& text, VariableValues& values)
{
    static const QRegularExpression assign(
        QStringLiteral("(?<![\\w.])(var|fvar|sysvar|sysfvar)\\s*\\(\\s*(\\d+)\\s*\\)\\s*:="),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression statedef(QStringLiteral("^\\s*\\[\\s*statedef\\s+(-?\\d+)"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression section(QStringLiteral("^\\s*\\[\\s*(\\w+)"));
    const bool zss = Zss::isZss(text);
    const QChar comment = zss ? QLatin1Char('#') : QLatin1Char(';');
    const QStringList lines = text.split(QLatin1Char('\n'));
    int state = -1;
    for (const QString& full : lines) {
        const QString line = full.section(comment, 0, 0);
        if (const QRegularExpressionMatch m = statedef.match(line); m.hasMatch())
            state = stateOf(m.captured(1).toInt());
        else if (const QRegularExpressionMatch s = section.match(line);
                 s.hasMatch() && s.captured(1).compare(QLatin1String("state"), Qt::CaseInsensitive) != 0)
            state = -1;
        for (auto it = assign.globalMatch(line); it.hasNext();) {
            const QRegularExpressionMatch m = it.next();
            setValues(values, variableKey(m.captured(1), m.captured(2).toInt()), expressionAt(line, m.capturedEnd()),
                      state);
        }
    }
    for (const Setter& controller : settersIn(text, lines, zss))
        readSetter(controller, values);
}

VariableValues variableValues(const QStringList& texts)
{
    constexpr int Passes = 8;
    VariableValues values;
    VariableValues before;
    for (int pass = 0; pass < Passes; ++pass) {
        before = values;
        for (const QString& text : texts)
            addVariableValues(text, values);
        if (values == before)
            return values;
    }
    // Still growing, like var(1) := var(2) + 1 with var(2) := var(1): any number.
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (it.value() != before.value(it.key()))
            it.value().insert(Any);
    }
    return values;
}

} // namespace OFS::Mugen
