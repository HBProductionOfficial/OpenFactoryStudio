#include "core/code/LuaHighlighter.h"

#include <QSet>

namespace OFS {

namespace {

// Block states: what a line ends inside, with the level of its long bracket ("[==[": 2).
constexpr int InLongComment = 0x100;
constexpr int InLongString = 0x200;

const QSet<QString>& keywords()
{
    static const QSet<QString> words = {
        QStringLiteral("and"),      QStringLiteral("break"),  QStringLiteral("do"),    QStringLiteral("else"),
        QStringLiteral("elseif"),   QStringLiteral("end"),    QStringLiteral("false"), QStringLiteral("for"),
        QStringLiteral("function"), QStringLiteral("goto"),   QStringLiteral("if"),    QStringLiteral("in"),
        QStringLiteral("local"),    QStringLiteral("nil"),    QStringLiteral("not"),   QStringLiteral("or"),
        QStringLiteral("repeat"),   QStringLiteral("return"), QStringLiteral("then"),  QStringLiteral("true"),
        QStringLiteral("until"),    QStringLiteral("while"),
    };
    return words;
}

const QSet<QString>& apiNames()
{
    static const QSet<QString> names = {
        QStringLiteral("FF"),          QStringLiteral("OFS"),   QStringLiteral("MUGEN"),  QStringLiteral("ScriptPath"),
        QStringLiteral("debugOutput"), QStringLiteral("print"), QStringLiteral("string"), QStringLiteral("table"),
        QStringLiteral("math"),        QStringLiteral("utf8"),  QStringLiteral("base"),
    };
    return names;
}

int bracketLevel(const QString& text, int i)
{
    if (i >= text.size() || text.at(i) != QLatin1Char('['))
        return -1;
    int j = i + 1;
    while (j < text.size() && text.at(j) == QLatin1Char('='))
        ++j;
    return j < text.size() && text.at(j) == QLatin1Char('[') ? j - i - 1 : -1;
}

int closeOf(const QString& text, int from, int level)
{
    const QString close = QLatin1Char(']') + QString(level, QLatin1Char('=')) + QLatin1Char(']');
    const int at = int(text.indexOf(close, from));
    return at < 0 ? -1 : at + int(close.size());
}

} // namespace

LuaHighlighter::LuaHighlighter(QTextDocument* document)
    : QSyntaxHighlighter(document)
{
    setColorSet(ColorSet());
}

void LuaHighlighter::setColorSet(const ColorSet& colors)
{
    m_keyword.setForeground(colors.color(QStringLiteral("keyword"), QColor(0x00, 0x00, 0xC0)));
    m_keyword.setFontWeight(QFont::Bold);
    m_number.setForeground(colors.color(QStringLiteral("number"), QColor(0xC0, 0x40, 0x00)));
    m_string.setForeground(colors.color(QStringLiteral("string"), QColor(0x80, 0x00, 0x80)));
    m_comment.setForeground(colors.color(QStringLiteral("comment"), QColor(0x00, 0x80, 0x00)));
    m_api.setForeground(colors.color(QStringLiteral("function"), QColor(0x00, 0x60, 0x90)));
    rehighlight();
}

void LuaHighlighter::highlightBlock(const QString& text)
{
    const int state = highlightLuaLine(text, previousBlockState(), [this](int start, int length, LuaPart part) {
        switch (part) {
        case LuaPart::Keyword:
            setFormat(start, length, m_keyword);
            break;
        case LuaPart::Number:
            setFormat(start, length, m_number);
            break;
        case LuaPart::String:
            setFormat(start, length, m_string);
            break;
        case LuaPart::Comment:
            setFormat(start, length, m_comment);
            break;
        case LuaPart::Api:
            setFormat(start, length, m_api);
            break;
        }
    });
    setCurrentBlockState(state);
}

int highlightLuaLine(const QString& text, int previousState,
                     const std::function<void(int start, int length, LuaPart part)>& paint)
{
    int i = 0;
    const int previous = previousState < 0 ? 0 : previousState;
    if (previous & (InLongComment | InLongString)) {
        const int level = previous & 0xFF;
        const int end = closeOf(text, 0, level);
        const LuaPart format = (previous & InLongComment) ? LuaPart::Comment : LuaPart::String;
        if (end < 0) {
            paint(0, int(text.size()), format);
            return previous;
        }
        paint(0, end, format);
        i = end;
    }
    while (i < text.size()) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('-') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('-')) {
            const int level = bracketLevel(text, i + 2);
            if (level >= 0) {
                const int end = closeOf(text, i + 2, level);
                if (end < 0) {
                    paint(i, int(text.size()) - i, LuaPart::Comment);
                    return InLongComment | level;
                }
                paint(i, end - i, LuaPart::Comment);
                i = end;
                continue;
            }
            paint(i, int(text.size()) - i, LuaPart::Comment);
            return 0;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            int j = i + 1;
            while (j < text.size() && text.at(j) != c)
                j += text.at(j) == QLatin1Char('\\') ? 2 : 1;
            j = std::min(int(text.size()), j + 1);
            paint(i, j - i, LuaPart::String);
            i = j;
            continue;
        }
        if (c == QLatin1Char('[')) {
            const int level = bracketLevel(text, i);
            if (level >= 0) {
                const int end = closeOf(text, i, level);
                if (end < 0) {
                    paint(i, int(text.size()) - i, LuaPart::String);
                    return InLongString | level;
                }
                paint(i, end - i, LuaPart::String);
                i = end;
                continue;
            }
        }
        if (c.isDigit() || (c == QLatin1Char('.') && i + 1 < text.size() && text.at(i + 1).isDigit())) {
            int j = i + 1;
            while (j < text.size() && (text.at(j).isLetterOrNumber() || text.at(j) == QLatin1Char('.')))
                ++j;
            paint(i, j - i, LuaPart::Number);
            i = j;
            continue;
        }
        if (c.isLetter() || c == QLatin1Char('_')) {
            int j = i + 1;
            while (j < text.size() && (text.at(j).isLetterOrNumber() || text.at(j) == QLatin1Char('_')))
                ++j;
            const QString word = text.mid(i, j - i);
            if (keywords().contains(word))
                paint(i, j - i, LuaPart::Keyword);
            else if (apiNames().contains(word))
                paint(i, j - i, LuaPart::Api);
            i = j;
            continue;
        }
        ++i;
    }
    return 0;
}

} // namespace OFS
