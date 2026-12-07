#include "core/syntax/SyntaxDatabase.h"

#include "core/settings/Config.h"

#include <QFile>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <algorithm>

namespace OFS {

namespace {

bool boolAttr(const QXmlStreamAttributes& a, const char* name)
{
    return Config::decodeBool(a.value(QLatin1String(name)).toString(), false);
}

int literalLength(const QString& pattern)
{
    return int(pattern.size() - pattern.count(QLatin1Char('*')));
}

// "[ja.Quotes]": localized sections carry a two-letter language prefix.
QString withoutLanguage(const QString& header)
{
    const QString h = header.trimmed();
    if (h.size() > 3 && h.at(2) == QLatin1Char('.') && h.at(0).isLetter() && h.at(1).isLetter() && !h.at(3).isSpace())
        return h.mid(3);
    return h;
}

QString firstWord(const QString& value)
{
    const QString v = value.trimmed();
    qsizetype end = 0;
    while (end < v.size() && !v.at(end).isSpace())
        ++end;
    return v.left(end);
}

QStringList listAttr(const QXmlStreamAttributes& a, const char* name)
{
    QStringList out;
    for (const QString& part : a.value(QLatin1String(name)).toString().split(QLatin1Char(','), Qt::SkipEmptyParts))
        out << part.trimmed();
    return out;
}

} // namespace

SyntaxDatabase::SyntaxDatabase() = default;
SyntaxDatabase::~SyntaxDatabase() = default;

bool SyntaxDatabase::load(const QString& path, QString* error)
{
    clear();
    return merge(path, error);
}

bool SyntaxDatabase::loadFromData(const QByteArray& xml, QString* error)
{
    clear();
    return read(xml, error);
}

bool SyntaxDatabase::merge(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return read(file.readAll(), error);
}

bool SyntaxDatabase::mergeFromData(const QByteArray& xml, QString* error)
{
    return read(xml, error);
}

void SyntaxDatabase::clear()
{
    m_files.clear();
    m_fileOrder.clear();
    m_triggers.clear();
    m_redirects.clear();
    m_redirectDocs.clear();
    m_consts.clear();
    const QMutexLocker lock(&m_cacheMutex);
    m_paramCache.clear();
}

bool SyntaxDatabase::read(const QByteArray& xml, QString* error)
{
    QXmlStreamReader r(xml);
    if (!r.readNextStartElement() || r.name() != QLatin1String("syntax")) {
        if (error)
            *error = QStringLiteral("not a syntax database");
        return false;
    }
    while (r.readNextStartElement()) {
        const auto attrs = r.attributes();
        if (r.name() == QLatin1String("file")) {
            SyntaxFileType ft;
            ft.type = attrs.value(QLatin1String("type")).toString();
            while (r.readNextStartElement()) {
                if (r.name() != QLatin1String("block")) {
                    r.skipCurrentElement();
                    continue;
                }
                const auto ba = r.attributes();
                SyntaxBlock block;
                QString type = ba.value(QLatin1String("type")).toString();
                type.replace(QLatin1String("::"), QLatin1String(":"));
                const qsizetype colon = type.indexOf(QLatin1Char(':'));
                if (colon >= 0) {
                    block.base = type.mid(colon + 1).trimmed();
                    type = type.left(colon);
                }
                block.name = type.trimmed();
                const qsizetype gt = block.name.indexOf(QLatin1Char('>'));
                block.section = (gt >= 0 ? block.name.left(gt) : block.name).trimmed();
                block.typeName = gt >= 0 ? block.name.mid(gt + 1).trimmed() : QString();
                block.minver = ba.value(QLatin1String("minver")).toString();
                block.deprecated = ba.value(QLatin1String("deprecated")).toString();
                block.doc = ba.value(QLatin1String("doc")).toString();
                block.required = boolAttr(ba, "required");
                block.raw = boolAttr(ba, "raw");
                while (r.readNextStartElement()) {
                    if (r.name() == QLatin1String("param")) {
                        const auto pa = r.attributes();
                        SyntaxParam p;
                        p.name = pa.value(QLatin1String("name")).toString();
                        p.type = pa.value(QLatin1String("type")).toString();
                        p.required = boolAttr(pa, "required");
                        p.optional = listAttr(pa, "optional");
                        p.max = pa.value(QLatin1String("max")).toInt();
                        // max="0" says there is no limit; only the Ikemen GO part needs to say so.
                        if (pa.hasAttribute(QLatin1String("max")) && p.max == 0)
                            p.ikemenMax = -1;
                        p.list = listAttr(pa, "list");
                        p.prefixes = pa.value(QLatin1String("char")).toString();
                        p.indexed = pa.value(QLatin1String("format")) == QLatin1String("indexed");
                        p.nil = boolAttr(pa, "nil");
                        p.minver = pa.value(QLatin1String("minver")).toString();
                        p.deprecated = pa.value(QLatin1String("deprecated")).toString();
                        p.doc = pa.value(QLatin1String("doc")).toString();
                        block.params << p;
                    }
                    r.skipCurrentElement();
                }
                ft.blocks << block;
            }
            mergeFileType(ft);
        } else if (r.name() == QLatin1String("consts")) {
            QStringList& names = m_consts[attrs.value(QLatin1String("name")).toString().toLower()];
            while (r.readNextStartElement()) {
                if (r.name() == QLatin1String("const")) {
                    const QString name = r.attributes().value(QLatin1String("name")).toString();
                    if (!names.contains(name, Qt::CaseInsensitive))
                        names << name;
                }
                r.skipCurrentElement();
            }
        } else if (r.name() == QLatin1String("trigger")) {
            SyntaxTrigger t;
            t.name = attrs.value(QLatin1String("name")).toString();
            t.type = attrs.value(QLatin1String("type")).toString();
            t.list = listAttr(attrs, "list");
            t.context = listAttr(attrs, "context");
            t.minver = attrs.value(QLatin1String("minver")).toString();
            t.deprecated = attrs.value(QLatin1String("deprecated")).toString();
            t.doc = attrs.value(QLatin1String("doc")).toString();
            const auto known = std::find_if(m_triggers.begin(), m_triggers.end(), [&t](const SyntaxTrigger& other) {
                return other.name.compare(t.name, Qt::CaseInsensitive) == 0;
            });
            if (known == m_triggers.end()) {
                m_triggers << t;
            } else {
                if (!t.type.isEmpty() && t.type.compare(known->type, Qt::CaseInsensitive) != 0)
                    known->ikemenType = t.type;
                if (!t.list.isEmpty() && t.list != known->list)
                    known->ikemenList = t.list;
            }
            r.skipCurrentElement();
        } else if (r.name() == QLatin1String("redirect")) {
            const QString name = attrs.value(QLatin1String("name")).toString();
            if (!m_redirects.contains(name, Qt::CaseInsensitive))
                m_redirects << name;
            if (const QString doc = attrs.value(QLatin1String("doc")).toString(); !doc.isEmpty())
                m_redirectDocs.insert(name.toLower(), doc);
            r.skipCurrentElement();
        } else {
            r.skipCurrentElement();
        }
    }
    {
        const QMutexLocker lock(&m_cacheMutex);
        m_paramCache.clear();
    }
    if (r.hasError()) {
        if (error)
            *error = QStringLiteral("line %1: %2").arg(r.lineNumber()).arg(r.errorString());
        return false;
    }
    return true;
}

void SyntaxDatabase::mergeFileType(const SyntaxFileType& incoming)
{
    const QString key = incoming.type.toLower();
    auto it = m_files.find(key);
    if (it == m_files.end()) {
        m_fileOrder << incoming.type;
        SyntaxFileType empty;
        empty.type = incoming.type;
        it = m_files.insert(key, empty);
    }
    SyntaxFileType& ft = *it;
    QHash<QString, int> blockIndex;
    for (int i = 0; i < ft.blocks.size(); ++i)
        blockIndex.insert(ft.blocks.at(i).name.toLower(), i);
    QHash<int, QSet<QString>> paramNames;
    for (const SyntaxBlock& block : incoming.blocks) {
        const auto found = blockIndex.constFind(block.name.toLower());
        if (found == blockIndex.cend()) {
            blockIndex.insert(block.name.toLower(), int(ft.blocks.size()));
            ft.blocks << block;
            continue;
        }
        SyntaxBlock& existing = ft.blocks[*found];
        auto names = paramNames.find(*found);
        if (names == paramNames.end()) {
            QSet<QString> known;
            for (const SyntaxParam& q : std::as_const(existing.params))
                known.insert(q.name.toLower());
            names = paramNames.insert(*found, known);
        }
        auto override = [](SyntaxParam& target, const SyntaxParam& p) {
            if (!p.type.isEmpty() && p.type.compare(target.type, Qt::CaseInsensitive) != 0)
                target.ikemenType = p.type;
            if (p.ikemenMax < 0 && target.max != 0)
                target.ikemenMax = -1;
            else if (p.max > 0 && p.max != target.max)
                target.ikemenMax = p.max;
            if (!p.list.isEmpty() && p.list != target.list)
                target.ikemenList = p.list;
        };
        QList<SyntaxParam> inherited;
        bool inheritedRead = false;
        for (const SyntaxParam& p : block.params) {
            const QString lower = p.name.toLower();
            if (names->contains(lower)) {
                for (SyntaxParam& own : existing.params) {
                    if (own.name.compare(p.name, Qt::CaseInsensitive) == 0)
                        override(own, p);
                }
                continue;
            }
            if (!inheritedRead) {
                QSet<QString> seen;
                collectParams(incoming.type, existing, inherited, seen, 0);
                inheritedRead = true;
            }
            const auto base = std::find_if(inherited.cbegin(), inherited.cend(), [&p](const SyntaxParam& q) {
                return q.name.compare(p.name, Qt::CaseInsensitive) == 0;
            });
            names->insert(lower);
            if (base == inherited.cend()) {
                existing.params << p;
                continue;
            }
            SyntaxParam copy = *base;
            override(copy, p);
            existing.params << copy;
        }
        if (existing.doc.isEmpty())
            existing.doc = block.doc;
    }
    ft.sections.clear();
    ft.sectionBlocks.clear();
    for (int i = 0; i < ft.blocks.size(); ++i) {
        const QString section = ft.blocks.at(i).section;
        QList<int>& indexes = ft.sectionBlocks[section.toLower()];
        if (indexes.isEmpty())
            ft.sections << section;
        indexes << i;
    }
    std::stable_sort(ft.sections.begin(), ft.sections.end(),
                     [](const QString& a, const QString& b) { return literalLength(a) > literalLength(b); });
}

QString SyntaxDatabase::paramDoc(const SyntaxParam& param, const SyntaxBlock& block)
{
    if (!param.doc.isEmpty())
        return param.doc;
    const bool ikemenOnly = isIkemen(param.minver) || isIkemen(block.minver);
    return ikemenOnly ? block.doc : QString();
}

const SyntaxFileType* SyntaxDatabase::fileType(const QString& type) const
{
    auto it = m_files.constFind(type.toLower());
    return it != m_files.cend() ? &it.value() : nullptr;
}

QStringList SyntaxDatabase::fileTypes() const
{
    return m_fileOrder;
}

bool SyntaxDatabase::wildcardMatch(const QString& pattern, const QString& text)
{
    if (!pattern.contains(QLatin1Char('*')))
        return pattern.compare(text, Qt::CaseInsensitive) == 0;
    // Patterns are few and reused all the time, so cache them per thread.
    thread_local QHash<QString, QRegularExpression> cache;
    auto it = cache.find(pattern);
    if (it == cache.end()) {
        QString escaped = QRegularExpression::escape(pattern);
        escaped.replace(QLatin1String("\\*"), QLatin1String(".*"));
        it = cache.insert(pattern, QRegularExpression(QRegularExpression::anchoredPattern(escaped),
                                                      QRegularExpression::CaseInsensitiveOption));
    }
    return it->match(text).hasMatch();
}

bool SyntaxDatabase::headerMatchesSection(const QString& header, const QString& section)
{
    const QString h = header.trimmed();
    if (section.contains(QLatin1Char('*'))) {
        // "BG*Def" matches "BGDef" and "BG1Def". Trailing text after a space is allowed ("Scene 3").
        if (wildcardMatch(section, h))
            return true;
        const qsizetype space = h.indexOf(QLatin1Char(' '));
        return space > 0 && wildcardMatch(section, h.left(space));
    }
    if (h.compare(section, Qt::CaseInsensitive) == 0)
        return true;
    if (h.size() > section.size() && h.startsWith(section, Qt::CaseInsensitive)) {
        const QChar next = h.at(section.size());
        return next == QLatin1Char(' ') || next == QLatin1Char('\t') || next.isDigit() || next == QLatin1Char('-');
    }
    return false;
}

QString SyntaxDatabase::sectionFor(const QString& fileTypeName, const QString& header) const
{
    const SyntaxFileType* ft = fileType(fileTypeName);
    if (!ft)
        return {};
    const QString h = withoutLanguage(header);
    for (const QString& section : ft->sections) {
        if (headerMatchesSection(h, section))
            return section;
    }
    return {};
}

const SyntaxBlock* SyntaxDatabase::findBlock(const QString& fileTypeName, const QString& header,
                                             const QString& typeValue) const
{
    const SyntaxFileType* ft = fileType(fileTypeName);
    const QString section = sectionFor(fileTypeName, header);
    if (!ft || section.isEmpty())
        return nullptr;
    const SyntaxBlock* plain = nullptr;
    QList<const SyntaxBlock*> typed;
    for (int index : ft->sectionBlocks.value(section.toLower())) {
        const SyntaxBlock& b = ft->blocks.at(index);
        if (b.typeName.isEmpty()) {
            if (!plain)
                plain = &b;
        } else {
            typed << &b;
        }
    }
    // The engine reads only the first word of the type ("truetype font").
    const QString value = firstWord(typeValue);
    if (typed.isEmpty() || value.isEmpty())
        return plain;
    for (const SyntaxBlock* b : std::as_const(typed)) {
        if (wildcardMatch(b->typeName, value))
            return b;
    }
    if (section.compare(QLatin1String("State"), Qt::CaseInsensitive) != 0) {
        const SyntaxBlock* match = nullptr;
        for (const SyntaxBlock* b : std::as_const(typed)) {
            if (b->typeName.startsWith(value, Qt::CaseInsensitive)) {
                if (match && match->typeName.compare(b->typeName, Qt::CaseInsensitive) != 0)
                    return nullptr; // ambiguous
                match = b;
            }
        }
        if (match)
            return match;
    }
    // No typed block: the untyped one, when the section has one ("[Def] type = bitmap").
    return plain;
}

bool SyntaxDatabase::isTypedSection(const QString& fileTypeName, const QString& header) const
{
    return !sectionTypes(fileTypeName, header).isEmpty();
}

bool SyntaxDatabase::hasPlainBlock(const QString& fileTypeName, const QString& header) const
{
    const SyntaxFileType* ft = fileType(fileTypeName);
    const QString section = sectionFor(fileTypeName, header);
    if (!ft || section.isEmpty())
        return false;
    for (int index : ft->sectionBlocks.value(section.toLower())) {
        if (ft->blocks.at(index).typeName.isEmpty())
            return true;
    }
    return false;
}

QStringList SyntaxDatabase::sectionTypes(const QString& fileTypeName, const QString& header) const
{
    QStringList types;
    const SyntaxFileType* ft = fileType(fileTypeName);
    const QString section = sectionFor(fileTypeName, header);
    if (!ft || section.isEmpty())
        return types;
    for (int index : ft->sectionBlocks.value(section.toLower())) {
        const SyntaxBlock& b = ft->blocks.at(index);
        if (!b.typeName.isEmpty() && !types.contains(b.typeName))
            types << b.typeName;
    }
    return types;
}

bool SyntaxDatabase::keywordMatches(const QStringList& keywords, const QString& word)
{
    const QString w = word.trimmed();
    if (w.isEmpty())
        return false;
    int prefixMatches = 0;
    for (const QString& k : keywords) {
        if (k.compare(w, Qt::CaseInsensitive) == 0)
            return true;
        if (k.startsWith(w, Qt::CaseInsensitive))
            ++prefixMatches;
    }
    return prefixMatches == 1;
}

const SyntaxBlock* SyntaxDatabase::resolveBase(const QString& fileTypeName, const SyntaxBlock& block,
                                               QString* baseFileType) const
{
    QString file = fileTypeName;
    QString name = block.base;
    // "file.Block" refers to another file type when the prefix is a known file type.
    const qsizetype dot = name.indexOf(QLatin1Char('.'));
    if (dot > 0 && fileType(name.left(dot))) {
        file = name.left(dot);
        name = name.mid(dot + 1);
    }
    *baseFileType = file;
    const SyntaxFileType* ft = fileType(file);
    if (!ft)
        return nullptr;
    auto byName = [ft](const QString& wanted) -> const SyntaxBlock* {
        for (const SyntaxBlock& b : ft->blocks) {
            if (b.name.compare(wanted, Qt::CaseInsensitive) == 0)
                return &b;
        }
        return nullptr;
    };
    // 1. A block named like the base.
    if (const SyntaxBlock* b = byName(name))
        return b;
    // Older files write typed blocks with dots: "BG.Normal" is "BG>Normal" and
    // "BGCtrlDef.Visible" is "BGCtrl>Visible".
    if (name.contains(QLatin1Char('.'))) {
        const QString section = name.section(QLatin1Char('.'), 0, -2);
        const QString type = name.section(QLatin1Char('.'), -1);
        if (const SyntaxBlock* b = byName(section + QLatin1Char('>') + type))
            return b;
        if (section.endsWith(QLatin1String("CtrlDef"), Qt::CaseInsensitive)) {
            if (const SyntaxBlock* b = byName(section.chopped(3) + QLatin1Char('>') + type))
                return b;
        }
        name = type;
    }
    // 2. A typed block of the inheriting block's section.
    if (const SyntaxBlock* b = byName(block.section + QLatin1Char('>') + name); b && b != &block)
        return b;
    // 3. Any typed block whose type is the base.
    for (const SyntaxBlock& b : ft->blocks) {
        if (b.typeName.compare(name, Qt::CaseInsensitive) == 0)
            return &b;
    }
    return nullptr;
}

void SyntaxDatabase::collectParams(const QString& fileTypeName, const SyntaxBlock& block, QList<SyntaxParam>& out,
                                   QSet<QString>& seen, int depth) const
{
    for (const SyntaxParam& p : block.params) {
        const QString key = p.name.toLower();
        if (!seen.contains(key)) {
            seen.insert(key);
            out << p;
        }
    }
    if (block.base.isEmpty() || depth > 16)
        return;
    QString baseFile;
    if (const SyntaxBlock* base = resolveBase(fileTypeName, block, &baseFile))
        collectParams(baseFile, *base, out, seen, depth + 1);
}

QList<SyntaxParam> SyntaxDatabase::params(const QString& fileTypeName, const SyntaxBlock& block) const
{
    const QString key = fileTypeName.toLower() + QLatin1Char('/') + block.name.toLower();
    // Validation runs in worker threads. Cache entries never change once added.
    QMutexLocker lock(&m_cacheMutex);
    auto it = m_paramCache.constFind(key);
    if (it != m_paramCache.cend())
        return *it;
    QList<SyntaxParam> out;
    QSet<QString> seen;
    collectParams(fileTypeName, block, out, seen, 0);
    m_paramCache.insert(key, out);
    return out;
}

const SyntaxParam* SyntaxDatabase::param(const QString& fileTypeName, const SyntaxBlock& block,
                                         const QString& name) const
{
    const QString key = fileTypeName.toLower() + QLatin1Char('/') + block.name.toLower();
    params(fileTypeName, block);
    QMutexLocker lock(&m_cacheMutex);
    const QList<SyntaxParam>& list = m_paramCache[key];
    for (const SyntaxParam& p : list) {
        if (wildcardMatch(p.name, name))
            return &p;
    }
    return nullptr;
}

const SyntaxTrigger* SyntaxDatabase::trigger(const QString& name) const
{
    for (const SyntaxTrigger& t : m_triggers) {
        if (t.name.compare(name, Qt::CaseInsensitive) == 0)
            return &t;
    }
    for (const SyntaxTrigger& t : m_triggers) {
        if (t.name.contains(QLatin1Char('*')) && wildcardMatch(t.name, name))
            return &t;
    }
    return nullptr;
}

QStringList SyntaxDatabase::triggerNames() const
{
    QStringList names;
    for (const SyntaxTrigger& t : m_triggers)
        names << t.name;
    return names;
}

bool SyntaxDatabase::isConst(const QString& group, const QString& name) const
{
    const auto it = m_consts.constFind(group.toLower());
    if (it == m_consts.cend())
        return false;
    for (const QString& c : *it) {
        if (c.compare(name, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

QStringList SyntaxDatabase::constNames(const QString& group) const
{
    return m_consts.value(group.toLower());
}

int SyntaxDatabase::versionRank(const QString& version)
{
    const QString v = version.trimmed().toLower();
    if (v.isEmpty())
        return 0;
    if (v == QLatin1String("dosbeta") || v == QLatin1String("dos"))
        return 1;
    if (v == QLatin1String("winbeta") || v == QLatin1String("win"))
        return 2;
    if (v == QLatin1String("1.0"))
        return 3;
    if (v == QLatin1String("1.1"))
        return 4;
    if (v == QLatin1String("ext"))
        return 5;
    if (v == QLatin1String("ikemen"))
        return 6;
    if (v == QLatin1String("ikemendev"))
        return 7;
    return 0;
}

bool SyntaxDatabase::isIkemen(const QString& version)
{
    return versionRank(version) >= versionRank(QStringLiteral("ikemen"));
}

SyntaxParam SyntaxDatabase::forVersion(const SyntaxParam& param, const QString& version)
{
    if (!isIkemen(version))
        return param;
    SyntaxParam p = param;
    if (!p.ikemenType.isEmpty())
        p.type = p.ikemenType;
    if (p.ikemenMax != 0)
        p.max = std::max(p.ikemenMax, 0);
    if (!p.ikemenList.isEmpty())
        p.list = p.ikemenList;
    return p;
}

SyntaxTrigger SyntaxDatabase::forVersion(const SyntaxTrigger& trigger, const QString& version)
{
    if (!isIkemen(version))
        return trigger;
    SyntaxTrigger t = trigger;
    if (!t.ikemenType.isEmpty())
        t.type = t.ikemenType;
    if (!t.ikemenList.isEmpty())
        t.list = t.ikemenList;
    return t;
}

bool SyntaxDatabase::availableIn(const QString& minver, const QString& projectVersion)
{
    if (minver.isEmpty() || projectVersion.trimmed().isEmpty())
        return true;
    return versionRank(projectVersion) >= versionRank(minver);
}

bool SyntaxDatabase::deprecatedIn(const QString& deprecated, const QString& projectVersion)
{
    // Ikemen GO still reads what M.U.G.E.N deprecated.
    if (isIkemen(projectVersion) && !isIkemen(deprecated))
        return false;
    if (deprecated.isEmpty() || projectVersion.trimmed().isEmpty())
        return false;
    return versionRank(projectVersion) >= versionRank(deprecated);
}

} // namespace OFS
