#include "core/code/DocumentationTopicParts.h"

#include "core/code/DocumentationTopic.h"
#include "core/code/ZssContext.h"
#include "core/syntax/SyntaxDatabase.h"

#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

#include <algorithm>

namespace OFS::DocTopicParts {

namespace {

using Kind = CodeToken::Kind;

QString tokenText(const QString& text, const CodeToken& token)
{
    return text.mid(token.start, token.length);
}

int tokenAt(const QList<CodeToken>& tokens, int at)
{
    for (int i = 0; i < tokens.size(); ++i) {
        const CodeToken& t = tokens.at(i);
        if ((t.kind == Kind::Identifier || t.kind == Kind::Number || t.kind == Kind::String) && at >= t.start &&
            at <= t.start + t.length)
            return i;
    }
    return -1;
}

DocTopic triggerTopic(const SyntaxTrigger& trigger, const QString& fileType, int start, int end, bool weak)
{
    QString name = trigger.name;
    name.remove(QLatin1Char('*')); // "ProjHit*" covers "ProjHit1000"
    return topic(QStringLiteral("trigger"), name, {}, fileType, start, end, weak);
}

bool endsComparison(const QString& op)
{
    static const QStringList ends{QStringLiteral("&&"), QStringLiteral("||"), QStringLiteral("^^"),
                                  QStringLiteral("&"),  QStringLiteral("|"),  QStringLiteral("^"),
                                  QStringLiteral(":"),  QStringLiteral(":=")};
    return ends.contains(op);
}

bool previousWordIs(const QString& text, int start, const char* word)
{
    const QString before = text.left(start).trimmed();
    const QString last = before.section(QRegularExpression(QStringLiteral("[^A-Za-z_]")), -1);
    return last.compare(QLatin1String(word), Qt::CaseInsensitive) == 0;
}

DocTopic zss(const QString& param, int start, int end, bool weak)
{
    return topic(QStringLiteral("zss"), QStringLiteral("ZSS"), param, QStringLiteral("zss"), start, end, weak);
}

} // namespace

std::pair<int, int> wordAround(const QString& text, int at)
{
    auto isWordChar = [](QChar c) {
        return c.isLetterOrNumber() || c == QLatin1Char('_');
    };
    int start = at;
    int end = at;
    while (start > 0 && isWordChar(text.at(start - 1)))
        --start;
    while (end < text.size() && isWordChar(text.at(end)))
        ++end;
    return {start, end};
}

bool isNumber(const QString& word)
{
    return !word.isEmpty() && word.at(0).isDigit();
}

DocTopic topic(const QString& kind, const QString& name, const QString& param, const QString& fileType, int start,
               int end, bool weak)
{
    DocTopic t;
    t.kind = kind;
    t.name = name;
    t.param = param;
    t.fileType = fileType;
    t.start = start;
    t.end = end;
    t.weak = weak;
    return t;
}

const SyntaxBlock* blockForHeader(const SyntaxDatabase& syntax, const QString& fileType, const QString& header,
                                  const QString& typeValue)
{
    if (const SyntaxBlock* found = syntax.findBlock(fileType, header, typeValue))
        return found;
    // A typed section without its type yet, like [BG sky] before its type line.
    const SyntaxFileType* file = syntax.fileType(fileType);
    const QString section = syntax.sectionFor(fileType, header);
    if (!file || section.isEmpty())
        return nullptr;
    for (const SyntaxBlock& block : file->blocks) {
        if (block.section.compare(section, Qt::CaseInsensitive) == 0)
            return &block;
    }
    return nullptr;
}

DocTopic constTopic(const QString& text, const QList<CodeToken>& tokens, int at, const SyntaxDatabase& syntax, int base)
{
    const int i = tokenAt(tokens, at);
    if (i < 2 || tokens.at(i).kind != Kind::Identifier || tokens.at(i - 1).kind != Kind::OpenParen ||
        tokenText(text, tokens.at(i - 2)).compare(QLatin1String("const"), Qt::CaseInsensitive) != 0)
        return {};
    const QString name = tokenText(text, tokens.at(i)).toLower();
    const QString section = name.section(QLatin1Char('.'), 0, 0);
    QString key = name.section(QLatin1Char('.'), 1);
    const SyntaxBlock* block = syntax.findBlock(QStringLiteral("state"), section, {});
    if (!block || key.isEmpty())
        return {};
    // const(velocity.walk.fwd.x) reads one part of walk.fwd.
    if (!syntax.param(QStringLiteral("state"), *block, key) &&
        (key.endsWith(QLatin1String(".x")) || key.endsWith(QLatin1String(".y")) || key.endsWith(QLatin1String(".z"))))
        key.chop(2);
    if (!syntax.param(QStringLiteral("state"), *block, key))
        return {};
    const CodeToken& t = tokens.at(i);
    return topic(QStringLiteral("key"), block->name, key, QStringLiteral("state"), base + t.start,
                 base + t.start + t.length, true);
}

DocTopic redirectTopic(const QString& text, const QList<CodeToken>& tokens, int at, const SyntaxDatabase& syntax,
                       const QString& fileType, int base)
{
    const int i = tokenAt(tokens, at);
    if (i < 0 || i + 1 >= tokens.size() || tokens.at(i).kind != Kind::Identifier)
        return {};
    // "root, var(1)" and "helper(1000), var(1)": a redirection comes before a comma or its own parentheses.
    const Kind next = tokens.at(i + 1).kind;
    if (next != Kind::Comma && next != Kind::OpenParen)
        return {};
    const QString word = tokenText(text, tokens.at(i));
    for (const QString& name : syntax.redirectNames()) {
        if (name.compare(word, Qt::CaseInsensitive) == 0) {
            const CodeToken& t = tokens.at(i);
            return topic(QStringLiteral("redirect"), name, {}, fileType, base + t.start, base + t.start + t.length);
        }
    }
    return {};
}

namespace {

// With `commaEndsArgument`, a comma means a later argument of a call like IfElse(a, b, c).
// `pastComma` says whether a comma came before the walk stopped without finding a call.
const SyntaxTrigger* ownerOf(const QString& text, const QList<CodeToken>& tokens, int clicked,
                             const SyntaxDatabase& syntax, bool commaEndsArgument, bool* pastComma)
{
    int depth = 0;
    bool comma = false;
    for (int i = clicked - 1; i >= 0; --i) {
        const CodeToken& t = tokens.at(i);
        switch (t.kind) {
        case Kind::CloseParen:
        case Kind::CloseBracket:
            ++depth;
            break;
        case Kind::OpenBracket:
            // An interval like Time = [2, 5] belongs to what it is compared with.
            depth = std::max(0, depth - 1);
            break;
        case Kind::OpenParen:
            if (depth > 0) {
                --depth;
                break;
            }
            if (i > 0 && tokens.at(i - 1).kind == Kind::Identifier)
                return syntax.trigger(tokenText(text, tokens.at(i - 1)));
            return nullptr;
        case Kind::Comma:
            comma = comma || depth == 0;
            break;
        case Kind::Identifier:
            if (depth == 0 && !(commaEndsArgument && comma)) {
                if (const SyntaxTrigger* trigger = syntax.trigger(tokenText(text, t)))
                    return trigger;
            }
            break;
        case Kind::Operator:
            if (depth == 0 && endsComparison(tokenText(text, t))) {
                *pastComma = comma;
                return nullptr;
            }
            break;
        case Kind::Other:
            *pastComma = comma;
            return nullptr;
        default:
            break;
        }
    }
    *pastComma = comma;
    return nullptr;
}

} // namespace

DocTopic ownerTriggerTopic(const QString& text, const QList<CodeToken>& tokens, int at, const SyntaxDatabase& syntax,
                           const QString& fileType, int base)
{
    const int clicked = tokenAt(tokens, at);
    if (clicked < 0)
        return {};
    const auto [start, end] = wordAround(text, at);
    bool pastComma = false;
    const SyntaxTrigger* trigger = ownerOf(text, tokens, clicked, syntax, true, &pastComma);
    // No call around it: commas only list values, like HitDefAttr = SC, NA or AnimElem = 2, >= 0.
    if (!trigger && pastComma)
        trigger = ownerOf(text, tokens, clicked, syntax, false, &pastComma);
    return trigger ? triggerTopic(*trigger, fileType, base + start, base + end, true) : DocTopic();
}

DocTopic zssTopicAt(const QTextDocument& document, int position, const SyntaxDatabase& syntax)
{
    const QTextBlock block = document.findBlock(position);
    const QString text = block.text();
    const int at = position - block.position();
    if (!block.isValid() || at < 0 || at > text.size())
        return {};
    const auto [start, end] = wordAround(text, at);
    if (start == end)
        return {};
    const QString word = text.mid(start, end - start);
    const QString state = QStringLiteral("state");
    const int base = block.position();
    const ZssContext context = zssContextAt(document, base + start);
    if (context.kind == ZssContext::Kind::None)
        return {};
    const QList<CodeToken> tokens = CodeLine::tokenize(text);
    if (const DocTopic found = constTopic(text, tokens, at, syntax, base); found.isValid())
        return found;
    // A local variable, made with let.
    if (start > 0 && text.at(start - 1) == QLatin1Char('$'))
        return zss(QStringLiteral("let"), base + start - 1, base + end, true);
    const bool dotted = (start > 0 && text.at(start - 1) == QLatin1Char('.')) ||
                        (end < text.size() && text.at(end) == QLatin1Char('.'));
    if (isZssKeyword(word) && !dotted)
        return zss(word.toLower(), base + start, base + end, false);
    int next = end;
    while (next < text.size() && text.at(next).isSpace())
        ++next;
    const QChar after = next < text.size() ? text.at(next) : QChar();
    switch (context.kind) {
    case ZssContext::Kind::None:
        return {};
    case ZssContext::Kind::Statement:
        if (after == QLatin1Char('{')) {
            const QStringList controllers = syntax.sectionTypes(state, QStringLiteral("State 0"));
            for (const QString& name : controllers) {
                if (name.compare(word, Qt::CaseInsensitive) == 0)
                    return topic(QStringLiteral("sctrl"), name, {}, state, base + start, base + end);
            }
            return {};
        }
        break;
    case ZssContext::Kind::Controller:
        if (context.atKey) {
            const SyntaxBlock* found = syntax.findBlock(state, QStringLiteral("State 0"), context.name);
            if (found && syntax.param(state, *found, word))
                return topic(QStringLiteral("sctrl"), found->typeName, word.toLower(), state, base + start, base + end);
            return {};
        }
        break;
    case ZssContext::Kind::Header: {
        if (text.left(start).trimmed() == QLatin1String("[")) {
            if (word.compare(QLatin1String("Function"), Qt::CaseInsensitive) == 0)
                return zss(QStringLiteral("function"), base + start, base + end, false);
            return topic(QStringLiteral("key"), QStringLiteral("StateDef"), {}, state, base + start, base + end);
        }
        if (context.name.compare(QLatin1String("StateDef"), Qt::CaseInsensitive) != 0)
            return zss(QStringLiteral("function"), base + start, base + end, true);
        const QString key = context.atKey ? word.toLower() : context.key.toLower();
        if (key.isEmpty())
            return topic(QStringLiteral("key"), QStringLiteral("StateDef"), {}, state, base + start, base + end, true);
        if (documentedStatedefParams().contains(key))
            return topic(QStringLiteral("statedef"), key, {}, state, base + start, base + end, !context.atKey);
        const SyntaxBlock* found = syntax.findBlock(state, QStringLiteral("Statedef 0"), QString());
        if (found && syntax.param(state, *found, key))
            return topic(QStringLiteral("key"), found->name, key, state, base + start, base + end, !context.atKey);
        if (context.atKey)
            return {};
        break;
    }
    case ZssContext::Kind::Expression:
        break;
    }
    if (const SyntaxTrigger* trigger = syntax.trigger(word); trigger && !dotted)
        return triggerTopic(*trigger, state, base + start, base + end, false);
    for (const DocTopic& found : {redirectTopic(text, tokens, at, syntax, state, base),
                                  ownerTriggerTopic(text, tokens, at, syntax, state, base)}) {
        if (found.isValid())
            return found;
    }
    if (previousWordIs(text, start, "let"))
        return zss(QStringLiteral("let"), base + start, base + end, true);
    if (previousWordIs(text, start, "call"))
        return zss(QStringLiteral("call"), base + start, base + end, true);
    if (context.kind == ZssContext::Kind::Controller && !context.key.isEmpty()) {
        const SyntaxBlock* found = syntax.findBlock(state, QStringLiteral("State 0"), context.name);
        if (found && syntax.param(state, *found, context.key))
            return topic(QStringLiteral("sctrl"), found->typeName, context.key.toLower(), state, base + start,
                         base + end, true);
    }
    return {};
}

} // namespace OFS::DocTopicParts
