#include "engines/mugen/MugenRunPlan.h"

#include "core/project/ContentPaths.h"
#include "engines/mugen/DefFile.h"
#include "engines/mugen/MugenTypes.h"
#include "engines/mugen/debugger/IkemenDebugSession.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

#include <algorithm>
#include <optional>
#include <utility>

namespace OFS::Mugen {

namespace {

const QString Project = QStringLiteral("%0");

bool isFlag(const QString& option)
{
    static const QStringList flags{QStringLiteral("-h"),
                                   QStringLiteral("-?"),
                                   QStringLiteral("-help"),
                                   QStringLiteral("-nosound"),
                                   QStringLiteral("-nomusic"),
                                   QStringLiteral("-nojoy"),
                                   QStringLiteral("-windowed"),
                                   QStringLiteral("-fullscreen"),
                                   QStringLiteral("-loadmotif"),
                                   QStringLiteral("-togglelifebars"),
                                   QStringLiteral("-maxpowermode"),
                                   QStringLiteral("-speedtest"),
                                   QStringLiteral("-debug")};
    return flags.contains(option);
}

bool isOption(const QString& argument)
{
    return argument.size() > 1 && argument.startsWith(QLatin1Char('-'));
}

// M.U.G.E.N reads -p1 to -p4, Ikemen GO up to -p8.
int playerOption(const QString& option)
{
    static const QRegularExpression player(QStringLiteral("^-p([1-8])$"));
    const QRegularExpressionMatch m = player.match(option);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

struct Slots
{
    QList<std::pair<int, int>> players; // the argument and the player number
    int stage = -1;                     // the argument after -s
    int motif = -1;                     // the argument after -r
    bool playerOptions = false;
};

Slots slotsOf(const QStringList& arguments)
{
    Slots out;
    int plain = 0;
    for (int i = 0; i < arguments.size(); ++i) {
        const QString& argument = arguments.at(i);
        if (isOption(argument)) {
            const QString option = argument.toLower();
            const bool hasValue = i + 1 < arguments.size();
            if (const int number = playerOption(option); number > 0) {
                out.playerOptions = true;
                if (hasValue)
                    out.players << std::pair{i + 1, number};
            } else if (option == QLatin1String("-s")) {
                out.stage = hasValue ? i + 1 : -1;
            } else if (option == QLatin1String("-r")) {
                out.motif = hasValue ? i + 1 : -1;
            } else if (isFlag(option)) {
                continue;
            }
            ++i;
            continue;
        }
        if (++plain <= 2)
            out.players << std::pair{i, plain};
    }
    return out;
}

QStringList withoutOption(QStringList arguments, int value)
{
    arguments.removeAt(value);
    arguments.removeAt(value - 1);
    return arguments;
}

bool namesProject(const QStringList& arguments, int index)
{
    return index >= 0 && arguments.at(index).contains(Project);
}

// An option at the end with no value, like a lone -s, would take what is added after it.
QStringList withoutDanglingOption(QStringList arguments)
{
    if (!arguments.isEmpty() && isOption(arguments.last()) && !isFlag(arguments.last().toLower()))
        arguments.removeLast();
    return arguments;
}

QStringList withoutProjectOptions(QStringList arguments, bool stage, bool motif)
{
    for (bool again = true; again;) {
        again = false;
        const Slots found = slotsOf(arguments);
        for (const int index : {stage ? found.stage : -1, motif ? found.motif : -1}) {
            if (namesProject(arguments, index)) {
                arguments = withoutOption(arguments, index);
                again = true;
                break;
            }
        }
    }
    return arguments;
}

QStringList placeCharacter(QStringList arguments)
{
    arguments = withoutProjectOptions(arguments, true, true);
    const Slots found = slotsOf(arguments);
    const bool placed = std::any_of(found.players.cbegin(), found.players.cend(),
                                    [&arguments](const auto& player) { return namesProject(arguments, player.first); });
    if (placed)
        return arguments;
    if (found.players.isEmpty()) {
        arguments.prepend(Project);
        return arguments;
    }
    const auto first = std::min_element(found.players.cbegin(), found.players.cend(),
                                        [](const auto& a, const auto& b) { return a.second < b.second; });
    arguments[first->first] = Project;
    return arguments;
}

QStringList placeStageOrMotif(QStringList arguments, bool stage)
{
    arguments = withoutProjectOptions(arguments, !stage, stage);
    const Slots found = slotsOf(arguments);
    for (const auto& [index, number] : std::as_const(found.players)) {
        if (namesProject(arguments, index))
            arguments[index].clear();
    }
    if (const int own = stage ? found.stage : found.motif; own >= 0)
        arguments[own] = Project;
    else
        arguments = withoutDanglingOption(arguments)
                    << (stage ? QStringLiteral("-s") : QStringLiteral("-r")) << Project;
    return arguments;
}

// A stage is only seen in a match, so both players must be there.
QStringList addMissingPlayers(QStringList arguments, bool ikemen)
{
    const Slots found = slotsOf(arguments);
    auto has = [&found](int number) {
        return std::any_of(found.players.cbegin(), found.players.cend(),
                           [number](const auto& player) { return player.second == number; });
    };
    if (found.playerOptions || ikemen) {
        for (const int number : {1, 2}) {
            if (!has(number))
                arguments = withoutDanglingOption(arguments) << QStringLiteral("-p%1").arg(number) << QString();
        }
        return arguments;
    }
    // Plain players come first on the line.
    const int after = found.players.isEmpty() ? 0 : found.players.last().first + 1;
    for (int count = int(found.players.size()); count < 2; ++count)
        arguments.insert(after, QString());
    return arguments;
}

std::optional<DefFile> smallDef(const QString& path)
{
    QFile file(path);
    if (file.size() > 1024 * 1024 || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    DefFile def;
    def.parse(QString::fromLatin1(file.readAll()));
    return def;
}

const QRegularExpression& runCopyName()
{
    static const QRegularExpression name(QStringLiteral("^ofs_\\d+$"), QRegularExpression::CaseInsensitiveOption);
    return name;
}

} // namespace

bool isCharacterDef(const QString& path)
{
    const std::optional<DefFile> def = smallDef(path);
    return def && (!def->value(QStringLiteral("Files"), QStringLiteral("cns")).isEmpty() ||
                   !def->value(QStringLiteral("Files"), QStringLiteral("sprite")).isEmpty());
}

bool isStageDef(const QString& path)
{
    const std::optional<DefFile> def = smallDef(path);
    return def && !def->value(QStringLiteral("BGdef"), QStringLiteral("spr")).isEmpty();
}

bool isIkemenFolder(const QString& engineDir)
{
    return QFileInfo(engineDir + QStringLiteral("/external/script/main.lua")).isFile();
}

bool isStageSpriteFile(const QString& path)
{
    return QFileInfo(path).suffix().compare(QLatin1String("sff"), Qt::CaseInsensitive) == 0;
}

bool isStageMusicFile(const QString& path)
{
    // What M.U.G.E.N 1.x plays through its plugins, game music formats too.
    static const QStringList music = {QStringLiteral("mp3"),  QStringLiteral("ogg"),  QStringLiteral("wav"),
                                      QStringLiteral("mid"),  QStringLiteral("midi"), QStringLiteral("mod"),
                                      QStringLiteral("s3m"),  QStringLiteral("xm"),   QStringLiteral("it"),
                                      QStringLiteral("flac"), QStringLiteral("ay"),   QStringLiteral("gbs"),
                                      QStringLiteral("gym"),  QStringLiteral("hes"),  QStringLiteral("kss"),
                                      QStringLiteral("nsf"),  QStringLiteral("nsfe"), QStringLiteral("sap"),
                                      QStringLiteral("spc"),  QStringLiteral("vgm"),  QStringLiteral("vgz")};
    return music.contains(QFileInfo(path).suffix().toLower());
}

RunPlan planRunArguments(const QString& projectType, const QString& copyName, const QString& executable,
                         const QString& parameters)
{
    QStringList arguments = QProcess::splitCommand(parameters);
    const bool stage = projectType == MugenType::Stage;
    if (projectType == MugenType::Storyboard) {
        // A storyboard plays on its own: only the flags of the configuration, like -nosound, go with it.
        QStringList flags;
        for (const QString& argument : std::as_const(arguments)) {
            if (isOption(argument) && isFlag(argument.toLower()))
                flags << argument;
        }
        arguments = flags << QStringLiteral("-storyboard") << Project;
    } else if (projectType == MugenType::Character) {
        arguments = placeCharacter(arguments);
    } else if (stage || projectType == MugenType::Motif) {
        arguments = placeStageOrMotif(arguments, stage);
        if (stage) {
            arguments = addMissingPlayers(arguments, IkemenDebugSession::isIkemen(executable));
        }
    }
    // The name goes in after the split, so a folder name with spaces or quotes stays one argument.
    for (QString& argument : arguments)
        argument.replace(Project, copyName);

    const QString engineDir = QFileInfo(executable).absolutePath();
    RunPlan plan;
    plan.arguments = arguments;
    for (const auto& [index, number] : slotsOf(arguments).players) {
        RunPlayer player;
        player.argument = index;
        player.number = number;
        player.name = arguments.at(index);
        player.found = hasCharacter(engineDir, player.name);
        plan.players << player;
    }
    std::sort(plan.players.begin(), plan.players.end(),
              [](const RunPlayer& a, const RunPlayer& b) { return a.number < b.number; });
    if (plan.needsPlayers())
        plan.characters = engineCharacters(engineDir);
    // A stage project is the stage itself.
    if (const int at = slotsOf(arguments).stage; !stage && at >= 0 && !arguments.at(at).trimmed().isEmpty()) {
        plan.stage.argument = at;
        plan.stage.name = arguments.at(at);
        plan.stage.found = hasStage(engineDir, plan.stage.name);
        if (!plan.stage.found)
            plan.stages = engineStages(engineDir);
    }
    return plan;
}

QString characterFile(const QString& engineDir, const QString& name)
{
    // Names come from Windows, so letter case doesn't matter, also on Linux.
    auto found = [](const QString& path) {
        const QString onDisk = findContentFile(path);
        return QFileInfo(onDisk).isFile() ? onDisk : QString();
    };
    QString wanted = cleanContentPath(name);
    while (wanted.endsWith(QLatin1Char('/')))
        wanted.chop(1);
    if (wanted.isEmpty() || isUnsafeName(wanted))
        return {};
    QStringList candidates;
    const QString chars = engineDir + QStringLiteral("/chars/");
    if (QDir::isAbsolutePath(wanted)) {
        candidates << wanted << wanted + QLatin1Char('/') + QFileInfo(wanted).fileName() + QStringLiteral(".def");
    } else if (wanted.endsWith(QLatin1String(".def"), Qt::CaseInsensitive)) {
        candidates << chars + wanted << engineDir + QLatin1Char('/') + wanted;
    } else {
        candidates << chars + wanted + QLatin1Char('/') + wanted.section(QLatin1Char('/'), -1) + QStringLiteral(".def");
        // Ikemen GO also reads a character from an archive of its folder.
        if (isIkemenFolder(engineDir))
            candidates << chars + wanted + QStringLiteral(".zip") << chars + wanted + QStringLiteral(".7z");
    }
    for (const QString& candidate : std::as_const(candidates)) {
        if (const QString path = found(candidate); !path.isEmpty())
            return path;
    }
    return {};
}

bool hasCharacter(const QString& engineDir, const QString& name)
{
    return !characterFile(engineDir, name).isEmpty();
}

QStringList engineCharacters(const QString& engineDir)
{
    const QDir chars(engineDir + QStringLiteral("/chars"));
    QStringList folders = foldersIn(chars.path());
    folders.sort(Qt::CaseInsensitive);
    QStringList out;
    for (const QString& folder : std::as_const(folders)) {
        if (runCopyName().match(folder).hasMatch())
            continue;
        const QDir dir(chars.filePath(folder));
        for (const QString& def :
             dir.entryList({QStringLiteral("*.def")}, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
            if (!isCharacterDef(dir.filePath(def)))
                continue;
            const bool own = QFileInfo(def).completeBaseName().compare(folder, Qt::CaseInsensitive) == 0;
            out << (own ? folder : folder + QLatin1Char('/') + def);
        }
    }
    if (isIkemenFolder(engineDir)) {
        for (const QString& archive : chars.entryList({QStringLiteral("*.zip"), QStringLiteral("*.7z")}, QDir::Files,
                                                      QDir::Name | QDir::IgnoreCase)) {
            const QString name = QFileInfo(archive).completeBaseName();
            if (!out.contains(name, Qt::CaseInsensitive))
                out << name;
        }
    }
    return out;
}

QString stageFile(const QString& engineDir, const QString& name)
{
    const QString wanted = cleanContentPath(name);
    if (wanted.isEmpty() || isUnsafeName(wanted))
        return {};
    const QString def =
        wanted.endsWith(QLatin1String(".def"), Qt::CaseInsensitive) ? wanted : wanted + QStringLiteral(".def");
    // The engines look in stages/, so only a name that starts with it is read from the engine folder.
    QString candidate = def;
    if (wanted.startsWith(QLatin1String("stages/"), Qt::CaseInsensitive))
        candidate = engineDir + QLatin1Char('/') + def;
    else if (!QDir::isAbsolutePath(wanted))
        candidate = engineDir + QStringLiteral("/stages/") + def;
    const QString onDisk = findContentFile(candidate);
    return QFileInfo(onDisk).isFile() ? onDisk : QString();
}

bool hasStage(const QString& engineDir, const QString& name)
{
    return !stageFile(engineDir, name).isEmpty();
}

QStringList engineStages(const QString& engineDir)
{
    const QString stages = engineDir + QStringLiteral("/stages");
    QStringList out;
    auto addFrom = [&out](const QString& folder, const QString& prefix) {
        const QDir dir(folder);
        for (const QString& def :
             dir.entryList({QStringLiteral("*.def")}, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
            const QString name = QFileInfo(def).completeBaseName();
            if (!runCopyName().match(name).hasMatch() && isStageDef(dir.filePath(def)))
                out << prefix + name;
        }
    };
    addFrom(stages, QString());
    QStringList folders = foldersIn(stages);
    folders.sort(Qt::CaseInsensitive);
    for (const QString& folder : std::as_const(folders))
        addFrom(stages + QLatin1Char('/') + folder, folder + QLatin1Char('/'));
    return out;
}

} // namespace OFS::Mugen
