#include "engines/mugen/MugenOptimize.h"

#include "core/anims/AirDocument.h"
#include "core/anims/AirEdits.h"
#include "core/code/CodeLine.h"
#include "core/code/CodeReference.h"
#include "core/code/LineDiff.h"
#include "core/editors/EditorInfo.h"
#include "core/project/Project.h"
#include "core/project/ProjectSnapshot.h"
#include "engines/mugen/MugenEngine.h"
#include "engines/mugen/MugenTypes.h"
#include "engines/mugen/Zss.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <climits>
#include <functional>
#include <optional>

namespace OFS::Mugen {

namespace Optimize {

void Used::add(const CodeReference& ref)
{
    if (ref.definition)
        return;
    if (ref.kind == CodeReference::Kind::State)
        states.insert(ref.number);
    else if (ref.kind == CodeReference::Kind::Command)
        commands.insert(ref.name.toLower());
    else if (ref.common)
        return; // the fight data's, like F5,0
    else if (ref.kind == CodeReference::Kind::Animation)
        animations.insert(ref.number);
    else if (ref.kind == CodeReference::Kind::Sprite && ref.index < 0)
        spriteGroups.insert(ref.number);
    else if (ref.kind == CodeReference::Kind::Sprite)
        sprites.insert(pair(ref.number, ref.index));
    else if (ref.kind == CodeReference::Kind::Sound && ref.index < 0)
        soundGroups.insert(ref.number);
    else if (ref.kind == CodeReference::Kind::Sound)
        sounds.insert(pair(ref.number, ref.index));
}

void Used::read(const QString& text)
{
    for (const TextReference& found : textReferences(text))
        add(found.reference);
    for (const CodeReference& ref : possibleReferences(text, &variables))
        add(ref);
    readPalettes(text);
}

void Used::read(const CodeText& code)
{
    for (const TextReference& found : code.references)
        add(found.reference);
    for (const CodeReference& ref : code.possible)
        add(ref);
    readPalettes(code.text);
}

void Used::readPalettes(const QString& text)
{
    for (const auto& [group, number] : remapPalettes(text, &palettesUnknown)) {
        if (number < 0)
            paletteGroups.insert(group);
        else
            palettes.insert(pair(group, number));
    }
}

} // namespace Optimize

namespace {

using namespace Optimize;

struct OptimizeTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::OptimizeTexts)
};

bool keptAnimation(int number)
{
    return (number >= 0 && number <= 199) || (number >= 5000 && number <= 5999);
}

void addUnique(QStringList& list, const QString& path)
{
    if (!path.isEmpty() && !list.contains(path, Qt::CaseInsensitive))
        list << path;
}

KeptPalettes keptFrom(const Used& used, bool character)
{
    KeptPalettes kept;
    kept.all = used.palettesUnknown;
    if (character)
        kept.palettes.append({1, -1}); // the character's colors
    for (int group : used.paletteGroups)
        kept.palettes.append({group, -1});
    for (qint64 key : used.palettes)
        kept.palettes.append({int(key >> 32), int(quint32(key))});
    return kept;
}

QStringList animationLines(const QStringList& lines, const AirAnimation& animation)
{
    const int first = animation.nameLine >= 0 ? animation.nameLine : animation.headerLine;
    return lines.mid(first, animation.lastLine - first + 1);
}

// Empty without a frame: boxes alone, as some placeholders have, are no frames.
QString framesOf(const QStringList& lines, const AirAnimation& animation)
{
    static const QRegularExpression frameLine(QStringLiteral("^\\s*-?\\d+\\s*,"));
    QStringList body;
    bool frame = false;
    for (int line = animation.headerLine + 1; line <= animation.lastLine && line < lines.size(); ++line) {
        const QString comparable = comparableLine(AirEdits::comparable({lines.at(line)}).first(), QLatin1Char(';'));
        if (!comparable.isEmpty())
            body << comparable;
        frame = frame || frameLine.match(lines.at(line)).hasMatch();
    }
    return frame ? body.join(QLatin1Char('\n')) : QString();
}

void airChanges(const QString& path, const QStringList& lines, QList<OptimizeItem>& out)
{
    for (const AirEdits::OptimizeChange& change : AirEdits::optimizeChanges(lines)) {
        const bool commented = change.kind == AirEdits::OptimizeChange::Kind::CommentedAnimation;
        OptimizeItem item =
            itemOf(commented ? OptimizeItem::Kind::CommentedAnimation : OptimizeItem::Kind::RepeatedBoxes,
                   change.animation, change.boxType, change.firstLine(), path);
        item.length = change.lastLine() - change.firstLine() + 1;
        item.lines = change.removed;
        item.rewrites = change.replaced;
        item.saves = change.removed.size();
        item.note = commented ? OptimizeTexts::tr("It's commented out, so the engine skips it.")
                              : OptimizeTexts::tr("Frames %1 to %2 repeat the same Clsn%3 boxes. One Clsn%3Default can "
                                                  "hold them.")
                                    .arg(change.firstFrame + 1)
                                    .arg(change.lastFrame + 1)
                                    .arg(change.boxType);
        out << item;
    }
}

} // namespace

