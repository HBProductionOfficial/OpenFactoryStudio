#include "engines/mugen/Zss.h"
#include "engines/mugen/runtime/CharacterData.h"

#include "core/code/Suggestions.h"
#include "core/syntax/SyntaxDatabase.h"
#include "engines/mugen/MugenSyntax.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <functional>

namespace OFS::Mugen::Zss {

namespace {

// The texts of the syntax checks of CNS, shared with it.
struct SyntaxValidatorTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::SyntaxValidatorTexts)
};

struct Token
{
    enum class Kind
    {
        Word,
        Variable,
        Number,
        String,
        Symbol
    };
    Kind kind = Kind::Symbol;
    int line = 0;
    int start = 0; // in the line
    int length = 0;
    QString text;
};

bool isWordChar(QChar c)
{
    return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('.');
}

QList<Token> tokenize(const QString& text)
{
    static const QSet<QString> pairs{QStringLiteral(":="), QStringLiteral("!="), QStringLiteral("<="),
                                     QStringLiteral(">="), QStringLiteral("&&"), QStringLiteral("||"),
                                     QStringLiteral("^^"), QStringLiteral("**")};
    QList<Token> tokens;
    int line = 0;
    int lineStart = 0;
    const int n = int(text.size());
    for (int i = 0; i < n;) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('\n')) {
            ++line;
            lineStart = ++i;
            continue;
        }
        if (c.isSpace()) {
            ++i;
            continue;
        }
        if (c == QLatin1Char('#')) {
            while (i < n && text.at(i) != QLatin1Char('\n'))
                ++i;
            continue;
        }
        Token token;
        token.line = line;
        token.start = i - lineStart;
        int end = i + 1;
        if (c == QLatin1Char('"')) {
            while (end < n && text.at(end) != QLatin1Char('"') && text.at(end) != QLatin1Char('\n'))
                ++end;
            if (end < n && text.at(end) == QLatin1Char('"'))
                ++end;
            token.kind = Token::Kind::String;
        } else if (c.isLetter() || c == QLatin1Char('_') || c == QLatin1Char('$')) {
            while (end < n && isWordChar(text.at(end)))
                ++end;
            token.kind = c == QLatin1Char('$') ? Token::Kind::Variable : Token::Kind::Word;
        } else if (c.isDigit() || (c == QLatin1Char('.') && i + 1 < n && text.at(i + 1).isDigit())) {
            while (end < n && (text.at(end).isLetterOrNumber() || text.at(end) == QLatin1Char('.')))
                ++end;
            token.kind = Token::Kind::Number;
        } else {
            if (end < n && pairs.contains(text.mid(i, 2)))
                ++end;
            token.kind = Token::Kind::Symbol;
        }
        token.length = end - i;
        token.text = text.mid(i, token.length);
        tokens << token;
        i = end;
    }
    return tokens;
}

class Parser
{
public:
    Parser(const QString& text, const QList<Token>& tokens)
        : m_lines(text.split(QLatin1Char('\n')))
        , m_tokens(tokens)
    {}

    Script run();

private:
    bool symbol(int k, const char* text) const
    {
        return k < m_tokens.size() && m_tokens.at(k).kind == Token::Kind::Symbol &&
               m_tokens.at(k).text == QLatin1String(text);
    }
    bool isWord(int k) const { return k < m_tokens.size() && m_tokens.at(k).kind == Token::Kind::Word; }
    // Like the engine, it ends whatever came before, so an unclosed brace doesn't take the rest of the file with it.
    bool headerStart(int k) const
    {
        if (!symbol(k, "[") || !isWord(k + 1) || (k > 0 && m_tokens.at(k - 1).line == m_tokens.at(k).line))
            return false;
        const QString& word = m_tokens.at(k + 1).text;
        return word.compare(QLatin1String("StateDef"), Qt::CaseInsensitive) == 0 ||
               word.compare(QLatin1String("Function"), Qt::CaseInsensitive) == 0;
    }

