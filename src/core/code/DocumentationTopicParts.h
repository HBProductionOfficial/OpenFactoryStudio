#pragma once

#include "core/code/CodeLine.h"
#include "core/docs/Documentation.h"

#include <QList>
#include <QString>

#include <utility>

class QTextDocument;

namespace OFS {

class SyntaxDatabase;
struct SyntaxBlock;

namespace DocTopicParts {

std::pair<int, int> wordAround(const QString& text, int at);
bool isNumber(const QString& word);

DocTopic topic(const QString& kind, const QString& name, const QString& param, const QString& fileType, int start,
               int end, bool weak = false);

const SyntaxBlock* blockForHeader(const SyntaxDatabase& syntax, const QString& fileType, const QString& header,
                                  const QString& typeValue);

// `at` and the token positions are in the line, which starts at `base` in the document.
DocTopic constTopic(const QString& text, const QList<CodeToken>& tokens, int at, const SyntaxDatabase& syntax,
                    int base);
DocTopic redirectTopic(const QString& text, const QList<CodeToken>& tokens, int at, const SyntaxDatabase& syntax,
                       const QString& fileType, int base);
DocTopic ownerTriggerTopic(const QString& text, const QList<CodeToken>& tokens, int at, const SyntaxDatabase& syntax,
                           const QString& fileType, int base);

DocTopic zssTopicAt(const QTextDocument& document, int position, const SyntaxDatabase& syntax);

} // namespace DocTopicParts

} // namespace OFS
