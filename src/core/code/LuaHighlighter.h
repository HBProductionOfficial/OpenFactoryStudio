#pragma once

#include "core/CoreExport.h"
#include "core/theme/ColorSet.h"

#include <QSyntaxHighlighter>
#include <QTextCharFormat>

#include <functional>

namespace OFS {

// One line of Lua: what each part is, through `paint`, and the state the next line starts in.
enum class LuaPart
{
    Keyword,
    Number,
    String,
    Comment,
    Api,
};
OFS_CORE_EXPORT int highlightLuaLine(const QString& text, int previousState,
                                     const std::function<void(int start, int length, LuaPart part)>& paint);

class OFS_CORE_EXPORT LuaHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT

public:
    explicit LuaHighlighter(QTextDocument* document);

    void setColorSet(const ColorSet& colors);

protected:
    void highlightBlock(const QString& text) override;

private:
    QTextCharFormat m_keyword;
    QTextCharFormat m_number;
    QTextCharFormat m_string;
    QTextCharFormat m_comment;
    QTextCharFormat m_api;
};

} // namespace OFS
