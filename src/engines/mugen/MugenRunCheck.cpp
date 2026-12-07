#include "engines/mugen/MugenRunCheck.h"

#include "core/debug/ProcessMemory.h"
#include "core/project/ContentPaths.h"
#include "core/project/Project.h"
#include "engines/mugen/DefFile.h"
#include "engines/mugen/MugenRunPlan.h"
#include "engines/mugen/MugenTypes.h"
#include "engines/mugen/ProjectGraphics.h"
#include "engines/mugen/debugger/IkemenDebugSession.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <optional>

namespace OFS::Mugen {

namespace {

struct RunCheckTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::RunCheckTexts)
};

QString engineName(EngineKind kind)
{
    switch (kind) {
    case EngineKind::Ikemen:
        return QStringLiteral("Ikemen GO");
    case EngineKind::WinMugen:
        return QStringLiteral("WinMUGEN");
    case EngineKind::Mugen10:
        return QStringLiteral("M.U.G.E.N 1.0");
    case EngineKind::Mugen11:
        return QStringLiteral("M.U.G.E.N 1.1");
    case EngineKind::Mugen:
        break;
    }
    return QStringLiteral("M.U.G.E.N");
}

QString projectNoun(const QString& type)
{
    if (type == MugenType::Stage)
        return RunCheckTexts::tr("stage");
    if (type == MugenType::Motif)
        return RunCheckTexts::tr("screenpack");
    if (type == MugenType::Storyboard)
        return RunCheckTexts::tr("storyboard");
    return RunCheckTexts::tr("character");
}

QStringList versionProblems(const Project& project, EngineKind kind)
{
    const QString version = project.versionId();
    const QString noun = projectNoun(project.typeId());
    if (version == QLatin1String("ikemen") && kind != EngineKind::Ikemen)
        return {RunCheckTexts::tr("This %1 is made for Ikemen GO, and %2 can't read what only Ikemen GO has.")
                    .arg(noun, engineName(kind))};
    if ((version == QLatin1String("1.0") || version == QLatin1String("1.1")) && kind == EngineKind::WinMugen)
        return {RunCheckTexts::tr("This %1 is made for M.U.G.E.N %2, and WinMUGEN is older, so it may not read it.")
                    .arg(noun, version)};
    if (version == QLatin1String("1.1") && kind == EngineKind::Mugen10)
        return {RunCheckTexts::tr("This %1 is made for M.U.G.E.N 1.1, and this engine is 1.0, which doesn't read "
                                  "what 1.1 added.")
                    .arg(noun)};
    return {};
}

bool isFile(const QString& path)
{
    return QFileInfo(path).isFile();
}

// Ikemen GO also reads states written as ZSS under the same name with .zss added, like its common1.cns.zss.
// A network path or a shortcut is never looked at.
bool engineFinds(const QString& value, const QStringList& folders, bool ikemen, const Project* project)
{
    if (isUnsafeName(value))
        return true;
    const QString file = cleanContentPath(value);
    if (QDir::isAbsolutePath(file))
        return isFile(findContentFile(file));
    for (const QString& folder : folders) {
        if (project && project->file(QDir::cleanPath(folder + QLatin1Char('/') + file)))
            return true;
    }
    return !findInFolders(file, folders).isEmpty() ||
           (ikemen && !findInFolders(file + QStringLiteral(".zss"), folders).isEmpty());
}

QStringList characterKeys(bool palettes)
{
    QStringList keys{QStringLiteral("cmd"),      QStringLiteral("cns"),    QStringLiteral("st"),
                     QStringLiteral("stcommon"), QStringLiteral("sprite"), QStringLiteral("anim"),
                     QStringLiteral("sound")};
    for (int n = 0; n <= 9; ++n)
        keys << QStringLiteral("st%1").arg(n);
    for (int n = 1; palettes && n <= 12; ++n)
        keys << QStringLiteral("pal%1").arg(n);
    return keys;
}

QStringList fontKeys(const DefFile& def, const QString& section)
{
    static const QRegularExpression font(QStringLiteral("^font\\d+$"), QRegularExpression::CaseInsensitiveOption);
    QStringList keys;
    for (const DefFile::Section& s : def.sections()) {
        if (s.name.compare(section, Qt::CaseInsensitive) != 0)
            continue;
        for (const auto& [key, value] : s.values) {
            if (font.match(key).hasMatch() && !keys.contains(key, Qt::CaseInsensitive))
                keys << key;
        }
    }
    return keys;
}

QStringList missingFiles(const DefFile& def, const QString& section, const QStringList& keys,
                         const QStringList& folders, bool ikemen, const Project* project)
{
    QStringList out;
    for (const QString& key : keys) {
        const QString value = def.value(section, key).trimmed();
        if (!value.isEmpty() && !engineFinds(value, folders, ikemen, project))
            out << QStringLiteral("%1 = %2").arg(key, value);
    }
    return out;
}

