#include "core/docs/SafeHtml.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextDocumentFragment>

namespace OFS::SafeHtml {

namespace {

const QSet<QString>& allowedTags()
{
    static const QSet<QString> tags{
        QStringLiteral("p"),     QStringLiteral("br"),         QStringLiteral("b"),     QStringLiteral("strong"),
        QStringLiteral("i"),     QStringLiteral("em"),         QStringLiteral("u"),     QStringLiteral("code"),
        QStringLiteral("tt"),    QStringLiteral("pre"),        QStringLiteral("kbd"),   QStringLiteral("var"),
        QStringLiteral("ul"),    QStringLiteral("ol"),         QStringLiteral("li"),    QStringLiteral("dl"),
        QStringLiteral("dt"),    QStringLiteral("dd"),         QStringLiteral("table"), QStringLiteral("thead"),
        QStringLiteral("tbody"), QStringLiteral("tr"),         QStringLiteral("th"),    QStringLiteral("td"),
        QStringLiteral("h1"),    QStringLiteral("h2"),         QStringLiteral("h3"),    QStringLiteral("h4"),
        QStringLiteral("h5"),    QStringLiteral("h6"),         QStringLiteral("hr"),    QStringLiteral("sub"),
        QStringLiteral("sup"),   QStringLiteral("blockquote"), QStringLiteral("span"),  QStringLiteral("div"),
    };
    return tags;
}

QString attribute(const QString& tag, const QString& name)
{
    static const QRegularExpression pattern(
        QStringLiteral(R"re((?:^|\s)([A-Za-z_:][-A-Za-z0-9_:.]*)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s"'>]+)))?)re"));
    for (auto it = pattern.globalMatch(tag); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        if (m.captured(1).compare(name, Qt::CaseInsensitive) != 0)
            continue;
        for (int i = 2; i <= 4; ++i) {
            if (m.capturedStart(i) >= 0)
                return m.captured(i);
        }
        return {};
    }
    return {};
}

} // namespace

QString escape(const QString& text)
{
    return text.toHtmlEscaped();
}

QString clean(const QString& html, const std::function<QString(const QString& href)>& link)
{
    QString out;
    out.reserve(html.size());
    int droppedLinks = 0;
    int keptLinks = 0;
    qsizetype i = 0;
    const qsizetype n = html.size();
    while (i < n) {
        const QChar c = html.at(i);
        if (c == QLatin1Char('&')) {
            static const QRegularExpression entity(
                QStringLiteral("^&(#[0-9]{1,7}|#[xX][0-9A-Fa-f]{1,6}|[A-Za-z][A-Za-z0-9]{1,31});"));
            const QRegularExpressionMatch m = entity.matchView(QStringView(html).mid(i, 40));
            if (m.hasMatch()) {
                out += m.captured(0);
                i += m.capturedLength(0);
            } else {
                out += QStringLiteral("&amp;");
                ++i;
            }
            continue;
        }
        if (c == QLatin1Char('>')) {
            out += QStringLiteral("&gt;");
            ++i;
            continue;
        }
        if (c != QLatin1Char('<')) {
            out += c;
            ++i;
            continue;
        }
        if (QStringView(html).mid(i, 4) == QLatin1String("<!--")) {
            const qsizetype end = html.indexOf(QLatin1String("-->"), i + 4);
            i = end < 0 ? n : end + 3;
            continue;
        }
        const QChar next = i + 1 < n ? html.at(i + 1) : QChar();
        const qsizetype close = html.indexOf(QLatin1Char('>'), i + 1);
        if (close < 0 || !(next.isLetter() || next == QLatin1Char('/') || next == QLatin1Char('!'))) {
            out += QStringLiteral("&lt;");
            ++i;
            continue;
        }
        const QString inside = html.mid(i + 1, close - i - 1).trimmed();
        i = close + 1;
        const bool closing = inside.startsWith(QLatin1Char('/'));
        static const QRegularExpression namePattern(QStringLiteral("^/?\\s*([A-Za-z][A-Za-z0-9]*)"));
        const QRegularExpressionMatch nameMatch = namePattern.match(inside);
        if (!nameMatch.hasMatch())
            continue; // <!DOCTYPE>, <?xml?> and broken tags
        const QString name = nameMatch.captured(1).toLower();
        if (!closing && (name == QLatin1String("script") || name == QLatin1String("style"))) {
            const QRegularExpression end(QStringLiteral("</\\s*%1\\s*>").arg(name),
                                         QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch m = end.match(html, i);
            i = m.hasMatch() ? m.capturedEnd(0) : n;
            continue;
        }
        if (name == QLatin1String("a")) {
            if (closing) {
                if (keptLinks > 0) {
                    out += QStringLiteral("</a>");
                    --keptLinks;
                } else if (droppedLinks > 0) {
                    --droppedLinks;
                }
                continue;
            }
            const QString attributes = inside.mid(nameMatch.capturedEnd(0));
            const QString target = link ? link(attribute(attributes, QStringLiteral("href"))) : QString();
            if (target.isEmpty()) {
                ++droppedLinks;
            } else {
                out += QStringLiteral("<a href=\"%1\">").arg(target.toHtmlEscaped());
                ++keptLinks;
            }
            continue;
        }
        if (!allowedTags().contains(name))
            continue;
        out += closing ? QStringLiteral("</%1>").arg(name) : QStringLiteral("<%1>").arg(name);
    }
    while (keptLinks-- > 0)
        out += QStringLiteral("</a>");
    return out;
}

QString firstSentence(const QString& text)
{
    static const QRegularExpression end(QStringLiteral("[.!?](\\s|$)"));
    const QRegularExpressionMatch m = end.match(text);
    QString sentence = m.hasMatch() ? text.left(m.capturedStart(0) + 1) : text;
    if (sentence.size() > 280)
        sentence = sentence.left(277).trimmed() + QStringLiteral("...");
    return sentence;
}

QString plainText(const QString& html)
{
    // Clean first, so that converting can't load anything.
    QString text = QTextDocumentFragment::fromHtml(clean(html)).toPlainText();
    text.replace(QChar::Nbsp, QLatin1Char(' '));
    return text.simplified();
}

} // namespace OFS::SafeHtml
