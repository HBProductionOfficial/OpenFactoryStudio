#include "core/code/Suggestions.h"

#include <QList>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>

namespace OFS {

namespace {

// Edits between two words, a swap of neighbors counting as one.
int distance(const QString& a, const QString& b, int limit)
{
    const int n = int(a.size());
    const int m = int(b.size());
    if (std::abs(n - m) > limit)
        return limit + 1;
    QList<QList<int>> d(n + 1, QList<int>(m + 1, 0));
    for (int i = 0; i <= n; ++i)
        d[i][0] = i;
    for (int j = 0; j <= m; ++j)
        d[0][j] = j;
    for (int i = 1; i <= n; ++i) {
        for (int j = 1; j <= m; ++j) {
            const int cost = a.at(i - 1) == b.at(j - 1) ? 0 : 1;
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + cost});
            if (i > 1 && j > 1 && a.at(i - 1) == b.at(j - 2) && a.at(i - 2) == b.at(j - 1))
                d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
        }
    }
    return d[n][m];
}

} // namespace

QString closestName(const QString& word, const QStringList& names)
{
    const QString wanted = word.toLower();
    const int limit = wanted.size() <= 4 ? 1 : (wanted.size() <= 8 ? 2 : 3);
    int best = limit + 1;
    QString found;
    bool tie = false;
    for (const QString& name : names) {
        const QString candidate = name.toLower();
        if (candidate == wanted)
            continue;
        const int d = distance(wanted, candidate, limit);
        if (d < best) {
            best = d;
            found = name;
            tie = false;
        } else if (d == best && candidate != found.toLower()) {
            tie = true;
        }
    }
    return tie ? QString() : found;
}

bool applyFix(QTextDocument& document, int line, int column, int length, const QString& expected, const QString& fix)
{
    const QTextBlock block = document.findBlockByNumber(line);
    if (!block.isValid() || fix.isEmpty() || column < 0 || column + length > block.length() - 1)
        return false;
    QTextCursor cursor(block);
    cursor.setPosition(block.position() + column);
    cursor.setPosition(block.position() + column + length, QTextCursor::KeepAnchor);
    if (!expected.isEmpty() && cursor.selectedText() != expected)
        return false;
    cursor.insertText(fix);
    return true;
}

} // namespace OFS
