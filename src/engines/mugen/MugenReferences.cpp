#include "engines/mugen/MugenReferences.h"

#include "core/code/CodeLine.h"
#include "engines/mugen/MugenOutline.h"
#include "engines/mugen/Zss.h"

#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextDocument>

#include <algorithm>
#include <climits>
#include <optional>

namespace OFS::Mugen {

namespace {

using Kind = CodeReference::Kind;

// "F5,0" is in the fight data and "S5,0" is the player's own.
enum class Prefix
{
    None,
    Own,    // the player's own unless F comes first
    Common, // the fight data's unless S comes first (HitDef sounds and sparks)
};

struct ParamRule
{
    const char* section; // first word of the header; "*BG" means any word ending in BG
    const char* type;    // value of the type parameter, nullptr for any
    const char* key;
    Kind kind;
    Prefix prefix;
};

// clang-format off
const ParamRule kParamRules[] = {
    {"State", "ChangeState", "value", Kind::State, Prefix::None},
    {"State", "SelfState", "value", Kind::State, Prefix::None},
    {"State", "TargetState", "value", Kind::State, Prefix::None},
    {"State", "HitDef", "p1stateno", Kind::State, Prefix::None},
    {"State", "HitDef", "p2stateno", Kind::State, Prefix::None},
    {"State", "ReversalDef", "p1stateno", Kind::State, Prefix::None},
    {"State", "ReversalDef", "p2stateno", Kind::State, Prefix::None},
    {"State", "Projectile", "p1stateno", Kind::State, Prefix::None},
    {"State", "Projectile", "p2stateno", Kind::State, Prefix::None},
    {"State", "HitOverride", "stateno", Kind::State, Prefix::None},
    {"State", "Helper", "stateno", Kind::State, Prefix::None},
    {"State", "ChangeAnim", "value", Kind::Animation, Prefix::Own},
    {"State", "ChangeAnim2", "value", Kind::Animation, Prefix::Own},
    {"Statedef", nullptr, "anim", Kind::Animation, Prefix::Own},
    {"State", "Explod", "anim", Kind::Animation, Prefix::Own},
    {"State", "ModifyExplod", "anim", Kind::Animation, Prefix::Own},
    {"State", "Projectile", "projanim", Kind::Animation, Prefix::Own},
    {"State", "Projectile", "projhitanim", Kind::Animation, Prefix::Own},
    {"State", "Projectile", "projremanim", Kind::Animation, Prefix::Own},
    {"State", "Projectile", "projcancelanim", Kind::Animation, Prefix::Own},
    {"State", "HitDef", "sparkno", Kind::Animation, Prefix::Common},
    {"State", "HitDef", "guard.sparkno", Kind::Animation, Prefix::Common},
    {"State", "ReversalDef", "sparkno", Kind::Animation, Prefix::Common},
    {"State", "Projectile", "sparkno", Kind::Animation, Prefix::Common},
    {"State", "Projectile", "guard.sparkno", Kind::Animation, Prefix::Common},
    {"Data", nullptr, "sparkno", Kind::Animation, Prefix::Common},
    {"Data", nullptr, "guard.sparkno", Kind::Animation, Prefix::Common},
    {"State", "SuperPause", "anim", Kind::Animation, Prefix::Common},
    {"State", "GameMakeAnim", "value", Kind::Animation, Prefix::Common},
    {"State", "ModifyProjectile", "projanim", Kind::Animation, Prefix::Own},
    {"State", "ModifyProjectile", "projhitanim", Kind::Animation, Prefix::Own},
    {"State", "ModifyProjectile", "projremanim", Kind::Animation, Prefix::Own},
    {"State", "ModifyProjectile", "projcancelanim", Kind::Animation, Prefix::Own},
    {"State", "ModifyHitDef", "sparkno", Kind::Animation, Prefix::Common},
    {"State", "ModifyHitDef", "guard.sparkno", Kind::Animation, Prefix::Common},
    {"State", "ModifyReversalDef", "sparkno", Kind::Animation, Prefix::Common},
    {"State", "ModifyProjectile", "sparkno", Kind::Animation, Prefix::Common},
    {"State", "ModifyProjectile", "guard.sparkno", Kind::Animation, Prefix::Common},
    {"State", "ModifyHitDef", "hitsound", Kind::Sound, Prefix::Common},
    {"State", "ModifyHitDef", "guardsound", Kind::Sound, Prefix::Common},
    {"State", "ModifyReversalDef", "hitsound", Kind::Sound, Prefix::Common},
    {"State", "ModifyProjectile", "hitsound", Kind::Sound, Prefix::Common},
    {"State", "ModifyProjectile", "guardsound", Kind::Sound, Prefix::Common},
    {"State", "ModifyHitDef", "p1stateno", Kind::State, Prefix::None},
    {"State", "ModifyHitDef", "p2stateno", Kind::State, Prefix::None},
    {"State", "ModifyReversalDef", "p1stateno", Kind::State, Prefix::None},
    {"State", "ModifyReversalDef", "p2stateno", Kind::State, Prefix::None},
    {"State", "ModifyProjectile", "p1stateno", Kind::State, Prefix::None},
    {"State", "ModifyProjectile", "p2stateno", Kind::State, Prefix::None},
    {"State", "TagIn", "stateno", Kind::State, Prefix::None},
    {"State", "TagOut", "stateno", Kind::State, Prefix::None},
    {"State", "RemapSprite", "source", Kind::Sprite, Prefix::None},
    {"State", "RemapSprite", "dest", Kind::Sprite, Prefix::None},
    {"State", "PlaySnd", "value", Kind::Sound, Prefix::Own},
    {"State", "HitDef", "hitsound", Kind::Sound, Prefix::Common},
    {"State", "HitDef", "guardsound", Kind::Sound, Prefix::Common},
    {"State", "ReversalDef", "hitsound", Kind::Sound, Prefix::Common},
    {"State", "Projectile", "hitsound", Kind::Sound, Prefix::Common},
    {"State", "Projectile", "guardsound", Kind::Sound, Prefix::Common},
    {"State", "SuperPause", "sound", Kind::Sound, Prefix::Common},
    {"*BG", nullptr, "spriteno", Kind::Sprite, Prefix::None},
    {"*BG", nullptr, "actionno", Kind::Animation, Prefix::None},
    {"*BGCtrl", "Anim", "value", Kind::Animation, Prefix::None},
};

struct ColorRule
{
    const char* section;
    const char* type;
    const char* key;
    CodeColor::Kind kind;
};

const ColorRule kColorRules[] = {
    {"State", "EnvColor", "value", CodeColor::Kind::Rgb},
    {"State", "PalFX", "add", CodeColor::Kind::Add},
    {"State", "PalFX", "mul", CodeColor::Kind::Mul},
    {"State", "PalFX", "sinadd", CodeColor::Kind::Add},
    {"State", "AllPalFX", "add", CodeColor::Kind::Add},
    {"State", "AllPalFX", "mul", CodeColor::Kind::Mul},
    {"State", "AllPalFX", "sinadd", CodeColor::Kind::Add},
    {"State", "BGPalFX", "add", CodeColor::Kind::Add},
    {"State", "BGPalFX", "mul", CodeColor::Kind::Mul},
    {"State", "BGPalFX", "sinadd", CodeColor::Kind::Add},
    {"State", "AfterImage", "palbright", CodeColor::Kind::Add},
    {"State", "AfterImage", "palpostbright", CodeColor::Kind::Add},
    {"State", nullptr, "palfx.add", CodeColor::Kind::Add},
    {"State", nullptr, "palfx.mul", CodeColor::Kind::Mul},
    {"State", nullptr, "palfx.sinadd", CodeColor::Kind::Add},
    {"*BGCtrl", "PalFX", "add", CodeColor::Kind::Add},
    {"*BGCtrl", "PalFX", "mul", CodeColor::Kind::Mul},
    {"*BGCtrl", "PalFX", "sinadd", CodeColor::Kind::Add},
    {"Shadow", nullptr, "color", CodeColor::Kind::Rgb},
    {"Reflection", nullptr, "color", CodeColor::Kind::Rgb},
    {"*BGdef", nullptr, "bgclearcolor", CodeColor::Kind::Rgb},
};
// clang-format on

const QStringList& otherPlayers()
{
    static const QStringList words{QStringLiteral("enemy"),  QStringLiteral("enemynear"), QStringLiteral("p2"),
                                   QStringLiteral("target"), QStringLiteral("partner"),   QStringLiteral("playerid")};
    return words;
}

bool sectionMatches(const char* pattern, const QString& name)
{
    const QLatin1String p(pattern);
    if (p.startsWith(QLatin1Char('*')))
        return name.endsWith(p.sliced(1), Qt::CaseInsensitive);
    return name.compare(p, Qt::CaseInsensitive) == 0;
}

bool ruleMatches(const char* section, const char* type, const char* key, const CodeSection& where,
                 const QString& lineKey)
{
    return lineKey.compare(QLatin1String(key), Qt::CaseInsensitive) == 0 && sectionMatches(section, where.name) &&
           (!type || where.type.compare(QLatin1String(type), Qt::CaseInsensitive) == 0);
}

QString sectionName(const QString& header)
{
    return header.section(QLatin1Char(' '), 0, 0).section(QLatin1Char(','), 0, 0).trimmed();
}

int valueEnd(const CodeLine& parsed, const QString& line)
{
    return parsed.commentStart >= 0 ? parsed.commentStart : int(line.size());
}

// The value is line[valueStart, valueEnd).
CodeReference numberIn(const QString& line, int valueStart, int valueEnd, const ParamRule& rule, int offset)
{
    static const QRegularExpression one(QStringLiteral("^\\s*([SsFf]?)\\s*(\\d+)\\s*$"));
    static const QRegularExpression two(QStringLiteral("^\\s*([SsFf]?)\\s*(\\d+)\\s*,\\s*(-?\\d+)\\s*$"));
    const bool pair = rule.kind == Kind::Sound || rule.kind == Kind::Sprite;
    const QString value = line.mid(valueStart, valueEnd - valueStart);
    const QRegularExpressionMatch m = (pair ? two : one).match(value);
    if (!m.hasMatch())
        return {};
    const QString letter = m.captured(1).toUpper();
    if (!letter.isEmpty() && rule.prefix == Prefix::None)
        return {};
    CodeReference ref;
    ref.kind = rule.kind;
    ref.number = m.captured(2).toInt();
    ref.index = pair ? m.captured(3).toInt() : 0;
    ref.common = rule.prefix == Prefix::Common ? letter != QLatin1String("S") : letter == QLatin1String("F");
    const int first = int(letter.isEmpty() ? m.capturedStart(2) : m.capturedStart(1));
    ref.start = offset + valueStart + first;
    ref.end = offset + valueStart + int(m.capturedEnd(pair ? 3 : 2));
    return ref;
}

CodeReference numberValue(const QString& line, const CodeLine& parsed, const ParamRule& rule, int offset)
{
    return numberIn(line, parsed.valueStart, valueEnd(parsed, line), rule, offset);
}

bool redirectedToOther(const QString& value, qsizetype at)
{
    static const QRegularExpression redirect(QStringLiteral("(\\w+)\\s*(?:\\([^()]*\\))?\\s*,\\s*$"));
    const QRegularExpressionMatch m = redirect.match(value.left(at));
    return m.hasMatch() && otherPlayers().contains(m.captured(1), Qt::CaseInsensitive);
}

void triggersIn(const QString& line, int valueStart, int valueEnd, int offset, QList<CodeReference>& refs)
{
    struct Pattern
    {
        QRegularExpression re;
        Kind kind;
        int group; // the captured number or name
    };
    static const QList<Pattern> patterns = {
        {QRegularExpression(QStringLiteral("\\b(?:prevstateno|stateno)\\s*!?=\\s*(\\d+)\\b"),
                            QRegularExpression::CaseInsensitiveOption),
         Kind::State, 1},
        {QRegularExpression(QStringLiteral("\\b(?:prevanim|anim)\\s*!?=\\s*(\\d+)\\b"),
                            QRegularExpression::CaseInsensitiveOption),
         Kind::Animation, 1},
        {QRegularExpression(QStringLiteral("\\b(?:selfanimexist|animexist)\\s*\\(\\s*(\\d+)\\s*\\)"),
                            QRegularExpression::CaseInsensitiveOption),
         Kind::Animation, 1},
        {QRegularExpression(QStringLiteral("\\bcommand\\s*!?=\\s*(\"[^\"]*\")"),
                            QRegularExpression::CaseInsensitiveOption),
         Kind::Command, 1},
    };
    if (valueEnd <= valueStart)
        return;
    const QString value = line.mid(valueStart, valueEnd - valueStart);
    for (const Pattern& p : patterns) {
        for (auto it = p.re.globalMatch(value); it.hasNext();) {
            const QRegularExpressionMatch m = it.next();
            if (p.kind != Kind::Command && redirectedToOther(value, m.capturedStart()))
                continue;
            CodeReference ref;
            ref.kind = p.kind;
            ref.fromTrigger = true;
            const QString captured = m.captured(p.group);
            if (p.kind == Kind::Command)
                ref.name = captured.mid(1, captured.size() - 2);
            else
                ref.number = captured.toInt();
            ref.start = offset + valueStart + int(m.capturedStart(p.group));
            ref.end = offset + valueStart + int(m.capturedEnd(p.group));
            refs << ref;
        }
    }
}

void triggerReferences(const QString& line, const CodeLine& parsed, int offset, QList<CodeReference>& refs)
{
    triggersIn(line, parsed.valueStart, valueEnd(parsed, line), offset, refs);
}

void zssParam(const QString& section, const QString& controller, const Zss::Param& param, const QStringList& lines,
              QList<TextReference>& out)
{
    const CodeSection where{section, QString(), controller};
    for (const ParamRule& rule : kParamRules) {
        if (!ruleMatches(rule.section, rule.type, rule.key, where, param.key))
            continue;
        if (param.valueSpans.size() == 1) {
            const Zss::Span& span = param.valueSpans.first();
            if (CodeReference ref = numberIn(lines.value(span.line), span.start, span.end(), rule, 0); ref.isValid()) {
                ref.controller = section == QLatin1String("Statedef") ? section : controller;
                ref.key = param.key.toLower();
                out << TextReference{span.line, ref};
                return;
            }
        }
        break; // an expression, like ifelse(anim = 210, 0, 11), whose triggers are read below
    }
    for (const Zss::Span& span : param.valueSpans) {
        QList<CodeReference> refs;
        triggersIn(lines.value(span.line), span.start, span.end(), 0, refs);
        for (const CodeReference& ref : std::as_const(refs))
            out << TextReference{span.line, ref};
    }
}

CodeReference functionReference(const QString& name, const Zss::Span& span, bool definition)
{
    CodeReference ref;
    ref.kind = Kind::Function;
    ref.name = name;
    ref.definition = definition;
    ref.start = span.start;
    ref.end = span.end();
    return ref;
}

using Values::expressionAt;
using Values::variableKey;
using Values::variablePattern;

void variablesIn(const QString& value, const ParamRule& rule, QList<CodeReference>& out,
                 const VariableValues& variables)
{
    for (auto it = variablePattern().globalMatch(value); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        const auto found = variables.constFind(variableKey(m.captured(1), m.captured(2).toInt()));
        if (found == variables.cend())
            continue;
        for (int number : *found) {
            if (number == Values::Any || number == Values::CurrentAnimation || number == Values::CurrentState)
                continue;
            CodeReference ref;
            ref.kind = rule.kind;
            ref.number = number;
            ref.index = rule.kind == Kind::Sound || rule.kind == Kind::Sprite ? -1 : 0;
            out << ref;
        }
    }
}

// False when a part can't be followed: the numbers written in it and in its variables then count.
bool possibleIn(const QString& value, const ParamRule& rule, QList<CodeReference>& out, const VariableValues* variables,
                int state, QSet<int>* offsets)
{
    const bool pair = rule.kind == Kind::Sound || rule.kind == Kind::Sprite;
    const auto add = [&rule, &out](const QString& letter, int number, int index) {
        if (!letter.isEmpty() && rule.prefix == Prefix::None)
            return;
        CodeReference ref;
        ref.kind = rule.kind;
        ref.number = number;
        ref.index = index;
        ref.common = rule.prefix == Prefix::Common ? letter.compare(QLatin1String("S"), Qt::CaseInsensitive) != 0
                                                   : letter.compare(QLatin1String("F"), Qt::CaseInsensitive) == 0;
        out << ref;
    };
    if (pair) {
        // A group written as a number keeps the whole group, whatever the index is.
        static const QRegularExpression group(QStringLiteral("^\\s*([SsFf]?)\\s*(\\d+)\\s*,"));
        if (const QRegularExpressionMatch m = group.match(value); m.hasMatch()) {
            add(m.captured(1), m.captured(2).toInt(), -1);
            return true;
        }
    }
    const QString first = pair ? expressionAt(value, 0) : value;
    const Values::Kind kind = rule.kind == Kind::Animation ? Values::Kind::Animation
                              : rule.kind == Kind::State   ? Values::Kind::State
                                                           : Values::Kind::Other;
    if (const std::optional<QSet<int>> numbers = Values::of(first, {variables, state, kind}, offsets)) {
        for (int number : *numbers) {
            if (number >= 0)
                add(QString(), number, pair ? -1 : 0);
        }
        return true;
    }
    if (variables)
        variablesIn(first, rule, out, *variables);
    static const QRegularExpression number(QStringLiteral("(?<![\\w.])([SsFf]?)(\\d+)(?![\\w.])"));
    for (auto it = number.globalMatch(first); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        add(m.captured(1), m.captured(2).toInt(), pair ? -1 : 0);
    }
    // Without an S, a worked-out spark or hit sound is the fight data's.
    static const QRegularExpression own(QStringLiteral("(?<![\\w.])[Ss]\\d"));
    return rule.prefix == Prefix::Common && !own.match(first).hasMatch();
}

const ParamRule* ruleFor(const CodeSection& where, const QString& key)
{
    for (const ParamRule& rule : kParamRules) {
        if (ruleMatches(rule.section, rule.type, rule.key, where, key))
            return &rule;
    }
    return nullptr;
}

void possibleValue(const QString& value, const ParamRule& rule, int line, QList<CodeReference>& out,
                   const VariableValues* variables, int state, QList<UnknownValue>* unknowns,
                   QList<RelativeValue>* relatives)
{
    QSet<int> offsets;
    if (!possibleIn(value, rule, out, variables, state, relatives ? &offsets : nullptr)) {
        if (unknowns)
            unknowns->append({rule.kind, line, value.trimmed()});
        return;
    }
    for (int offset : std::as_const(offsets))
        relatives->append({rule.kind, offset});
}

void zssPossible(const QString& section, const QString& controller, const Zss::Param& param, const QStringList& lines,
                 QList<CodeReference>& out, const VariableValues* variables, int state, QList<UnknownValue>* unknowns,
                 QList<RelativeValue>* relatives)
{
    const ParamRule* rule = ruleFor({section, QString(), controller}, param.key);
    if (!rule)
        return;
    if (param.valueSpans.size() == 1) {
        const Zss::Span& span = param.valueSpans.first();
        if (numberIn(lines.value(span.line), span.start, span.end(), *rule, 0).isValid())
            return;
    }
    possibleValue(param.value, *rule, param.valueSpans.isEmpty() ? param.keySpan.line : param.valueSpans.first().line,
                  out, variables, state, unknowns, relatives);
}

// -1 for -1 to -3, which run in every state, or when it isn't a number.
int stateNumber(const QString& id)
{
    bool ok = false;
    const int number = id.trimmed().toInt(&ok);
    return ok && number >= 0 ? number : -1;
}

QList<TextReference> zssReferences(const QString& text)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    const Zss::Script script = Zss::parse(text);
    QList<TextReference> out;
    for (const Zss::Header& header : script.headers) {
        if (header.kind == Zss::Header::Kind::Function && !header.id.isEmpty()) {
            out << TextReference{header.idSpan.line, functionReference(header.id, header.idSpan, true)};
            continue;
        }
        if (header.kind != Zss::Header::Kind::StateDef)
            continue;
        bool ok = false;
        const int number = header.id.toInt(&ok);
        // [StateDef +1] is a special state of Ikemen GO's, not state 1.
        if (ok && header.idSpan.line >= 0 && !header.id.startsWith(QLatin1Char('+'))) {
            CodeReference ref;
            ref.kind = Kind::State;
            ref.number = number;
            ref.definition = true;
            ref.start = header.idSpan.start;
            ref.end = header.idSpan.end();
            out << TextReference{header.idSpan.line, ref};
        }
        for (const Zss::Param& param : header.params)
            zssParam(QStringLiteral("Statedef"), QString(), param, lines, out);
    }
    for (const Zss::Controller& controller : script.controllers) {
        for (const Zss::Param& param : controller.params)
            zssParam(QStringLiteral("State"), controller.name, param, lines, out);
    }
    for (const Zss::Span& call : script.calls)
        out << TextReference{call.line,
                             functionReference(lines.value(call.line).mid(call.start, call.length), call, false)};
    for (const Zss::Expression& expression : script.expressions) {
        for (const Zss::Span& span : expression.spans) {
            QList<CodeReference> refs;
            triggersIn(lines.value(span.line), span.start, span.end(), 0, refs);
            for (const CodeReference& ref : std::as_const(refs))
                out << TextReference{span.line, ref};
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const TextReference& a, const TextReference& b) {
        return a.line != b.line ? a.line < b.line : a.reference.start < b.reference.start;
    });
    return out;
}

QHash<int, QList<CodeColor>> zssColors(const QString& text)
{
    static const QRegularExpression three(QStringLiteral("^\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\b"));
    const QStringList lines = text.split(QLatin1Char('\n'));
    QHash<int, QList<CodeColor>> colors;
    for (const Zss::Controller& controller : Zss::parse(text).controllers) {
        const CodeSection where{QStringLiteral("State"), QString(), controller.name};
        for (const Zss::Param& param : controller.params) {
            if (param.valueSpans.size() != 1)
                continue;
            for (const ColorRule& rule : kColorRules) {
                if (!ruleMatches(rule.section, rule.type, rule.key, where, param.key))
                    continue;
                const Zss::Span& span = param.valueSpans.first();
                const QRegularExpressionMatch m = three.match(lines.value(span.line).mid(span.start, span.length));
                if (!m.hasMatch())
                    break;
                CodeColor color;
                color.kind = rule.kind;
                color.start = span.start + int(m.capturedStart(1));
                color.end = span.start + int(m.capturedEnd(3));
                for (int i = 0; i < 3; ++i)
                    color.values[i] = m.captured(i + 1).toInt();
                colors[span.line] << color;
                break;
            }
        }
    }
    return colors;
}

struct ZssDocument
{
    QPointer<const QTextDocument> document; // a closed document's address can be reused
    int revision = -1;
    int characters = -1;
    bool zss = false;
    QList<TextReference> references;
    QHash<int, QList<CodeColor>> colors;
};

const ZssDocument* zssDocument(const QTextDocument& document)
{
    static QHash<const QTextDocument*, ZssDocument> cache;
    if (cache.size() > 64) {
        for (auto it = cache.begin(); it != cache.end();)
            it = it->document ? std::next(it) : cache.erase(it);
    }
    ZssDocument& entry = cache[&document];
    if (entry.document.data() != &document || entry.revision != document.revision() ||
        entry.characters != document.characterCount()) {
        const QString text = document.toPlainText();
        entry.document = &document;
        entry.revision = document.revision();
        entry.characters = document.characterCount();
        entry.zss = Zss::isZss(text);
        entry.references = entry.zss ? zssReferences(text) : QList<TextReference>();
        entry.colors = entry.zss ? zssColors(text) : QHash<int, QList<CodeColor>>();
    }
    return entry.zss ? &entry : nullptr;
}

const QList<TextReference>* zssDocumentReferences(const QTextDocument& document)
{
    const ZssDocument* zss = zssDocument(document);
    return zss ? &zss->references : nullptr;
}

CodeReference statedefHeader(const QString& line, const CodeLine& parsed, int offset)
{
    static const QRegularExpression statedef(QStringLiteral("^\\s*statedef\\s+(-?\\d+)"),
                                             QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = statedef.match(parsed.header);
    if (!m.hasMatch())
        return {};
    CodeReference ref;
    ref.kind = Kind::State;
    ref.number = m.captured(1).toInt();
    ref.definition = true;
    const int headerAt = int(line.indexOf(parsed.header, parsed.headerStart));
    ref.start = offset + (headerAt >= 0 ? headerAt : parsed.headerStart) + int(m.capturedStart(1));
    ref.end = ref.start + int(m.capturedLength(1));
    return ref;
}

QString typeOf(const QStringList& lines, int header)
{
    for (int i = header + 1; i < lines.size(); ++i) {
        const CodeLine line = CodeLine::parse(lines.at(i));
        if (line.kind == CodeLine::Kind::Section)
            break;
        if (line.kind == CodeLine::Kind::KeyValue && line.key.compare(QLatin1String("type"), Qt::CaseInsensitive) == 0)
            return line.value.trimmed();
    }
    return {};
}

} // namespace

CodeSection sectionOf(const QTextBlock& block)
{
    CodeSection section;
    QTextBlock header = block;
    for (; header.isValid(); header = header.previous()) {
        const CodeLine line = CodeLine::parse(header.text());
        if (line.kind == CodeLine::Kind::Section) {
            section.header = line.header;
            section.name = sectionName(line.header);
            break;
        }
    }
    if (!header.isValid())
        return {};
    for (QTextBlock b = header.next(); b.isValid(); b = b.next()) {
        const CodeLine line = CodeLine::parse(b.text());
        if (line.kind == CodeLine::Kind::Section)
            break;
        if (line.kind == CodeLine::Kind::KeyValue &&
            line.key.compare(QLatin1String("type"), Qt::CaseInsensitive) == 0) {
            section.type = line.value.trimmed();
            break;
        }
    }
    return section;
}

QList<CodeReference> lineReferences(const QString& line, const CodeSection& section, int offset)
{
    QList<CodeReference> refs;
    const CodeLine parsed = CodeLine::parse(line);
    if (parsed.kind == CodeLine::Kind::Section) {
        if (const CodeReference ref = statedefHeader(line, parsed, offset); ref.isValid())
            refs << ref;
        return refs;
    }
    if (parsed.kind != CodeLine::Kind::KeyValue)
        return refs;
    if (section.name.compare(QLatin1String("Command"), Qt::CaseInsensitive) == 0 &&
        parsed.key.compare(QLatin1String("name"), Qt::CaseInsensitive) == 0) {
        static const QRegularExpression quoted(QStringLiteral("\"[^\"]*\""));
        const QString value = line.mid(parsed.valueStart, valueEnd(parsed, line) - parsed.valueStart);
        if (const QRegularExpressionMatch m = quoted.match(value); m.hasMatch()) {
            CodeReference ref;
            ref.kind = Kind::Command;
            ref.name = m.captured().mid(1, m.capturedLength() - 2);
            ref.definition = true;
            ref.start = offset + parsed.valueStart + int(m.capturedStart());
            ref.end = offset + parsed.valueStart + int(m.capturedEnd());
            refs << ref;
        }
        return refs;
    }
    if (section.name.compare(QLatin1String("BGdef"), Qt::CaseInsensitive) == 0 &&
        parsed.key.compare(QLatin1String("model"), Qt::CaseInsensitive) == 0) {
        const int end = valueEnd(parsed, line);
        QString value = line.mid(parsed.valueStart, end - parsed.valueStart);
        int start = parsed.valueStart;
        while (start < end && line.at(start).isSpace())
            ++start;
        value = value.trimmed();
        if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"'))) {
            value = value.mid(1, value.size() - 2);
            ++start;
        }
        if (!value.isEmpty()) {
            CodeReference ref;
            ref.kind = Kind::Model;
            ref.name = value;
            ref.start = offset + start;
            ref.end = ref.start + int(value.size());
            refs << ref;
        }
        return refs;
    }
    const bool statedef = sectionMatches("Statedef", section.name);
    for (const ParamRule& rule : kParamRules) {
        if (!ruleMatches(rule.section, rule.type, rule.key, section, parsed.key))
            continue;
        if (CodeReference ref = numberValue(line, parsed, rule, offset); ref.isValid()) {
            ref.controller = statedef ? QStringLiteral("Statedef") : section.type;
            ref.key = parsed.key.toLower();
            refs << ref;
            return refs;
        }
        break; // an expression, like ifelse(anim = 210, 0, 11), whose triggers are read below
    }
    if (statedef || section.name.compare(QLatin1String("State"), Qt::CaseInsensitive) == 0)
        triggerReferences(line, parsed, offset, refs);
    return refs;
}

