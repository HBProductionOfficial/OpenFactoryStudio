#pragma once

#include <QDateTime>
#include <QHash>
#include <QString>
#include <QStringList>

#include <memory>

namespace OFS::Mugen {

// Read from the user's own M.U.G.E.N docs and rebuilt as safe HTML, so nothing of Elecbyte's is in the program.
class ElecbyteDocs
{
public:
    struct Param
    {
        QString anchor;
        QString summary;
    };

    struct Entry
    {
        QString page; // "sctrls", "trigger" or "cns"
        QString id;
        QString title;
        QString html; // without the title; links to other entries are "ofsdoc:<page>/<id>"
        QString summary;
        QHash<QString, Param> params; // by lowercase parameter name
    };

    explicit ElecbyteDocs(const QString& docsFolder);

    // Kept while the files stay the same.
    static std::shared_ptr<const ElecbyteDocs> forFolder(const QString& docsFolder);
    static QString docsFolderOf(const QStringList& engineFolders);

    QString folder() const { return m_folder; }
    bool isEmpty() const { return m_entries.isEmpty(); }

    const Entry* entry(const QString& page, const QString& id) const;
    const Entry* controller(const QString& name) const;
    const Entry* trigger(const QString& name) const;
    const Entry* statedefParam(const QString& name) const;

private:
    void loadPage(const QString& page);

    QString m_folder;
    QHash<QString, QHash<QString, Entry>> m_entries;
};

} // namespace OFS::Mugen