QStringList fontFolders(const QString& folder, const QString& engineDir)
{
    return {folder, engineDir + QStringLiteral("/font"), engineDir + QStringLiteral("/data"), engineDir};
}

QStringList missingWithFonts(const DefFile& def, const QString& section, const QStringList& keys, const QString& folder,
                             const QString& engineDir, const Project* project)
{
    const QStringList folders{folder, engineDir + QStringLiteral("/data"), engineDir};
    return missingFiles(def, section, keys, folders, false, project) +
           missingFiles(def, section, fontKeys(def, section), fontFolders(folder, engineDir), false, project);
}

DefFile projectDef(const Project& project)
{
    DefFile def;
    def.parse(projectFileText(project, project.filePath()));
    return def;
}

QStringList characterProblems(const Project& project, const RunCopy& copy, const QString& engineDir, bool ikemen)
{
    const QString folder = copy.inPlace ? project.directory() : engineDir + QStringLiteral("/chars/") + copy.name;
    QStringList out;
    for (const QString& file :
         missingFiles(projectDef(project), QStringLiteral("Files"), characterKeys(true),
                      {folder, engineDir + QStringLiteral("/data"), engineDir}, ikemen, &project)) {
        out << RunCheckTexts::tr("%1 in [Files]: the engine won't find this file next to the character or in its "
                                 "data folder.")
                   .arg(file);
    }
    return out;
}

QStringList stageProblems(const Project& project, const RunCopy& copy, const QString& engineDir)
{
    const DefFile def = projectDef(project);
    const QString sprites = def.value(QStringLiteral("BGdef"), QStringLiteral("spr")).trimmed();
    if (sprites.isEmpty())
        return {RunCheckTexts::tr("[BGdef] has no spr, the sprite file of the stage.")};
    const QString folder = copy.inPlace ? project.directory() : engineDir + QStringLiteral("/stages");
    if (engineFinds(sprites, {engineDir, folder}, false, &project))
        return {};
    return {RunCheckTexts::tr("spr = %1 in [BGdef]: the engine won't find this sprite file.").arg(sprites)};
}

QStringList namedDefProblems(const QString& path, const QString& section, const QStringList& keys,
                             const QString& engineDir)
{
    DefFile def;
    if (path.isEmpty() || !def.load(path, kMaxDefinitionSize))
        return {};
    QStringList out;
    for (const QString& file : missingWithFonts(def, section, keys, QFileInfo(path).absolutePath(), engineDir, nullptr))
        out << RunCheckTexts::tr("%1 in [%2] of %3: the engine won't find this file.")
                   .arg(file, section, QFileInfo(path).fileName());
    return out;
}

QStringList motifProblems(const Project& project, const RunCopy& copy, const QString& engineDir)
{
    const QString folder = copy.inPlace ? project.directory() : engineDir + QStringLiteral("/data/") + copy.name;
    const QStringList folders{folder, engineDir + QStringLiteral("/data"), engineDir};
    const DefFile def = projectDef(project);
    const QString files = QStringLiteral("Files");
    const QString fight = QStringLiteral("fight");
    const QStringList storyboards{QStringLiteral("logo.storyboard"), QStringLiteral("intro.storyboard")};
    const QStringList keys =
        QStringList{QStringLiteral("spr"), QStringLiteral("snd"), QStringLiteral("select"), fight} + storyboards;
    QStringList out;
    for (const QString& file : missingWithFonts(def, files, keys, folder, engineDir, &project))
        out << RunCheckTexts::tr("%1 in [Files]: the engine won't find this file.").arg(file);

    out << namedDefProblems(findInFolders(def.value(files, fight), folders), files,
                            {QStringLiteral("sff"), QStringLiteral("snd"), QStringLiteral("fightfx.sff"),
                             QStringLiteral("fightfx.air"), QStringLiteral("common.snd")},
                            engineDir);
    for (const QString& key : storyboards) {
        out << namedDefProblems(findInFolders(def.value(files, key), folders), QStringLiteral("SceneDef"),
                                {QStringLiteral("spr"), QStringLiteral("snd")}, engineDir);
    }
    return out;
}

QStringList storyboardProblems(const Project& project, const RunCopy& copy, const QString& engineDir)
{
    // In place or copied, the name is the path from the engine folder.
    const QString folder = QFileInfo(engineDir + QLatin1Char('/') + copy.name).absolutePath();
    QStringList out;
    for (const QString& file :
         missingWithFonts(projectDef(project), QStringLiteral("SceneDef"),
                          {QStringLiteral("spr"), QStringLiteral("snd")}, folder, engineDir, &project))
        out << RunCheckTexts::tr("%1 in [SceneDef]: the engine won't find this file.").arg(file);
    return out;
}