    // The first token from `from` where stop() holds outside parentheses and brackets, or the end.
    int scanTo(int from, const std::function<bool(int)>& stop) const;
    int matching(int open) const; // the ")" of the "(" at open
    QList<Span> spansOf(int from, int to) const;
    QString textOf(int from, int to) const;
    Param param(int key, int valueEnd) const;
    int header(int at);
    int controller(int at);
    void expression(int from, int to, Expression::Kind kind);

    QStringList m_lines;
    const QList<Token>& m_tokens;
    Script m_script;
};

int Parser::scanTo(int from, const std::function<bool(int)>& stop) const
{
    int depth = 0;
    int k = from;
    for (; k < m_tokens.size(); ++k) {
        if ((depth == 0 && stop(k)) || headerStart(k))
            return k;
        if (symbol(k, "(") || symbol(k, "["))
            ++depth;
        else if ((symbol(k, ")") || symbol(k, "]")) && depth > 0)
            --depth;
    }
    return k;
}

int Parser::matching(int open) const
{
    return scanTo(open + 1, [this](int k) { return symbol(k, ")"); });
}

QList<Span> Parser::spansOf(int from, int to) const
{
    QList<Span> spans;
    for (int k = from; k < to && k < m_tokens.size(); ++k) {
        const Token& t = m_tokens.at(k);
        if (!spans.isEmpty() && spans.last().line == t.line) {
            spans.last().length = t.start + t.length - spans.last().start;
            continue;
        }
        spans << Span{t.line, t.start, t.length};
    }
    return spans;
}

QString Parser::textOf(int from, int to) const
{
    QStringList parts;
    for (const Span& span : spansOf(from, to))
        parts << m_lines.value(span.line).mid(span.start, span.length);
    return parts.join(QLatin1Char(' '));
}

Param Parser::param(int key, int valueEnd) const
{
    Param p;
    const Token& t = m_tokens.at(key);
    p.key = t.text;
    p.keySpan = Span{t.line, t.start, t.length};
    p.value = textOf(key + 2, valueEnd);
    p.valueSpans = spansOf(key + 2, valueEnd);
    return p;
}

int Parser::header(int at)
{
    const int close = scanTo(at + 1, [this](int k) { return symbol(k, "]"); });
    Header h;
    h.line = m_tokens.at(at).line;
    if (isWord(at + 1) && at + 1 < close) {
        const Token& word = m_tokens.at(at + 1);
        h.word = Span{word.line, word.start, word.length};
        if (word.text.compare(QLatin1String("StateDef"), Qt::CaseInsensitive) == 0)
            h.kind = Header::Kind::StateDef;
        else if (word.text.compare(QLatin1String("Function"), Qt::CaseInsensitive) == 0)
            h.kind = Header::Kind::Function;
    }
    if (h.kind == Header::Kind::StateDef) {
        auto separator = [this, close](int k) {
            return k >= close || symbol(k, ";");
        };
        int k = scanTo(at + 2, separator);
        h.id = textOf(at + 2, k);
        if (const QList<Span> spans = spansOf(at + 2, k); !spans.isEmpty())
            h.idSpan = spans.first();
        while (k < close) {
            ++k;
            const int end = scanTo(k, separator);
            if (isWord(k) && symbol(k + 1, ":") && k + 1 < end)
                h.params << param(k, end);
            k = end;
        }
    } else if (h.kind == Header::Kind::Function && isWord(at + 2) && at + 2 < close) {
        const Token& name = m_tokens.at(at + 2);
        h.id = name.text;
        h.idSpan = Span{name.line, name.start, name.length};
        if (symbol(at + 3, "(")) {
            const int end = matching(at + 3);
            for (int k = at + 4; k < end; ++k) {
                if (isWord(k))
                    h.arguments << m_tokens.at(k).text;
            }
        }
    }
    m_script.headers << h;
    return symbol(close, "]") ? close + 1 : close;
}