namespace {

bool isActionHeader(const QString& header)
{
    return header.startsWith(QLatin1String("Begin Action"), Qt::CaseInsensitive);
}

// A frame without a sprite (group -1) has none.
CodeReference frameSprite(const QString& line, int offset)
{
    if (CodeLine::parse(line).kind != CodeLine::Kind::Raw)
        return {};
    static const QRegularExpression frame(QStringLiteral("^\\s*(-?\\d+)\\s*,\\s*(-?\\d+)"));
    const QRegularExpressionMatch m = frame.match(line);
    if (!m.hasMatch() || m.captured(1).toInt() < 0)
        return {};
    CodeReference ref;
    ref.kind = Kind::Sprite;
    ref.number = m.captured(1).toInt();
    ref.index = m.captured(2).toInt();
    ref.start = offset + int(m.capturedStart(1));
    ref.end = offset + int(m.capturedEnd(2));
    return ref;
}

CodeReference frameSpriteAt(const QTextBlock& block, int position)
{
    if (!isActionHeader(sectionOf(block).header))
        return {};
    const CodeReference ref = frameSprite(block.text(), block.position());
    return position >= ref.start && position <= ref.end ? ref : CodeReference();
}

} // namespace

CodeReference referenceAt(const QTextDocument& document, int position)
{
    const QTextBlock block = document.findBlock(position);
    if (!block.isValid())
        return {};
    // Only for going there: animations are full of frames, and the checker looks at sprites elsewhere.
    if (const CodeReference sprite = frameSpriteAt(block, position); sprite.isValid())
        return sprite;
    if (const QList<TextReference>* zss = zssDocumentReferences(document)) {
        for (const TextReference& found : *zss) {
            if (found.line != block.blockNumber())
                continue;
            CodeReference ref = found.reference;
            ref.start += block.position();
            ref.end += block.position();
            if (position >= ref.start && position <= ref.end)
                return ref;
        }
        return {};
    }
    for (const CodeReference& ref : lineReferences(block.text(), sectionOf(block), block.position())) {
        if (position >= ref.start && position <= ref.end)
            return ref;
    }
    return {};
}

