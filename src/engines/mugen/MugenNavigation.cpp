#include "engines/mugen/MugenEngine.h"

#include "core/code/DocumentationTopic.h"
#include "core/code/ZssContext.h"
#include "core/editors/EditorInfo.h"
#include "core/project/ContentPaths.h"
#include "core/project/Project.h"
#include "core/project/ProjectSearch.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/SpriteFile.h"
#include "core/syntax/SyntaxDatabase.h"
#include "engines/mugen/DefFile.h"
#include "engines/mugen/MugenReferences.h"
#include "engines/mugen/MugenTypes.h"
#include "engines/mugen/emulator/EmulatorSession.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>

namespace OFS::Mugen {

namespace {

QString textOf(const Project& project, const QString& path)
{
    return ProjectSearch::fileText({const_cast<Project*>(&project)}, path);
}

struct FileScan
{
    QString text;
    QList<TextReference> references;
    QHash<QString, int> constants;
};

FileScan scanText(const QString& text)
{
    FileScan scan;
    scan.text = text;
    scan.references = textReferences(text);
    if (text.contains(QLatin1String("[Constants"), Qt::CaseInsensitive)) {
        DefFile file;
        file.parse(text);
        for (const DefFile::Section& section : file.sections()) {
            if (section.name.compare(QLatin1String("Constants"), Qt::CaseInsensitive) != 0)
                continue;
            for (const auto& [key, value] : section.values) {
                bool ok = false;
                const int number = value.trimmed().toInt(&ok);
                if (ok)
                    scan.constants.insert(key.toLower(), number);
            }
        }
    }
    return scan;
}

FileScan scanOf(const Project& project, const QString& path)
{
    struct Cached
    {
        qint64 a = -1;
        qint64 b = -1;
        FileScan scan;
    };
    static QMutex mutex;
    static QHash<QString, Cached> cache;
    const bool own = project.file(path) != nullptr;
    QString text;
    qint64 a = 0;
    qint64 b = 0;
    if (own) {
        text = textOf(project, path);
        a = qint64(qHash(text));
        b = text.size();
    } else {
        const QFileInfo info(path);
        a = info.lastModified().toMSecsSinceEpoch();
        b = info.exists() ? info.size() : -1;
    }
    const QString key = (own ? QStringLiteral("project|") : QStringLiteral("disk|")) + path;
    QMutexLocker lock(&mutex);
    Cached& entry = cache[key];
    if (entry.a != a || entry.b != b) {
        entry.a = a;
        entry.b = b;
        entry.scan = scanText(own ? text : textOf(project, path));
    }
    return entry.scan;
}

void addUnique(QStringList& list, const QString& path)
{
    if (!path.isEmpty() && !list.contains(path, Qt::CaseInsensitive))
        list << path;
}

struct ReferenceTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::ReferenceTexts)
};

// The states of the common states file M.U.G.E.N comes with, for when that file can't be found.
bool usuallyCommon(int state)
{
    return state < 200 || (state >= 5000 && state < 6000);
}