int Parser::controller(int at)
{
    Controller c;
    const Token& name = m_tokens.at(at);
    c.name = name.text;
    c.nameSpan = Span{name.line, name.start, name.length};
    c.header = int(m_script.headers.size()) - 1;
    auto separator = [this](int k) {
        return symbol(k, ";") || symbol(k, "}");
    };
    int k = at + 2;
    while (k < m_tokens.size() && !symbol(k, "}") && !headerStart(k)) {
        if (symbol(k, ";")) {
            ++k;
            continue;
        }
        const int end = scanTo(k, separator);
        if (isWord(k) && symbol(k + 1, ":") && k + 1 < end)
            c.params << param(k, end);
        k = std::max(end, k + 1);
    }
    m_script.controllers << c;
    return symbol(k, "}") ? k + 1 : k;
}

void Parser::expression(int from, int to, Expression::Kind kind)
{
    Expression e;
    e.kind = kind;
    e.spans = spansOf(from, to);
    if (!e.spans.isEmpty())
        m_script.expressions << e;
}

Script Parser::run()
{
    auto statementEnd = [this](int k) {
        return symbol(k, ";") || symbol(k, "{") || symbol(k, "}");
    };
    auto blockStart = [this](int k) {
        return symbol(k, "{") || symbol(k, ";") || symbol(k, "}");
    };
    int i = 0;
    while (i < m_tokens.size()) {
        if (symbol(i, "[")) {
            i = header(i);
            continue;
        }
        if (symbol(i, "{") || symbol(i, "}") || symbol(i, ";")) {
            ++i;
            continue;
        }
        const QString word = isWord(i) ? m_tokens.at(i).text.toLower() : QString();
        if (word == QLatin1String("if") || word == QLatin1String("while") || word == QLatin1String("switch") ||
            word == QLatin1String("for")) {
            // A for head has semicolons of its own, and may declare its variable: "for i = 0; 10; 1 {".
            const bool loop = word == QLatin1String("for");
            const int end = loop ? scanTo(i + 1, [this](int k) { return symbol(k, "{") || symbol(k, "}"); })
                                 : scanTo(i + 1, blockStart);
            int from = i + 1;
            if (loop && isWord(from) && symbol(from + 1, "=") && from + 1 < end) {
                const Token& name = m_tokens.at(from);
                m_script.declarations << Span{name.line, name.start, name.length};
                from += 2;
            }
            expression(from, end, loop ? Expression::Kind::Loop : Expression::Kind::Condition);
            i = end;
            continue;
        }
        if (word == QLatin1String("case")) {
            const int end = scanTo(i + 1, [this](int k) { return symbol(k, ":") || symbol(k, "{") || symbol(k, "}"); });
            expression(i + 1, end, Expression::Kind::Case);
            i = symbol(end, ":") ? end + 1 : end;
            continue;
        }
        if (word == QLatin1String("default")) {
            i += symbol(i + 1, ":") ? 2 : 1;
            continue;
        }
        if (word == QLatin1String("else") || word == QLatin1String("ignorehitpause") ||
            word == QLatin1String("break") || word == QLatin1String("continue")) {
            ++i;
            continue;
        }
        if (word == QLatin1String("persistent")) {
            if (!symbol(i + 1, "(")) {
                ++i;
                continue;
            }
            const int close = matching(i + 1);
            expression(i + 2, close, Expression::Kind::Condition);
            i = symbol(close, ")") ? close + 1 : close;
            continue;
        }
        if (word == QLatin1String("call")) {
            if (!isWord(i + 1)) {
                ++i;
                continue;
            }
            const Token& name = m_tokens.at(i + 1);
            m_script.calls << Span{name.line, name.start, name.length};
            if (!symbol(i + 2, "(")) {
                i += 2;
                continue;
            }
            const int close = matching(i + 2);
            expression(i + 3, close, Expression::Kind::Values);
            i = symbol(close, ")") ? close + 1 : close;
            continue;
        }
        if (word == QLatin1String("let")) {
            const int equals =
                scanTo(i + 1, [this, &statementEnd](int k) { return symbol(k, "=") || statementEnd(k); });
            const int end = scanTo(equals, statementEnd);
            int names = 0;
            for (int k = i + 1; k < equals; ++k) {
                if (isWord(k)) {
                    const Token& name = m_tokens.at(k);
                    m_script.declarations << Span{name.line, name.start, name.length};
                    ++names;
                }
            }
            bool arguments = false;
            int value = equals + 1;
            int valueEnd = end;
            if (symbol(equals, "=") && isWord(value) &&
                m_tokens.at(value).text.compare(QLatin1String("call"), Qt::CaseInsensitive) == 0 && isWord(value + 1) &&
                value + 1 < end) {
                const Token& name = m_tokens.at(value + 1);
                m_script.calls << Span{name.line, name.start, name.length};
                value += 2;
                if (symbol(value, "(")) {
                    valueEnd = std::min(matching(value), end);
                    ++value;
                } else {
                    valueEnd = value;
                }
                arguments = true;
            }
            if (symbol(equals, "="))
                expression(value, valueEnd,
                           arguments || names > 1 ? Expression::Kind::Values : Expression::Kind::Assignment);
            i = end;
            continue;
        }
        if (!word.isEmpty() && symbol(i + 1, "{")) {
            i = controller(i);
            continue;
        }
        const int end = scanTo(i, statementEnd);
        expression(i, end, Expression::Kind::Assignment);
        i = std::max(end, i + 1);
    }
    return m_script;
}

} // namespace

