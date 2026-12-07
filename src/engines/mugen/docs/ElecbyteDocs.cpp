#include "engines/mugen/docs/ElecbyteDocs.h"

#include "core/docs/SafeHtml.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringDecoder>

namespace OFS::Mugen {

namespace {

const QStringList kPages{QStringLiteral("sctrls"), QStringLiteral("trigger"), QStringLiteral("cns")};
constexpr QChar kMarkStart(0x1);
constexpr QChar kMarkEnd(0x2);

QString readPage(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024)
        return {};
    const QByteArray bytes = file.readAll();
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString text = utf8(bytes);
    if (utf8.hasError())
        text = QString::fromLatin1(bytes);
    return text;
}

// `from` is just after the element's opening tag.
qsizetype sectionEnd(const QString& html, qsizetype from)
{
    static const QRegularExpression tag(QStringLiteral("<(/?)div\\b[^>]*>"), QRegularExpression::CaseInsensitiveOption);
    int depth = 1;
    for (auto it = tag.globalMatch(html, from); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        depth += m.captured(1).isEmpty() ? 1 : -1;
        if (depth == 0)
            return m.capturedStart(0);
    }
    return html.size();
}

using SafeHtml::firstSentence;

// Links between Elecbyte's pages become "ofsdoc:<page>/<id>". Other links keep only their text.
QString mapLink(const QString& page, const QString& href)
{
    static const QRegularExpression local(QStringLiteral("^([A-Za-z0-9_-]+)\\.html#([A-Za-z0-9_-]+)$"));
    if (href.startsWith(QLatin1Char('#')) && href.size() > 1)
        return QStringLiteral("ofsdoc:%1/%2").arg(page, href.mid(1));
    const QRegularExpressionMatch m = local.match(href);
    if (m.hasMatch() && kPages.contains(m.captured(1)))
        return QStringLiteral("ofsdoc:%1/%2").arg(m.captured(1), m.captured(2));
    return {};
}

} // namespace

ElecbyteDocs::ElecbyteDocs(const QString& docsFolder)
    : m_folder(QDir::cleanPath(docsFolder))
{
    for (const QString& page : kPages)
        loadPage(page);
}

std::shared_ptr<const ElecbyteDocs> ElecbyteDocs::forFolder(const QString& docsFolder)
{
    struct Cached
    {
        QString signature;
        std::shared_ptr<const ElecbyteDocs> docs;
    };
    static QHash<QString, Cached> cache;
    const QString folder = QDir::cleanPath(docsFolder);
    QString signature;
    for (const QString& page : kPages) {
        const QFileInfo info(QDir(folder).filePath(page + QStringLiteral(".html")));
        signature += QStringLiteral("%1:%2;").arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
    }
    Cached& cached = cache[folder];
    if (!cached.docs || cached.signature != signature) {
        cached.signature = signature;
        cached.docs = std::make_shared<const ElecbyteDocs>(folder);
    }
    return cached.docs;
}

QString ElecbyteDocs::docsFolderOf(const QStringList& engineFolders)
{
    for (const QString& engine : engineFolders) {
        if (engine.isEmpty())
            continue;
        const QString docs = QDir(engine).filePath(QStringLiteral("docs"));
        if (QFileInfo(QDir(docs).filePath(QStringLiteral("sctrls.html"))).isFile())
            return QDir::cleanPath(docs);
    }
    return {};
}

const ElecbyteDocs::Entry* ElecbyteDocs::entry(const QString& page, const QString& id) const
{
    const auto pageIt = m_entries.constFind(page);
    if (pageIt == m_entries.cend())
        return nullptr;
    const auto it = pageIt->constFind(id.toLower());
    return it == pageIt->cend() ? nullptr : &*it;
}

const ElecbyteDocs::Entry* ElecbyteDocs::controller(const QString& name) const
{
    return entry(QStringLiteral("sctrls"), name);
}

