#include "core/code/CodeHighlighter.h"

#include "core/code/CodeBlockData.h"
#include "core/code/CodeLine.h"
#include "core/code/LuaHighlighter.h"
#include "core/code/ZssContext.h"
#include "core/syntax/SyntaxDatabase.h"

#include <QRegularExpression>
#include <QTextBlock>

#include <algorithm>

namespace OFS {

namespace {

const QStringList kConstTriggers = {QStringLiteral("const"), QStringLiteral("gethitvar"), QStringLiteral("stagevar"),
                                    QStringLiteral("stageinfo")};

} // namespace

CodeHighlighter::CodeHighlighter(QTextDocument* document, const SyntaxDatabase* syntax, const QString& fileType)
    : QSyntaxHighlighter(document)
    , m_syntax(syntax)
    , m_fileType(fileType)
{
    if (m_syntax) {
        for (const QString& t : m_syntax->triggerNames())
            m_triggers.insert(t.toLower());
        for (const QString& r : m_syntax->redirectNames())
            m_triggers.insert(r.toLower());
        for (const char* group : {"const", "GetHitVar", "AssertSpecial", "StageVar", "StageInfo"}) {
            for (const QString& c : m_syntax->constNames(QString::fromLatin1(group)))
                m_consts.insert(c.toLower());
        }
        for (const QString& name : m_syntax->sectionTypes(QStringLiteral("state"), QStringLiteral("State 0")))
            m_controllers.insert(name.toLower());
    }
}

void CodeHighlighter::setColorSet(const ColorSet& colors)
{
    m_formats.clear();
    for (const QString& role : colors.roles()) {
        const ColorSet::Entry e = colors.entry(role);
        QTextCharFormat f;
        f.setForeground(e.color);
        if (e.bold)
            f.setFontWeight(QFont::Bold);
        if (e.italic)
            f.setFontItalic(true);
        m_formats.insert(role, f);
    }
    const char* const names[RoleCount] = {"comment",  "block", "keyword",       "number",     "string",
                                          "function", "const", "keyword_value", "block_type", "symbol"};
    for (int r = 0; r < RoleCount; ++r)
        m_roles[std::size_t(r)] = m_formats.value(QLatin1String(names[r]));
    rehighlight();
}

void CodeHighlighter::setFileType(const QString& fileType)
{
    if (m_fileType == fileType)
        return;
    m_fileType = fileType;
    m_sections.clear();
    m_sectionKeys.clear();
    rehighlight();
}

const CodeHighlighter::SectionInfo& CodeHighlighter::sectionInfo(const QString& header)
{
    // Most lines repeat the header of the line above: its section is looked up once.
    if (const auto known = m_sectionKeys.constFind(header); known != m_sectionKeys.cend()) {
        if (const auto it = m_sections.constFind(*known); it != m_sections.cend())
            return *it;
    }
    const QString section = m_syntax ? m_syntax->sectionFor(m_fileType, header) : QString();
    const QString key = section.isEmpty() ? QStringLiteral("\x01") + header.toLower() : section.toLower();
    m_sectionKeys.insert(header, key);
    auto it = m_sections.find(key);
    if (it != m_sections.end())
        return *it;

    SectionInfo info;
    if (m_syntax && !section.isEmpty()) {
        if (const SyntaxFileType* ft = m_syntax->fileType(m_fileType)) {
            info.typed = m_syntax->isTypedSection(m_fileType, header);
            for (int index : ft->sectionBlocks.value(section.toLower())) {
                for (const SyntaxParam& p : m_syntax->params(m_fileType, ft->blocks.at(index))) {
                    if (p.name.contains(QLatin1Char('*')))
                        info.wildcardParams.insert(p.name);
                    else
                        info.params.insert(p.name.toLower());
                    for (const QString& k : p.list + p.ikemenList)
                        info.keywords.insert(k.toLower());
                }
            }
            if (info.typed)
                info.params.insert(QStringLiteral("type"));
        }
    }
    return *m_sections.insert(key, info);
}

bool CodeHighlighter::isKnownParam(const SectionInfo& info, const QString& key) const
{
    const QString k = key.toLower();
    if (info.params.contains(k))
        return true;
    for (const QString& pattern : info.wildcardParams) {
        if (SyntaxDatabase::wildcardMatch(pattern, key))
            return true;
    }
    return false;
}

CodeBlockData* CodeHighlighter::blockData()
{
    CodeBlockData* data = CodeBlockData::get(currentBlock());
    if (!data) {
        data = new CodeBlockData;
        setCurrentBlockUserData(data);
    }
    return data;
}

void CodeHighlighter::highlightZss(const QString& text)
{
    auto isWordChar = [](QChar c) {
        return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('.');
    };
    const int previous = std::max(previousBlockState(), 0);
    bool header = previous & 1;
    bool controller = previous & 2;

    CodeBlockData* data = blockData();
    const QString trimmed = text.trimmed();
    data->isHeader = !header && trimmed.startsWith(QLatin1Char('['));
    if (data->isHeader) {
        data->header = trimmed;
        header = true;
    } else {
        data->folded = false;
        const QTextBlock prev = currentBlock().previous();
        const CodeBlockData* before = prev.isValid() ? CodeBlockData::get(prev) : nullptr;
        data->header = before ? before->header : QString();
    }

    const QTextCharFormat& symbol = m_roles[Symbol];
    const bool symbols = symbol.foreground().style() != Qt::NoBrush;
    bool braceOpensController = false;
    // Only a word that starts a statement opens a controller's braces: in "if moveContact {" it's a trigger.
    bool statementStart = true;
    const int n = int(text.size());
    for (int i = 0; i < n;) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('#')) {
            setFormat(i, n - i, m_roles[Comment]);
            break;
        }
        if (c == QLatin1Char('"')) {
            const qsizetype close = text.indexOf(QLatin1Char('"'), i + 1);
            const int end = close < 0 ? n : int(close) + 1;
            setFormat(i, end - i, header ? m_roles[Block] : m_roles[String]);
            i = end;
            continue;
        }
        if (header) {
            int end = i;
            while (end < n && text.at(end) != QLatin1Char(']') && text.at(end) != QLatin1Char('#') &&
                   text.at(end) != QLatin1Char('"'))
                ++end;
            if (end < n && text.at(end) == QLatin1Char(']')) {
                ++end;
                header = false;
            }
            setFormat(i, end - i, m_roles[Block]);
            i = end;
            continue;
        }
        if (c.isLetter() || c == QLatin1Char('_') || c == QLatin1Char('$')) {
            int end = i + 1;
            while (end < n && isWordChar(text.at(end)))
                ++end;
            const QString word = text.mid(i, end - i).toLower();
            int next = end;
            while (next < n && text.at(next).isSpace())
                ++next;
            const QChar after = next < n ? text.at(next) : QChar();
            const bool keyword = isZssKeyword(word);
            const bool known = m_controllers.contains(word);
            if (c == QLatin1Char('$')) {
                setFormat(i, end - i, m_roles[KeywordValue]);
            } else if (after == QLatin1Char('{') && !keyword && statementStart &&
                       (known || !m_triggers.contains(word))) {
                braceOpensController = true;
                if (known)
                    setFormat(i, end - i, m_roles[BlockType]);
            } else if (keyword) {
                setFormat(i, end - i, m_roles[Block]);
            } else if (controller && after == QLatin1Char(':') &&
                       !(next + 1 < n && text.at(next + 1) == QLatin1Char('='))) {
                setFormat(i, end - i, m_roles[Keyword]);
            } else if (m_triggers.contains(word)) {
                setFormat(i, end - i, m_roles[Function]);
            } else if (m_consts.contains(word)) {
                setFormat(i, end - i, m_roles[Constant]);
            }
            statementStart = false;
            i = end;
            continue;
        }
        if (c.isDigit() || (c == QLatin1Char('.') && i + 1 < n && text.at(i + 1).isDigit())) {
            int end = i + 1;
            while (end < n && (text.at(end).isLetterOrNumber() || text.at(end) == QLatin1Char('.')))
                ++end;
            setFormat(i, end - i, m_roles[Number]);
            statementStart = false;
            i = end;
            continue;
        }
        if (c == QLatin1Char('{')) {
            controller = braceOpensController;
            braceOpensController = false;
        } else if (c == QLatin1Char('}')) {
            controller = false;
        }
        if (!c.isSpace())
            statementStart = c == QLatin1Char('{') || c == QLatin1Char('}') || c == QLatin1Char(';');
        if (symbols && !c.isSpace())
            setFormat(i, 1, symbol);
        ++i;
    }
    setCurrentBlockState((header ? 1 : 0) | (controller ? 2 : 0));
}