bool isKeyword(const QString& word)
{
    static const QSet<QString> keywords{
        QStringLiteral("if"),
        QStringLiteral("else"),
        QStringLiteral("switch"),
        QStringLiteral("case"),
        QStringLiteral("default"),
        QStringLiteral("for"),
        QStringLiteral("while"),
        QStringLiteral("break"),
        QStringLiteral("continue"),
        QStringLiteral("let"),
        QStringLiteral("call"),
        QStringLiteral("persistent"),
        QStringLiteral("ignorehitpause"),
    };
    return keywords.contains(word.toLower());
}

bool isZss(const QString& text)
{
    return Runtime::isZssText(text);
}

Script parse(const QString& text)
{
    const QList<Token> tokens = tokenize(text);
    Script script = Parser(text, tokens).run();
    for (const Token& token : tokens) {
        if (token.kind == Token::Kind::Variable && token.length > 1)
            script.variables << Span{token.line, token.start + 1, token.length - 1};
    }
    return script;
}

QString fromCnsController(const QString& cns)
{
    static const QRegularExpression keyValue(QStringLiteral("^\\s*([\\w.]+)\\s*=\\s*(.*?)\\s*$"));
    struct Line
    {
        QString code;
        QString comment;
    };
    static const QRegularExpression statedefHeader(QStringLiteral("^\\[\\s*statedef\\s+([^\\]]*)\\]"),
                                                   QRegularExpression::CaseInsensitiveOption);
    QStringList head;
    QString name;
    QString statedef; // the number of a [Statedef] template, which becomes a [StateDef 0; ...] header
    QList<Line> body;
    for (QString line : cns.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        if (line.startsWith(QLatin1Char('['))) {
            if (const QRegularExpressionMatch s = statedefHeader.match(line); s.hasMatch())
                statedef = s.captured(1).trimmed();
            continue;
        }
        const bool commented = line.startsWith(QLatin1Char(';'));
        QString code = commented ? line.mid(1) : line;
        QString comment;
        if (const qsizetype semicolon = code.indexOf(QLatin1Char(';')); semicolon >= 0) {
            comment = code.mid(semicolon + 1).trimmed();
            code = code.left(semicolon);
        }
        const QRegularExpressionMatch m = keyValue.match(code);
        if (!m.hasMatch()) {
            const QString text = QStringLiteral("# ") + line.mid(commented ? 1 : 0).trimmed();
            if (name.isEmpty() && statedef.isEmpty())
                head << text;
            else
                body << Line{text, {}};
            continue;
        }
        const QString key = m.captured(1);
        const QString lower = key.toLower();
        if (lower == QLatin1String("type") && statedef.isEmpty()) {
            name = m.captured(2);
            continue;
        }
        if (lower.startsWith(QLatin1String("trigger")) || lower == QLatin1String("persistent") ||
            (lower == QLatin1String("ignorehitpause") &&
             name.compare(QLatin1String("Explod"), Qt::CaseInsensitive) != 0))
            continue;
        body << Line{(commented ? QStringLiteral("# ") : QString()) + key + QStringLiteral(": ") + m.captured(2) +
                         QLatin1Char(';'),
                     comment};
    }
    if (name.isEmpty() && statedef.isEmpty())
        return cns;
    // posAdd{...}, the way Ikemen GO's own files write them.
    if (!name.isEmpty())
        name[0] = name.at(0).toLower();
    qsizetype width = 0;
    for (const Line& line : std::as_const(body)) {
        if (!line.comment.isEmpty())
            width = std::max(width, line.code.size());
    }
    QStringList out = head;
    out << (statedef.isEmpty() ? name + QLatin1Char('{') : QStringLiteral("[StateDef %1;").arg(statedef));
    for (const Line& line : std::as_const(body)) {
        QString text = QStringLiteral("    ") + line.code;
        if (!line.comment.isEmpty())
            text += QString(width - line.code.size() + 2, QLatin1Char(' ')) + QStringLiteral("# ") + line.comment;
        out << text;
    }
    out << (statedef.isEmpty() ? QStringLiteral("}") : QStringLiteral("]"));
    return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

namespace {

// A ZSS text written as CNS, so the CNS checks can run on it.
class CnsCopy
{
public:
    CnsCopy(const QStringList& lines, const SyntaxDatabase& syntax)
        : m_lines(lines)
        , m_syntax(syntax)
    {}

    void pinned(const QString& line, const Span& at)
    {
        Origin o;
        o.key = at;
        o.pinned = true;
        add(line, o);
    }
    void plain(const QString& line) { add(line, Origin{}); }
    void keyValue(const QString& key, const Span& keySpan, const QList<Span>& valueSpans)
    {
        Origin o;
        o.key = keySpan;
        o.value = valueSpans.value(0);
        o.valueStart = int(key.size()) + 3;
        add(key + QStringLiteral(" = ") + withoutPrefix(text(valueSpans)), o);
    }

    // Ikemen GO takes an expression after a prefix, like "F(60 + $n)", where M.U.G.E.N only takes a number.
    QString withoutPrefix(QString value) const
    {
        static const QRegularExpression prefix(QStringLiteral("^(\\s*)([A-Z]{1,4})(?=\\s+\\S|\\()"));
        const QRegularExpressionMatch m = prefix.match(value);
        if (m.hasMatch() && !m_syntax.trigger(m.captured(2)))
            value.replace(m.capturedStart(2), m.capturedLength(2), QString(m.capturedLength(2), QLatin1Char(' ')));
        return value;
    }
    void trigger(const QString& value, const Span& first, int from)
    {
        Origin o;
        o.key = first;
        o.value = Span{first.line, first.start + from, int(value.size())};
        o.valueStart = 11; // "trigger1 = "
        add(QStringLiteral("trigger1 = ") + value, o);
    }

    // The text of spans with $name made a number of the same length, which CNS takes anywhere a value goes.
    QString text(const QList<Span>& spans) const
    {
        static const QRegularExpression variable(QStringLiteral("\\$\\w*"));
        QStringList parts;
        for (const Span& span : spans) {
            QString part = m_lines.value(span.line).mid(span.start, span.length);
            for (auto it = variable.globalMatch(part); it.hasNext();) {
                const QRegularExpressionMatch m = it.next();
                part.replace(m.capturedStart(), m.capturedLength(), QString(m.capturedLength(), QLatin1Char('0')));
            }
            parts << part;
        }
        return parts.join(QLatin1Char(' '));
    }

    QString cns() const { return m_cns.join(QLatin1Char('\n')); }

    // A message of the CNS checks at its place in the ZSS text, or false for the lines made up here.
    bool place(Issue& issue) const
    {
        if (issue.line < 0 || issue.line >= m_origins.size())
            return false;
        const Origin& o = m_origins.at(issue.line);
        if (o.pinned) {
            issue.line = o.key.line;
            issue.column = o.key.start;
            issue.length = o.key.length;
            return o.key.line >= 0;
        }
        if (issue.column >= o.valueStart && o.value.line >= 0) {
            issue.line = o.value.line;
            issue.column = o.value.start + issue.column - o.valueStart;
        } else if (o.key.line >= 0) {
            issue.line = o.key.line;
            issue.column = o.key.start + std::min(issue.column, o.key.length);
            issue.length = std::min(issue.length, o.key.length);
        } else {
            return false;
        }
        const int size = int(m_lines.value(issue.line).size());
        issue.column = std::clamp(issue.column, 0, size);
        issue.length = std::clamp(issue.length, 0, size - issue.column);
        return true;
    }

private:
    struct Origin
    {
        Span key;
        Span value;
        int valueStart = 0;
        bool pinned = false;
    };
    void add(const QString& line, const Origin& origin)
    {
        m_cns << line;
        m_origins << origin;
    }

    const QStringList& m_lines;
    const SyntaxDatabase& m_syntax;
    QStringList m_cns;
    QList<Origin> m_origins;
};

// The comma of a redirection ("enemy, Life") doesn't separate.
QList<std::pair<int, int>> parts(const QString& text, QChar separator, const QStringList& redirections)
{
    static const QRegularExpression before(QStringLiteral("(\\w+)\\s*(?:\\([^()]*\\))?\\s*$"));
    QList<std::pair<int, int>> out;
    int depth = 0;
    bool quoted = false;
    int from = 0;
    for (int i = 0; i <= text.size(); ++i) {
        const QChar c = i < text.size() ? text.at(i) : separator;
        if (c == QLatin1Char('"'))
            quoted = !quoted;
        if (quoted)
            continue;
        if (c == QLatin1Char('(') || c == QLatin1Char('['))
            ++depth;
        else if ((c == QLatin1Char(')') || c == QLatin1Char(']')) && depth > 0)
            --depth;
        else if (c == separator && depth == 0) {
            if (c == QLatin1Char(',') && i < text.size()) {
                const QRegularExpressionMatch m = before.match(text.left(i));
                if (m.hasMatch() && redirections.contains(m.captured(1), Qt::CaseInsensitive))
                    continue;
            }
            out << std::pair{from, i};
            from = i + 1;
        }
    }
    return out;
}

} // namespace

IssueList validate(const SyntaxDatabase& syntax, const QString& text, const QString& version)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    const Script script = parse(text);
    CnsCopy copy(lines, syntax);
    QStringList redirections{QStringLiteral("parent"),    QStringLiteral("root"),     QStringLiteral("helper"),
                             QStringLiteral("target"),    QStringLiteral("partner"),  QStringLiteral("enemy"),
                             QStringLiteral("enemynear"), QStringLiteral("playerid"), QStringLiteral("p2")};
    redirections += syntax.redirectNames();

    auto headerOf = [&script](int line) {
        int index = -1;
        for (int h = 0; h < script.headers.size() && script.headers.at(h).line <= line; ++h)
            index = h;
        return index;
    };
    for (int h = -1; h < script.headers.size(); ++h) {
        const Header* header = h >= 0 ? &script.headers.at(h) : nullptr;
        bool started = false;
        auto start = [&] {
            if (started)
                return;
            started = true;
            bool numbered = false;
            const int number = header && header->kind == Header::Kind::StateDef ? header->id.toInt(&numbered) : 0;
            copy.plain(QStringLiteral("[Statedef %1]").arg(numbered ? number : 0));
            if (header && header->kind == Header::Kind::StateDef) {
                for (const Param& param : header->params)
                    copy.keyValue(param.key, param.keySpan, param.valueSpans);
            }
        };
        if (header)
            start();
        for (const Controller& controller : script.controllers) {
            if (controller.header != h)
                continue;
            start();
            copy.pinned(QStringLiteral("[State 0, zss]"), controller.nameSpan);
            copy.keyValue(QStringLiteral("type"), controller.nameSpan, {controller.nameSpan});
            copy.plain(QStringLiteral("trigger1 = 1"));
            for (const Param& param : controller.params)
                copy.keyValue(param.key, param.keySpan, param.valueSpans);
        }
        bool holder = false;
        for (const Expression& expression : script.expressions) {
            if (headerOf(expression.spans.first().line) != h)
                continue;
            start();
            if (!holder) {
                holder = true;
                copy.plain(QStringLiteral("[State 0, zss]"));
                // Not Null: the checks leave a Null's triggers alone.
                copy.plain(QStringLiteral("type = Turn"));
            }
            const QString value = copy.text(expression.spans);
            const QChar separator =
                expression.kind == Expression::Kind::Values ? QLatin1Char(',')
                : expression.kind == Expression::Kind::Case || expression.kind == Expression::Kind::Loop
                    ? QLatin1Char(';')
                    : QChar();
            if (separator.isNull()) {
                copy.trigger(value, expression.spans.first(), 0);
                continue;
            }
            for (const auto& [from, to] : parts(value, separator, redirections)) {
                const QString part = value.mid(from, to - from);
                if (!part.trimmed().isEmpty())
                    copy.trigger(part, expression.spans.first(), from);
            }
        }
    }

    IssueList issues;
    for (Issue issue : validateMugenCode(syntax, QStringLiteral("state"), version, copy.cns())) {
        // Ikemen GO still reads what M.U.G.E.N deprecated.
        if (issue.severity != Issue::Severity::Deprecation && copy.place(issue))
            issues << issue;
    }

    for (int h = -1; h < script.headers.size(); ++h) {
        QSet<QString> declared;
        if (h >= 0) {
            for (const QString& argument : script.headers.at(h).arguments)
                declared.insert(argument.toLower());
        }
        for (const Span& name : script.declarations) {
            if (headerOf(name.line) == h)
                declared.insert(lines.value(name.line).mid(name.start, name.length).toLower());
        }
        for (const Span& use : script.variables) {
            const QString name = lines.value(use.line).mid(use.start, use.length);
            if (headerOf(use.line) != h || declared.contains(name.toLower()))
                continue;
            Issue issue;
            issue.severity = Issue::Severity::Warning;
            issue.line = use.line;
            issue.column = use.start - 1;
            issue.length = use.length + 1;
            issue.message = SyntaxValidatorTexts::tr("Local variable '$%1' isn't declared with let").arg(name);
            const QStringList names(declared.cbegin(), declared.cend());
            issue.fix = closestName(name, names).isEmpty() ? QString() : QLatin1Char('$') + closestName(name, names);
            issues << issue;
        }
    }
    std::stable_sort(issues.begin(), issues.end(), [](const Issue& a, const Issue& b) {
        return a.line != b.line ? a.line < b.line : a.column < b.column;
    });
    return issues;
}

} // namespace OFS::Mugen::Zss
