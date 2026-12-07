#include "core/project/ProjectSnapshot.h"

#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/SpriteFile.h"

#include <QDir>
#include <QTextDocument>

namespace OFS {

namespace {

thread_local const ProjectSnapshot* t_current = nullptr;

} // namespace

QString ProjectSnapshot::keyOf(const QString& path)
{
    // Project::file() finds a file in any letter case, so the snapshot does too.
    return QDir::fromNativeSeparators(path).toLower();
}

std::shared_ptr<const ProjectSnapshot> ProjectSnapshot::take(const Project& project)
{
    auto snapshot = std::make_shared<ProjectSnapshot>();
    snapshot->m_project = &project;
    snapshot->m_editorIds = project.editorIds();
    for (const QString& id : std::as_const(snapshot->m_editorIds))
        snapshot->m_editorFiles.insert(id, project.editorFiles(id));
    for (const ProjectFile* file : project.files()) {
        const QString key = keyOf(file->path());
        snapshot->m_open.insert(key, {file->isModified(), file->revision()});
        if (const auto* code = qobject_cast<const CodeFile*>(file))
            snapshot->m_texts.insert(key, code->document()->toPlainText());
        else if (const auto* sprites = qobject_cast<const SpriteFile*>(file))
            snapshot->m_sprites.insert(key, sprites->document());
        else if (const auto* sounds = qobject_cast<const SoundFile*>(file))
            snapshot->m_sounds.insert(key, sounds->document());
    }
    return snapshot;
}

const ProjectSnapshot* ProjectSnapshot::current()
{
    return t_current;
}

ProjectSnapshot::Scope::Scope(const ProjectSnapshot* snapshot)
    : m_previous(t_current)
{
    t_current = snapshot;
}

ProjectSnapshot::Scope::~Scope()
{
    t_current = m_previous;
}

std::optional<QString> ProjectSnapshot::text(const QString& path) const
{
    return textByKey(keyOf(path));
}

std::optional<QString> ProjectSnapshot::textByKey(const QString& key) const
{
    const auto found = m_texts.constFind(key);
    if (found == m_texts.cend())
        return std::nullopt;
    return *found;
}

const SpriteDocument* ProjectSnapshot::sprites(const QString& path) const
{
    const auto found = m_sprites.constFind(keyOf(path));
    return found == m_sprites.cend() ? nullptr : &*found;
}

const SoundDocument* ProjectSnapshot::sounds(const QString& path) const
{
    const auto found = m_sounds.constFind(keyOf(path));
    return found == m_sounds.cend() ? nullptr : &*found;
}

} // namespace OFS