void CodeHighlighter::highlightLua(const QString& text)
{
    setCurrentBlockState(highlightLuaLine(text, previousBlockState(), [this](int start, int length, LuaPart part) {
        const Role role = part == LuaPart::Keyword   ? Block
                          : part == LuaPart::Number  ? Number
                          : part == LuaPart::String  ? String
                          : part == LuaPart::Comment ? Comment
                                                     : Function;
        setFormat(start, length, m_roles[role]);
    }));
}

void CodeHighlighter::highlightGlsl(const QString& text)
{
    static const QSet<QString> keywords{
        QStringLiteral("attribute"), QStringLiteral("break"),     QStringLiteral("const"),  QStringLiteral("continue"),
        QStringLiteral("discard"),   QStringLiteral("do"),        QStringLiteral("else"),   QStringLiteral("false"),
        QStringLiteral("for"),       QStringLiteral("if"),        QStringLiteral("in"),     QStringLiteral("inout"),
        QStringLiteral("out"),       QStringLiteral("precision"), QStringLiteral("highp"),  QStringLiteral("mediump"),
        QStringLiteral("lowp"),      QStringLiteral("return"),    QStringLiteral("struct"), QStringLiteral("true"),
        QStringLiteral("uniform"),   QStringLiteral("varying"),   QStringLiteral("while"),  QStringLiteral("layout"),
    };
    static const QSet<QString> types{
        QStringLiteral("void"),  QStringLiteral("bool"),  QStringLiteral("int"),   QStringLiteral("uint"),
        QStringLiteral("float"), QStringLiteral("vec2"),  QStringLiteral("vec3"),  QStringLiteral("vec4"),
        QStringLiteral("ivec2"), QStringLiteral("ivec3"), QStringLiteral("ivec4"), QStringLiteral("bvec2"),
        QStringLiteral("mat2"),  QStringLiteral("mat3"),  QStringLiteral("mat4"),  QStringLiteral("sampler2D"),
    };
    const int n = int(text.size());
    int i = 0;
    bool comment = previousBlockState() == 1;
    if (!comment && text.trimmed().startsWith(QLatin1Char('#'))) {
        setFormat(0, n, m_roles[Block]);
        setCurrentBlockState(0);
        return;
    }
    while (i < n) {
        if (comment) {
            const qsizetype close = text.indexOf(QLatin1String("*/"), i);
            const int end = close < 0 ? n : int(close) + 2;
            setFormat(i, end - i, m_roles[Comment]);
            i = end;
            comment = close < 0;
            continue;
        }
        const QChar c = text.at(i);
        if (c == QLatin1Char('/') && i + 1 < n && text.at(i + 1) == QLatin1Char('/')) {
            setFormat(i, n - i, m_roles[Comment]);
            break;
        }
        if (c == QLatin1Char('/') && i + 1 < n && text.at(i + 1) == QLatin1Char('*')) {
            comment = true;
            continue;
        }
        if (c.isDigit() || (c == QLatin1Char('.') && i + 1 < n && text.at(i + 1).isDigit())) {
            int end = i + 1;
            while (end < n && (text.at(end).isLetterOrNumber() || text.at(end) == QLatin1Char('.')))
                ++end;
            setFormat(i, end - i, m_roles[Number]);
            i = end;
            continue;
        }
        if (c.isLetter() || c == QLatin1Char('_')) {
            int end = i + 1;
            while (end < n && (text.at(end).isLetterOrNumber() || text.at(end) == QLatin1Char('_')))
                ++end;
            const QString word = text.mid(i, end - i);
            int next = end;
            while (next < n && text.at(next).isSpace())
                ++next;
            if (keywords.contains(word))
                setFormat(i, end - i, m_roles[Block]);
            else if (types.contains(word))
                setFormat(i, end - i, m_roles[BlockType]);
            else if (next < n && text.at(next) == QLatin1Char('('))
                setFormat(i, end - i, m_roles[Function]);
            i = end;
            continue;
        }
        ++i;
    }
    setCurrentBlockState(comment ? 1 : 0);
}

