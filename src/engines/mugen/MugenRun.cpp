#include "engines/mugen/MugenRun.h"

#include "core/editors/EditorInfo.h"
#include "core/project/ContentPaths.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/project/ProjectSearch.h"
#include "engines/mugen/DefFile.h"
#include "engines/mugen/MugenRunPlan.h"
#include "engines/mugen/MugenTypes.h"
#include "engines/mugen/ProjectGraphics.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace OFS::Mugen {

namespace {

struct MugenRunTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::MugenRunTexts)
};

// The path is the folder itself or something inside it.
QString freeName(const QString& dir)
{
    for (int n = 0;; ++n) {
        const QString name = QStringLiteral("ofs_%1").arg(n);
        const QString path = dir + QLatin1Char('/') + name;
        if (!QFileInfo::exists(path) && !QFileInfo::exists(path + QStringLiteral(".def")))
            return name;
    }
}

bool makeFolders(const QString& folder, RunCopy& copy)
{
    QStringList missing;
    for (QString dir = QDir::cleanPath(folder); !QFileInfo::exists(dir);) {
        missing.prepend(dir);
        const QString parent = QFileInfo(dir).absolutePath();
        if (parent == dir)
            break;
        dir = parent;
    }
    for (const QString& dir : std::as_const(missing)) {
        if (!QDir().mkdir(dir)) {
            copy.error = MugenRunTexts::tr("Could not create the folder %1.").arg(QDir::toNativeSeparators(dir));
            return false;
        }
        copy.folders << dir;
    }
    return true;
}

bool put(const Project& project, const QString& source, const QString& target, RunCopy& copy)
{
    if (QFileInfo::exists(target)) {
        copy.error =
            MugenRunTexts::tr("%1 already exists; running would overwrite it.").arg(QDir::toNativeSeparators(target));
        return false;
    }
    if (!makeFolders(QFileInfo(target).absolutePath(), copy))
        return false;
    QString error;
    bool ok = false;
    if (const ProjectFile* file = project.file(source)) {
        ok = file->writeCopy(target, &error);
    } else {
        QFile in(source);
        ok = in.copy(target);
        error = in.errorString();
    }
    if (!ok) {
        copy.error = MugenRunTexts::tr("Could not write %1: %2").arg(QDir::toNativeSeparators(target), error);
        return false;
    }
    copy.files << target;
    return true;
}

QByteArray fileHash(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return hash.result();
}

QStringList namedFiles(const DefFile& def, const QString& folder, const QRegularExpression& sections,
                       const QRegularExpression& keys)
{
    QStringList out;
    for (const DefFile::Section& section : def.sections()) {
        if (!sections.match(section.name).hasMatch())
            continue;
        for (const auto& [key, value] : section.values) {
            if (!keys.match(key).hasMatch() || isUnsafeName(value))
                continue;
            if (const QString found = findInFolders(value, {folder}); !found.isEmpty())
                out << found;
        }
    }
    return out;
}

QRegularExpression whole(const QString& pattern)
{
    return QRegularExpression(QStringLiteral("^(?:%1)$").arg(pattern), QRegularExpression::CaseInsensitiveOption);
}

QStringList storyboardFiles(const DefFile& def, const QString& folder)
{
    return namedFiles(def, folder, whole(QStringLiteral("SceneDef")), whole(QStringLiteral(".*"))) +
           namedFiles(def, folder, whole(QStringLiteral("Scene\\s.*")), whole(QStringLiteral("bgm")));
}

