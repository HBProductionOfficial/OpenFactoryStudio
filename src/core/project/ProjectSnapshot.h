#pragma once

#include "core/CoreExport.h"
#include "core/sounds/SoundDocument.h"
#include "core/sprites/SpriteDocument.h"

#include <QHash>
#include <QString>

#include <memory>
#include <optional>

namespace OFS {

class Project;

// Copied on the GUI thread, so other threads never touch the editors. Files that aren't open come from disk.
class OFS_CORE_EXPORT ProjectSnapshot
{
public:
    struct Open
    {
        bool modified = false;
        quint64 revision = 0;
    };

    static std::shared_ptr<const ProjectSnapshot> take(const Project& project);

    // The snapshot this thread reads from while a Scope lives, or nullptr.
    static const ProjectSnapshot* current();
    class OFS_CORE_EXPORT Scope
    {
    public:
        explicit Scope(const ProjectSnapshot* snapshot);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        const ProjectSnapshot* m_previous;
    };

    // Only files that were open, by their path in any letter case.
    std::optional<QString> text(const QString& path) const;
    const SpriteDocument* sprites(const QString& path) const;
    const SoundDocument* sounds(const QString& path) const;
    // Every file that was open, by its key (the path in lower case).
    const QHash<QString, Open>& open() const { return m_open; }
    std::optional<QString> textByKey(const QString& key) const;

    static QString keyOf(const QString& path);

    // Project::editorFiles() and editorIds() answer from here on the snapshot's thread, as the GUI may add files.
    const Project* project() const { return m_project; }
    QStringList editorIds() const { return m_editorIds; }
    QStringList editorFiles(const QString& editorId) const { return m_editorFiles.value(editorId); }

private:
    const Project* m_project = nullptr;
    QStringList m_editorIds;
    QHash<QString, QStringList> m_editorFiles;
    QHash<QString, QString> m_texts;
    QHash<QString, SpriteDocument> m_sprites;
    QHash<QString, SoundDocument> m_sounds;
    QHash<QString, Open> m_open;
};

} // namespace OFS
