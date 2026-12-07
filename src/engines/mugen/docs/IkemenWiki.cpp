#include "engines/mugen/docs/IkemenWiki.h"

#include "core/docs/DocumentationUpdates.h"
#include "core/docs/SafeHtml.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextDocument>
#include <QUrl>

namespace OFS::Mugen {

namespace {

constexpr qint64 kMaxPageBytes = 2 * 1024 * 1024;
constexpr int kTimeoutMs = 15000;
constexpr int kRefreshDays = 7;
const QString kWikiAddress = QStringLiteral("https://github.com/ikemen-engine/Ikemen-GO/wiki/");
const QString kRawAddress = QStringLiteral("https://raw.githubusercontent.com/wiki/ikemen-engine/Ikemen-GO/");

int headingLevel(const QString& line)
{
    int level = 0;
    while (level < line.size() && line.at(level) == QLatin1Char('#'))
        ++level;
    return level > 0 && level <= 6 && (level == line.size() || line.at(level).isSpace()) ? level : 0;
}

// Raw HTML and pictures are left out, so the page can't load anything when shown.
QString withoutHtml(const QString& line)
{
    static const QRegularExpression tag(QStringLiteral("<[^>]*>"));
    static const QRegularExpression image(QStringLiteral("!\\[([^\\]]*)\\]\\([^)]*\\)"));
    QString out = line;
    out.replace(image, QStringLiteral("\\1"));
    out.remove(tag);
    return out;
}

// QTextDocument writes bold, italic and code as styled spans, and the cleaning would drop the styles.
QString plainTags(const QString& html)
{
    static const QRegularExpression span(QStringLiteral("<span style=\"([^\"]*)\">(.*?)</span>"),
                                         QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression bold(QStringLiteral("font-weight:\\s*[6-9]00"));
    QString out;
    qsizetype last = 0;
    for (auto it = span.globalMatch(html); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        const QString style = m.captured(1);
        QStringList tags;
        if (style.contains(bold))
            tags << QStringLiteral("b");
        if (style.contains(QLatin1String("italic")))
            tags << QStringLiteral("i");
        if (style.contains(QLatin1String("monospace")))
            tags << QStringLiteral("code");
        out += html.mid(last, m.capturedStart() - last);
        for (const QString& t : tags)
            out += QLatin1Char('<') + t + QLatin1Char('>');
        out += m.captured(2);
        for (auto t = tags.crbegin(); t != tags.crend(); ++t)
            out += QStringLiteral("</") + *t + QLatin1Char('>');
        last = m.capturedEnd();
    }
    return out + html.mid(last);
}

} // namespace

IkemenWiki::IkemenWiki(QObject* parent)
    : QObject(parent)
{}

IkemenWiki& IkemenWiki::instance()
{
    static IkemenWiki* wiki = new IkemenWiki(QCoreApplication::instance());
    return *wiki;
}

bool IkemenWiki::parseUrl(const QString& docUrl, QString* page, QString* anchor)
{
    if (!docUrl.startsWith(kWikiAddress))
        return false;
    const QString rest = docUrl.mid(kWikiAddress.size());
    const QString name = rest.section(QLatin1Char('#'), 0, 0);
    const QString id = rest.section(QLatin1Char('#'), 1);
    static const QRegularExpression pageName(QStringLiteral("^[A-Za-z0-9()_.-]{1,80}$"));
    static const QRegularExpression anchorName(QStringLiteral("^[A-Za-z0-9_.-]{0,80}$"));
    if (!pageName.match(name).hasMatch() || name.contains(QLatin1String("..")) || !anchorName.match(id).hasMatch())
        return false;
    if (page)
        *page = name;
    if (anchor)
        *anchor = id;
    return true;
}

IkemenWiki::Section IkemenWiki::extract(const QString& markdown, const QString& anchor)
{
    QStringList lines = markdown.split(QLatin1Char('\n'));
    for (QString& line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
    }
    const QString mark = QStringLiteral("name=\"%1\"").arg(anchor);
    Section section;
    int start = -1;
    int level = 0;
    int end = int(lines.size());
    bool fence = false;
    for (int i = 0; i < lines.size(); ++i) {
        const QString& line = lines.at(i);
        if (line.trimmed().startsWith(QLatin1String("```"))) {
            fence = !fence;
            continue;
        }
        const int lineLevel = fence ? 0 : headingLevel(line);
        if (lineLevel == 0)
            continue;
        if (start < 0 && !anchor.isEmpty() && line.contains(mark)) {
            start = i;
            level = lineLevel;
            section.title = withoutHtml(line.mid(lineLevel)).trimmed();
        } else if (start >= 0 && lineLevel <= level) {
            end = i;
            break;
        }
    }
    if (start < 0)
        return section;

    QStringList body;
    fence = false;
    for (int i = start + 1; i < end; ++i) {
        const QString& line = lines.at(i);
        if (line.trimmed().startsWith(QLatin1String("```")))
            fence = !fence;
        body << (fence ? line : withoutHtml(line));
    }
    QTextDocument doc;
    doc.setMarkdown(body.join(QLatin1Char('\n')), QTextDocument::MarkdownDialectGitHub);
    // Links stay only when they lead to Ikemen GO's own pages, which open in the browser.
    section.html = SafeHtml::clean(plainTags(doc.toHtml()), [](const QString& href) {
        return href.startsWith(QLatin1String("https://github.com/ikemen-engine/")) ? href : QString();
    });
    static const QRegularExpression paragraph(QStringLiteral("<p>(.*?)</p>"),
                                              QRegularExpression::DotMatchesEverythingOption);
    for (auto it = paragraph.globalMatch(section.html); it.hasNext();) {
        const QString text = SafeHtml::plainText(it.next().captured(1));
        if (!text.isEmpty()) {
            section.summary = SafeHtml::firstSentence(text);
            break;
        }
    }
    return section;
}

QString IkemenWiki::cacheFile(const QString& page) const
{
    return QDir(m_cacheFolder).filePath(page + QStringLiteral(".md"));
}

IkemenWiki::Section IkemenWiki::section(const QString& docUrl, bool fetch)
{
    QString page;
    QString anchor;
    if (!parseUrl(docUrl, &page, &anchor))
        return {};
    const QFileInfo cached(cacheFile(page));
    if (!m_cacheFolder.isEmpty() && cached.isFile() && cached.size() <= kMaxPageBytes) {
        QFile file(cached.filePath());
        if (file.open(QIODevice::ReadOnly)) {
            Section found = extract(QString::fromUtf8(file.readAll()), anchor);
            if (fetch && cached.lastModified().daysTo(QDateTime::currentDateTime()) >= kRefreshDays)
                this->fetch(page);
            return found;
        }
    }
    Section waiting;
    if (fetch) {
        m_errors.remove(page);
        this->fetch(page);
    }
    waiting.pending = m_fetching.contains(page);
    waiting.error = m_errors.value(page);
    return waiting;
}

void IkemenWiki::fetch(const QString& page)
{
    if (m_cacheFolder.isEmpty() || m_fetching.contains(page))
        return;
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request(QUrl(kRawAddress + page + QStringLiteral(".md")));
    request.setTransferTimeout(kTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OpenFactoryStudio"));
    QNetworkReply* reply = m_network->get(request);
    m_fetching.insert(page);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > kMaxPageBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, page] {
        reply->deleteLater();
        m_fetching.remove(page);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status != 200) {
            m_errors.insert(page, reply->error() != QNetworkReply::NoError ? reply->errorString()
                                                                           : QStringLiteral("HTTP %1").arg(status));
        } else {
            const QByteArray data = reply->readAll();
            QDir().mkpath(m_cacheFolder);
            QSaveFile file(cacheFile(page));
            if (data.size() <= kMaxPageBytes && file.open(QIODevice::WriteOnly) && file.write(data) == data.size() &&
                file.commit())
                m_errors.remove(page);
            else
                m_errors.insert(page, file.errorString());
        }
        Q_EMIT DocumentationUpdates::instance().changed();
    });
}

} // namespace OFS::Mugen
