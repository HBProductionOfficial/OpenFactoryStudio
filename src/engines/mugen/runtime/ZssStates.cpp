#include "engines/mugen/runtime/CharacterData.h"

#include <QRegularExpression>

#include <climits>

namespace OFS::Mugen::Runtime {

namespace {

class Scanner
{
public:
    explicit Scanner(const QString& text)
        : m_text(text)
    {}

    // Words in lower case. Empty at the end of the text.
    QString next()
    {
        skip();
        m_tokenLine = m_line;
        if (m_pos >= m_text.size())
            return {};
        const QChar c = m_text.at(m_pos);
        if (isWordChar(c)) {
            const qsizetype start = m_pos;
            while (m_pos < m_text.size() && isWordChar(m_text.at(m_pos)))
                ++m_pos;
            return m_text.mid(start, m_pos - start).toLower();
        }
        if (c == QLatin1Char('"')) {
            const qsizetype end = m_text.indexOf(QLatin1Char('"'), m_pos + 1);
            const qsizetype stop = end < 0 ? m_text.size() : end + 1;
            const QString s = m_text.mid(m_pos, stop - m_pos);
            countLines(m_pos, stop);
            m_pos = stop;
            return s;
        }
        ++m_pos;
        if (c == QLatin1Char(':') && m_pos < m_text.size() && m_text.at(m_pos) == QLatin1Char('=')) {
            ++m_pos;
            return QStringLiteral(":=");
        }
        return QString(c);
    }

    QString peek()
    {
        const qsizetype pos = m_pos;
        const int line = m_line;
        const int tokenLine = m_tokenLine;
        const QString token = next();
        m_pos = pos;
        m_line = line;
        m_tokenLine = tokenLine;
        return token;
    }

    void skipToSection()
    {
        while (m_pos < m_text.size()) {
            qsizetype lineEnd = m_text.indexOf(QLatin1Char('\n'), m_pos);
            if (lineEnd < 0)
                lineEnd = m_text.size();
            if (QStringView(m_text).mid(m_pos, lineEnd - m_pos).trimmed().startsWith(QLatin1Char('[')))
                return;
            m_pos = lineEnd < m_text.size() ? lineEnd + 1 : lineEnd;
            ++m_line;
        }
    }

    // The line (from 0) of the last token or sentence.
    int line() const { return m_tokenLine; }

    // Up to the next ; : { or } outside strings (or ] with header), which it consumes and gives in stop.
    QString sentence(QChar* stop, bool header = false)
    {
        skip();
        m_tokenLine = m_line;
        QString out;
        *stop = QChar();
        while (m_pos < m_text.size()) {
            const QChar c = m_text.at(m_pos);
            if (c == QLatin1Char('"')) {
                const qsizetype end = m_text.indexOf(QLatin1Char('"'), m_pos + 1);
                const qsizetype stopAt = end < 0 ? m_text.size() : end + 1;
                out += m_text.mid(m_pos, stopAt - m_pos);
                countLines(m_pos, stopAt);
                m_pos = stopAt;
                continue;
            }
            if (c == QLatin1Char('#')) {
                while (m_pos < m_text.size() && m_text.at(m_pos) != QLatin1Char('\n'))
                    ++m_pos;
                continue;
            }
            if (c == QLatin1Char(':') && m_pos + 1 < m_text.size() && m_text.at(m_pos + 1) == QLatin1Char('=')) {
                out += QStringLiteral(":=");
                m_pos += 2;
                continue;
            }
            if (c == QLatin1Char(';') || c == QLatin1Char(':') || c == QLatin1Char('{') || c == QLatin1Char('}') ||
                (header && c == QLatin1Char(']'))) {
                *stop = c;
                ++m_pos;
                break;
            }
            if (c == QLatin1Char('\n')) {
                ++m_line;
                out += QLatin1Char(' ');
            } else {
                out += c;
            }
            ++m_pos;
        }
        return out.trimmed();
    }

private:
    static bool isWordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('.'); }