QList<TextReference> textReferences(const QString& text)
{
    if (Zss::isZss(text))
        return zssReferences(text);
    QList<TextReference> out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    CodeSection section;
    for (int i = 0; i < lines.size(); ++i) {
        const QString& line = lines.at(i);
        const CodeLine parsed = CodeLine::parse(line);
        if (parsed.kind == CodeLine::Kind::Section) {
            section.header = parsed.header;
            section.name = sectionName(parsed.header);
            section.type = typeOf(lines, i);
        }
        for (const CodeReference& ref : lineReferences(line, section))
            out << TextReference{i, ref};
    }
    return out;
}

QList<TextReference> frameSprites(const QString& text)
{
    QList<TextReference> out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    bool action = false;
    for (int i = 0; i < lines.size(); ++i) {
        const CodeLine parsed = CodeLine::parse(lines.at(i));
        if (parsed.kind == CodeLine::Kind::Section) {
            action = isActionHeader(parsed.header);
        } else if (action) {
            if (const CodeReference ref = frameSprite(lines.at(i), 0); ref.isValid())
                out << TextReference{i, ref};
        }
    }
    return out;
}

QList<CodeReference> possibleReferences(const QString& text, const VariableValues* variables,
                                        QList<UnknownValue>* unknowns, QList<RelativeValue>* relatives)
{
    QList<CodeReference> out;
    const QStringList lines = text.split(QLatin1Char('\n'));
    if (Zss::isZss(text)) {
        const Zss::Script script = Zss::parse(text);
        for (const Zss::Header& header : script.headers) {
            if (header.kind != Zss::Header::Kind::StateDef)
                continue;
            for (const Zss::Param& param : header.params)
                zssPossible(QStringLiteral("Statedef"), QString(), param, lines, out, variables, stateNumber(header.id),
                            unknowns, relatives);
        }
        for (const Zss::Controller& controller : script.controllers) {
            const int state = controller.header >= 0 && controller.header < script.headers.size()
                                  ? stateNumber(script.headers.at(controller.header).id)
                                  : -1;
            for (const Zss::Param& param : controller.params)
                zssPossible(QStringLiteral("State"), controller.name, param, lines, out, variables, state, unknowns,
                            relatives);
        }
        return out;
    }
    static const QRegularExpression statedef(QStringLiteral("^\\s*statedef\\s+(-?\\d+)"),
                                             QRegularExpression::CaseInsensitiveOption);
    CodeSection section;
    int state = -1;
    for (int i = 0; i < lines.size(); ++i) {
        const QString& line = lines.at(i);
        const CodeLine parsed = CodeLine::parse(line);
        if (parsed.kind == CodeLine::Kind::Section) {
            section.header = parsed.header;
            section.name = sectionName(parsed.header);
            section.type = typeOf(lines, i);
            if (const QRegularExpressionMatch m = statedef.match(parsed.header); m.hasMatch())
                state = stateNumber(m.captured(1));
            else if (section.name.compare(QLatin1String("State"), Qt::CaseInsensitive) != 0)
                state = -1;
            continue;
        }
        if (parsed.kind != CodeLine::Kind::KeyValue)
            continue;
        const ParamRule* rule = ruleFor(section, parsed.key);
        if (!rule || numberValue(line, parsed, *rule, 0).isValid())
            continue;
        possibleValue(line.mid(parsed.valueStart, valueEnd(parsed, line) - parsed.valueStart), *rule, i, out, variables,
                      state, unknowns, relatives);
    }
    return out;
}

