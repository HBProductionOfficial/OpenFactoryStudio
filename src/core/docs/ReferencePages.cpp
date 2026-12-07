#include "core/docs/ReferencePages.h"

#include "core/docs/SafeHtml.h"
#include "core/syntax/SyntaxDatabase.h"

#include <QCoreApplication>
#include <QRegularExpression>

namespace OFS::ReferencePages {

namespace {

struct Texts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::ReferencePages)
};

QString slug(const QString& section)
{
    return section.toLower().replace(QLatin1Char(' '), QLatin1Char('-'));
}

const SyntaxBlock* blockNamed(const SyntaxDatabase& syntax, const QString& fileType, const QString& name)
{
    const SyntaxFileType* file = syntax.fileType(fileType);
    if (!file)
        return nullptr;
    for (const SyntaxBlock& block : file->blocks) {
        if (block.name.compare(name, Qt::CaseInsensitive) == 0)
            return &block;
    }
    return nullptr;
}

void addStem(QStringList& stems, const QString& stem)
{
    if (!stems.contains(stem))
        stems << stem;
}

QString countWord(int count)
{
    switch (count) {
    case 2:
        return Texts::tr("Two");
    case 3:
        return Texts::tr("Three");
    case 4:
        return Texts::tr("Four");
    default:
        return QString::number(count);
    }
}

QString valueText(const SyntaxParam& param)
{
    static const QRegularExpression counted(QStringLiteral("^(int|float|exp|ifloat)(\\d)?([a-z]*)$"));
    const QString type = param.type.toLower();
    const QString words = param.list.join(QStringLiteral(", "));
    if (type == QLatin1String("keyword"))
        return Texts::tr("One of these words: %1.").arg(words);
    if (type == QLatin1String("expkeyword") || type == QLatin1String("exp2keyword"))
        return Texts::tr("One of these words, or an expression: %1.").arg(words);
    if (type == QLatin1String("string"))
        return Texts::tr("Text in double quotes.");
    if (type == QLatin1String("ustring"))
        return Texts::tr("Text.");
    if (type == QLatin1String("file"))
        return Texts::tr("A file name, usually next to this file.");
    if (type == QLatin1String("intvec"))
        return param.max > 0 ? Texts::tr("Whole numbers separated by commas, up to %1 of them.").arg(param.max)
                             : Texts::tr("Whole numbers separated by commas.");
    if (type == QLatin1String("expvec"))
        return Texts::tr("Expressions separated by commas.");
    if (type == QLatin1String("expb"))
        return Texts::tr("An expression. 0 means no, anything else means yes.");
    if (type == QLatin1String("exp2b"))
        return Texts::tr("Two expressions. For each, 0 means no and anything else means yes.");
    if (type == QLatin1String("hitflags"))
        return Texts::tr("Hit flags: letters like H, L, A, M, F and D, maybe with + or - after them.");
    if (type == QLatin1String("guardflags"))
        return Texts::tr("Guard flags: the letters H, L, A or M.");
    if (type == QLatin1String("hitattr"))
        return Texts::tr("A hit attribute: S, C or A for the state type, then pairs like NA, SA or HP.");
    const QRegularExpressionMatch m = counted.match(type);
    if (!m.hasMatch())
        return {};
    const QString kind = m.captured(1);
    const int count = m.captured(2).isEmpty() ? 1 : m.captured(2).toInt();
    const bool whole = kind == QLatin1String("int") || m.captured(3) == QLatin1String("i");
    const bool expression = kind == QLatin1String("exp");
    if (count == 1) {
        if (expression && m.captured(3).isEmpty())
            return Texts::tr("An expression.");
        if (expression)
            return whole ? Texts::tr("A whole number, or an expression that works one out.")
                         : Texts::tr("A number, or an expression that works one out.");
        return whole ? Texts::tr("A whole number.") : Texts::tr("A number. It can have decimals.");
    }
    if (expression && m.captured(3).isEmpty())
        return Texts::tr("%1 expressions, separated by commas.").arg(countWord(count));
    if (expression)
        return whole ? Texts::tr("%1 whole numbers or expressions, separated by commas.").arg(countWord(count))
                     : Texts::tr("%1 numbers or expressions, separated by commas.").arg(countWord(count));
    return whole ? Texts::tr("%1 whole numbers, separated by commas.").arg(countWord(count))
                 : Texts::tr("%1 numbers, separated by commas.").arg(countWord(count));
}

