#pragma once

#include "core/CoreExport.h"

#include <QHash>
#include <QList>
#include <QMutex>
#include <QSet>
#include <QString>
#include <QStringList>

#include <memory>

namespace OFS {

// syntax.xml <param>.
struct SyntaxParam
{
    QString name;
    QString type;
    bool required = false;
    QStringList optional; // per-component requirement: req, def, prev
    int max = 0;
    QStringList list;
    QString prefixes; // letters allowed before a number ("S", "F", "SF")
    bool indexed = false;
    bool nil = false; // value may be omitted or -1
    QString minver;
    QString deprecated;
    QString doc; // address of its documentation, for entries the program has no reference page for
    // How Ikemen GO reads it where that differs (empty or 0: the same, -1: any number of values).
    QString ikemenType;
    int ikemenMax = 0;
    QStringList ikemenList;
};

// syntax.xml <block type="Section>Type:Base">.
struct SyntaxBlock
{
    QString name;
    QString section;
    QString typeName;
    QString base; // inherited block ("Pause", "state.HitDef")
    QString minver;
    QString deprecated;
    QString doc; // address of its documentation, for entries the program has no reference page for
    bool required = false;
    bool raw = false; // free text without parameters ([Infobox Text], [Characters])
    QList<SyntaxParam> params;
};

struct SyntaxFileType
{
    QString type;
    QList<SyntaxBlock> blocks;
    QStringList sections;
    QHash<QString, QList<int>> sectionBlocks;
};

struct SyntaxTrigger
{
    QString name;
    QString type;
    QStringList list;
    QStringList context;
    QString minver;
    QString deprecated;
    QString doc;        // address of its documentation, for entries the program has no reference page for
    QString ikemenType; // as for SyntaxParam
    QStringList ikemenList;
};

// The syntax.xml of an engine, used by the highlighter, the validator and the completer.
class OFS_CORE_EXPORT SyntaxDatabase
{
public:
    SyntaxDatabase();
    ~SyntaxDatabase();
    SyntaxDatabase(const SyntaxDatabase&) = delete;
    SyntaxDatabase& operator=(const SyntaxDatabase&) = delete;

    bool load(const QString& path, QString* error = nullptr);
    bool loadFromData(const QByteArray& xml, QString* error = nullptr);
    bool merge(const QString& path, QString* error = nullptr);
    bool mergeFromData(const QByteArray& xml, QString* error = nullptr);
    bool isEmpty() const { return m_files.isEmpty(); }

    const SyntaxFileType* fileType(const QString& type) const;
    QStringList fileTypes() const;

    QString sectionFor(const QString& fileType, const QString& header) const;
    // Outside state controllers a unique abbreviation of the type works too ("norm").
    const SyntaxBlock* findBlock(const QString& fileType, const QString& header, const QString& typeValue) const;
    bool isTypedSection(const QString& fileType, const QString& header) const;
    bool hasPlainBlock(const QString& fileType, const QString& header) const;
    QStringList sectionTypes(const QString& fileType, const QString& header) const;

    // Case-insensitive. The engine reads keywords by their first letters, so "Med" is "Medium".
    static bool keywordMatches(const QStringList& keywords, const QString& word);

    QList<SyntaxParam> params(const QString& fileType, const SyntaxBlock& block) const;
    const SyntaxParam* param(const QString& fileType, const SyntaxBlock& block, const QString& name) const;
    // Its own address, or for a parameter or block only Ikemen GO has, the block's.
    static QString paramDoc(const SyntaxParam& param, const SyntaxBlock& block);

    const SyntaxTrigger* trigger(const QString& name) const;
    const QList<SyntaxTrigger>& triggers() const { return m_triggers; }
    QStringList triggerNames() const;
    const QStringList& redirectNames() const { return m_redirects; }
    // Where a redirection only Ikemen GO has is documented, or nothing.
    QString redirectDoc(const QString& name) const { return m_redirectDocs.value(name.toLower()); }
    bool isConst(const QString& group, const QString& name) const;
    QStringList constNames(const QString& group) const;

    // "" (any) < dosbeta < winbeta < 1.0 < 1.1 < ext < ikemen, case-insensitive.
    static int versionRank(const QString& version);
    static bool isIkemen(const QString& version);
    static SyntaxParam forVersion(const SyntaxParam& param, const QString& version);
    static SyntaxTrigger forVersion(const SyntaxTrigger& trigger, const QString& version);
    static bool availableIn(const QString& minver, const QString& projectVersion);
    static bool deprecatedIn(const QString& deprecated, const QString& projectVersion);

    static bool wildcardMatch(const QString& pattern, const QString& text);
    static bool headerMatchesSection(const QString& header, const QString& section);

private:
    void clear();
    bool read(const QByteArray& xml, QString* error);
    void mergeFileType(const SyntaxFileType& incoming);
    const SyntaxBlock* resolveBase(const QString& fileType, const SyntaxBlock& block, QString* baseFileType) const;
    void collectParams(const QString& fileType, const SyntaxBlock& block, QList<SyntaxParam>& out, QSet<QString>& seen,
                       int depth) const;

    QHash<QString, SyntaxFileType> m_files;
    QStringList m_fileOrder;
    QList<SyntaxTrigger> m_triggers;
    QStringList m_redirects;
    QHash<QString, QString> m_redirectDocs;
    QHash<QString, QStringList> m_consts;
    mutable QHash<QString, QList<SyntaxParam>> m_paramCache;
    mutable QMutex m_cacheMutex;
};

} // namespace OFS