    void skip()
    {
        while (m_pos < m_text.size()) {
            const QChar c = m_text.at(m_pos);
            if (c == QLatin1Char('\n')) {
                ++m_line;
                ++m_pos;
            } else if (c.isSpace()) {
                ++m_pos;
            } else if (c == QLatin1Char('#')) {
                while (m_pos < m_text.size() && m_text.at(m_pos) != QLatin1Char('\n'))
                    ++m_pos;
            } else {
                break;
            }
        }
    }

    void countLines(qsizetype from, qsizetype to)
    {
        for (qsizetype i = from; i < to; ++i) {
            if (m_text.at(i) == QLatin1Char('\n'))
                ++m_line;
        }
    }

    const QString& m_text;
    qsizetype m_pos = 0;
    int m_line = 0;
    int m_tokenLine = 0;
};

struct Failure
{
    int line = 0;
    QString message;
};

bool isName(const QString& word)
{
    static const QRegularExpression name(QStringLiteral("^[a-z_][a-z0-9_]*$"));
    return name.match(word).hasMatch();
}

} // namespace

bool isZssText(const QString& text)
{
    // Statements that may have an "=" go first, then "key = value", which also covers "persistent = 0".
    static const QRegularExpression flow(QStringLiteral("^(?:if|else|switch|for|while|let|call)\\b"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression keyValue(QStringLiteral("^[\\w.]+\\s*(?:\\([^)]*\\))?\\s*="));
    static const QRegularExpression statement(
        QStringLiteral("^(?:persistent|ignorehitpause)\\b|^[A-Za-z_][\\w.]*\\s*\\{|\\{\\s*$|^\\}|:="),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression function(QStringLiteral("^function\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression statedef(QStringLiteral("^statedef\\b"), QRegularExpression::CaseInsensitiveOption);
    for (QStringView line : QStringView(text).split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char(';')))
            continue;
        if (line.startsWith(QLatin1Char('#')))
            return true;
        if (line.startsWith(QLatin1Char('['))) {
            qsizetype close = line.indexOf(QLatin1Char(']'));
            const QStringView inner = line.mid(1, close < 0 ? -1 : close - 1).trimmed();
            if (inner.contains(QLatin1Char(';')) || function.matchView(inner).hasMatch())
                return true;
            if (statedef.matchView(inner).hasMatch())
                continue;
            return false;
        }
        if (flow.matchView(line).hasMatch())
            return true;
        if (keyValue.matchView(line).hasMatch())
            return false;
        if (statement.matchView(line).hasMatch())
            return true;
    }
    return false;
}

// A mistake stops the file there, as it does in Ikemen GO.
class ZssReader
{
public:
    ZssReader(CharacterData& data, const QString& text, const QString& file)
        : m_data(data)
        , m_scan(text)
        , m_file(file)
    {}

    struct Scope
    {
        LocalNames names;
        int variables = 0;
        int* persistents = nullptr; // none in a function
        bool loop = false;
        bool hitPause = false;
    };

    void read(QMap<int, StateDef>& states, QHash<QString, ZssFunction>& functions)
    {
        try {
            for (QString token = m_scan.next(); !token.isEmpty(); token = m_scan.next()) {
                if (token != QLatin1String("["))
                    fail(QStringLiteral("'[' expected, not '%1'").arg(token));
                const QString kind = m_scan.next();
                if (kind == QLatin1String("statedef"))
                    readState(states);
                else if (kind == QLatin1String("function"))
                    readFunction(functions);
                else
                    fail(QStringLiteral("unknown section [%1]").arg(kind));
            }
        } catch (const Failure& failure) {
            m_data.m_issues << LoadIssue{m_file, failure.line, failure.message};
        }
    }

private:
    [[noreturn]] void fail(const QString& message) { throw Failure{m_scan.line(), message}; }

    void expect(const char* token)
    {
        const QString got = m_scan.next();
        if (got != QLatin1String(token))
            fail(got.isEmpty() ? QStringLiteral("'%1' expected").arg(QLatin1String(token))
                               : QStringLiteral("'%1' expected, not '%2'").arg(QLatin1String(token), got));
    }

    int declare(Scope& scope, const QString& name)
    {
        if (name == QLatin1String("_"))
            return -1;
        if (!isName(name))
            fail(QStringLiteral("'%1' is not a name for a variable").arg(name));
        if (!scope.names.contains(name)) {
            if (scope.variables >= 256)
                fail(QStringLiteral("more than 256 local variables"));
            scope.names.insert(name, scope.variables++);
        }
        return scope.names.value(name);
    }

    Expr compile(const QString& text, const Scope& scope, int line)
    {
        QString error;
        Expr expr = Expr::compile(text, &error, &scope.names);
        if (!error.isEmpty())
            m_data.m_issues << LoadIssue{m_file, line, error};
        return expr;
    }

    std::shared_ptr<const Controller> marker(int line, const QString& type = QString()) const
    {
        auto c = std::make_shared<Controller>();
        c->file = m_file;
        c->line = line;
        c->type = type;
        return c;
    }

    void readState(QMap<int, StateDef>& states)
    {
        StateDef def;
        def.file = m_file;
        def.line = m_scan.line();
        QChar stop;
        const QString id = m_scan.sentence(&stop, true);
        bool ok = false;
        def.number = id.toInt(&ok);
        // Ikemen GO's [StateDef +1] runs after the current state each frame.
        if (!ok || id.startsWith(QLatin1Char('+'))) {
            // The rest of the file still loads.
            m_data.m_issues << LoadIssue{
                m_file, def.line,
                QStringLiteral("the emulator only runs states with a number, not [StateDef %1]").arg(id)};
            m_scan.skipToSection();
            return;
        }
        while (stop == QLatin1Char(';')) {
            const QString key = m_scan.next();
            if (key == QLatin1String("]")) {
                stop = QLatin1Char(']');
                break;
            }
            expect(":");
            const int line = m_scan.line();
            const QString value = m_scan.sentence(&stop, true);
            const bool letters =
                key == QLatin1String("type") || key == QLatin1String("movetype") || key == QLatin1String("physics");
            def.params.insert(key, letters ? Param{value, {}, line, QChar(), QString()}
                                           : m_data.compileParam(value, line, m_file, true));
        }
        if (stop != QLatin1Char(']'))
            fail(QStringLiteral("']' expected"));
        Scope scope;
        scope.persistents = &def.zssPersistents;
        auto body = std::make_shared<ZssBlock>();
        readStatements(*body, scope, true);
        def.zss = std::move(body);
        def.zssVariables = scope.variables;
        if (!states.contains(def.number))
            states.insert(def.number, def);
    }

    void readFunction(QHash<QString, ZssFunction>& functions)
    {
        ZssFunction function;
        function.file = m_file;
        function.line = m_scan.line();
        const QString name = m_scan.next();
        if (!isName(name))
            fail(QStringLiteral("'%1' is not a name for a function").arg(name));
        expect("(");
        Scope scope;
        // Functions run in a hit pause, as the call already checked.
        scope.hitPause = true;
        auto names = [&](const char* end) {
            int count = 0;
            QString token = m_scan.next();
            while (token != QLatin1String(end)) {
                if (token == QLatin1String("_") || scope.names.contains(token))
                    fail(QStringLiteral("'%1' is not a name for an argument").arg(token));
                declare(scope, token);
                ++count;
                token = m_scan.next();
                if (token == QLatin1String(","))
                    token = m_scan.next();
                else if (token != QLatin1String(end))
                    fail(QStringLiteral("'%1' expected").arg(QLatin1String(end)));
            }
            return count;
        };
        function.arguments = names(")");
        function.returns = names("]");
        readStatements(function.body, scope, true);
        function.variables = scope.variables;
        if (!functions.contains(name))
            functions.insert(name, function);
    }

    // Statements until the next section ([), or the end of a block (} case default), which stays unread.
    void readStatements(ZssBlock& out, Scope& scope, bool root)
    {
        for (;;) {
            const QString token = m_scan.peek();
            if (token.isEmpty() || token == QLatin1String("[")) {
                if (!root)
                    fail(QStringLiteral("'}' expected"));
                return;
            }
            if (token == QLatin1String("}") || token == QLatin1String("case") || token == QLatin1String("default")) {
                if (root)
                    fail(QStringLiteral("unexpected '%1'").arg(token));
                return;
            }
            if (token == QLatin1String("if") || token == QLatin1String("for") || token == QLatin1String("while") ||
                token == QLatin1String("switch") || token == QLatin1String("persistent") ||
                token == QLatin1String("ignorehitpause")) {
                out.push_back(readBlock(scope, scope.hitPause));
            } else if (token == QLatin1String("call")) {
                m_scan.next();
                out.push_back(readCall(scope, {}));
            } else if (token == QLatin1String("break") || token == QLatin1String("continue")) {
                m_scan.next();
                if (!scope.loop)
                    fail(QStringLiteral("%1 can only be used inside a loop").arg(token));
                expect(";");
                ZssStatement s;
                s.kind = token == QLatin1String("break") ? ZssStatement::Kind::Break : ZssStatement::Kind::Continue;
                out.push_back(s);
            } else if (token == QLatin1String("let")) {
                m_scan.next();
                out.push_back(readLet(scope));
            } else {
                readControllerOrExpression(out, scope);
            }
        }
    }

    ZssStatement readCall(Scope& scope, std::vector<int> returns)
    {
        ZssStatement s;
        s.kind = ZssStatement::Kind::Call;
        s.function = m_scan.next();
        const int line = m_scan.line();
        s.controller = marker(line);
        expect("(");
        QChar stop;
        QString arguments = m_scan.sentence(&stop);
        if (stop != QLatin1Char(';') || !arguments.endsWith(QLatin1Char(')')))
            fail(QStringLiteral("a call ends with ');'"));
        arguments.chop(1);
        if (!arguments.trimmed().isEmpty()) {
            QString error;
            s.values = Expr::compileList(arguments, &error, &scope.names);
            if (!error.isEmpty())
                m_data.m_issues << LoadIssue{m_file, line, error};
        }
        s.variables = std::move(returns);
        return s;
    }

    ZssStatement readLet(Scope& scope)
    {
        QStringList names;
        for (;;) {
            names << m_scan.next();
            const QString token = m_scan.next();
            if (token == QLatin1String("="))
                break;
            if (token != QLatin1String(","))
                fail(QStringLiteral("'=' expected after the names of let"));
        }
        std::vector<int> variables;
        for (const QString& name : std::as_const(names))
            variables.push_back(declare(scope, name));
        if (m_scan.peek() == QLatin1String("call")) {
            m_scan.next();
            return readCall(scope, variables);
        }
        ZssStatement s;
        s.kind = ZssStatement::Kind::Let;
        const int line = m_scan.line();
        s.controller = marker(line);
        QChar stop;
        const QString values = m_scan.sentence(&stop);
        if (stop != QLatin1Char(';'))
            fail(QStringLiteral("';' expected after let"));
        if (variables.size() == 1) {
            s.values.push_back(compile(values, scope, line));
        } else {
            QString error;
            s.values = Expr::compileList(values, &error, &scope.names);
            if (!error.isEmpty() || s.values.size() != variables.size()) {
                m_data.m_issues << LoadIssue{
                    m_file, line, error.isEmpty() ? QStringLiteral("let needs one value for each name") : error};
                s.values.assign(variables.size(), Expr());
            }
        }
        s.variables = std::move(variables);
        return s;
    }

    void readControllerOrExpression(ZssBlock& out, Scope& scope)
    {
        const QString name = m_scan.next();
        const int line = m_scan.line();
        if (m_scan.peek() == QLatin1String("{")) {
            m_scan.next();
            auto c = std::make_shared<Controller>();
            c->type = name;
            c->label = name;
            c->file = m_file;
            c->line = line;
            c->ignoreHitPause = scope.hitPause;
            QChar stop;
            for (;;) {
                const QString key = m_scan.next();
                if (key == QLatin1String("}"))
                    break;
                if (key.isEmpty())
                    fail(QStringLiteral("'}' expected"));
                expect(":");
                const int valueLine = m_scan.line();
                const QString value = m_scan.sentence(&stop);
                c->params.insert(key, m_data.compileParam(value, valueLine, m_file, false, &scope.names));
                if (stop == QLatin1Char('}'))
                    break;
                if (stop != QLatin1Char(';'))
                    fail(QStringLiteral("';' expected"));
            }
            ZssStatement s;
            s.kind = ZssStatement::Kind::Controller;
            s.controller = c;
            out.push_back(s);
            return;
        }
        QChar stop;
        const QString rest = m_scan.sentence(&stop);
        const QString text =
            name == QLatin1String("$") ? QString(name + rest) : QString(name + QLatin1Char(' ') + rest);
        if (stop != QLatin1Char(';'))
            fail(QStringLiteral("';' expected"));
        if (!text.contains(QLatin1String(":=")))
            fail(QStringLiteral("an expression with an unused value"));
        ZssStatement s;
        s.kind = ZssStatement::Kind::Expression;
        s.controller = marker(line);
        s.expression = compile(text, scope, line);
        out.push_back(s);
    }

    ZssStatement readBlock(Scope& scope, bool inheritHitPause)
    {
        // Each level, else if included, takes room on the stack here and when it runs.
        struct Level
        {
            int& depth;
            ~Level() { --depth; }
        } level{++m_depth};
        if (m_depth > MaxNesting)
            fail(QStringLiteral("blocks inside blocks more than %1 deep").arg(MaxNesting));
        ZssStatement s;
        s.kind = ZssStatement::Kind::Block;
        s.runsInHitPause = s.statementsInHitPause = inheritHitPause;
        for (;;) {
            const QString token = m_scan.peek();
            if (token == QLatin1String("ignorehitpause")) {
                m_scan.next();
                s.runsInHitPause = s.statementsInHitPause = true;
            } else if (token == QLatin1String("persistent")) {
                m_scan.next();
                if (!scope.persistents)
                    fail(QStringLiteral("persistent cannot be used in a function"));
                if (s.persistentIndex >= 0)
                    fail(QStringLiteral("persistent twice"));
                expect("(");
                QString number = m_scan.next();
                if (number == QLatin1String("-"))
                    number += m_scan.next();
                bool ok = false;
                const int n = number.toInt(&ok);
                if (!ok)
                    fail(QStringLiteral("persistent needs a number"));
                expect(")");
                s.persistent = n <= 0 ? INT_MAX : n;
                s.persistentIndex = (*scope.persistents)++;
            } else {
                break;
            }
        }
        Scope inner = scope;
        const QString token = m_scan.next();
        s.controller = marker(m_scan.line());
        auto body = [&](Scope& in) {
            Scope nested = in;
            nested.hitPause = s.statementsInHitPause;
            readStatements(s.body, nested, false);
            // Variables declared inside belong to the whole state.
            scope.names = nested.names;
            scope.variables = nested.variables;
            expect("}");
        };
        if (token == QLatin1String("{")) {
            body(inner);
        } else if (token == QLatin1String("if")) {
            QChar stop;
            const QString condition = m_scan.sentence(&stop);
            if (stop != QLatin1Char('{'))
                fail(QStringLiteral("'{' expected after the condition"));
            s.conditional = true;
            s.condition = compile(condition, scope, m_scan.line());
            body(inner);
            if (m_scan.peek() == QLatin1String("else")) {
                m_scan.next();
                auto otherwise = std::make_shared<ZssStatement>(readBlock(scope, s.statementsInHitPause));
                if (otherwise->runsInHitPause)
                    s.runsInHitPause = true;
                s.otherwise = std::move(otherwise);
            }
        } else if (token == QLatin1String("switch")) {
            readSwitch(s, scope);
        } else if (token == QLatin1String("for") || token == QLatin1String("while")) {
            readLoop(s, scope, token == QLatin1String("for"));
            inner = scope;
            inner.loop = true;
            body(inner);
        } else {
            fail(QStringLiteral("unexpected '%1'").arg(token));
        }
        for (const ZssStatement& child : s.body) {
            if (child.kind == ZssStatement::Kind::Block && child.runsInHitPause)
                s.runsInHitPause = true;
        }
        return s;
    }

    void readSwitch(ZssStatement& s, Scope& scope)
    {
        QChar stop;
        const QString value = m_scan.sentence(&stop);
        if (stop != QLatin1Char('{'))
            fail(QStringLiteral("'{' expected after the switch value"));
        std::vector<ZssStatement> cases;
        std::optional<ZssStatement> fallback;
        for (;;) {
            const QString token = m_scan.next();
            if (token == QLatin1String("}"))
                break;
            ZssStatement c;
            c.kind = ZssStatement::Kind::Block;
            c.runsInHitPause = c.statementsInHitPause = s.statementsInHitPause;
            c.controller = marker(m_scan.line());
            if (token == QLatin1String("case")) {
                QString condition;
                for (;;) {
                    condition += value + QStringLiteral(" = ") + m_scan.sentence(&stop);
                    if (stop == QLatin1Char(':'))
                        break;
                    if (stop != QLatin1Char(';'))
                        fail(QStringLiteral("':' expected after the case"));
                    condition += QStringLiteral(" || ");
                }
                c.conditional = true;
                c.condition = compile(condition, scope, m_scan.line());
            } else if (token == QLatin1String("default")) {
                if (fallback)
                    fail(QStringLiteral("default twice"));
                expect(":");
            } else {
                fail(QStringLiteral("case or default expected"));
            }
            Scope nested = scope;
            nested.hitPause = c.statementsInHitPause;
            readStatements(c.body, nested, false);
            scope.names = nested.names;
            scope.variables = nested.variables;
            for (const ZssStatement& child : c.body) {
                if (child.kind == ZssStatement::Kind::Block && child.runsInHitPause)
                    c.runsInHitPause = true;
            }
            if (token == QLatin1String("default"))
                fallback = std::move(c);
            else
                cases.push_back(std::move(c));
            if (cases.size() > std::size_t(MaxNesting))
                fail(QStringLiteral("a switch with more than %1 cases").arg(MaxNesting));
        }
        if (fallback)
            cases.push_back(std::move(*fallback));
        std::shared_ptr<const ZssStatement> chain;
        for (auto it = cases.rbegin(); it != cases.rend(); ++it) {
            ZssStatement c = std::move(*it);
            c.otherwise = chain;
            if (chain && chain->runsInHitPause)
                c.runsInHitPause = true;
            chain = std::make_shared<ZssStatement>(std::move(c));
        }
        if (chain) {
            if (chain->runsInHitPause)
                s.runsInHitPause = true;
            s.body.push_back(*chain);
        }
    }

    void readLoop(ZssStatement& s, Scope& scope, bool isFor)
    {
        QChar stop;
        if (!isFor) {
            s.loop = ZssStatement::Loop::While;
            const QString condition = m_scan.sentence(&stop);
            if (stop != QLatin1Char('{'))
                fail(QStringLiteral("'{' expected after the condition"));
            s.conditional = true;
            s.condition = compile(condition, scope, m_scan.line());
            return;
        }
        s.loop = ZssStatement::Loop::For;
        const QString head = m_scan.peek();
        if (!head.isEmpty() && (head.at(0).isLower() || head.at(0) == QLatin1Char('_'))) {
            m_scan.next();
            expect("=");
            s.forVariable = declare(scope, head);
        }
        const int line = m_scan.line();
        QString parts[3];
        int count = 0;
        do {
            if (count == 3)
                fail(QStringLiteral("a for loop has at most three parts"));
            parts[count++] = m_scan.sentence(&stop);
        } while (stop == QLatin1Char(';'));
        if (stop != QLatin1Char('{') || count < 2)
            fail(QStringLiteral("a for loop needs a first and a last value"));
        for (int i = 0; i < count; ++i)
            s.forValues[i] = compile(parts[i], scope, line);
        if (count < 3)
            s.forValues[2] = Expr::constant(Value::integer(1));
    }

    static constexpr int MaxNesting = 256;

    CharacterData& m_data;
    int m_depth = 0;
    Scanner m_scan;
    QString m_file;
};

void CharacterData::addZssStates(const QString& text, const QString& file, bool replace)
{
    QMap<int, StateDef> loaded;
    ZssReader(*this, text, file).read(loaded, m_functions);
    for (auto it = loaded.cbegin(); it != loaded.cend(); ++it) {
        if (replace || !m_states.contains(it.key()))
            m_states.insert(it.key(), it.value());
    }
}

const ZssFunction* CharacterData::function(const QString& name) const
{
    const auto it = m_functions.constFind(name.toLower());
    return it != m_functions.cend() ? &*it : nullptr;
}

} // namespace OFS::Mugen::Runtime
