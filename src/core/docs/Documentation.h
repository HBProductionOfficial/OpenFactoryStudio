#pragma once

#include <QString>

namespace OFS {

struct DocTopic
{
    // "sctrl", "trigger", "statedef", "key", "air", "zss", "redirect" or "link"
    QString kind;
    // The parameter name for "statedef", the block for "key" ("BG>Normal"), "Action" and "ZSS" for "air" and "zss"
    QString name;
    QString param;
    QString fileType; // the syntax database's file type of the code, such as "state"
    int start = -1;   // where the word is in the document, -1 when unknown
    int end = -1;
    bool forTooltip = false; // only what is at hand is wanted, nothing is fetched
    // Found from the line around the word, like the key of a value. A reference at the same place comes first.
    bool weak = false;

    bool isValid() const { return !kind.isEmpty() && !name.isEmpty(); }
};

struct DocPage
{
    QString title;
    QString html;    // safe to show: only text tags, and links that the page's source resolves
    QString anchor;  // where to scroll, such as the clicked parameter; empty for the top
    QString summary; // plain text for a tooltip
    QString source;
    QString filePath;     // set when the page is a file of the program's own reference
    bool pending = false; // the text is being fetched; DocumentationUpdates::changed() says when to ask again

    bool isValid() const { return !html.isEmpty() || !filePath.isEmpty(); }
};

} // namespace OFS
