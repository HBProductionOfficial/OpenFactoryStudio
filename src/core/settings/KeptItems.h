#pragma once

#include "core/CoreExport.h"
#include "core/engine/Engine.h"

#include <QList>
#include <QObject>
#include <QString>

namespace OFS {

// A change reads the file again and writes it at once, so what another copy of the program kept isn't lost.
// A file that can't be read is never written over.
class OFS_CORE_EXPORT KeptItems : public QObject
{
    Q_OBJECT

public:
    explicit KeptItems(QObject* parent = nullptr);

    void load(const QString& path);
    bool save(QString* error = nullptr) const;
    bool isReadable() const { return m_readable; }

    // In the order they were kept.
    QList<OptimizeKept> of(const QString& project) const;
    void add(const QString& project, const QList<OptimizeKept>& items);
    void remove(const QString& project, const QList<OptimizeKept>& items);
    void clear();

Q_SIGNALS:
    void changed();

private:
    struct Entry
    {
        QString project;
        OptimizeKept item;
    };

    void read();

    QList<Entry> m_entries;
    QString m_path;
    bool m_readable = true;
};

} // namespace OFS