QByteArray utf16(QLatin1StringView text)
{
    QByteArray out;
    for (const char c : text) {
        out += c;
        out += '\0';
    }
    return out;
}

struct ProgramVersion
{
    quint32 version = 0; // 0x00010000 for 1.0, 0x00010001 for 1.1
    bool elecbyte = false;
    bool ikemen = false;
};

// VS_FIXEDFILEINFO, which starts with its signature, comes right after the key VS_VERSION_INFO.
// The block's length is 6 bytes before the key, and any other match of the signature is skipped.
std::optional<ProgramVersion> programVersion(const QString& executable)
{
    QFile file(executable);
    if (file.size() > 64 * 1024 * 1024 || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QByteArray bytes = file.readAll();
    const auto* data = reinterpret_cast<const uchar*>(bytes.constData());
    static const QByteArray signature("\xbd\x04\xef\xfe", 4);
    static const QByteArray key = utf16(QLatin1StringView("VS_VERSION_INFO"));
    constexpr qsizetype keyRoom = 40; // the key, its ending zero and the padding after it
    for (qsizetype at = bytes.indexOf(signature); at >= 0; at = bytes.indexOf(signature, at + 1)) {
        const qsizetype before = bytes.mid(std::max<qsizetype>(at - keyRoom, 0), keyRoom).indexOf(key);
        const qsizetype keyAt = std::max<qsizetype>(at - keyRoom, 0) + before;
        if (before < 0 || keyAt < 6 || at + 12 > bytes.size())
            continue;
        const qsizetype length = data[keyAt - 6] | data[keyAt - 5] << 8;
        const QByteArray block = bytes.mid(keyAt - 6, length);
        ProgramVersion out;
        const uchar* version = data + at + 8;
        out.version =
            quint32(version[0]) | quint32(version[1]) << 8 | quint32(version[2]) << 16 | quint32(version[3]) << 24;
        out.elecbyte = block.contains(utf16(QLatin1StringView("Elecbyte")));
        out.ikemen = block.contains(utf16(QLatin1StringView("Ikemen")));
        return out;
    }
    return std::nullopt;
}

} // namespace

EngineKind engineKindOf(const QString& executable)
{
    const QString engineDir = QFileInfo(executable).absolutePath();
    if (IkemenDebugSession::isIkemen(executable) || isIkemenFolder(engineDir))
        return EngineKind::Ikemen;
    if (Debug::importedLibraries(executable).contains(QStringLiteral("alleg40.dll")))
        return EngineKind::WinMugen;
    if (const std::optional<ProgramVersion> program = programVersion(executable)) {
        if (program->ikemen)
            return EngineKind::Ikemen;
        if (program->elecbyte && program->version == 0x00010000)
            return EngineKind::Mugen10;
        if (program->elecbyte && program->version == 0x00010001)
            return EngineKind::Mugen11;
    }
    return EngineKind::Mugen;
}

QStringList runProblems(const Project& project, const RunCopy& copy, const QString& executable, EngineKind kind)
{
    const QString engineDir = QFileInfo(executable).absolutePath();
    QStringList out = versionProblems(project, kind);
    const QString type = project.typeId();
    if (type == MugenType::Character)
        out << characterProblems(project, copy, engineDir, kind == EngineKind::Ikemen);
    else if (type == MugenType::Stage)
        out << stageProblems(project, copy, engineDir);
    else if (type == MugenType::Motif)
        out << motifProblems(project, copy, engineDir);
    else if (type == MugenType::Storyboard)
        out << storyboardProblems(project, copy, engineDir);
    return out;
}

QStringList opponentProblems(const RunPlan& plan, const QString& copyName, const QString& executable, EngineKind kind)
{
    const QString engineDir = QFileInfo(executable).absolutePath();
    QStringList out;
    QStringList checked;
    for (const RunPlayer& player : plan.players) {
        if (!player.found || player.name == copyName || checked.contains(player.name, Qt::CaseInsensitive))
            continue;
        checked << player.name;
        const QString path = characterFile(engineDir, player.name);
        DefFile def;
        if (!path.endsWith(QLatin1String(".def"), Qt::CaseInsensitive) || !def.load(path, kMaxDefinitionSize))
            continue;
        const QStringList folders{QFileInfo(path).absolutePath(), engineDir + QStringLiteral("/data"), engineDir};
        for (const QString& missing : missingFiles(def, QStringLiteral("Files"), characterKeys(false), folders,
                                                   kind == EngineKind::Ikemen, nullptr)) {
            out << RunCheckTexts::tr("%1, player %2: %3 in [Files] isn't there.")
                       .arg(player.name, QString::number(player.number), missing);
        }
    }
    return out;
}

} // namespace OFS::Mugen
