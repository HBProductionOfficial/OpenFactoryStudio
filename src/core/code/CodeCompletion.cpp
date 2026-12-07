#include "core/code/CodeCompletion.h"

#include "core/code/CodeLine.h"
#include "core/code/CompletionModels.h"
#include "core/code/ZssContext.h"
#include "core/syntax/SyntaxDatabase.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>

#include <algorithm>

namespace OFS {

CompletionProvider::~CompletionProvider() = default;

namespace {

bool isWordChar(QChar c)
{
    return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('.');
}

QStringList sortedWords(QStringList words)
{
    words.removeDuplicates();
    std::sort(words.begin(), words.end(),
              [](const QString& a, const QString& b) { return QString::compare(a, b, Qt::CaseInsensitive) < 0; });
    return words;
}

QString withoutSpaces(const QString& text)
{
    QString result;
    for (QChar c : text) {
        if (!c.isSpace())
            result += c;
    }
    return result;
}

int topLevelCommas(const QString& text, qsizetype* lastComma)
{
    int depth = 0;
    int count = 0;
    bool quoted = false;
    *lastComma = -1;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('"'))
            quoted = !quoted;
        else if (quoted)
            continue;
        else if (c == QLatin1Char('(') || c == QLatin1Char('['))
            ++depth;
        else if (c == QLatin1Char(')') || c == QLatin1Char(']'))
            --depth;
        else if (c == QLatin1Char(',') && depth <= 0) {
            ++count;
            *lastComma = i;
        }
    }
    return count;
}

bool isBuiltInExpressionKey(const QString& key)
{
    static const QRegularExpression trigger(QStringLiteral("^trigger(all|\\d+)$"),
                                            QRegularExpression::CaseInsensitiveOption);
    return trigger.match(key).hasMatch() || key.compare(QLatin1String("persistent"), Qt::CaseInsensitive) == 0 ||
           key.compare(QLatin1String("ignorehitpause"), Qt::CaseInsensitive) == 0;
}

} // namespace

SyntaxCompletionProvider::SyntaxCompletionProvider(const SyntaxDatabase* syntax, const QString& fileType,
                                                   const CompletionModels* models, const QString& version)
    : m_syntax(syntax)
    , m_fileType(fileType)
    , m_models(models)
    , m_version(version)
{}

CompletionRequest SyntaxCompletionProvider::completeKey(const QTextBlock& block, int column) const
{
    const QString text = block.text();
    int start = 0;
    while (start < column && text.at(start).isSpace())
        ++start;
    const QString word = text.mid(start, column - start);
    if (word.size() < 2 || !word.at(0).isLetter() ||
        !std::all_of(word.cbegin(), word.cend(), [](QChar c) { return isWordChar(c); }) ||
        (column < text.size() && isWordChar(text.at(column))))
        return {};
    QString header;
    QTextBlock headerBlock;
    for (QTextBlock b = block.previous(); b.isValid(); b = b.previous()) {
        const CodeLine l = CodeLine::parse(b.text());
        if (l.kind == CodeLine::Kind::Section) {
            header = l.header;
            headerBlock = b;
            break;
        }
    }
    if (header.isEmpty())
        return {};
    QString typeValue;
    QSet<QString> used;
    for (QTextBlock b = headerBlock.next(); b.isValid(); b = b.next()) {
        const CodeLine l = CodeLine::parse(b.text());
        if (l.kind == CodeLine::Kind::Section)
            break;
        if (b == block || l.kind != CodeLine::Kind::KeyValue)
            continue;
        used.insert(l.key.toLower());
        if (l.key.compare(QLatin1String("type"), Qt::CaseInsensitive) == 0)
            typeValue = l.value;
    }
    const SyntaxBlock* syntaxBlock = m_syntax->findBlock(m_fileType, header, typeValue);
    if (!syntaxBlock)
        return {};
    QStringList names;
    for (const SyntaxParam& param : m_syntax->params(m_fileType, *syntaxBlock)) {
        if (!param.name.contains(QLatin1Char('*')) && !used.contains(param.name.toLower()) &&
            SyntaxDatabase::availableIn(param.minver, m_version))
            names << param.name;
    }
    const QString section = header.section(QLatin1Char(' '), 0, 0).section(QLatin1Char(','), 0, 0).trimmed();
    const bool state = section.compare(QLatin1String("State"), Qt::CaseInsensitive) == 0;
    if (state || m_syntax->isTypedSection(m_fileType, header)) {
        for (const char* key : {"type", "triggerall", "trigger1", "persistent", "ignorehitpause"}) {
            const QString name = QString::fromLatin1(key);
            if ((state || name == QLatin1String("type")) &&
                (!used.contains(name) || name == QLatin1String("triggerall")))
                names << name;
        }
    }
    CompletionRequest request;
    request.words = sortedWords(names);
    if (request.words.isEmpty())
        return {};
    request.start = block.position() + start;
    if (state && !typeValue.isEmpty()) {
        request.docKind = QStringLiteral("param");
        request.docName = typeValue.trimmed();
    } else if (section.compare(QLatin1String("Statedef"), Qt::CaseInsensitive) == 0) {
        request.docKind = QStringLiteral("statedef");
    }
    return request;
}

