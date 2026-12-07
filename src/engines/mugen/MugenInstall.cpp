#include "engines/mugen/MugenInstall.h"

#include "core/project/ContentPaths.h"
#include "engines/mugen/DefFile.h"
#include "engines/mugen/MugenRunPlan.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include <algorithm>

namespace OFS::Mugen {

namespace {

struct InstallTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::InstallTexts)
};

constexpr int kMaxFiles = 20000;
constexpr qint64 kMaxBytes = qint64(4) * 1024 * 1024 * 1024;

bool exists(const QString& path)
{
    return QFileInfo::exists(findContentFile(path));
}

RunInstall failed(const QString& error)
{
    RunInstall install;
    install.error = error;
    return install;
}

QString native(const QString& path)
{
    return QDir::toNativeSeparators(path);
}

bool hasFolderNamed(const QDir& dir, QLatin1String name)
{
    const QStringList folders = foldersIn(dir.absolutePath());
    return std::any_of(folders.cbegin(), folders.cend(),
                       [name](const QString& folder) { return folder.compare(name, Qt::CaseInsensitive) == 0; });
}

// A folder like chars/kfm/kfm.def, which another character's folder sits in.
bool holdsCharacters(const QDir& dir)
{
    const QStringList folders = foldersIn(dir.absolutePath());
    return std::any_of(folders.cbegin(), folders.cend(), [&dir](const QString& folder) {
        const QString def = findContentFile(dir.filePath(folder + QLatin1Char('/') + folder + QStringLiteral(".def")));
        return QFileInfo(def).isFile() && isCharacterDef(def);
    });
}

// An engine folder, a chars folder or a folder of downloads would take far more than one character along.
bool isOwnFolder(const QDir& folder, const QString& engineDir)
{
    return !folder.isRoot() && folder.dirName().compare(QLatin1String("chars"), Qt::CaseInsensitive) != 0 &&
           !hasFolderNamed(folder, QLatin1String("chars")) && !isInsideFolder(engineDir, folder.absolutePath()) &&
           !holdsCharacters(folder);
}

// The stages folder the definition is in, or the one above, and the definition's place in it.
std::pair<QString, QString> stagesPlace(const QFileInfo& def)
{
    QDir dir = def.absoluteDir();
    for (int up = 0; up < 2; ++up) {
        if (dir.dirName().compare(QLatin1String("stages"), Qt::CaseInsensitive) == 0) {
            const QString relative = dir.relativeFilePath(def.absoluteFilePath());
            return {QFileInfo(dir.absolutePath()).absolutePath(), relative};
        }
        if (!dir.cdUp())
            break;
    }
    return {QString(), def.fileName()};
}

struct StageFile
{
    QString name;
    bool sprites = false;
};

QList<StageFile> stageFiles(const DefFile& def)
{
    QList<StageFile> out{{def.value(QStringLiteral("BGdef"), QStringLiteral("spr")), true}};
    for (const QString& music : def.values(QStringLiteral("Music"), QStringLiteral("bgmusic(\\..*)?")))
        out << StageFile{music, false};
    QList<StageFile> cleaned;
    for (const auto& [value, sprites] : std::as_const(out)) {
        const QString name = cleanContentPath(DefFile::unquote(value));
        const bool taken = std::any_of(cleaned.cbegin(), cleaned.cend(), [&name](const StageFile& file) {
            return file.name.compare(name, Qt::CaseInsensitive) == 0;
        });
        // A CD track like 3.da isn't a file.
        if (!name.isEmpty() && !name.endsWith(QLatin1String(".da"), Qt::CaseInsensitive) && !taken)
            cleaned << StageFile{name, sprites};
    }
    return cleaned;
}

} // namespace

