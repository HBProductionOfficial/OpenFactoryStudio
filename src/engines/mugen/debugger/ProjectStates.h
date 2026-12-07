#pragma once

#include "engines/mugen/debugger/ExternalDebugger.h"

#include <QDateTime>
#include <QHash>

#include <optional>

namespace OFS {
class Project;
}

namespace OFS::Mugen {

// Read again when a file changes in its editor or on disk.
class ProjectStates
{
public:
    explicit ProjectStates(Project& project);

    const QList<StatePlace>& of(const QString& file);
    std::optional<StatePlace> atLine(const QString& file, int line);
    std::optional<StatePlace> find(int state);

private:
    struct FileStates
    {
        int revision = -1;
        QDateTime modified;
        QList<StatePlace> statedefs;
    };

    Project& m_project;
    QHash<QString, FileStates> m_files;
};

} // namespace OFS::Mugen