QStringList SyntaxCompletionProvider::triggerNames() const
{
    QStringList names;
    for (const SyntaxTrigger& trigger : m_syntax->triggers()) {
        if (SyntaxDatabase::availableIn(trigger.minver, m_version))
            names << QString(trigger.name).remove(QLatin1Char('*'));
    }
    return names;
}

CompletionRequest SyntaxCompletionProvider::completeZss(const QTextBlock& block, int column) const
{
    const QString text = block.text();
    int start = column;
    while (start > 0 && isWordChar(text.at(start - 1)))
        --start;
    const QString word = text.mid(start, column - start);
    if (word.size() < 2 || !word.at(0).isLetter() || (start > 0 && text.at(start - 1) == QLatin1Char('$')) ||
        (column < text.size() && isWordChar(text.at(column))))
        return {};
    const QString state = QStringLiteral("state");
    const ZssContext context = zssContextAt(*block.document(), block.position() + column);
    auto paramWords = [&](const SyntaxBlock* syntaxBlock, const ZssContext& at, QStringList* words) {
        if (!syntaxBlock)
            return false;
        if (at.atKey) {
            for (const SyntaxParam& param : m_syntax->params(state, *syntaxBlock)) {
                if (!param.name.contains(QLatin1Char('*')) && SyntaxDatabase::availableIn(param.minver, m_version))
                    *words << param.name;
            }
            return true;
        }
        const SyntaxParam* found = m_syntax->param(state, *syntaxBlock, at.key);
        if (!found)
            return false;
        // ZSS is Ikemen GO's: its lists.
        const SyntaxParam param = SyntaxDatabase::forVersion(*found, QStringLiteral("ikemen"));
        if (param.list.isEmpty() || param.type.startsWith(QLatin1String("exp"), Qt::CaseInsensitive))
            return false;
        *words << param.list;
        return true;
    };
    CompletionRequest request;
    QStringList words;
    switch (context.kind) {
    case ZssContext::Kind::None:
        return {};
    case ZssContext::Kind::Statement:
        for (const QString& type : m_syntax->sectionTypes(state, QStringLiteral("State 0"))) {
            const SyntaxBlock* typed = m_syntax->findBlock(state, QStringLiteral("State 0"), type);
            if (!typed || SyntaxDatabase::availableIn(typed->minver, m_version))
                words << type;
        }
        words << zssKeywords();
        request.docKind = QStringLiteral("sctrl");
        break;
    case ZssContext::Kind::Controller: {
        const SyntaxBlock* controller = m_syntax->findBlock(state, QStringLiteral("State 0"), context.name);
        if (paramWords(controller, context, &words)) {
            if (context.atKey) {
                request.docKind = QStringLiteral("param");
                request.docName = controller->typeName;
            }
            break;
        }
        words = triggerNames();
        request.docKind = QStringLiteral("trigger");
        break;
    }
    case ZssContext::Kind::Header:
        if (context.name.compare(QLatin1String("StateDef"), Qt::CaseInsensitive) == 0 &&
            paramWords(m_syntax->findBlock(state, QStringLiteral("Statedef 0"), QString()), context, &words)) {
            if (context.atKey)
                request.docKind = QStringLiteral("statedef");
            break;
        }
        if (context.atKey || context.name.compare(QLatin1String("StateDef"), Qt::CaseInsensitive) != 0)
            return {};
        words = triggerNames();
        request.docKind = QStringLiteral("trigger");
        break;
    case ZssContext::Kind::Expression:
        words = triggerNames();
        request.docKind = QStringLiteral("trigger");
        break;
    }
    request.words = sortedWords(words);
    if (request.words.isEmpty())
        return {};
    request.start = block.position() + start;
    return request;
}

