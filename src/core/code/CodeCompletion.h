#pragma once

#include "core/CoreExport.h"

#include <QString>
#include <QStringList>

class QTextBlock;

namespace OFS {

class CompletionModels;
class SyntaxDatabase;

struct OFS_CORE_EXPORT CompletionRequest
{
    int start = -1; // -1: no completion
    QStringList words;
    // What the words are: "sctrl", "trigger", "param" (parameters of the controller `docName`) or "statedef".
    QString docKind;
    QString docName;
    bool isValid() const { return start >= 0 && !words.isEmpty(); }
};

class OFS_CORE_EXPORT CompletionProvider
{
public:
    virtual ~CompletionProvider();
    virtual CompletionRequest complete(const QTextBlock& block, int column) const = 0;
};

// Completion from the syntax database. It offers:
//   - after "type =" in a typed section (state controllers): the type names
//   - after "key =" of a keyword parameter or the expressions of an expkeyword value: its keywords
//   - after "const(" and the other "(" models of completer.xml: their words
//   - from the second letter of a word in an expression value: the trigger names
//   - from the second letter of a new line: the parameters of the section, without the ones it already has
// Lists are sorted case-insensitively.
class OFS_CORE_EXPORT SyntaxCompletionProvider : public CompletionProvider
{
public:
    // With a project version, controllers and triggers that version doesn't have are left out.
    SyntaxCompletionProvider(const SyntaxDatabase* syntax, const QString& fileType, const CompletionModels* models,
                             const QString& version = QString());

    CompletionRequest complete(const QTextBlock& block, int column) const override;

private:
    CompletionRequest completeKey(const QTextBlock& block, int column) const;
    CompletionRequest completeZss(const QTextBlock& block, int column) const;
    QStringList triggerNames() const;

    const SyntaxDatabase* m_syntax;
    QString m_fileType;
    const CompletionModels* m_models;
    QString m_version;
};

} // namespace OFS
