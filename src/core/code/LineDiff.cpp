#include "core/code/LineDiff.h"

#include <QHash>

#include <algorithm>
#include <vector>

namespace OFS {

namespace {

// Past this many cells the table would be too big, and lines only need a match somewhere in the other text.
constexpr qint64 MaxTable = 4'000'000;

QList<int> contentLines(const QStringList& normalized)
{
    QList<int> out;
    for (int i = 0; i < normalized.size(); ++i) {
        if (!normalized.at(i).isEmpty())
            out << i;
    }
    return out;
}

void markLoosely(const QStringList& a, const QList<int>& aLines, const QStringList& b, const QList<int>& bLines,
                 QList<bool>& aChanged)
{
    QHash<QString, int> counts;
    for (int i : bLines)
        ++counts[b.at(i)];
    for (int i : aLines) {
        int& left = counts[a.at(i)];
        if (left > 0)
            --left;
        else
            aChanged[i] = true;
    }
}

} // namespace

QString comparableLine(const QString& line, QChar comment)
{
    QString out;
    out.reserve(line.size());
    // Text in quotes keeps its case: command names are case sensitive.
    bool quoted = false;
    for (const QChar c : line) {
        if (c == QLatin1Char('"'))
            quoted = !quoted;
        else if (c == comment && !quoted)
            break;
        if (!c.isSpace())
            out += quoted ? c : c.toLower();
    }
    return out;
}

LineDiff diffLines(const QStringList& left, const QStringList& right, QChar comment)
{
    QStringList a;
    QStringList b;
    for (const QString& line : left)
        a << comparableLine(line, comment);
    for (const QString& line : right)
        b << comparableLine(line, comment);
    const QList<int> aLines = contentLines(a);
    const QList<int> bLines = contentLines(b);
    LineDiff diff;
    diff.leftChanged = QList<bool>(left.size(), false);
    diff.rightChanged = QList<bool>(right.size(), false);
    const qint64 n = aLines.size();
    const qint64 m = bLines.size();
    if (n * m > MaxTable) {
        markLoosely(a, aLines, b, bLines, diff.leftChanged);
        markLoosely(b, bLines, a, aLines, diff.rightChanged);
    } else {
        // lengths[i][j]: the longest common run of aLines[i..] and bLines[j..].
        std::vector<int> lengths(std::size_t((n + 1) * (m + 1)), 0);
        const auto at = [m, &lengths](qint64 i, qint64 j) -> int& {
            return lengths[std::size_t(i * (m + 1) + j)];
        };
        for (qint64 i = n - 1; i >= 0; --i) {
            for (qint64 j = m - 1; j >= 0; --j)
                at(i, j) = a.at(aLines.at(i)) == b.at(bLines.at(j)) ? at(i + 1, j + 1) + 1
                                                                    : std::max(at(i + 1, j), at(i, j + 1));
        }
        qint64 i = 0;
        qint64 j = 0;
        while (i < n && j < m) {
            if (a.at(aLines.at(i)) == b.at(bLines.at(j))) {
                ++i;
                ++j;
            } else if (at(i + 1, j) >= at(i, j + 1)) {
                diff.leftChanged[aLines.at(i++)] = true;
            } else {
                diff.rightChanged[bLines.at(j++)] = true;
            }
        }
        for (; i < n; ++i)
            diff.leftChanged[aLines.at(i)] = true;
        for (; j < m; ++j)
            diff.rightChanged[bLines.at(j)] = true;
    }
    diff.changes = int(std::max(std::count(diff.leftChanged.cbegin(), diff.leftChanged.cend(), true),
                                std::count(diff.rightChanged.cbegin(), diff.rightChanged.cend(), true)));
    return diff;
}

} // namespace OFS