namespace {

void remapValue(const QString& value, QList<std::pair<int, int>>& out, bool* unknown)
{
    static const QRegularExpression exact(QStringLiteral("^\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*$"));
    static const QRegularExpression group(QStringLiteral("^\\s*(-?\\d+)\\s*,"));
    if (value.trimmed().isEmpty())
        return;
    if (const QRegularExpressionMatch m = exact.match(value); m.hasMatch()) {
        if (m.captured(1).toInt() >= 0)
            out.append({m.captured(1).toInt(), m.captured(2).toInt()});
    } else if (const QRegularExpressionMatch g = group.match(value); g.hasMatch()) {
        if (g.captured(1).toInt() >= 0)
            out.append({g.captured(1).toInt(), -1});
    } else if (unknown) {
        *unknown = true;
    }
}

bool isRemapDest(const QString& type, const QString& key)
{
    return type.compare(QLatin1String("RemapPal"), Qt::CaseInsensitive) == 0 &&
           key.compare(QLatin1String("dest"), Qt::CaseInsensitive) == 0;
}

bool switchesPalette(const QString& type, const QString& key)
{
    return isRemapDest(type, key) || key.compare(QLatin1String("remappal"), Qt::CaseInsensitive) == 0 ||
           (type.compare(QLatin1String("RemapPal"), Qt::CaseInsensitive) == 0 &&
            key.compare(QLatin1String("source"), Qt::CaseInsensitive) == 0);
}

} // namespace

