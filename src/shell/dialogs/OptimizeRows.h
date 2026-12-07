#pragma once

#include "core/engine/Engine.h"

#include <QCoreApplication>
#include <QList>
#include <QLocale>
#include <QString>
#include <QStringList>

#include <algorithm>

namespace OFS::OptimizeRows {

// Indexes into areaTitles() and checkTitles().
struct Place
{
    int area = 0;
    int check = 0;
};

Place placeOf(const OptimizeItem& item);
QStringList areaTitles();
QList<QStringList> checkTitles();
QString itemText(const OptimizeItem& item);

bool canKeep(const OptimizeItem& item);
OptimizeKept keptOf(const OptimizeItem& item);
int areaOf(const OptimizeKept& kept);
QString keptText(const OptimizeKept& kept);

QString changeText(const OptimizeItem& item);
QString changesText(const QList<OptimizeItem>& items);

struct Total
{
    qint64 bytes = 0;
    qint64 lines = 0;

    void add(const OptimizeItem& item)
    {
        (item.inText() ? lines : bytes) += std::max<qint64>(item.saves, 0);
        bytes += item.freedSaves();
    }
    QString text() const
    {
        QStringList parts;
        if (bytes > 0)
            parts << QLocale().formattedDataSize(bytes);
        if (lines > 0)
            parts << (lines == 1 ? QCoreApplication::translate("OFS::OptimizeProjectDialog", "1 line")
                                 : QCoreApplication::translate("OFS::OptimizeProjectDialog", "%1 lines").arg(lines));
        return parts.join(QStringLiteral(", "));
    }
};

QString savesText(const OptimizeItem& item);

// The same change in the same place, so making it now does what the pane showed.
bool sameItem(const OptimizeItem& a, const OptimizeItem& b);

} // namespace OFS::OptimizeRows