bool isHitController(const QString& type)
{
    for (const char* name : {"HitDef", "ReversalDef", "Projectile"}) {
        if (type.compare(QLatin1String(name), Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

QString ikemenFolderOf(const QString& projectFile)
{
    if (!QFileInfo(projectFile).isAbsolute())
        return {};
    QDir dir = QFileInfo(projectFile).absoluteDir();
    for (int up = 0; up < 4 && dir.cdUp(); ++up) {
        for (const char* marker : {"data/common1.cns.zss", "data/common.const"}) {
            if (QFileInfo(dir.filePath(QLatin1String(marker))).isFile())
                return QDir::cleanPath(dir.absolutePath());
        }
    }
    return {};
}

// What Ikemen GO 1.0 loads for every character when its save/config.ini doesn't say.
QStringList ikemenDefaultCommon(const QString& kind)
{
    if (kind == QLatin1String("Air"))
        return {QStringLiteral("data/common.air")};
    if (kind == QLatin1String("Cmd"))
        return {QStringLiteral("data/common.cmd")};
    if (kind == QLatin1String("Const"))
        return {QStringLiteral("data/common.const")};
    QStringList states;
    for (const char* name :
         {"functions", "action", "demo", "dizzy", "guardbreak", "score", "system", "tag", "training"})
        states << QStringLiteral("data/%1.zss").arg(QLatin1String(name));
    return states;
}

// Like the engine, a kind's own key that the file doesn't have keeps its default.
QStringList ikemenCommonNames(const QString& engine, const QString& kind)
{
    struct Cached
    {
        QDateTime modified;
        qint64 size = -2;
        QHash<QString, QStringList> names;
    };
    static QMutex mutex;
    static QHash<QString, Cached> cache;
    const QString path = QDir(engine).filePath(QStringLiteral("save/config.ini"));
    const QFileInfo info(path);
    const qint64 size = info.exists() ? info.size() : -1;
    QMutexLocker lock(&mutex);
    Cached& entry = cache[path];
    if (entry.size != size || entry.modified != info.lastModified()) {
        entry.size = size;
        entry.modified = info.lastModified();
        entry.names.clear();
        DefFile config;
        if (size >= 0)
            config.load(path);
        for (const char* each : {"Air", "Cmd", "Const", "States"}) {
            const QString name = QLatin1String(each);
            const QRegularExpression keyPattern(QStringLiteral("^") + name + QStringLiteral("[0-9]*$"),
                                                QRegularExpression::CaseInsensitiveOption);
            QStringList names;
            bool ownKey = false;
            for (const DefFile::Section& section : config.sections()) {
                if (section.name.compare(QLatin1String("Common"), Qt::CaseInsensitive) != 0)
                    continue;
                for (const auto& [key, value] : section.values) {
                    if (!keyPattern.match(key).hasMatch())
                        continue;
                    ownKey = ownKey || key.compare(name, Qt::CaseInsensitive) == 0;
                    for (const QString& file : value.split(QLatin1Char(','), Qt::SkipEmptyParts))
                        names << cleanContentPath(DefFile::unquote(file.trimmed()));
                }
            }
            if (!ownKey)
                names = ikemenDefaultCommon(name) + names;
            entry.names.insert(name, names);
        }
    }
    return entry.names.value(kind);
}

QStringList ikemenCommonFiles(const Project& project, const QString& kind)
{
    const QString engine = ikemenFolderOf(project.filePath());
    if (engine.isEmpty())
        return {};
    const QStringList names = ikemenCommonNames(engine, kind);
    const QStringList dirs{project.directory(), engine, engine + QStringLiteral("/data")};
    QStringList files;
    for (const QString& name : std::as_const(names)) {
        if (name.isEmpty() || isUnsafeName(name))
            continue;
        for (const QString& dir : dirs) {
            const QString found = findContentFile(QDir::cleanPath(QDir(dir).filePath(name)));
            if (QFileInfo(found).isFile()) {
                addUnique(files, found);
                break;
            }
        }
    }
    return files;
}

// data/common.const first, then the character's own [Constants].
QHash<QString, int> ikemenConstants(const Project& project)
{
    QHash<QString, int> numbers;
    QStringList files = ikemenCommonFiles(project, QStringLiteral("Const"));
    for (const QString& path : project.editorFiles(EditorId::States))
        addUnique(files, path);
    for (const QString& path : std::as_const(files))
        numbers.insert(scanOf(project, path).constants);
    return numbers;
}

QList<int> constantStatedefs(const QString& text, const QHash<QString, int>& constants)
{
    static const QRegularExpression header(QStringLiteral("^\\s*\\[\\s*statedef\\s+const\\s*\\(\\s*([^)\\s]+)\\s*\\)"),
                                           QRegularExpression::CaseInsensitiveOption |
                                               QRegularExpression::MultilineOption);
    QList<int> states;
    for (auto it = header.globalMatch(text); it.hasNext();) {
        const auto found = constants.constFind(it.next().captured(1).toLower());
        if (found != constants.cend())
            states << *found;
    }
    return states;
}

} // namespace

QString MugenEngine::commonStatesFile(const Project& project) const
{
    DefFile def;
    def.parse(textOf(project, project.filePath()));
    const QString name =
        cleanContentPath(DefFile::unquote(def.value(QStringLiteral("Files"), QStringLiteral("stcommon"))));
    if (name.isEmpty() || isUnsafeName(name))
        return {};
    QStringList candidates{QDir(project.directory()).filePath(name)};
    for (const QString& engine :
         {EmulatorSession::engineFolderOf(project.filePath()), ikemenFolderOf(project.filePath())}) {
        if (!engine.isEmpty())
            candidates << QDir(engine).filePath(name) << QDir(engine).filePath(QStringLiteral("data/") + name);
    }
    // Ikemen GO reads common1.cns.zss when there's no common1.cns.
    for (const QString& suffix : {QString(), QStringLiteral(".zss")}) {
        for (const QString& candidate : std::as_const(candidates)) {
            const QString found = findContentFile(QDir::cleanPath(candidate + suffix));
            if (QFileInfo(found).isFile())
                return found;
        }
    }
    return {};
}

QStringList MugenEngine::commandFiles(const Project& project) const
{
    QStringList files = project.editorFiles(EditorId::Commands);
    for (const QString& path : ikemenCommonFiles(project, QStringLiteral("Cmd")))
        addUnique(files, path);
    return files;
}

QStringList MugenEngine::ownStateFiles(const Project& project) const
{
    static const QRegularExpression stKey(QStringLiteral("^st(\\d*)$"), QRegularExpression::CaseInsensitiveOption);
    QStringList files;
    const QStringList listed = project.editorFiles(EditorId::States);
    DefFile def;
    if (project.typeId() == MugenType::Character && def.load(project.filePath())) {
        QList<std::pair<int, QString>> named;
        for (const DefFile::Section& section : def.sections()) {
            if (section.name.compare(QLatin1String("Files"), Qt::CaseInsensitive) != 0)
                continue;
            for (const auto& [key, value] : section.values) {
                if (const QRegularExpressionMatch m = stKey.match(key.trimmed()); m.hasMatch())
                    named.append({m.captured(1).isEmpty() ? -1 : m.captured(1).toInt(), DefFile::unquote(value)});
            }
        }
        std::stable_sort(named.begin(), named.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        const QDir folder = QFileInfo(project.filePath()).absoluteDir();
        for (const auto& [number, name] : std::as_const(named)) {
            const QString wanted =
                QDir::cleanPath(folder.absoluteFilePath(QString(name).replace(QLatin1Char('\\'), QLatin1Char('/'))));
            for (const QString& path : listed) {
                if (QDir::cleanPath(path).compare(wanted, Qt::CaseInsensitive) == 0) {
                    addUnique(files, path);
                    break;
                }
            }
        }
    }
    for (const QString& path : project.editorFiles(EditorId::Commands))
        addUnique(files, path);
    return files;
}

QStringList MugenEngine::stateFiles(const Project& project) const
{
    // The order the engine reads them in: the first definition of a state wins.
    QStringList files = ownStateFiles(project);
    for (const QString& path : project.editorFiles(EditorId::States))
        addUnique(files, path);
    addUnique(files, commonStatesFile(project));
    for (const QString& path : ikemenCommonFiles(project, QStringLiteral("States")))
        addUnique(files, path);
    return files;
}

CodeReference MugenEngine::codeReference(const QTextDocument& document, int position, const QString&) const
{
    return referenceAt(document, position);
}

CodeDefinition MugenEngine::codeDefinition(const Project& project, const CodeReference& reference) const
{
    if (reference.common)
        return {};
    CodeDefinition definition;
    if (reference.kind == CodeReference::Kind::State) {
        for (const QString& path : stateFiles(project)) {
            const int line = findStatedef(textOf(project, path), reference.number, &definition.name);
            if (line >= 0) {
                definition.filePath = path;
                definition.line = line;
                return definition;
            }
        }
    } else if (reference.kind == CodeReference::Kind::Function) {
        for (const QString& path : stateFiles(project)) {
            const int line = findFunction(textOf(project, path), reference.name, &definition.name);
            if (line >= 0) {
                definition.filePath = path;
                definition.line = line;
                return definition;
            }
        }
    } else if (reference.kind == CodeReference::Kind::Command) {
        for (const QString& path : commandFiles(project)) {
            const int line = findCommand(textOf(project, path), reference.name, &definition.detail, &definition.name);
            if (line >= 0) {
                definition.filePath = path;
                definition.line = line;
                return definition;
            }
        }
    }
    return {};
}

QList<SearchHit> MugenEngine::codeReferences(const Project& project, const CodeReference& reference,
                                             bool withDefinitions) const
{
    QStringList code = stateFiles(project);
    for (const QString& path : project.editorFiles(EditorId::Definitions))
        addUnique(code, path);
    const QStringList animations =
        reference.kind == CodeReference::Kind::Sprite ? project.editorFiles(EditorId::Animations) : QStringList();
    QStringList files = code;
    for (const QString& path : animations)
        addUnique(files, path);
    QList<SearchHit> hits;
    for (const QString& path : std::as_const(files)) {
        const QString text = textOf(project, path);
        QList<TextReference> references;
        if (code.contains(path, Qt::CaseInsensitive))
            references = textReferences(text);
        if (animations.contains(path, Qt::CaseInsensitive))
            references += frameSprites(text);
        const QStringList lines = text.split(QLatin1Char('\n'));
        QList<int> starts;
        int offset = 0;
        for (const QString& line : lines) {
            starts << offset;
            offset += int(line.size()) + 1;
        }
        for (const TextReference& found : std::as_const(references)) {
            const CodeReference& ref = found.reference;
            if ((ref.definition && !withDefinitions) || !ref.sameTarget(reference))
                continue;
            SearchHit hit;
            hit.filePath = path;
            hit.line = found.line;
            hit.column = ref.start;
            hit.length = ref.end - ref.start;
            hit.lineText = lines.at(found.line);
            hit.offset = starts.at(found.line) + ref.start;
            hit.matched = hit.lineText.mid(hit.column, hit.length);
            hits << hit;
        }
    }
    return hits;
}

QList<CodeColor> MugenEngine::codeColors(const QTextBlock& block, const QString&) const
{
    return blockColors(block);
}

CodeTargets MugenEngine::codeTargets(const Project& project) const
{
    CodeTargets targets;
    if (project.typeId() == MugenType::Character) {
        targets.statesKnown = true;
        targets.commonStatesKnown = !commonStatesFile(project).isEmpty();
        const QHash<QString, int> constants =
            ikemenFolderOf(project.filePath()).isEmpty() && project.versionId() != QLatin1String("ikemen")
                ? QHash<QString, int>()
                : ikemenConstants(project);
        for (const QString& path : stateFiles(project)) {
            const FileScan scan = scanOf(project, path);
            for (const int state : constantStatedefs(scan.text, constants))
                targets.states.insert(state);
            for (const TextReference& found : scan.references) {
                const CodeReference& ref = found.reference;
                if (ref.kind == CodeReference::Kind::State && ref.definition)
                    targets.states.insert(ref.number);
                else if (ref.kind == CodeReference::Kind::State && !ref.fromTrigger &&
                         ((ref.key == QLatin1String("p2stateno") && isHitController(ref.controller)) ||
                          (ref.key == QLatin1String("value") &&
                           ref.controller.compare(QLatin1String("TargetState"), Qt::CaseInsensitive) == 0)))
                    targets.customStates.insert(ref.number);
                else if (ref.kind == CodeReference::Kind::Command && ref.definition)
                    targets.commands.insert(ref.name);
            }
        }
        for (const QString& path : ikemenCommonFiles(project, QStringLiteral("Cmd"))) {
            for (const TextReference& found : scanOf(project, path).references) {
                if (found.reference.kind == CodeReference::Kind::Command && found.reference.definition)
                    targets.commands.insert(found.reference.name);
            }
        }
        targets.commandsKnown = !project.editorFiles(EditorId::Commands).isEmpty();
    }
    for (const QString& path : project.editorFiles(EditorId::Animations)) {
        bool ok = false;
        const QString text = ProjectSearch::fileText({const_cast<Project*>(&project)}, path, &ok);
        if (ok) {
            targets.animationsKnown = true;
            targets.animations.unite(actionNumbers(text));
        }
    }
    // Ikemen GO's common animations use the character's sprites.
    if (targets.animationsKnown) {
        for (const QString& path : ikemenCommonFiles(project, QStringLiteral("Air")))
            targets.animations.unite(actionNumbers(scanOf(project, path).text));
    }
    for (const QString& path : project.editorFiles(EditorId::Sounds)) {
        if (const auto* file = qobject_cast<SoundFile*>(project.file(path))) {
            targets.soundsKnown = true;
            for (const SoundEntry& sound : file->document().sounds())
                targets.sounds.insert(CodeTargets::pair(sound.group, sound.number));
        }
    }
    for (const QString& path : project.editorFiles(EditorId::Sprites)) {
        if (const auto* file = qobject_cast<SpriteFile*>(project.file(path))) {
            targets.spritesKnown = true;
            for (const SpriteEntry& sprite : file->document().sprites())
                targets.sprites.insert(CodeTargets::pair(sprite.group(), sprite.number()));
        }
    }
    return targets;
}

IssueList MugenEngine::checkReferences(const QString& text, const QString& fileType, const CodeTargets& targets) const
{
    if (isPlainCode(fileType))
        return {};
    const QList<TextReference> references = textReferences(text);
    // A controller that checks an animation, as in SelfAnimExist(5052), handles it being missing.
    QList<int> headerOf;
    int header = -1;
    for (const QStringView line : QStringView(text).split(QLatin1Char('\n'))) {
        if (line.trimmed().startsWith(QLatin1Char('[')))
            header = int(headerOf.size());
        headerOf << header;
    }
    QSet<qint64> checkedAnimations;
    for (const TextReference& found : references) {
        if (found.reference.fromTrigger && found.reference.kind == CodeReference::Kind::Animation)
            checkedAnimations.insert(CodeTargets::pair(headerOf.value(found.line, -1), found.reference.number));
    }

    IssueList issues;
    int statedef = 0;
    bool inStatedef = false;
    for (const TextReference& found : references) {
        const CodeReference& ref = found.reference;
        if (ref.kind == CodeReference::Kind::State && ref.definition) {
            statedef = ref.number;
            inStatedef = true;
            continue;
        }
        // A ZSS [Function] isn't part of the state above it.
        if (ref.kind == CodeReference::Kind::Function && ref.definition) {
            inStatedef = false;
            continue;
        }
        // A trigger may compare with anything, and the fight data isn't the project's.
        if (ref.definition || ref.common || (ref.fromTrigger && ref.kind != CodeReference::Kind::Command))
            continue;
        QString message;
        switch (ref.kind) {
        case CodeReference::Kind::State:
            if (targets.statesKnown && !targets.states.contains(ref.number) &&
                (targets.commonStatesKnown || !usuallyCommon(ref.number)))
                message = ReferenceTexts::tr("State %1 isn't defined in this character.").arg(ref.number);
            break;
        case CodeReference::Kind::Animation: {
            // In a state the opponent is put in, ChangeAnim and the [Statedef]'s anim use the opponent's animations.
            const bool opponents = inStatedef && targets.customStates.contains(statedef) &&
                                   (ref.controller.compare(QLatin1String("ChangeAnim"), Qt::CaseInsensitive) == 0 ||
                                    ref.controller == QLatin1String("Statedef"));
            const bool checked =
                checkedAnimations.contains(CodeTargets::pair(headerOf.value(found.line, -1), ref.number));
            if (targets.animationsKnown && !opponents && !checked && !targets.animations.contains(ref.number))
                message = ReferenceTexts::tr("Animation %1 isn't in the animations.").arg(ref.number);
            break;
        }
        case CodeReference::Kind::Sound:
            if (targets.soundsKnown && !targets.sounds.contains(CodeTargets::pair(ref.number, ref.index)))
                message = ReferenceTexts::tr("Sound %1,%2 isn't in the sound file.").arg(ref.number).arg(ref.index);
            break;
        case CodeReference::Kind::Sprite:
            if (targets.spritesKnown && !targets.sprites.contains(CodeTargets::pair(ref.number, ref.index)))
                message = ReferenceTexts::tr("Sprite %1,%2 isn't in the sprite file.").arg(ref.number).arg(ref.index);
            break;
        case CodeReference::Kind::Command:
            if (targets.commandsKnown && !targets.commands.contains(ref.name))
                message = ReferenceTexts::tr("Command \"%1\" isn't defined in the commands file.").arg(ref.name);
            break;
        case CodeReference::Kind::Function:
        case CodeReference::Kind::Model:
        case CodeReference::Kind::None:
            break;
        }
        if (message.isEmpty())
            continue;
        Issue issue;
        issue.severity = Issue::Severity::Warning;
        issue.line = found.line;
        issue.column = ref.start;
        issue.length = ref.end - ref.start;
        issue.message = message;
        issues << issue;
    }
    return issues;
}

QList<DocTopic> MugenEngine::documentationIndex(const Project& project) const
{
    const SyntaxDatabase* db = syntax();
    const QString version = project.syntaxVersion();
    QList<DocTopic> topics;
    QSet<QString> seen;
    auto add = [&](const QString& kind, const QString& name, const QString& param = {}, const QString& fileType = {}) {
        // [Info] of a character and [Info] of a stage are two entries.
        const QString key =
            kind + QLatin1Char('/') + fileType + QLatin1Char('/') + name.toLower() + QLatin1Char('/') + param.toLower();
        if (name.isEmpty() || seen.contains(key))
            return;
        seen.insert(key);
        DocTopic topic;
        topic.kind = kind;
        topic.name = name;
        topic.param = param;
        topic.fileType = fileType;
        topics << topic;
    };
    if (const SyntaxFileType* state = db->fileType(QStringLiteral("state"))) {
        for (const SyntaxBlock& block : state->blocks) {
            if (block.section.compare(QLatin1String("State"), Qt::CaseInsensitive) == 0 && !block.typeName.isEmpty() &&
                !block.typeName.contains(QLatin1Char('*')) && SyntaxDatabase::availableIn(block.minver, version))
                add(QStringLiteral("sctrl"), block.typeName);
        }
    }
    for (const SyntaxTrigger& trigger : db->triggers()) {
        if (SyntaxDatabase::availableIn(trigger.minver, version))
            add(QStringLiteral("trigger"), QString(trigger.name).remove(QLatin1Char('*')));
    }
    QStringList statedef(documentedStatedefParams().cbegin(), documentedStatedefParams().cend());
    statedef.sort();
    for (const QString& param : std::as_const(statedef))
        add(QStringLiteral("statedef"), param);
    for (const char* param : {"", "type", "triggerall", "trigger1", "persistent", "ignorehitpause"})
        add(QStringLiteral("key"), QStringLiteral("State"), QLatin1String(param), QStringLiteral("state"));
    for (const QString& fileType : db->fileTypes()) {
        for (const SyntaxBlock& block : db->fileType(fileType)->blocks) {
            if (block.section.compare(QLatin1String("State"), Qt::CaseInsensitive) == 0 ||
                block.name.startsWith(QLatin1Char(']')) || !SyntaxDatabase::availableIn(block.minver, version))
                continue;
            add(QStringLiteral("key"), block.name, {}, fileType);
            for (const SyntaxParam& param : db->params(fileType, block)) {
                const QString minver = param.minver.isEmpty() ? block.minver : param.minver;
                if (!param.name.contains(QLatin1Char('*')) && SyntaxDatabase::availableIn(minver, version))
                    add(QStringLiteral("key"), block.name, param.name, fileType);
            }
        }
    }
    for (const char* param : {"", "clsn1", "clsn2", "clsn1default", "clsn2default", "loopstart", "interpolate", "group",
                              "image", "x", "y", "time", "flip", "trans", "xscale", "yscale", "angle"})
        add(QStringLiteral("air"), QStringLiteral("Action"), QLatin1String(param), QStringLiteral("air"));
    for (const QString& name : db->redirectNames())
        add(QStringLiteral("redirect"), name);
    if (SyntaxDatabase::isIkemen(version)) {
        for (const QString& keyword : zssKeywords())
            add(QStringLiteral("zss"), QStringLiteral("ZSS"), keyword, QStringLiteral("zss"));
        add(QStringLiteral("zss"), QStringLiteral("ZSS"), QStringLiteral("function"), QStringLiteral("zss"));
    }
    return topics;
}

} // namespace OFS::Mugen