QList<std::pair<int, int>> remapPalettes(const QString& text, bool* unknown)
{
    QList<std::pair<int, int>> out;
    if (Zss::isZss(text)) {
        for (const Zss::Controller& controller : Zss::parse(text).controllers) {
            for (const Zss::Param& param : controller.params) {
                if (switchesPalette(controller.name, param.key))
                    remapValue(param.value, out, unknown);
            }
        }
        return out;
    }
    const QStringList lines = text.split(QLatin1Char('\n'));
    CodeSection section;
    for (int i = 0; i < lines.size(); ++i) {
        const QString& line = lines.at(i);
        const CodeLine parsed = CodeLine::parse(line);
        if (parsed.kind == CodeLine::Kind::Section) {
            section.name = sectionName(parsed.header);
            section.type = typeOf(lines, i);
        } else if (parsed.kind == CodeLine::Kind::KeyValue &&
                   ((section.name.compare(QLatin1String("State"), Qt::CaseInsensitive) == 0 &&
                     switchesPalette(section.type, parsed.key)) ||
                    (section.name.endsWith(QLatin1String("BGCtrl"), Qt::CaseInsensitive) &&
                     isRemapDest(section.type, parsed.key)))) {
            remapValue(line.mid(parsed.valueStart, valueEnd(parsed, line) - parsed.valueStart), out, unknown);
        }
    }
    return out;
}

