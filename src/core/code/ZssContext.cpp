#include "core/code/ZssContext.h"

#include <QList>
#include <QTextBlock>
#include <QTextDocument>

namespace OFS {

namespace {

bool isWordChar(QChar c)
{
    return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('.');
}

struct Frame
{
    bool controller = false; // posAdd{ rather than if ... {
    QString name;
};

// From the last line that starts with "[": headers start lines at the top level, so nothing before it matters.
QString textBefore(const QTextDocument& document, int position)
{
    const QTextBlock here = document.findBlock(position);
    QTextBlock start = here;
    for (QTextBlock b = here; b.isValid(); b = b.previous()) {
        start = b;
        if (b.text().trimmed().startsWith(QLatin1Char('[')))
            break;
    }
    QString text;
    for (QTextBlock b = start; b.isValid(); b = b.next()) {
        if (b == here) {
            text += b.text().left(position - b.position());
            break;
        }
        text += b.text() + QLatin1Char('\n');
    }
    return text;
}

} // namespace

const QStringList& zssKeywords()
{
    static const QStringList words{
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
    return words;
}

bool isZssKeyword(const QString& word)
{
    return zssKeywords().contains(word, Qt::CaseInsensitive);
}

ZssContext zssContextAt(const QTextDocument& document, int position)
{
    if (!document.findBlock(position).isValid())
        return {};
    const QString text = textBefore(document, position);
    const int n = int(text.size());

    QList<Frame> frames;
    bool header = false;
    bool headerWordNext = false;
    QString headerWord;
    int headerPart = 0; // 0: the number or name, then one per parameter
    bool colon = false; // a ":" since the parameter started
    QString key;        // the word before that ":"
    QString lastWord;
    int tokens = 0; // since the statement started
    QString first;  // the statement's first word, in lower case: a for head and a case label have ";" of their own
    auto startStatement = [&] {
        tokens = 0;
        first.clear();
    };
    bool comment = false;
    bool string = false;
    for (int i = 0; i < n; ++i) {
        const QChar c = text.at(i);
        if (comment) {
            comment = c != QLatin1Char('\n');
            continue;
        }
        if (string) {
            string = c != QLatin1Char('"') && c != QLatin1Char('\n');
            continue;
        }
        if (c == QLatin1Char('#')) {
            comment = true;
            continue;
        }
        if (c == QLatin1Char('"')) {
            string = true;
            ++tokens;
            continue;
        }
        if (c.isSpace())
            continue;
        if (c.isLetter() || c == QLatin1Char('_') || c == QLatin1Char('$')) {
            int end = i + 1;
            while (end < n && isWordChar(text.at(end)))
                ++end;
            lastWord = text.mid(i, end - i);
            if (headerWordNext) {
                headerWord = lastWord;
                headerWordNext = false;
            }
            if (tokens == 0)
                first = lastWord.toLower();
            ++tokens;
            i = end - 1;
            continue;
        }
        if (c.isDigit()) {
            while (i + 1 < n && (text.at(i + 1).isLetterOrNumber() || text.at(i + 1) == QLatin1Char('.')))
                ++i;
            ++tokens;
            continue;
        }
        if (header) {
            if (c == QLatin1Char(']')) {
                header = false;
                startStatement();
            } else if (c == QLatin1Char(';')) {
                ++headerPart;
                colon = false;
                key.clear();
            } else if (c == QLatin1Char(':')) {
                colon = true;
                key = lastWord;
            }
            continue;
        }
        const bool inController = !frames.isEmpty() && frames.last().controller;
        switch (c.unicode()) {
        case '[':
            if (tokens == 0 && !inController) {
                header = true;
                headerWordNext = true;
                headerWord.clear();
                headerPart = 0;
                colon = false;
                key.clear();
            } else {
                ++tokens;
            }
            break;
        case '{':
            frames << Frame{tokens == 1 && !lastWord.isEmpty() && !lastWord.startsWith(QLatin1Char('$')) &&
                                !isZssKeyword(lastWord),
                            lastWord};
            startStatement();
            colon = false;
            key.clear();
            break;
        case '}':
            if (!frames.isEmpty())
                frames.removeLast();
            startStatement();
            colon = false;
            key.clear();
            break;
        case ';':
            if (inController) {
                colon = false;
                key.clear();
            } else if (first != QLatin1String("for") && first != QLatin1String("case")) {
                startStatement();
            }
            break;
        case ':':
            if (i + 1 < n && text.at(i + 1) == QLatin1Char('=')) {
                ++i;
                ++tokens;
            } else if (inController) {
                colon = true;
                key = lastWord;
            } else if (first == QLatin1String("case") || first == QLatin1String("default")) {
                startStatement();
            } else {
                ++tokens;
            }
            break;
        default:
            ++tokens;
        }
    }

    ZssContext context;
    if (comment || string)
        return context;
    if (header) {
        context.kind = ZssContext::Kind::Header;
        context.name = headerWord;
        context.atKey = headerPart > 0 && !colon;
        context.key = colon ? key : QString();
        return context;
    }
    if (!frames.isEmpty() && frames.last().controller) {
        context.kind = ZssContext::Kind::Controller;
        context.name = frames.last().name;
        context.atKey = !colon;
        context.key = colon ? key : QString();
        return context;
    }
    // A word being typed at the position is still the start of the statement.
    const bool typing = n > 0 && isWordChar(text.at(n - 1));
    context.kind = tokens == 0 || (tokens == 1 && typing) ? ZssContext::Kind::Statement : ZssContext::Kind::Expression;
    return context;
}

} // namespace OFS
