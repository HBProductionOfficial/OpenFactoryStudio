#pragma once

#include "core/CoreExport.h"

#include <QString>

#include <functional>

namespace OFS::SafeHtml {

// Only text tags without attributes stay, so a user's documentation can't load images or reach other computers.
// A link keeps its address only when `link` returns a non-empty replacement for it.
OFS_CORE_EXPORT QString clean(const QString& html, const std::function<QString(const QString& href)>& link = {});

OFS_CORE_EXPORT QString plainText(const QString& html);

OFS_CORE_EXPORT QString escape(const QString& text);

OFS_CORE_EXPORT QString firstSentence(const QString& text);

} // namespace OFS::SafeHtml