QStringList namedProjectFiles(const Project& project)
{
    const QString type = project.typeId();
    const QString folder = project.directory();
    DefFile def;
    def.parse(projectFileText(project, project.filePath()));
    if (type == MugenType::Character)
        return namedFiles(def, folder, whole(QStringLiteral("Files")), whole(QStringLiteral(".*")));
    if (type == MugenType::Storyboard)
        return storyboardFiles(def, folder);
    if (type != MugenType::Motif)
        return {};
    QStringList out = namedFiles(def, folder, whole(QStringLiteral("Files|Music")), whole(QStringLiteral(".*")));
    auto inner = [&](const QString& key) {
        const QString path = findInFolders(def.value(QStringLiteral("Files"), key), {folder});
        DefFile other;
        if (path.isEmpty() || !isInsideFolder(path, folder) || !other.load(path, kMaxDefinitionSize))
            return QStringList();
        return key == QLatin1String("fight") ? namedFiles(other, QFileInfo(path).absolutePath(),
                                                          whole(QStringLiteral("Files")), whole(QStringLiteral(".*")))
                                             : storyboardFiles(other, QFileInfo(path).absolutePath());
    };
    out << inner(QStringLiteral("fight")) << inner(QStringLiteral("logo.storyboard"))
        << inner(QStringLiteral("intro.storyboard"));
    return out;
}

bool copyProjectFiles(const Project& project, const QString& dir, RunCopy& copy)
{
    const QDir projectDir(project.directory());
    QStringList paths = ProjectSearch::projectFiles(project);
    for (const QString& path : namedProjectFiles(project)) {
        if (!paths.contains(path, Qt::CaseInsensitive))
            paths << path;
    }
    for (const QString& path : std::as_const(paths)) {
        const QString relative = projectDir.relativeFilePath(path);
        if (relative.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(relative))
            continue; // outside the project folder: the engine finds it in its own folders
        if (const ProjectFile* file = project.file(path); file && file->isUntitled())
            continue; // a new document nothing refers to yet
        if (!put(project, path, dir + QLatin1Char('/') + relative, copy))
            return false;
    }
    return true;
}

} // namespace