RunInstall planCharacterInstall(const QString& source, const QString& engineDir)
{
    const QFileInfo info(source);
    if (!info.isFile())
        return failed(InstallTexts::tr("%1 isn't there.").arg(native(source)));
    const QString chars = engineDir + QStringLiteral("/chars/");
    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("zip") || suffix == QLatin1String("7z")) {
        if (!isIkemenFolder(engineDir))
            return failed(InstallTexts::tr("Only Ikemen GO reads a character from an archive. Unpack %1 and pick the "
                                           "character's .def file.")
                              .arg(info.fileName()));
        const QString target = chars + info.fileName();
        if (exists(target))
            return failed(InstallTexts::tr("%1 is already there.").arg(native(target)));
        RunInstall install;
        install.name = info.completeBaseName();
        install.files << std::pair{info.absoluteFilePath(), target};
        install.bytes = info.size();
        return install;
    }
    if (!isCharacterDef(source))
        return failed(
            InstallTexts::tr("%1 isn't a character: its [Files] names no cns or sprite file.").arg(native(source)));
    const QDir folder = info.absoluteDir();
    if (!isOwnFolder(folder, engineDir))
        return failed(InstallTexts::tr("Keep the character in a folder of its own, then add it."));
    const QString name = folder.dirName();
    const QString target = chars + name;
    if (exists(target))
        return failed(InstallTexts::tr("%1 already has a folder named %2 in chars. Rename one of them, or pick the "
                                       "character it has.")
                          .arg(native(engineDir), name));

    RunInstall install;
    install.name = info.completeBaseName().compare(name, Qt::CaseInsensitive) == 0
                       ? name
                       : name + QLatin1Char('/') + info.fileName();
    QDirIterator it(folder.absolutePath(), QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo file = it.nextFileInfo();
        const QString relative = folder.relativeFilePath(file.absoluteFilePath());
        if (isUnsafeName(relative))
            continue;
        install.bytes += file.size();
        if (install.files.size() >= kMaxFiles || install.bytes > kMaxBytes)
            return failed(
                InstallTexts::tr("%1 has too many files to copy as one character.").arg(native(folder.absolutePath())));
        install.files << std::pair{file.absoluteFilePath(), target + QLatin1Char('/') + relative};
    }
    return install;
}

RunInstall planStageInstall(const QString& source, const QString& engineDir)
{
    const QFileInfo info(source);
    if (!info.isFile())
        return failed(InstallTexts::tr("%1 isn't there.").arg(native(source)));
    if (info.suffix().compare(QLatin1String("def"), Qt::CaseInsensitive) != 0)
        return failed(InstallTexts::tr("Pick the stage's .def file."));
    DefFile def;
    if (!isStageDef(source) || !def.load(source, kMaxDefinitionSize))
        return failed(InstallTexts::tr("%1 isn't a stage: [BGdef] names no spr file.").arg(native(source)));
    const auto [sourceRoot, relative] = stagesPlace(info);
    const QString targetDef = engineDir + QStringLiteral("/stages/") + relative;
    if (exists(targetDef))
        return failed(InstallTexts::tr("%1 is already there.").arg(native(targetDef)));

    RunInstall install;
    install.name = relative.chopped(info.suffix().size() + 1);
    install.files << std::pair{info.absoluteFilePath(), targetDef};
    install.bytes = info.size();
    const QString targetFolder = QFileInfo(targetDef).absolutePath();
    for (const auto& [name, sprites] : stageFiles(def)) {
        // The engine reads a full path itself.
        if (QDir::isAbsolutePath(name) || namesDriveOrStream(name))
            continue;
        if (isUnsafeName(name) || !(sprites ? isStageSpriteFile(name) : isStageMusicFile(name))) {
            install.leftOut << name;
            continue;
        }
        const QString clean = QDir::cleanPath(name);
        // M.U.G.E.N looks next to the stage first, then from its own folder. A stage made for another folder
        // often keeps its files next to the .def anyway.
        QString from = findContentFile(info.absolutePath() + QLatin1Char('/') + clean);
        QString to = targetFolder + QLatin1Char('/') + clean;
        if (!QFileInfo(from).isFile() && !sourceRoot.isEmpty()) {
            from = findContentFile(sourceRoot + QLatin1Char('/') + clean);
            to = engineDir + QLatin1Char('/') + clean;
        }
        if (!QFileInfo(from).isFile()) {
            from = findContentFile(info.absolutePath() + QLatin1Char('/') + QFileInfo(clean).fileName());
            to = engineDir + QLatin1Char('/') + clean;
        }
        to = QDir::cleanPath(to);
        if (!QFileInfo(from).isFile()) {
            if (!exists(to) && !exists(targetFolder + QLatin1Char('/') + clean))
                install.notFound << name;
            continue;
        }
        if (!isInsideFolder(to, engineDir)) {
            install.leftOut << name;
            continue;
        }
        if (exists(to)) {
            install.kept << name;
            continue;
        }
        const bool taken = std::any_of(install.files.cbegin(), install.files.cend(),
                                       [&to](const auto& file) { return file.second == to; });
        if (!taken) {
            install.files << std::pair{from, to};
            install.bytes += QFileInfo(from).size();
        }
    }
    return install;
}

} // namespace OFS::Mugen