void CodeHighlighter::highlightMovelist(const QString& text)
{
    // "<#f0f000>Throws</>" shows its text in that color; "_QDF" and "_AIR" are direction glyphs, "^P" buttons.
    static const QRegularExpression token(QStringLiteral("<#([0-9a-fA-F]{6})>|</>|_[A-Z!+]+_?|\\^[A-Za-z0-9]+"));
    QColor color;
    int colorFrom = -1;
    for (auto it = token.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        const int start = int(m.capturedStart());
        const int length = int(m.capturedLength());
        const QString found = m.captured();
        if (found.startsWith(QLatin1String("<#"))) {
            color = QColor(QLatin1Char('#') + m.captured(1));
            colorFrom = start + length;
            setFormat(start, length, m_roles[Constant]);
        } else if (found == QLatin1String("</>")) {
            if (colorFrom >= 0 && color.isValid()) {
                QTextCharFormat colored;
                colored.setForeground(color);
                setFormat(colorFrom, start - colorFrom, colored);
            }
            colorFrom = -1;
            setFormat(start, length, m_roles[Constant]);
        } else {
            setFormat(start, length, found.startsWith(QLatin1Char('^')) ? m_roles[Keyword] : m_roles[Function]);
        }
    }
    setCurrentBlockState(0);
}