int findStatedef(const QString& text, int state, QString* name)
{
    static const QRegularExpression header(QStringLiteral("^\\s*\\[\\s*statedef\\s+(-?\\d+)"),
                                           QRegularExpression::CaseInsensitiveOption);
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        const QRegularExpressionMatch m = header.match(lines.at(i));
        if (!m.hasMatch() || m.captured(1).toInt() != state)
            continue;
        if (name)
            *name = i > 0 ? commentName(lines.at(i - 1)) : QString();
        return i;
    }
    return -1;
}

int findFunction(const QString& text, const QString& function, QString* name)
{
    static const QRegularExpression header(QStringLiteral("^\\s*\\[\\s*function\\s+(\\w+)"),
                                           QRegularExpression::CaseInsensitiveOption);
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        const QRegularExpressionMatch m = header.match(lines.at(i));
        if (!m.hasMatch() || m.captured(1).compare(function, Qt::CaseInsensitive) != 0)
            continue;
        if (name)
            *name = i > 0 ? commentName(lines.at(i - 1)) : QString();
        return i;
    }
    return -1;
}

int findCommand(const QString& text, const QString& command, QString* keys, QString* name)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    int header = -1;
    for (int i = 0; i < lines.size(); ++i) {
        const CodeLine line = CodeLine::parse(lines.at(i));
        if (line.kind == CodeLine::Kind::Section) {
            header = line.header.trimmed().compare(QLatin1String("Command"), Qt::CaseInsensitive) == 0 ? i : -1;
            continue;
        }
        if (header < 0 || line.kind != CodeLine::Kind::KeyValue ||
            line.key.compare(QLatin1String("name"), Qt::CaseInsensitive) != 0)
            continue;
        QString value = line.value.trimmed();
        if (value.startsWith(QLatin1Char('"')))
            value = value.mid(1).section(QLatin1Char('"'), 0, 0);
        if (value != command)
            continue;
        if (keys) {
            keys->clear();
            for (int j = header + 1; j < lines.size(); ++j) {
                const CodeLine other = CodeLine::parse(lines.at(j));
                if (other.kind == CodeLine::Kind::Section)
                    break;
                if (other.kind == CodeLine::Kind::KeyValue &&
                    other.key.compare(QLatin1String("command"), Qt::CaseInsensitive) == 0) {
                    *keys = other.value.trimmed();
                    break;
                }
            }
        }
        if (name)
            *name = header > 0 ? commentName(lines.at(header - 1)) : QString();
        return i;
    }
    return -1;
}