CompletionRequest SyntaxCompletionProvider::complete(const QTextBlock& block, int column) const
{
    if (!m_syntax || m_fileType.isEmpty())
        return {};
    if (m_fileType == QLatin1String("zss"))
        return completeZss(block, column);
    if (m_fileType == QLatin1String("lua") || m_fileType == QLatin1String("glsl") ||
        m_fileType == QLatin1String("movelist"))
        return {};
    const QString text = block.text();
    const CodeLine line = CodeLine::parse(text);
    if (line.kind == CodeLine::Kind::Raw && (line.commentStart < 0 || column <= line.commentStart))
        return completeKey(block, column);
    if (line.kind != CodeLine::Kind::KeyValue || line.separator < 0 || column <= line.separator ||
        column > text.size() || (line.commentStart >= 0 && column > line.commentStart))
        return {};
    const QString valueBefore = text.mid(line.separator + 1, column - line.separator - 1);
    if (valueBefore.count(QLatin1Char('"')) % 2 == 1)
        return {};

    QString header;
    QString typeValue;
    QTextBlock headerBlock;
    for (QTextBlock b = block; b.isValid(); b = b.previous()) {
        const CodeLine l = CodeLine::parse(b.text());
        if (l.kind == CodeLine::Kind::Section) {
            header = l.header;
            headerBlock = b;
            break;
        }
    }
    if (header.isEmpty())
        return {};
    for (QTextBlock b = headerBlock.next(); b.isValid(); b = b.next()) {
        const CodeLine l = CodeLine::parse(b.text());
        if (l.kind == CodeLine::Kind::Section)
            break;
        if (l.kind == CodeLine::Kind::KeyValue && l.key.compare(QLatin1String("type"), Qt::CaseInsensitive) == 0) {
            typeValue = l.value;
            break;
        }
    }
    const SyntaxBlock* syntaxBlock = m_syntax->findBlock(m_fileType, header, typeValue);
    const SyntaxParam* found = syntaxBlock ? m_syntax->param(m_fileType, *syntaxBlock, line.key) : nullptr;
    // The project's engine may read the parameter differently (Ikemen GO's longer keyword lists).
    const SyntaxParam versioned = found ? SyntaxDatabase::forVersion(*found, m_version) : SyntaxParam();
    const SyntaxParam* param = found ? &versioned : nullptr;
    const QString paramType = param ? param->type.toLower() : QString();
    const int caret = block.position() + column;

    CompletionRequest request;
    // Right after "=": the section types for "type", or the keywords of a keyword parameter.
    if (valueBefore.trimmed().isEmpty()) {
        if (line.key.compare(QLatin1String("type"), Qt::CaseInsensitive) == 0 &&
            m_syntax->isTypedSection(m_fileType, header)) {
            QStringList types;
            for (const QString& type : m_syntax->sectionTypes(m_fileType, header)) {
                const SyntaxBlock* typed = m_syntax->findBlock(m_fileType, header, type);
                if (!typed || SyntaxDatabase::availableIn(typed->minver, m_version))
                    types << type;
            }
            request.words = sortedWords(types);
            if (header.section(QLatin1Char(' '), 0, 0)
                    .section(QLatin1Char(','), 0, 0)
                    .trimmed()
                    .compare(QLatin1String("State"), Qt::CaseInsensitive) == 0)
                request.docKind = QStringLiteral("sctrl");
        } else if (paramType == QLatin1String("keyword") && !param->list.isEmpty()) {
            request.words = sortedWords(param->list);
        }
        if (!request.words.isEmpty())
            request.start = caret;
        return request;
    }

    // The keyword that follows the expressions of an expkeyword value ("priority = 3, ").
    if ((paramType == QLatin1String("expkeyword") || paramType == QLatin1String("exp2keyword")) &&
        !param->list.isEmpty()) {
        qsizetype lastComma = -1;
        const int commas = topLevelCommas(valueBefore, &lastComma);
        const int expressions = paramType == QLatin1String("expkeyword") ? 1 : 2;
        const QString afterComma = valueBefore.mid(lastComma + 1);
        if (commas == expressions && !afterComma.isEmpty() && afterComma.trimmed().isEmpty()) {
            request.words = sortedWords(param->list);
            request.start = caret;
            return request;
        }
    }

    int wordStart = column;
    while (wordStart > line.separator + 1 && isWordChar(text.at(wordStart - 1)))
        --wordStart;
    const QString word = text.mid(wordStart, column - wordStart);
    const QString beforeWord = withoutSpaces(text.mid(line.separator + 1, wordStart - line.separator - 1));

    // "const(" and the other "(" models: the constants, inserted without the closing parenthesis.
    if (m_models) {
        for (const CompletionModels::Model& model : m_models->models()) {
            const QString prefix = withoutSpaces(model.prefix);
            if (!prefix.endsWith(QLatin1Char('(')) || !beforeWord.endsWith(prefix, Qt::CaseInsensitive))
                continue;
            // The prefix must start a word: "const(" matches, "myconst(" does not.
            const qsizetype at = beforeWord.size() - prefix.size();
            if (at > 0 && isWordChar(beforeWord.at(at - 1)))
                continue;
            QStringList words;
            for (QString w : model.words) {
                w = w.trimmed();
                if (w.endsWith(QLatin1Char(')')))
                    w.chop(1);
                words << w;
            }
            request.words = sortedWords(words);
            request.start = block.position() + wordStart;
            return request;
        }
    }

    // Trigger names, from the second letter of a word in an expression.
    const bool expression = paramType.startsWith(QLatin1String("exp")) ||
                            (m_syntax->isTypedSection(m_fileType, header) && isBuiltInExpressionKey(line.key));
    if (expression && word.size() >= 2 && word.at(0).isLetter() && !word.contains(QLatin1Char('.')) &&
        (wordStart == 0 || text.at(wordStart - 1) != QLatin1Char('.'))) {
        QStringList names;
        for (const SyntaxTrigger& trigger : m_syntax->triggers()) {
            if (SyntaxDatabase::availableIn(trigger.minver, m_version))
                names << QString(trigger.name).remove(QLatin1Char('*'));
        }
        request.words = sortedWords(names);
        request.start = block.position() + wordStart;
        request.docKind = QStringLiteral("trigger");
    }
    return request;
}

} // namespace OFS
