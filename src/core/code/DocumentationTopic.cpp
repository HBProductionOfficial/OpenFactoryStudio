#include "core/code/DocumentationTopic.h"

#include "core/code/CodeLine.h"
#include "core/code/DocumentationTopicParts.h"
#include "core/syntax/SyntaxDatabase.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextDocument>

namespace OFS {

using namespace DocTopicParts;

namespace {

struct Section
{
    QString name;
    QString header;
    QString typeValue;
    int headerStart = 0;
};

// Only a typed section is searched for its type, since another long section would be read to its end each time.
Section sectionOf(const QTextBlock& block, const SyntaxDatabase& syntax, const QString& fileType)
{
    Section section;
    QTextBlock header = block;
    for (; header.isValid(); header = header.previous()) {
        const CodeLine line = CodeLine::parse(header.text());
        if (line.kind != CodeLine::Kind::Section)
            continue;
        section.header = line.header;
        section.headerStart = line.headerStart;
        section.name = line.header.section(QLatin1Char(' '), 0, 0).section(QLatin1Char(','), 0, 0).trimmed();
        break;
    }
    if (!header.isValid() || !syntax.isTypedSection(fileType, section.header))
        return section;
    for (QTextBlock b = header.next(); b.isValid(); b = b.next()) {
        const CodeLine line = CodeLine::parse(b.text());
        if (line.kind == CodeLine::Kind::Section)
            break;
        if (line.kind == CodeLine::Kind::KeyValue &&
            line.key.compare(QLatin1String("type"), Qt::CaseInsensitive) == 0) {
            section.typeValue = line.value.trimmed();
            break;
        }
    }
    return section;
}

bool is(const QString& a, const char* b)
{
    return a.compare(QLatin1String(b), Qt::CaseInsensitive) == 0;
}

bool isCommonStateKey(const QString& key)
{
    static const QRegularExpression trigger(QStringLiteral("^trigger(all|\\d+)$"),
                                            QRegularExpression::CaseInsensitiveOption);
    return trigger.match(key).hasMatch() || is(key, "persistent") || is(key, "ignorehitpause");
}

bool isStateFile(const QString& fileType)
{
    return fileType == QLatin1String("state") || fileType == QLatin1String("command");
}

bool inString(const QList<CodeToken>& tokens, int at)
{
    for (const CodeToken& t : tokens) {
        if (t.kind == CodeToken::Kind::String && at > t.start && at < t.start + t.length)
            return true;
    }
    return false;
}

const QStringList& frameFields()
{
    static const QStringList fields{QStringLiteral("group"), QStringLiteral("image"),  QStringLiteral("x"),
                                    QStringLiteral("y"),     QStringLiteral("time"),   QStringLiteral("flip"),
                                    QStringLiteral("trans"), QStringLiteral("xscale"), QStringLiteral("yscale"),
                                    QStringLiteral("angle")};
    return fields;
}

DocTopic airTopic(const CodeLine& line, const QString& text, int at, int start, int end, int base)
{
    auto air = [&](const QString& param, bool weak) {
        return topic(QStringLiteral("air"), QStringLiteral("Action"), param, QStringLiteral("air"), base + start,
                     base + end, weak);
    };
    if (line.kind == CodeLine::Kind::Section)
        return air(QString(), isNumber(text.mid(start, end - start)));
    if (line.kind == CodeLine::Kind::KeyValue) {
        const QString key = line.key.toLower();
        static const QStringList boxes{QStringLiteral("clsn1"), QStringLiteral("clsn2"), QStringLiteral("clsn1default"),
                                       QStringLiteral("clsn2default")};
        if (!boxes.contains(key))
            return {};
        return air(key, at > line.keyStart + line.keyLength);
    }
    const QString code = text.left(line.commentStart >= 0 ? line.commentStart : text.size()).trimmed();
    if (code.startsWith(QLatin1String("loopstart"), Qt::CaseInsensitive))
        return air(QStringLiteral("loopstart"), false);
    if (code.startsWith(QLatin1String("interpolate"), Qt::CaseInsensitive))
        return air(QStringLiteral("interpolate"), false);
    const int field = int(text.left(at).count(QLatin1Char(',')));
    return field < frameFields().size() ? air(frameFields().at(field), true) : DocTopic();
}

// The number or label of a header opens the section's page too, unless a reference is there.
DocTopic headerTopic(const Section& section, const SyntaxDatabase& syntax, const QString& fileType, int start, int end,
                     int base)
{
    const bool weak = start > section.headerStart + int(section.name.size());
    if (isStateFile(fileType) && is(section.name, "State"))
        return topic(QStringLiteral("key"), QStringLiteral("State"), {}, fileType, base + start, base + end, weak);
    const SyntaxBlock* block = blockForHeader(syntax, fileType, section.header, section.typeValue);
    if (!block)
        return {};
    return topic(QStringLiteral("key"), block->name, {}, fileType, base + start, base + end, weak);
}

DocTopic keyTopic(const Section& section, const QString& rawKey, const SyntaxDatabase& syntax, const QString& fileType,
                  int start, int end, int base, bool weak)
{
    const QString key = rawKey.toLower();
    const bool statedef = is(section.name, "Statedef");
    if (statedef && documentedStatedefParams().contains(key))
        return topic(QStringLiteral("statedef"), key, {}, fileType, base + start, base + end, weak);
    const bool state = isStateFile(fileType) && is(section.name, "State");
    if (state && isCommonStateKey(key))
        return topic(QStringLiteral("key"), QStringLiteral("State"), key, fileType, base + start, base + end, weak);
    if (state && section.typeValue.isEmpty())
        return {};
    const SyntaxBlock* found = state ? syntax.findBlock(fileType, section.header, section.typeValue)
                                     : blockForHeader(syntax, fileType, section.header, section.typeValue);
    // Only a controller the database knows, by its own name: the type's text never names a page itself.
    if (state && (!found || found->typeName.isEmpty()))
        return {};
    if (state && key == QLatin1String("type"))
        return topic(QStringLiteral("sctrl"), found->typeName, {}, fileType, base + start, base + end, weak);
    // The type of a [BG] or [BGCtrl] chooses its block, so the database lists it with none of them.
    if (found && !state && key == QLatin1String("type") && syntax.isTypedSection(fileType, section.header))
        return topic(QStringLiteral("key"), found->name, key, fileType, base + start, base + end, weak);
    if (!found || !syntax.param(fileType, *found, key))
        return {};
    if (state)
        return topic(QStringLiteral("sctrl"), found->typeName, key, fileType, base + start, base + end, weak);
    return topic(QStringLiteral("key"), found->name, key, fileType, base + start, base + end, weak);
}

// In a select file line like "kfm, stages/kfm.def, order=2", an option and randomselect open their own rows.
DocTopic selectLineTopic(const Section& section, const QString& text, int start, int end, const SyntaxDatabase& syntax,
                         const QString& fileType, int base)
{
    if (fileType != QLatin1String("select") || !(is(section.name, "Characters") || is(section.name, "ExtraStages")))
        return {};
    const SyntaxBlock* block = blockForHeader(syntax, fileType, section.header, {});
    if (!block)
        return {};
    const QString word = text.mid(start, end - start).toLower();
    int next = end;
    while (next < text.size() && text.at(next).isSpace())
        ++next;
    const bool option = next < text.size() && text.at(next) == QLatin1Char('=');
    const QString param = option || word == QLatin1String("randomselect") ? word : QString();
    return topic(QStringLiteral("key"), block->name, param, fileType, base + start, base + end, true);
}

DocTopic valueTopic(const Section& section, const CodeLine& line, const QString& text, int at,
                    const SyntaxDatabase& syntax, const QString& fileType, int base)
{
    const auto [start, end] = wordAround(text, at);
    if (start == end)
        return {};
    const QString word = text.mid(start, end - start);
    if (is(line.key, "type") && is(section.name, "State"))
        return topic(QStringLiteral("sctrl"), word, {}, fileType, base + start, base + end);
    // Only state code has expressions.
    if (!isStateFile(fileType))
        return keyTopic(section, line.key, syntax, fileType, start, end, base, true);
    // const(data.life) names a constant, though Life is a trigger too.
    if (const DocTopic found = constTopic(text, line.tokens, at, syntax, base); found.isValid())
        return found;
    const bool dotted = (start > 0 && text.at(start - 1) == QLatin1Char('.')) ||
                        (end < text.size() && text.at(end) == QLatin1Char('.'));
    if (const SyntaxTrigger* trigger = syntax.trigger(word); trigger && !dotted && !inString(line.tokens, at)) {
        QString name = trigger->name;
        name.remove(QLatin1Char('*')); // "ProjHit*" covers "ProjHit1000"
        return topic(QStringLiteral("trigger"), name, {}, fileType, base + start, base + end);
    }
    // A string compared with a trigger, like command = "x", opens the trigger.
    for (const DocTopic& found : {redirectTopic(text, line.tokens, at, syntax, fileType, base),
                                  ownerTriggerTopic(text, line.tokens, at, syntax, fileType, base)}) {
        if (found.isValid())
            return found;
    }
    return keyTopic(section, line.key, syntax, fileType, start, end, base, true);
}

} // namespace

const QSet<QString>& documentedStatedefParams()
{
    static const QSet<QString> params{
        QStringLiteral("type"),          QStringLiteral("movetype"),       QStringLiteral("physics"),
        QStringLiteral("anim"),          QStringLiteral("velset"),         QStringLiteral("ctrl"),
        QStringLiteral("poweradd"),      QStringLiteral("juggle"),         QStringLiteral("facep2"),
        QStringLiteral("hitdefpersist"), QStringLiteral("movehitpersist"), QStringLiteral("hitcountpersist"),
        QStringLiteral("sprpriority"),
    };
    return params;
}

DocTopic documentationTopicAt(const QTextDocument& document, int position, const SyntaxDatabase& syntax,
                              const QString& fileType)
{
    if (fileType == QLatin1String("zss"))
        return zssTopicAt(document, position, syntax);
    if (fileType == QLatin1String("lua") || fileType == QLatin1String("glsl") || fileType == QLatin1String("movelist"))
        return {};
    const QTextBlock block = document.findBlock(position);
    const QString text = block.text();
    const int at = position - block.position();
    if (!block.isValid() || at < 0 || at > text.size())
        return {};
    const CodeLine line = CodeLine::parse(text);
    if (line.kind == CodeLine::Kind::Blank || line.kind == CodeLine::Kind::Comment)
        return {};
    const auto [start, end] = wordAround(text, at);
    if (start == end || (line.commentStart >= 0 && start >= line.commentStart))
        return {};
    const int base = block.position();
    const Section section = sectionOf(block, syntax, fileType);
    static const QRegularExpression air(QStringLiteral("^begin\\s+action\\b"),
                                        QRegularExpression::CaseInsensitiveOption);
    if (air.match(section.header).hasMatch())
        return airTopic(line, text, at, start, end, base);
    if (line.kind == CodeLine::Kind::Section)
        return headerTopic(section, syntax, fileType, start, end, base);
    if (const DocTopic found = selectLineTopic(section, text, start, end, syntax, fileType, base); found.isValid())
        return found;
    if (line.kind == CodeLine::Kind::Raw)
        return {};
    if (at >= line.keyStart && at <= line.keyStart + line.keyLength && line.keyLength > 0)
        return keyTopic(section, line.key, syntax, fileType, line.keyStart, line.keyStart + line.keyLength, base,
                        false);
    // The number in var(12) = 5 belongs to its key.
    if (line.indexStart >= 0 && at >= line.indexStart && at <= line.indexStart + line.indexLength)
        return keyTopic(section, line.key, syntax, fileType, start, end, base, true);
    if (at < line.valueStart)
        return {};
    return valueTopic(section, line, text, at, syntax, fileType, base);
}

} // namespace OFS