namespace Optimize {

void Unknown::add(const QString& file, int line, const QString& text)
{
    if (count++ == 0)
        where = OptimizeTexts::tr("%1, line %2: %3").arg(file).arg(line + 1).arg(text);
}

QString Unknown::note() const
{
    return any() ? OptimizeTexts::tr("It may still be a number the code works out, like in %1.").arg(where) : QString();
}

QString joined(const QStringList& parts)
{
    if (parts.size() <= 1)
        return parts.value(0);
    return OptimizeTexts::tr("%1 and %2").arg(parts.mid(0, parts.size() - 1).join(QStringLiteral(", ")), parts.last());
}

int firstStaying(const QList<OptimizeCopy>& copies)
{
    for (int i = 0; i < copies.size(); ++i) {
        if (!copies.at(i).mustStay.isEmpty())
            return i;
    }
    return 0;
}

bool Names::animationChecked(int number) const
{
    return animationChecks.contains(number) ||
           std::any_of(animationRanges.cbegin(), animationRanges.cend(),
                       [number](const auto& range) { return number >= range.first && number <= range.second; });
}

QString Names::animationMustStay(int number, bool character) const
{
    if (character && keptAnimation(number))
        return OptimizeTexts::tr("The engine plays it by itself");
    if (keptAnimations.contains(number))
        return OptimizeTexts::tr("You chose to always keep it");
    if (animationsOfOthers.contains(number))
        return OptimizeTexts::tr("Other characters play it on this one");
    if (animationsOfOtherPlayers.contains(number))
        return OptimizeTexts::tr("The code plays it with animplayerno, so it may be another player's");
    if (copiedAnimations.contains(number))
        return OptimizeTexts::tr("Another animation copies it");
    if (const auto found = animationsElsewhere.constFind(number); found != animationsElsewhere.cend())
        return OptimizeTexts::tr("%1 plays it, and that file isn't the character's").arg(*found);
    if (const auto found = animationsWorkedOut.constFind(number); found != animationsWorkedOut.cend())
        return OptimizeTexts::tr("The code works the number out in %1").arg(*found);
    return {};
}

QString Names::soundMustStay(int group, int index, bool character) const
{
    if (character && group == 11 && index == 0)
        return OptimizeTexts::tr("The engine plays it when the character is KO'd");
    if (keptSounds.contains(pair(group, index)))
        return OptimizeTexts::tr("You chose to always keep it");
    if (const auto found = soundGroupsWorkedOut.constFind(group); found != soundGroupsWorkedOut.cend())
        return OptimizeTexts::tr("The code picks a sound of group %1 in %2").arg(group).arg(*found);
    if (const auto found = soundsElsewhere.constFind(pair(group, index)); found != soundsElsewhere.cend())
        return OptimizeTexts::tr("%1 plays it, and that file isn't the character's").arg(*found);
    return {};
}

namespace {

QSet<int> animPlayerLines(const QString& text, const QStringList& lines)
{
    QSet<int> out;
    if (!text.contains(QLatin1String("animplayerno"), Qt::CaseInsensitive))
        return out;
    if (Zss::isZss(text)) {
        for (const Zss::Controller& controller : Zss::parse(text).controllers) {
            const bool other =
                std::any_of(controller.params.cbegin(), controller.params.cend(), [](const Zss::Param& p) {
                    return p.key.trimmed().compare(QLatin1String("animplayerno"), Qt::CaseInsensitive) == 0;
                });
            if (!other)
                continue;
            for (const Zss::Param& param : controller.params) {
                for (const Zss::Span& span : param.valueSpans)
                    out.insert(span.line);
            }
        }
        return out;
    }
    int start = -1;
    bool other = false;
    const auto close = [&out, &start, &other](int end) {
        for (int line = start; other && line >= 0 && line < end; ++line)
            out.insert(line);
        other = false;
    };
    for (int i = 0; i < lines.size(); ++i) {
        const CodeLine parsed = CodeLine::parse(lines.at(i));
        if (parsed.kind == CodeLine::Kind::Section) {
            close(i);
            start = i;
        } else if (parsed.kind == CodeLine::Kind::KeyValue &&
                   parsed.key.trimmed().compare(QLatin1String("animplayerno"), Qt::CaseInsensitive) == 0) {
            other = true;
        }
    }
    close(int(lines.size()));
    return out;
}

bool checksAnimation(const QString& line, int start)
{
    static const QRegularExpression check(QStringLiteral("\\b(?:prevanim|anim)\\s*!?=\\s*$"),
                                          QRegularExpression::CaseInsensitiveOption);
    return start >= 0 && check.match(line.left(start)).hasMatch();
}

} // namespace

Names namesIn(const Project& project, const QList<CodeText>& code, const GameUse& game)
{
    static const QRegularExpression range(
        QStringLiteral("\\b(?:prevanim|anim)\\s*!?=\\s*[\\[(]\\s*(-?\\d+)\\s*,\\s*(-?\\d+)\\s*[\\])]"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression compare(QStringLiteral("\\b(?:prevanim|anim)\\s*(<=|>=|<|>)\\s*(-?\\d+)"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression check(QStringLiteral("\\b(?:prevanim|anim)\\s*(?:!?=|<=|>=|<|>)\\s*"),
                                          QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression plain(
        QStringLiteral("^(?:-?\\d+\\s*(?![-+*/%\\w.])|[\\[(]\\s*-?\\d+\\s*,\\s*-?\\d+\\s*[\\])])"));
    Names names;
    names.animationsOfOthers = game.animations;
    names.animationChecks = game.animationChecks;
    QStringList owned;
    for (const auto editor : {EditorId::States, EditorId::Commands, EditorId::Definitions})
        owned += project.editorFiles(editor);
    for (const CodeText& file : code) {
        const QString& path = file.path;
        const QString& text = file.text;
        const bool own = owned.contains(path, Qt::CaseInsensitive);
        const QString name = QFileInfo(path).fileName();
        const QStringList lines = text.split(QLatin1Char('\n'));
        const QSet<int> animPlayer = animPlayerLines(text, lines);
        for (const TextReference& found : file.references) {
            const CodeReference& ref = found.reference;
            if (ref.definition || ref.common || ref.start < 0)
                continue;
            const OptimizeReference place{path, found.line, ref.start, ref.end};
            if (ref.kind == CodeReference::Kind::Animation && ref.fromTrigger &&
                checksAnimation(lines.value(found.line), ref.start)) {
                names.animationChecks.insert(ref.number);
            } else if (ref.kind == CodeReference::Kind::Animation && animPlayer.contains(found.line)) {
                names.animationsOfOtherPlayers.insert(ref.number);
            } else if (ref.kind == CodeReference::Kind::Animation) {
                if (own)
                    names.animations[ref.number] << place;
                else
                    names.animationsElsewhere.insert(ref.number, name);
            } else if (ref.kind == CodeReference::Kind::Sound && ref.index >= 0) {
                if (own)
                    names.sounds[pair(ref.number, ref.index)] << place;
                else
                    names.soundsElsewhere.insert(pair(ref.number, ref.index), name);
            }
        }
        for (const CodeReference& ref : file.possible) {
            if (ref.common)
                continue;
            if (ref.kind == CodeReference::Kind::Animation)
                names.animationsWorkedOut.insert(ref.number, name);
            else if (ref.kind == CodeReference::Kind::Sound)
                names.soundGroupsWorkedOut.insert(ref.number, name);
        }
        const QChar comment = commentOf(path);
        for (int i = 0; i < lines.size(); ++i) {
            const QString line = lines.at(i).section(comment, 0, 0);
            // In a CNS file only values hold checks: "anim = var(1)" as a whole line is Explod's parameter.
            const CodeLine parsed = CodeLine::parse(line);
            const int from = comment == QLatin1Char('#') || parsed.kind != CodeLine::Kind::KeyValue
                                 ? (parsed.kind == CodeLine::Kind::Section ? int(line.size()) : 0)
                                 : parsed.valueStart;
            for (auto it = check.globalMatch(line, from); it.hasNext();) {
                const QRegularExpressionMatch m = it.next();
                if (!line.left(m.capturedStart()).trimmed().endsWith(QLatin1Char(',')) &&
                    !plain.match(line.mid(m.capturedEnd())).hasMatch())
                    names.unknownChecks.add(name, i, line.mid(m.capturedStart()).trimmed().left(60));
            }
            for (auto it = range.globalMatch(line); it.hasNext();) {
                const QRegularExpressionMatch m = it.next();
                const int a = m.captured(1).toInt();
                const int b = m.captured(2).toInt();
                names.animationRanges.append({std::min(a, b), std::max(a, b)});
            }
            for (auto it = compare.globalMatch(line); it.hasNext();) {
                const QRegularExpressionMatch m = it.next();
                const int n = m.captured(2).toInt();
                const QString op = m.captured(1);
                if (op.startsWith(QLatin1Char('<')))
                    names.animationRanges.append({INT_MIN, op == QLatin1String("<") && n > INT_MIN ? n - 1 : n});
                else
                    names.animationRanges.append({op == QLatin1String(">") && n < INT_MAX ? n + 1 : n, INT_MAX});
            }
        }
    }
    for (const QString& path : project.editorFiles(EditorId::Animations)) {
        const AirDocument air = AirDocument::parse(textOf(project, path));
        for (const AirAnimation& animation : air.animations()) {
            if (animation.isCopy())
                names.copiedAnimations.insert(animation.copyOf);
        }
    }
    return names;
}

} // namespace Optimize

namespace {

void addCounted(QSet<int>& used, const QSet<int>& offsets, const QSet<int>& existing,
                const std::function<bool(int)>& kept)
{
    if (offsets.isEmpty())
        return;
    QList<int> queue(used.cbegin(), used.cend());
    for (int number : existing) {
        if (kept(number) && !used.contains(number)) {
            used.insert(number);
            queue << number;
        }
    }
    while (!queue.isEmpty()) {
        const int from = queue.takeLast();
        for (int offset : offsets) {
            const qint64 to = qint64(from) + offset;
            if (to < INT_MIN || to > INT_MAX || !existing.contains(int(to)) || used.contains(int(to)))
                continue;
            used.insert(int(to));
            queue << int(to);
        }
    }
}

bool spriteKept(bool character, int group, int number)
{
    // A screenpack can show a stage's sprites in group 9000 as its picture.
    return character ? (group == 0 && number == 0) || group == 9000 || (group >= 5000 && group <= 5999) : group == 9000;
}

QHash<int, QList<OptimizeFreed>> freedSprites(const SpriteFiles& files, const Used& code,
                                              const QHash<qint64, QSet<int>>& shownBy, const QSet<int>& unused,
                                              bool character)
{
    QHash<int, QList<OptimizeFreed>> out;
    for (const auto& [path, doc] : files) {
        QHash<qint64, QList<int>> positions;
        QHash<const SpritePixels*, int> users;
        for (int i = 0; i < doc.spriteCount(); ++i) {
            const SpriteEntry& sprite = doc.sprites().at(i);
            positions[pair(sprite.group(), sprite.number())] << i;
            ++users[sprite.pixels.get()];
        }
        for (auto it = positions.cbegin(); it != positions.cend(); ++it) {
            const int group = int(it.key() >> 32);
            const int number = int(quint32(it.key()));
            const auto shown = shownBy.constFind(it.key());
            if (shown == shownBy.cend() || code.sprites.contains(it.key()) || code.spriteGroups.contains(group) ||
                spriteKept(character, group, number))
                continue;
            const bool onlyUnused =
                std::all_of(shown->cbegin(), shown->cend(), [&unused](int a) { return unused.contains(a); });
            if (!onlyUnused)
                continue;
            OptimizeFreed freed;
            freed.filePath = path;
            freed.positions = it.value();
            freed.group = group;
            freed.number = number;
            for (int i : it.value()) {
                const SpriteEntry& sprite = doc.sprites().at(i);
                freed.saves += users.value(sprite.pixels.get()) > 1 ? 0 : spriteSize(sprite);
            }
            for (int animation : *shown) {
                OptimizeFreed mine = freed;
                for (int other : *shown) {
                    if (other != animation)
                        mine.alsoShownBy << other;
                }
                out[animation] << mine;
            }
        }
    }
    return out;
}

void listAnimations(const Project& project, const Used& used, const Names& names,
                    const QHash<int, QList<OptimizeFreed>>& freed, bool character, QList<OptimizeItem>& out)
{
    for (const QString& path : project.editorFiles(EditorId::Animations)) {
        const QStringList lines = textOf(project, path).split(QLatin1Char('\n'));
        const AirDocument doc = AirDocument::parse(lines);
        const QList<AirAnimation>& list = doc.animations();
        // The engine plays the first [Begin Action] with a number.
        QHash<int, QList<int>> byNumber;
        QList<int> order;
        for (int i = 0; i < list.size(); ++i) {
            if (!byNumber.contains(list.at(i).number))
                order << list.at(i).number;
            byNumber[list.at(i).number] << i;
        }
        QHash<QString, QList<int>> byFrames;
        QStringList frameOrder;
        for (int number : std::as_const(order)) {
            const QList<int>& at = byNumber[number];
            const int first = at.first();
            const bool unused = !used.animations.contains(number) && !(character && keptAnimation(number));
            if (unused) {
                OptimizeItem item = itemOf(OptimizeItem::Kind::Animation, number, 0, first, path);
                for (int i : at)
                    item.saves += animationLines(lines, list.at(i)).size();
                item.note = at.size() == 1
                                ? OptimizeTexts::tr("The code never plays it.")
                                : OptimizeTexts::tr("The code never plays it, so its %1 copies go.").arg(at.size());
                item.freed = freed.value(number);
                caution(item, used.unknownAnimations.note());
                out << item;
                continue;
            }
            if (at.size() > 1) {
                OptimizeItem item = itemOf(OptimizeItem::Kind::Animation, number, 0, first, path);
                item.usedFilePath = path;
                item.usedPosition = first;
                const QStringList firstLines = animationLines(lines, list.at(first));
                for (int i : at) {
                    OptimizeCopy copy;
                    copy.number = number;
                    copy.position = i;
                    copy.filePath = path;
                    const QStringList mine = animationLines(lines, list.at(i));
                    copy.saves = mine.size();
                    if (i == first) {
                        copy.note = OptimizeTexts::tr("The engine plays this one");
                    } else {
                        const int differ =
                            diffLines(AirEdits::comparable(firstLines), AirEdits::comparable(mine), QLatin1Char(';'))
                                .changes;
                        copy.note = differ == 0 ? OptimizeTexts::tr("Same as the first")
                                                : OptimizeTexts::tr("Lines that differ: %1").arg(differ);
                    }
                    item.copies << copy;
                }
                item.note =
                    at.size() == 2
                        ? OptimizeTexts::tr("Animation %1 comes twice, and the engine plays the first one.").arg(number)
                        : OptimizeTexts::tr("Animation %1 is in the file %2 times, and the engine plays the "
                                            "first one.")
                              .arg(number)
                              .arg(at.size());
                item.saves = item.groupSaves();
                out << item;
            }
            if (list.at(first).isCopy())
                continue;
            // The code tells a number it checks from the others, so it keeps its own frames.
            // A number that comes more than once merges once only one copy is left.
            const QString key = framesOf(lines, list.at(first));
            if (key.isEmpty() || names.animationChecked(number) || at.size() > 1)
                continue;
            if (!byFrames.contains(key))
                frameOrder << key;
            byFrames[key] << first;
        }
        for (const QString& key : std::as_const(frameOrder)) {
            const QList<int>& same = byFrames[key];
            if (same.size() < 2)
                continue;
            OptimizeItem item =
                itemOf(OptimizeItem::Kind::SameFrames, list.at(same.first()).number, 0, same.first(), path);
            item.usedFilePath = path;
            item.usedPosition = same.first();
            QStringList numbers;
            for (int i : same) {
                const int number = list.at(i).number;
                numbers << QString::number(number);
                OptimizeCopy copy;
                copy.number = number;
                copy.position = i;
                copy.filePath = path;
                copy.saves = animationLines(lines, list.at(i)).size();
                copy.references = names.animations.value(number);
                copy.mustStay = names.animationMustStay(number, character);
                copy.note = OptimizeTexts::tr("Places in the code: %1").arg(copy.references.size());
                item.copies << copy;
            }
            item.stays = firstStaying(item.copies);
            item.note = OptimizeTexts::tr("Animations %1 have the same frames.").arg(joined(numbers));
            item.saves = item.groupSaves();
            if (used.unknownAnimations.any())
                caution(item, used.unknownAnimations.note());
            else if (names.unknownChecks.any())
                caution(item, OptimizeTexts::tr("The code checks for an animation it works out, like in %1.")
                                  .arg(names.unknownChecks.where));
            out << item;
        }
        airChanges(path, lines, out);
    }
}

} // namespace

QStringList MugenEngine::codeFiles(const Project& project, bool character) const
{
    QStringList files = character ? stateFiles(project) : QStringList();
    for (const QString& path : commandFiles(project))
        addUnique(files, path);
    for (const QString& path : project.editorFiles(EditorId::Definitions))
        addUnique(files, path);
    return files;
}

KeptPalettes MugenEngine::keptPalettes(const Project& project) const
{
    const bool character = project.typeId() == MugenType::Character;
    Used used;
    for (const QString& path : codeFiles(project, character))
        used.readPalettes(textOf(project, path));
    return keptFrom(used, character);
}

namespace {

constexpr int MaxKeyFiles = 20000; // a bigger folder is searched every time

QString stampOf(const QFileInfo& info)
{
    return info.exists() ? QStringLiteral("%1|%2|%3")
                               .arg(info.absoluteFilePath())
                               .arg(info.size())
                               .arg(info.lastModified().toMSecsSinceEpoch())
                         : info.absoluteFilePath() + QStringLiteral("|-");
}

constexpr int KeptProjects = 4;

struct ReadCode
{
    QByteArray key;
    QList<CodeText> code;
    VariableValues variables;
};

QMutex& readCodeMutex()
{
    static QMutex mutex;
    return mutex;
}

QList<std::pair<QString, ReadCode>>& readCodes()
{
    static QList<std::pair<QString, ReadCode>> codes;
    return codes;
}

std::optional<ReadCode> cachedCode(const QString& project, const QByteArray& key)
{
    const QMutexLocker lock(&readCodeMutex());
    for (const auto& [path, read] : std::as_const(readCodes())) {
        if (path == project && read.key == key)
            return read;
    }
    return std::nullopt;
}

void keepCode(const QString& project, ReadCode read)
{
    const QMutexLocker lock(&readCodeMutex());
    QList<std::pair<QString, ReadCode>>& codes = readCodes();
    codes.removeIf([&project](const auto& entry) { return entry.first == project; });
    codes.prepend({project, std::move(read)});
    while (codes.size() > KeptProjects)
        codes.removeLast();
}

OptimizeReport canceledReport()
{
    OptimizeReport report;
    report.supported = true;
    report.canceled = true;
    return report;
}

} // namespace

OptimizeReport MugenEngine::optimizeReport(const Project& project, const OptimizeOptions& options) const
{
    const bool character = project.typeId() == MugenType::Character;
    if (!character && project.typeId() != MugenType::Stage)
        return {};
    // Called without a snapshot, on the GUI thread, it takes one of the open files here.
    std::shared_ptr<const ProjectSnapshot> own;
    std::optional<ProjectSnapshot::Scope> scope;
    if (!ProjectSnapshot::current()) {
        own = ProjectSnapshot::take(project);
        scope.emplace(own.get());
    }
    Progress progress(options.progress);
    progress.step(1, OptimizeTexts::tr("Reading the other characters"));
    const GameUse game = character ? gameUse(project, options.progress, options.fresh) : GameUse();
    if (progress.canceled())
        return canceledReport();
    const QByteArray key = optimizeKey(project, options, game, character);
    const QString memo = ProjectSnapshot::keyOf(project.filePath());
    if (!options.fresh && !key.isEmpty()) {
        const QMutexLocker lock(&m_optimizeMutex);
        if (const auto found = m_optimizeMemo.constFind(memo); found != m_optimizeMemo.cend() && found->key == key)
            return found->report;
    }
    OptimizeReport report = buildOptimizeReport(project, options, game);
    if (!report.canceled && !key.isEmpty()) {
        const QMutexLocker lock(&m_optimizeMutex);
        m_optimizeMemo.insert(memo, {key, report});
        m_optimizeOrder.removeAll(memo);
        m_optimizeOrder.prepend(memo);
        while (m_optimizeOrder.size() > KeptProjects)
            m_optimizeMemo.remove(m_optimizeOrder.takeLast());
    }
    return report;
}

QByteArray MugenEngine::optimizeKey(const Project& project, const OptimizeOptions& options, const GameUse& game,
                                    bool character) const
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    const auto add = [&hash](const QString& text) {
        hash.addData(text.toUtf8());
        hash.addData(QByteArrayView("\n"));
    };
    add(project.filePath());
    add(project.typeId() + QLatin1Char('|') + project.versionId());
    for (const OptimizeKept& item : options.kept)
        add(QStringLiteral("kept %1 %2 %3").arg(int(item.kind)).arg(item.number).arg(item.index));
    hash.addData(game.stamp);
    const QString folder = QFileInfo(project.filePath()).absolutePath();
    QStringList stamps;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (stamps.size() >= MaxKeyFiles)
            return {};
        stamps << stampOf(it.fileInfo());
    }
    QStringList inputs = codeFiles(project, character);
    for (const QString& editor : project.editorIds()) {
        add(QStringLiteral("editor ") + editor);
        inputs += project.editorFiles(editor);
    }
    for (const QString& path : std::as_const(inputs))
        add(QStringLiteral("reads ") + ProjectSnapshot::keyOf(path));
    for (const QString& path : std::as_const(inputs)) {
        const QFileInfo info(path);
        if (!info.absoluteFilePath().startsWith(folder + QLatin1Char('/'), Qt::CaseInsensitive))
            stamps << stampOf(info);
    }
    stamps.sort(Qt::CaseInsensitive);
    for (const QString& stamp : std::as_const(stamps))
        add(stamp);
    if (const ProjectSnapshot* snapshot = ProjectSnapshot::current()) {
        QStringList open = snapshot->open().keys();
        open.sort();
        for (const QString& path : std::as_const(open)) {
            // The editor's text may differ from disk even with no unsaved changes, like after a declined reload.
            const ProjectSnapshot::Open& file = snapshot->open().value(path);
            add(path);
            if (const std::optional<QString> text = snapshot->textByKey(path))
                add(*text);
            else
                add(QString::number(file.revision));
        }
    }
    return hash.result();
}

OptimizeReport MugenEngine::buildOptimizeReport(const Project& project, const OptimizeOptions& options,
                                                const GameUse& game) const
{
    const QList<OptimizeKept>& kept = options.kept;
    Progress progress(options.progress);
    OptimizeReport out;
    const bool character = project.typeId() == MugenType::Character;
    out.supported = true;
    if (character)
        out.kept = {OptimizeTexts::tr("Sprite 0,0 and the portraits (group 9000)"),
                    OptimizeTexts::tr("Sprites 5000 to 5999, shown when another character throws this one"),
                    OptimizeTexts::tr("Animations 0 to 199 and 5000 to 5999, which the engine plays by itself"),
                    OptimizeTexts::tr("Sound 11,0, the KO sound"),
                    OptimizeTexts::tr("States below 200 and 5000 to 5999, which the engine uses by itself"),
                    OptimizeTexts::tr("The commands holdfwd, holdback, holdup, holddown and recovery"),
                    OptimizeTexts::tr("Palettes in group 1, the character's colors")};
    else
        out.kept = {OptimizeTexts::tr("Sprites in group 9000, the stage's picture on the select screen")};

    progress.step(2, OptimizeTexts::tr("Reading the code"));
    // What the code puts in a variable is read first, so a value like var(42) names it.
    QList<CodeText> code;
    Used used;
    QStringList texts;
    QCryptographicHash codeKey(QCryptographicHash::Sha1);
    for (const QString& path : codeFiles(project, character)) {
        code.append({path, textOf(project, path), {}, {}, {}, {}});
        texts << code.last().text;
        codeKey.addData(path.toUtf8());
        codeKey.addData(QByteArrayView("\n"));
        codeKey.addData(code.last().text.toUtf8());
        codeKey.addData(QByteArrayView("\n"));
    }
    const QString projectKey = ProjectSnapshot::keyOf(project.filePath());
    if (std::optional<ReadCode> read = cachedCode(projectKey, codeKey.result())) {
        code = std::move(read->code);
        used.variables = std::move(read->variables);
    } else {
        used.variables = variableValues(texts);
        for (CodeText& file : code) {
            file.references = textReferences(file.text);
            file.possible = possibleReferences(file.text, &used.variables, &file.unknowns, &file.relatives);
        }
        keepCode(projectKey, {codeKey.result(), code, used.variables});
    }
    for (CodeText& file : code) {
        used.read(file);
        for (const RelativeValue& value : std::as_const(file.relatives)) {
            if (value.kind == CodeReference::Kind::Animation)
                used.animationOffsets.insert(value.offset);
            else if (value.kind == CodeReference::Kind::State)
                used.stateOffsets.insert(value.offset);
        }
        const QString name = QFileInfo(file.path).fileName();
        for (const UnknownValue& value : std::as_const(file.unknowns)) {
            switch (value.kind) {
            case CodeReference::Kind::State:
                used.unknownStates.add(name, value.line, value.text);
                break;
            case CodeReference::Kind::Animation:
                used.unknownAnimations.add(name, value.line, value.text);
                break;
            case CodeReference::Kind::Sound:
                used.unknownSounds.add(name, value.line, value.text);
                break;
            case CodeReference::Kind::Sprite:
                used.unknownSprites.add(name, value.line, value.text);
                break;
            default:
                break;
            }
        }
    }
    if (used.unknownStates.any())
        out.kept << OptimizeTexts::tr("States nothing seems to go to are ticked one by one, because the code works out "
                                      "state numbers it can't follow, like in %1")
                        .arg(used.unknownStates.where);
    if (used.unknownAnimations.any())
        out.kept << OptimizeTexts::tr("Animations nothing seems to play are ticked one by one, because the code works "
                                      "out animation numbers it can't follow, like in %1")
                        .arg(used.unknownAnimations.where);
    if (used.unknownSounds.any())
        out.kept << OptimizeTexts::tr("Sounds nothing seems to play are ticked one by one, because the code works out "
                                      "sound groups it can't follow, like in %1")
                        .arg(used.unknownSounds.where);
    if (used.unknownSprites.any())
        out.kept << OptimizeTexts::tr("Sprites nothing seems to show are ticked one by one, because the code works out "
                                      "sprite groups it can't follow, like in %1")
                        .arg(used.unknownSprites.where);
    if (progress.canceled())
        return canceledReport();
    used.sprites.unite(game.sprites);
    used.animations.unite(game.animations);
    used.states.unite(game.states);
    used.commands.unite(game.commands);
    if (!game.sprites.isEmpty() || !game.animations.isEmpty() || !game.states.isEmpty() || !game.commands.isEmpty())
        out.kept << OptimizeTexts::tr("What the other characters in this game use on this one, like the sprites their "
                                      "throws show (characters read: %1)")
                        .arg(game.characters);
    QSet<int> keptAnimations;
    QSet<qint64> keptSounds;
    for (const OptimizeKept& item : kept) {
        switch (item.kind) {
        case OptimizeItem::Kind::Sprite:
            used.sprites.insert(pair(item.number, item.index));
            break;
        case OptimizeItem::Kind::Animation:
            used.animations.insert(item.number);
            keptAnimations.insert(item.number);
            break;
        case OptimizeItem::Kind::Sound:
            used.sounds.insert(pair(item.number, item.index));
            keptSounds.insert(pair(item.number, item.index));
            break;
        case OptimizeItem::Kind::State:
            used.states.insert(item.number);
            break;
        default:
            break;
        }
    }
    if (used.palettesUnknown)
        out.kept << OptimizeTexts::tr("Every palette, because a RemapPal in the code picks one while the game runs");
    QList<AirDocument> airs;
    QSet<int> numbers;
    for (const QString& path : project.editorFiles(EditorId::Animations)) {
        airs << AirDocument::parse(textOf(project, path));
        for (const AirAnimation& animation : airs.last().animations())
            numbers.insert(animation.number);
    }
    addCounted(used.animations, used.animationOffsets, numbers,
               [character](int number) { return character && keptAnimation(number); });
    if (!used.stateOffsets.isEmpty()) {
        static const QRegularExpression statedef(QStringLiteral("^\\s*\\[\\s*statedef\\s+(-?\\d+)"),
                                                 QRegularExpression::CaseInsensitiveOption |
                                                     QRegularExpression::MultilineOption);
        QSet<int> states;
        for (const CodeText& file : std::as_const(code)) {
            for (auto it = statedef.globalMatch(file.text); it.hasNext();)
                states.insert(it.next().captured(1).toInt());
        }
        addCounted(used.states, used.stateOffsets, states,
                   [](int number) { return number < 200 || (number >= 5000 && number <= 5999); });
    }
    const Used named = used; // what the code names, before the frames count
    QHash<qint64, QSet<int>> shownBy;
    for (const AirDocument& air : std::as_const(airs)) {
        for (const AirAnimation& animation : air.animations()) {
            if (animation.isCopy())
                used.animations.insert(animation.copyOf);
            for (const AirFrame& frame : animation.frames) {
                if (frame.group < 0)
                    continue;
                used.sprites.insert(pair(frame.group, frame.number));
                shownBy[pair(frame.group, frame.number)].insert(animation.number);
            }
        }
    }
    QSet<int> unusedAnimations;
    for (int number : std::as_const(numbers)) {
        if (!used.animations.contains(number) && !(character && keptAnimation(number)))
            unusedAnimations.insert(number);
    }

    if (progress.canceled())
        return canceledReport();
    progress.step(3, OptimizeTexts::tr("Checking the sprites"));
    SpriteFiles sprites;
    for (const QString& path : project.editorFiles(EditorId::Sprites))
        sprites.append({path, spritesOf(project, path)});
    const auto freed = freedSprites(sprites, named, shownBy, unusedAnimations, character);
    listSprites(sprites, used, character, out.items);
    Names names = namesIn(project, code, game);
    names.keptAnimations = keptAnimations;
    names.keptSounds = keptSounds;
    if (progress.canceled())
        return canceledReport();
    progress.step(4, OptimizeTexts::tr("Checking the animations"));
    listAnimations(project, used, names, freed, character, out.items);
    if (progress.canceled())
        return canceledReport();
    progress.step(5, OptimizeTexts::tr("Checking the sounds"));
    listSounds(project, used, names, character, out.items);
    listPalettes(sprites, keptFrom(used, character), out.items);
    if (progress.canceled())
        return canceledReport();
    progress.step(6, OptimizeTexts::tr("Checking the code"));
    if (character) {
        // The character's own states: the common states are the engine's.
        const QStringList own = ownStateFiles(project);
        listStates(project, own, used.states, used.unknownStates, character, out.items);
        listControllers(project, own, out.items);
        listCommands(project, project.editorFiles(EditorId::Commands), used.commands, out.items);
        listCommentedCode(project, own, out.items);
        listFiles(project, out.items);
    }
    return out;
}

} // namespace OFS::Mugen