QString partText(const QString& key)
{
    const QString part = key.section(QLatin1Char('.'), -1).toLower();
    static const QList<std::pair<const char*, const char*>> parts{
        {"spr", QT_TRANSLATE_NOOP("OFS::ReferencePages", "The sprite to show: group, number.")},
        {"anim", QT_TRANSLATE_NOOP("OFS::ReferencePages", "The animation to play, by its action number.")},
        {"font", QT_TRANSLATE_NOOP("OFS::ReferencePages",
                                   "The font: its number, its color bank, then 1 to align left, 0 to center or -1 to "
                                   "align right.")},
        {"offset", QT_TRANSLATE_NOOP("OFS::ReferencePages", "Where it shows: x, y.")},
        {"pos", QT_TRANSLATE_NOOP("OFS::ReferencePages", "Where it shows: x, y.")},
        {"scale", QT_TRANSLATE_NOOP("OFS::ReferencePages", "How much it is stretched: x, y. 1 is the normal size.")},
        {"facing", QT_TRANSLATE_NOOP("OFS::ReferencePages", "1 faces right, -1 faces left.")},
        {"vfacing", QT_TRANSLATE_NOOP("OFS::ReferencePages", "1 is upright, -1 is upside down.")},
        {"layerno",
         QT_TRANSLATE_NOOP("OFS::ReferencePages", "The layer it is drawn on. A higher layer draws over a lower one.")},
        {"snd", QT_TRANSLATE_NOOP("OFS::ReferencePages", "The sound to play: group, number.")},
        {"text", QT_TRANSLATE_NOOP("OFS::ReferencePages", "The text to show.")},
        {"displaytime", QT_TRANSLATE_NOOP("OFS::ReferencePages", "How many ticks it stays on screen.")},
        {"time", QT_TRANSLATE_NOOP("OFS::ReferencePages", "How many ticks it lasts.")},
        {"starttime", QT_TRANSLATE_NOOP("OFS::ReferencePages", "The tick it starts on.")},
        {"window", QT_TRANSLATE_NOOP("OFS::ReferencePages", "The area it is cut to: x1, y1, x2, y2.")},
        {"spacing", QT_TRANSLATE_NOOP("OFS::ReferencePages", "The gap between items: x, y.")},
        {"vel", QT_TRANSLATE_NOOP("OFS::ReferencePages", "How far it moves each tick: x, y.")},
        {"velocity", QT_TRANSLATE_NOOP("OFS::ReferencePages", "How far it moves each tick: x, y.")},
        {"color", QT_TRANSLATE_NOOP("OFS::ReferencePages", "A color: red, green, blue, each from 0 to 255.")},
        {"trans", QT_TRANSLATE_NOOP("OFS::ReferencePages", "How it blends with what is behind it.")},
        {"alpha", QT_TRANSLATE_NOOP("OFS::ReferencePages",
                                    "How much of it and of what is behind it shows: source, destination, each from 0 "
                                    "to 256.")},
        {"tile", QT_TRANSLATE_NOOP("OFS::ReferencePages", "Whether it repeats: x, y. 0 shows it once.")},
    };
    for (const auto& [name, text] : parts) {
        if (part == QLatin1String(name))
            return Texts::tr(text);
    }
    return {};
}

QString versionText(const QString& version)
{
    const QString v = version.toLower();
    if (v.isEmpty() || v == QLatin1String("dosbeta"))
        return {};
    if (v == QLatin1String("winbeta"))
        return QStringLiteral("WinMUGEN");
    if (v == QLatin1String("ikemen"))
        return QStringLiteral("Ikemen GO");
    if (v == QLatin1String("ikemendev"))
        return Texts::tr("a newer Ikemen GO");
    return QStringLiteral("M.U.G.E.N ") + version;
}

QString keyText(const SyntaxParam& param, const SyntaxBlock& block)
{
    QStringList lines;
    if (const QString part = partText(param.name); !part.isEmpty())
        lines << part;
    if (const QString value = valueText(param); !value.isEmpty())
        lines << value;
    if (param.prefixes.contains(QLatin1Char('S')))
        lines << Texts::tr("Put S before the number for the character's own file, or F for the common one.");
    if (param.required)
        lines << Texts::tr("It is required.");
    else if (param.nil)
        lines << Texts::tr("It can be left out.");
    const QString minver = param.minver.isEmpty() ? block.minver : param.minver;
    if (const QString version = versionText(minver); !version.isEmpty())
        lines << Texts::tr("It needs %1 or newer.").arg(version);
    if (const QString version = versionText(param.deprecated); !version.isEmpty())
        lines << Texts::tr("%1 and newer don't use it anymore.").arg(version);
    return lines.join(QLatin1Char(' '));
}

QString blockTitle(const SyntaxBlock& block)
{
    return block.typeName.isEmpty() ? QStringLiteral("[%1]").arg(block.section)
                                    : QStringLiteral("[%1] %2").arg(block.section, block.typeName);
}

} // namespace

