#include "engines/mugen/debugger/ProjectStates.h"

#include "core/editors/EditorInfo.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"

#include <QFile>
#include <QFileInfo>
#include <QTextDocument>

namespace OFS::Mugen {

ProjectStates::ProjectStates(Project& project)
    : m_project(project)
{}

const QList<StatePlace>& ProjectStates::of(const QString& file)
{
    FileStates& cached = m_files[file];
    if (auto* code = qobject_cast<CodeFile*>(m_project.file(file))) {
        const int revision = code->document()->revision();
        if (cached.revision != revision) {
            cached.revision = revision;
            cached.statedefs = statedefs(code->document()->toPlainText());
        }
        return cached.statedefs;
    }
    const QDateTime modified = QFileInfo(file).lastModified();
    if (cached.revision != -2 || cached.modified != modified) {
        cached.revision = -2;
        cached.modified = modified;
        QFile f(file);
        QString text;
        if (f.open(QIODevice::ReadOnly)) {
            QString encoding;
            QByteArray bom;
            text = CodeFile::decode(f.readAll(), &encoding, &bom);
        }
        cached.statedefs = statedefs(text);
    }
    return cached.statedefs;
}

std::optional<StatePlace> ProjectStates::atLine(const QString& file, int line)
{
    std::optional<StatePlace> place = stateOfLine(of(file), line);
    if (place)
        place->file = file;
    return place;
}

std::optional<StatePlace> ProjectStates::find(int state)
{
    for (ProjectFile* file : m_project.files()) {
        if (file->editorId() != EditorId::States)
            continue;
        for (const StatePlace& place : of(file->path())) {
            if (place.state == state)
                return StatePlace{state, file->path(), place.line};
        }
    }
    return std::nullopt;
}

} // namespace OFS::Mugen