void CodeHighlighter::highlightBlock(const QString& text)
{
    if (m_fileType == QLatin1String("zss")) {
        highlightZss(text);
        return;
    }
    if (m_fileType == QLatin1String("lua")) {
        highlightLua(text);
        return;
    }
    if (m_fileType == QLatin1String("glsl")) {
        highlightGlsl(text);
        return;
    }
    if (m_fileType == QLatin1String("movelist")) {
        highlightMovelist(text);
        return;
    }
    const CodeLine line = CodeLine::parse(text);

    QString header;
    if (line.kind == CodeLine::Kind::Section) {
        header = line.header;
    } else if (const QTextBlock prev = currentBlock().previous(); prev.isValid()) {
        if (auto* data = CodeBlockData::get(prev))
            header = data->header;
    }
    CodeBlockData* data = blockData();
    data->header = header;
    data->isHeader = line.kind == CodeLine::Kind::Section;
    if (!data->isHeader)
        data->folded = false;
    setCurrentBlockState(int(qHash(header.toLower()) & 0x7fffffff));

    if (line.commentStart >= 0)
        setFormat(line.commentStart, int(text.size()) - line.commentStart, m_roles[Comment]);

    if (line.kind == CodeLine::Kind::Section) {
        const int start = int(text.indexOf(QLatin1Char('[')));
        const int end =
            line.headerClosed ? int(text.indexOf(QLatin1Char(']'), start)) + 1 : line.headerStart + line.headerLength;
        setFormat(start, end - start, m_roles[Block]);
        return;
    }
    if (line.kind != CodeLine::Kind::KeyValue && line.kind != CodeLine::Kind::Raw)
        return;

    const SectionInfo& info = sectionInfo(header);
    bool typeLine = false;
    if (line.kind == CodeLine::Kind::KeyValue) {
        if (isKnownParam(info, line.key))
            setFormat(line.keyStart, line.keyLength, m_roles[Keyword]);
        typeLine = info.typed && line.key.compare(QLatin1String("type"), Qt::CaseInsensitive) == 0;
    }

    const QTextCharFormat& number = m_roles[Number];
    const QTextCharFormat& string = m_roles[String];
    const QTextCharFormat& function = m_roles[Function];
    const QTextCharFormat& constant = m_roles[Constant];
    const QTextCharFormat& keywordValue = m_roles[KeywordValue];
    const QTextCharFormat& blockType = m_roles[BlockType];
    const QTextCharFormat& symbol = m_roles[Symbol];

    for (qsizetype i = 0; i < line.tokens.size(); ++i) {
        const CodeToken& t = line.tokens[i];
        switch (t.kind) {
        case CodeToken::Kind::Number:
            setFormat(t.start, t.length, number);
            break;
        case CodeToken::Kind::String:
            setFormat(t.start, t.length, string);
            break;
        case CodeToken::Kind::Identifier: {
            const QString word = text.mid(t.start, t.length).toLower();
            if (typeLine) {
                setFormat(t.start, t.length, blockType);
                break;
            }
            if (i >= 2 && line.tokens[i - 1].kind == CodeToken::Kind::OpenParen &&
                kConstTriggers.contains(text.mid(line.tokens[i - 2].start, line.tokens[i - 2].length).toLower()) &&
                m_consts.contains(word)) {
                setFormat(t.start, t.length, constant);
            } else if (m_triggers.contains(word)) {
                setFormat(t.start, t.length, function);
            } else if (info.keywords.contains(word)) {
                setFormat(t.start, t.length, keywordValue);
            } else if (m_consts.contains(word)) {
                setFormat(t.start, t.length, constant);
            }
            break;
        }
        case CodeToken::Kind::Operator:
        case CodeToken::Kind::Comma:
        case CodeToken::Kind::OpenParen:
        case CodeToken::Kind::CloseParen:
        case CodeToken::Kind::OpenBracket:
        case CodeToken::Kind::CloseBracket:
            if (symbol.foreground().style() != Qt::NoBrush)
                setFormat(t.start, t.length, symbol);
            break;
        case CodeToken::Kind::Other:
            break;
        }
    }
}

} // namespace OFS