QStringList stems(const DocTopic& topic, const SyntaxDatabase* syntax)
{
    QStringList out;
    if (topic.kind == QLatin1String("sctrl") || topic.kind == QLatin1String("trigger"))
        return {topic.kind + QLatin1Char('.') + topic.name.toLower()};
    if (topic.kind == QLatin1String("statedef"))
        return {QStringLiteral("key.state.statedef")};
    if (topic.kind == QLatin1String("air") || topic.kind == QLatin1String("zss") ||
        topic.kind == QLatin1String("redirect"))
        return {topic.kind};
    if (topic.kind != QLatin1String("key"))
        return {};
    // Controllers in a command file are state controllers too.
    QStringList fileTypes{topic.fileType};
    if (topic.fileType == QLatin1String("command"))
        fileTypes << QStringLiteral("state");
    if (topic.name.compare(QLatin1String("State"), Qt::CaseInsensitive) == 0)
        return {QStringLiteral("key.state.state")};
    if (!syntax)
        return {};
    for (const QString& fileType : std::as_const(fileTypes)) {
        QString type = fileType;
        const SyntaxBlock* block = blockNamed(*syntax, type, topic.name);
        for (int depth = 0; block && depth < 4; ++depth) {
            // Blocks named "]..." are only shared parts of others.
            if (!block->name.startsWith(QLatin1Char(']')))
                addStem(out, QStringLiteral("key.%1.%2").arg(type, slug(block->section)));
            if (block->base.isEmpty())
                break;
            QString base = block->base;
            if (base.contains(QLatin1Char('.'))) {
                type = base.section(QLatin1Char('.'), 0, 0);
                base = base.section(QLatin1Char('.'), 1);
            } else if (!base.contains(QLatin1Char('>')) && !block->typeName.isEmpty()) {
                base = block->section + QLatin1Char('>') + base; // "BG>Anim" takes after "Normal" of its section
            }
            block = blockNamed(*syntax, type, base);
        }
    }
    return out;
}

QString paramOf(const DocTopic& topic)
{
    if (topic.kind == QLatin1String("statedef"))
        return topic.name;
    if (topic.kind == QLatin1String("redirect"))
        return topic.name.toLower();
    return topic.param;
}

bool findRow(const QString& html, const QString& param, Row* row)
{
    if (param.isEmpty())
        return false;
    static const QRegularExpression digits(QStringLiteral("\\d+"));
    QString general = param.toLower();
    general.replace(digits, QStringLiteral("n"));
    for (const QString& name : {param.toLower(), general}) {
        const QString anchor = QStringLiteral("param-") + name;
        const QString mark = QStringLiteral("<a name=\"%1\"").arg(anchor);
        const qsizetype at = html.indexOf(mark, 0, Qt::CaseInsensitive);
        if (at < 0)
            continue;
        if (row) {
            // The description is the row's last cell.
            static const QRegularExpression rowEnds(QStringLiteral("</tr>|<tr[\\s>]|</table>"),
                                                    QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch end = rowEnds.match(html, at);
            const QString cells = html.mid(at, end.hasMatch() ? end.capturedStart() - at : -1);
            const qsizetype cell = cells.lastIndexOf(QLatin1String("<td"), -1, Qt::CaseInsensitive);
            const QString text = cell < 0 ? QString() : cells.mid(cells.indexOf(QLatin1Char('>'), cell) + 1);
            row->anchor = anchor;
            row->summary = SafeHtml::firstSentence(SafeHtml::plainText(text));
        }
        return true;
    }
    return false;
}

QString pageTitle(const QString& html)
{
    static const QRegularExpression heading(QStringLiteral("<h2[^>]*>(.*?)</h2>"),
                                            QRegularExpression::CaseInsensitiveOption |
                                                QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch m = heading.match(html);
    return m.hasMatch() ? SafeHtml::plainText(m.captured(1)) : QString();
}

DocPage generated(const SyntaxDatabase& syntax, const QString& fileType, const QString& blockName, const QString& param)
{
    QStringList fileTypes{fileType};
    if (fileType == QLatin1String("command"))
        fileTypes << QStringLiteral("state");
    const SyntaxBlock* block = nullptr;
    QString type;
    for (const QString& candidate : std::as_const(fileTypes)) {
        if ((block = blockNamed(syntax, candidate, blockName))) {
            type = candidate;
            break;
        }
    }
    if (!block)
        return {};
    const QList<SyntaxParam> params = syntax.params(type, *block);
    DocPage page;
    page.title = blockTitle(*block);
    page.source = Texts::tr("From what Open Factory Studio knows about this file");
    QString html;
    const SyntaxParam* clicked = param.isEmpty() ? nullptr : syntax.param(type, *block, param);
    if (clicked) {
        const QString text = keyText(*clicked, *block);
        html += QStringLiteral("<h3>%1</h3><p>%2</p>").arg(param.toHtmlEscaped(), text.toHtmlEscaped());
        page.summary = text.isEmpty() ? QString() : SafeHtml::firstSentence(text);
    }
    html += QStringLiteral("<p>%1</p><table cellspacing=\"0\" cellpadding=\"3\">")
                .arg(Texts::tr("The keys of this section:").toHtmlEscaped());
    for (const SyntaxParam& p : params) {
        html += QStringLiteral("<tr><td><a name=\"param-%1\"></a><b>%2</b></td><td>%3</td></tr>")
                    .arg(p.name.toLower().toHtmlEscaped(), p.name.toHtmlEscaped(), keyText(p, *block).toHtmlEscaped());
    }
    html += QStringLiteral("</table>");
    page.html = html;
    if (page.summary.isEmpty())
        page.summary = Texts::tr("A key of the %1 section.").arg(page.title);
    return page;
}

} // namespace OFS::ReferencePages