const ElecbyteDocs::Entry* ElecbyteDocs::trigger(const QString& name) const
{
    // Some triggers are described with another one.
    static const QHash<QString, QString> sharedEntries{
        {QStringLiteral("winko"), QStringLiteral("win")},      {QStringLiteral("wintime"), QStringLiteral("win")},
        {QStringLiteral("winperfect"), QStringLiteral("win")}, {QStringLiteral("loseko"), QStringLiteral("lose")},
        {QStringLiteral("losetime"), QStringLiteral("lose")},  {QStringLiteral("statetime"), QStringLiteral("time")},
    };
    const QString id = sharedEntries.value(name.toLower(), name);
    if (const Entry* found = entry(QStringLiteral("trigger"), id))
        return found;
    // Math functions have their own ids: abs-math, ifelse-math.
    return entry(QStringLiteral("trigger"), id + QStringLiteral("-math"));
}

const ElecbyteDocs::Entry* ElecbyteDocs::statedefParam(const QString& name) const
{
    return entry(QStringLiteral("cns"), name);
}

void ElecbyteDocs::loadPage(const QString& page)
{
    const QString html = readPage(QDir(m_folder).filePath(page + QStringLiteral(".html")));
    if (html.isEmpty())
        return;
    static const QRegularExpression sectionStart(
        QStringLiteral("<div\\s+class=\"section\"\\s+id=\"([A-Za-z0-9_-]+)\"\\s*>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression heading(QStringLiteral("<h([1-6])[^>]*>(.*?)</h\\1\\s*>"),
                                            QRegularExpression::CaseInsensitiveOption |
                                                QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression term(QStringLiteral("<dt>(.*?)</dt>"),
                                         QRegularExpression::CaseInsensitiveOption |
                                             QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression nextTerm(QStringLiteral("<dt>|</dl>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression paragraph(QStringLiteral("<p>(.*?)</p>"),
                                              QRegularExpression::CaseInsensitiveOption |
                                                  QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression paramName(QStringLiteral("^([A-Za-z_][A-Za-z0-9_.]*)$"));
    QHash<QString, Entry>& entries = m_entries[page];
    for (auto it = sectionStart.globalMatch(html); it.hasNext();) {
        const QRegularExpressionMatch start = it.next();
        const qsizetype bodyStart = start.capturedEnd(0);
        QString body = html.mid(bodyStart, sectionEnd(html, bodyStart) - bodyStart);
        Entry entry;
        entry.page = page;
        entry.id = start.captured(1).toLower();
        const QRegularExpressionMatch title = heading.match(body);
        if (title.hasMatch()) {
            entry.title = SafeHtml::plainText(title.captured(2));
            body.remove(title.capturedStart(0), title.capturedLength(0));
        }
        if (const QRegularExpressionMatch p = paragraph.match(body); p.hasMatch())
            entry.summary = firstSentence(SafeHtml::plainText(p.captured(1)));

        QList<std::pair<qsizetype, QString>> marks;
        for (auto terms = term.globalMatch(body); terms.hasNext();) {
            const QRegularExpressionMatch t = terms.next();
            const QString text = SafeHtml::plainText(t.captured(1));
            const qsizetype equals = text.indexOf(QLatin1Char('='));
            if (equals <= 0)
                continue;
            const qsizetype descStart = t.capturedEnd(0);
            const QRegularExpressionMatch next = nextTerm.match(body, descStart);
            const qsizetype descEnd = next.hasMatch() ? next.capturedStart(0) : body.size();
            const QString summary = firstSentence(SafeHtml::plainText(body.mid(descStart, descEnd - descStart)));
            QString first;
            for (const QString& part : text.left(equals).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                const QString name = part.trimmed().toLower();
                if (!paramName.match(name).hasMatch() || entry.params.contains(name))
                    continue;
                if (first.isEmpty())
                    first = name;
                entry.params.insert(name, Param{QStringLiteral("param-") + first, summary});
            }
            if (!first.isEmpty())
                marks.append({t.capturedStart(1), first});
        }
        for (auto mark = marks.crbegin(); mark != marks.crend(); ++mark)
            body.insert(mark->first, kMarkStart + mark->second + kMarkEnd);

        QString clean = SafeHtml::clean(body, [&page](const QString& href) { return mapLink(page, href); });
        static const QRegularExpression placed(QStringLiteral("\\x01([A-Za-z0-9_.]+)\\x02"));
        clean.replace(placed, QStringLiteral("<a name=\"param-\\1\"></a>"));
        entry.html = clean;
        if (!entry.id.isEmpty())
            entries.insert(entry.id, entry);
    }
}

} // namespace OFS::Mugen