QList<CodeColor> lineColors(const QString& line, const CodeSection& section)
{
    static const QRegularExpression three(QStringLiteral("^\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\b"));
    const CodeLine parsed = CodeLine::parse(line);
    if (parsed.kind != CodeLine::Kind::KeyValue)
        return {};
    for (const ColorRule& rule : kColorRules) {
        if (!ruleMatches(rule.section, rule.type, rule.key, section, parsed.key))
            continue;
        const QString value = line.mid(parsed.valueStart, valueEnd(parsed, line) - parsed.valueStart);
        const QRegularExpressionMatch m = three.match(value);
        if (!m.hasMatch())
            return {};
        CodeColor color;
        color.kind = rule.kind;
        color.start = parsed.valueStart + int(m.capturedStart(1));
        color.end = parsed.valueStart + int(m.capturedEnd(3));
        for (int i = 0; i < 3; ++i)
            color.values[i] = m.captured(i + 1).toInt();
        return {color};
    }
    return {};
}

QSet<int> actionNumbers(const QString& text)
{
    static const QRegularExpression header(QStringLiteral("^\\s*\\[\\s*begin\\s+action\\s+(-?\\d+)"),
                                           QRegularExpression::CaseInsensitiveOption |
                                               QRegularExpression::MultilineOption);
    QSet<int> numbers;
    for (auto it = header.globalMatch(text); it.hasNext();)
        numbers.insert(it.next().captured(1).toInt());
    return numbers;
}

QList<CodeColor> blockColors(const QTextBlock& block)
{
    if (const ZssDocument* zss = block.document() ? zssDocument(*block.document()) : nullptr)
        return zss->colors.value(block.blockNumber());
    static const QSet<QString> keys = [] {
        QSet<QString> names;
        for (const ColorRule& rule : kColorRules)
            names.insert(QString::fromLatin1(rule.key));
        return names;
    }();
    const QString text = block.text();
    const CodeLine parsed = CodeLine::parse(text);
    if (parsed.kind != CodeLine::Kind::KeyValue || !keys.contains(parsed.key.toLower()))
        return {};
    return lineColors(text, sectionOf(block));
}

} // namespace OFS::Mugen