RunCopy prepareRunCopy(const Project& project, const QString& engineDir)
{
    RunCopy copy;
    const QString root = QDir::cleanPath(QDir::fromNativeSeparators(engineDir));
    copy.root = root;
    const QString type = project.typeId();
    auto fail = [&copy]() {
        const QString error = copy.error;
        copy.remove();
        copy = RunCopy();
        copy.error = error;
        return copy;
    };

    // A project already inside the engine folder runs from there (saved first) without a copy: a
    // character by its folder (or folder/file.def), a stage by its name, a motif by its folder.
    const QString projectFile = QDir::cleanPath(QDir::fromNativeSeparators(project.filePath()));
    auto inside = [&](const QString& folder) -> QString {
        const QString base = QDir::cleanPath(root + QLatin1Char('/') + folder);
        if (project.isMemoryOnly() || !isInsideFolder(projectFile, base))
            return {};
        const QString relative = QDir(base).relativeFilePath(projectFile);
        return relative == QLatin1String(".") ? QString() : relative;
    };
    if (type == MugenType::Character) {
        if (const QString relative = inside(QStringLiteral("chars")); relative.count(QLatin1Char('/')) == 1) {
            const QString folder = relative.section(QLatin1Char('/'), 0, 0);
            const bool same = QFileInfo(relative).completeBaseName().compare(folder, Qt::CaseInsensitive) == 0;
            copy.name = same ? folder : relative;
            copy.inPlace = true;
            return copy;
        }
    } else if (type == MugenType::Stage) {
        if (const QString relative = inside(QStringLiteral("stages")); !relative.isEmpty()) {
            copy.name = relative.endsWith(QLatin1String(".def"), Qt::CaseInsensitive) ? relative.chopped(4) : relative;
            copy.inPlace = true;
            return copy;
        }
    } else if (type == MugenType::Motif) {
        const QString relative = inside(QStringLiteral("data"));
        if (relative.count(QLatin1Char('/')) == 1 &&
            QFileInfo(relative).fileName().compare(QLatin1String("system.def"), Qt::CaseInsensitive) == 0) {
            copy.name = relative.section(QLatin1Char('/'), 0, 0);
            copy.inPlace = true;
            return copy;
        }
    } else if (type == MugenType::Storyboard) {
        // -storyboard takes a path from the engine folder, like chars/kfm/intro.def.
        if (const QString relative = inside(QString()); !relative.isEmpty()) {
            copy.name = relative;
            copy.inPlace = true;
            return copy;
        }
    }

    if (type == MugenType::Storyboard) {
        const QString data = root + QStringLiteral("/data");
        const QString folder = freeName(data);
        const QString dir = data + QLatin1Char('/') + folder;
        const QString file = QFileInfo(project.filePath()).fileName();
        copy.name = QStringLiteral("data/%1/%2").arg(folder, file);
        if (!makeFolders(dir, copy) || !copyProjectFiles(project, dir, copy))
            return fail();
        const QString def = dir + QLatin1Char('/') + file;
        if (!QFileInfo::exists(def) && !put(project, project.filePath(), def, copy))
            return fail();
        return copy;
    }

    if (type == MugenType::Character) {
        const QString chars = root + QStringLiteral("/chars");
        copy.name = freeName(chars);
        const QString dir = chars + QLatin1Char('/') + copy.name;
        if (!makeFolders(dir, copy) || !copyProjectFiles(project, dir, copy) ||
            !put(project, project.filePath(), dir + QLatin1Char('/') + copy.name + QStringLiteral(".def"), copy))
            return fail();
        return copy;
    }

    if (type == MugenType::Stage) {
        const QString stages = root + QStringLiteral("/stages");
        copy.name = freeName(stages);
        DefFile def;
        def.parse(projectFileText(project, project.filePath()));
        struct Referenced
        {
            QString raw;
            QString known;
            bool (*allowedType)(const QString&);
        };
        const Referenced referenced[] = {
            {def.value(QStringLiteral("BGdef"), QStringLiteral("spr")), project.editorFiles(EditorId::Sprites).value(0),
             &isStageSpriteFile},
            {def.value(QStringLiteral("Music"), QStringLiteral("bgmusic")), QString(), &isStageMusicFile}};
        const QString projectDir = QDir::cleanPath(project.directory());
        for (const auto& [raw, known, allowedType] : referenced) {
            if (raw.trimmed().isEmpty())
                continue;
            const QString relative = cleanContentPath(raw);
            const QString source = !known.isEmpty() ? known : QDir::cleanPath(projectDir + QLatin1Char('/') + relative);
            const QString target = QDir::cleanPath(root + QLatin1Char('/') + relative);
            // Anything else is left where it is; the engine reads absolute paths itself.
            const bool allowed = !QDir::isAbsolutePath(relative) && !relative.contains(QLatin1Char(':')) &&
                                 isInsideFolder(target, root) && isInsideFolder(source, projectDir);
            if (!allowed || !allowedType(target))
                continue;
            if (!QFileInfo::exists(source) ||
                QFileInfo(source).canonicalFilePath() == QFileInfo(target).canonicalFilePath())
                continue;
            if (QFileInfo::exists(target)) {
                if (fileHash(target) == fileHash(source))
                    continue;
                copy.error = MugenRunTexts::tr("%1 already exists with other content; running would overwrite it.")
                                 .arg(QDir::toNativeSeparators(target));
                return fail();
            }
            if (!put(project, source, target, copy))
                return fail();
        }
        if (!put(project, project.filePath(), stages + QLatin1Char('/') + copy.name + QStringLiteral(".def"), copy))
            return fail();
        return copy;
    }

    if (type == MugenType::Motif) {
        const QString data = root + QStringLiteral("/data");
        copy.name = freeName(data);
        const QString dir = data + QLatin1Char('/') + copy.name;
        if (!makeFolders(dir, copy) || !copyProjectFiles(project, dir, copy))
            return fail();
        const QString system = dir + QStringLiteral("/system.def");
        if (!QFileInfo::exists(system) && !put(project, project.filePath(), system, copy))
            return fail();
        return copy;
    }

    copy.error = MugenRunTexts::tr("Only characters, stages, screenpacks and storyboards can be run.");
    return copy;
}

} // namespace OFS::Mugen
