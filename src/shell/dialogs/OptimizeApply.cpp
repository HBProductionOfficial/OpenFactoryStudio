#include "shell/dialogs/OptimizeApply.h"

#include "core/anims/AirDocument.h"
#include "core/anims/AirEdits.h"
#include "core/editors/EditorInfo.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/sounds/SoundDocument.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/PaletteEdits.h"
#include "core/sprites/SpriteEdits.h"
#include "core/sprites/SpriteFile.h"

#include <QCoreApplication>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>

namespace OFS::OptimizeApply {

namespace {

using Kind = OptimizeItem::Kind;

struct Texts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::OptimizeApply)
};

bool inSprites(Kind kind)
{
    return kind == Kind::Sprite || kind == Kind::Palette || kind == Kind::SharedPicture || kind == Kind::Border ||
           kind == Kind::SameColors;
}

bool inSounds(Kind kind)
{
    return kind == Kind::Sound || kind == Kind::MonoSound || kind == Kind::SameSound;
}

struct SpriteWork
{
    struct TakeOver
    {
        int stays = -1;
        int goes = -1;
        bool axis = true;
        bool palette = true;
    };
    QList<TakeOver> takeOvers;
    QList<QList<int>> links; // {keeps its picture, shares it}
    QList<int> crops;
    QList<std::pair<int, int>> palettes; // a palette that goes, and the one its sprites move to (-1: none)
    QList<int> removed;
};

struct SoundWork
{
    QList<int> mono;
    QList<int> removed;
};

struct Rename
{
    int line = 0;
    int start = 0;
    int end = 0;
    bool sound = false; // "S5, 11": a group and a number; else an animation number
    int number = 0;
    int index = 0;
};

struct TextWork
{
    QString editor;
    QList<int> animations;             // by their place among the animations
    QSet<int> unusedNumbers;           // AIR animations that go with every copy of their number
    QList<std::pair<int, int>> ranges; // lines [first, first + count) that go
    QList<std::pair<int, QString>> rewrites;
    QList<Rename> renames;
};

void unique(QList<int>& list)
{
    std::sort(list.begin(), list.end());
    list.erase(std::unique(list.begin(), list.end()), list.end());
}

QString renamed(const QString& value, const Rename& rename)
{
    static const QRegularExpression one(QStringLiteral("^([SsFf]?)(\\s*)(\\d+)$"));
    static const QRegularExpression two(QStringLiteral("^([SsFf]?)(\\s*)(\\d+)(\\s*,\\s*)(-?\\d+)$"));
    const QRegularExpressionMatch m = (rename.sound ? two : one).match(value);
    if (!m.hasMatch())
        return value;
    if (!rename.sound)
        return m.captured(1) + m.captured(2) + QString::number(rename.number);
    return m.captured(1) + m.captured(2) + QString::number(rename.number) + m.captured(4) +
           QString::number(rename.index);
}

QList<std::pair<int, int>> rangesOf(QList<int> lines)
{
    std::sort(lines.begin(), lines.end());
    lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
    QList<std::pair<int, int>> out;
    for (int line : std::as_const(lines)) {
        if (!out.isEmpty() && out.last().first + out.last().second == line)
            ++out.last().second;
        else
            out.append({line, 1});
    }
    return out;
}

// Each range is removed on its own, so the lines between keep their bookmarks and folds.
void editLines(QTextDocument* document, const QList<std::pair<int, QString>>& rewrites,
               QList<std::pair<int, int>> ranges)
{
    std::sort(ranges.begin(), ranges.end());
    QList<std::pair<int, int>> merged;
    for (const auto& [first, count] : std::as_const(ranges)) {
        if (first < 0 || count <= 0)
            continue;
        if (!merged.isEmpty() && first <= merged.last().first + merged.last().second)
            merged.last().second = std::max(merged.last().second, first + count - merged.last().first);
        else
            merged.append({first, count});
    }
    QTextCursor cursor(document);
    cursor.beginEditBlock();
    for (const auto& [line, text] : rewrites) {
        const QTextBlock block = document->findBlockByNumber(line);
        if (!block.isValid())
            continue;
        cursor.setPosition(block.position());
        cursor.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
        cursor.insertText(text);
    }
    // From the last, so the others keep their place.
    for (auto it = merged.crbegin(); it != merged.crend(); ++it) {
        const int blocks = document->blockCount();
        // Text that ends with a line break has an empty last line after it.
        const bool lastEmpty = document->lastBlock().text().isEmpty();
        const int lines = lastEmpty ? blocks - 1 : blocks;
        int first = it->first;
        const int end = std::min(first + it->second, lines);
        if (first >= end)
            continue;
        int from = document->findBlockByNumber(first).position();
        int to = document->characterCount() - 1;
        if (end < lines) {
            to = document->findBlockByNumber(end).position();
        } else if (lastEmpty) {
            // Down to the end of the file: the empty lines above go too, and the file still ends with a line break.
            while (first > 0 && document->findBlockByNumber(first - 1).text().trimmed().isEmpty())
                --first;
            from = document->findBlockByNumber(first).position();
        } else if (first > 0) {
            // Down to the end of a file without a last line break: the line break before the range goes.
            const QTextBlock before = document->findBlockByNumber(first - 1);
            from = before.position() + before.length() - 1;
        }
        cursor.setPosition(from);
        cursor.setPosition(to, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
    }
    cursor.endEditBlock();
}

void applySprites(SpriteFile& file, SpriteWork work)
{
    SpriteDocument edited = file.document();
    for (const SpriteWork::TakeOver& take : std::as_const(work.takeOvers)) {
        if (take.stays < 0 || take.goes < 0 || take.stays >= edited.spriteCount() || take.goes >= edited.spriteCount())
            continue;
        SpriteEntry& stays = edited.sprites()[take.stays];
        const SpriteEntry& goes = edited.sprites().at(take.goes);
        if (take.axis) {
            stays.header.axisX = goes.header.axisX;
            stays.header.axisY = goes.header.axisY;
        }
        // In SFF v1 the palette is part of the picture.
        if (take.palette && edited.version() != Formats::SffVersion::V1)
            stays.palette = goes.palette;
    }
    SpriteEdits::linkGroups(edited, work.links);
    // Sprites that share a picture are cropped together, so they keep sharing it.
    QSet<const SpritePixels*> cropped;
    for (int index : std::as_const(work.crops)) {
        if (index < 0 || index >= edited.spriteCount() || cropped.contains(edited.sprites().at(index).pixels.get()))
            continue;
        cropped.insert(edited.sprites().at(index).pixels.get());
        SpriteEdits::crop(edited, edited.linkedSprites(index));
    }
    // Found by pointer, because each removal moves the palettes after it.
    QList<std::pair<SpritePalettePtr, SpritePalettePtr>> moves;
    for (const auto& [index, replacement] : std::as_const(work.palettes)) {
        if (index < 0 || index >= edited.palettes().size())
            continue;
        const bool target = replacement >= 0 && replacement < edited.palettes().size() && replacement != index;
        moves.append({edited.palettes().at(index), target ? edited.palettes().at(replacement) : SpritePalettePtr()});
    }
    for (const auto& [gone, target] : std::as_const(moves)) {
        const int at = int(edited.palettes().indexOf(gone));
        if (at >= 0)
            PaletteEdits::remove(edited, at, target ? int(edited.palettes().indexOf(target)) : -1);
    }
    unique(work.removed);
    SpriteEdits::remove(edited, work.removed);
    file.apply(Texts::tr("Optimize"), edited);
}

void applySounds(SoundFile& file, SoundWork work)
{
    unique(work.removed);
    SoundDocument edited = file.document();
    for (int index : work.mono) {
        if (index < 0 || index >= edited.count())
            continue;
        const auto decoded = SoundEdits::decode(edited.sounds().at(index));
        if (!decoded || decoded.value().buffer.channels() != 2)
            continue;
        const int bits = decoded.value().bitsPerSample == 8 ? 8 : 16;
        SoundEdits::setSamples(edited, index, Formats::convertChannels(decoded.value().buffer, 1), bits);
    }
    SoundEdits::remove(edited, work.removed);
    file.apply(Texts::tr("Optimize"), edited);
}

void applyText(CodeFile& file, TextWork work)
{
    if (!work.unusedNumbers.isEmpty()) {
        const QList<AirAnimation> list = AirDocument::parse(AirEdits::lines(file.document())).animations();
        for (int i = 0; i < list.size(); ++i) {
            if (work.unusedNumbers.contains(list.at(i).number))
                work.animations << i;
        }
    }
    unique(work.animations);
    if (!work.renames.isEmpty()) {
        // Each line gets its new numbers from the last to the first, so the others keep their place.
        const QStringList lines = AirEdits::lines(file.document());
        QMap<int, QList<Rename>> byLine;
        for (const Rename& rename : std::as_const(work.renames))
            byLine[rename.line] << rename;
        for (auto it = byLine.begin(); it != byLine.end(); ++it) {
            if (it.key() < 0 || it.key() >= lines.size())
                continue;
            QString text = lines.at(it.key());
            QList<Rename> renames = it.value();
            std::sort(renames.begin(), renames.end(),
                      [](const Rename& a, const Rename& b) { return a.start > b.start; });
            for (const Rename& rename : std::as_const(renames)) {
                if (rename.start < 0 || rename.end > text.size() || rename.end <= rename.start)
                    continue;
                text.replace(rename.start, rename.end - rename.start,
                             renamed(text.mid(rename.start, rename.end - rename.start), rename));
            }
            work.rewrites.append({it.key(), text});
        }
    }
    if (!work.animations.isEmpty()) {
        const QStringList lines = AirEdits::lines(file.document());
        const QList<AirAnimation> list = AirDocument::parse(lines).animations();
        for (int position : std::as_const(work.animations)) {
            if (position < 0 || position >= list.size())
                continue;
            const AirAnimation& animation = list.at(position);
            const int first = animation.nameLine >= 0 ? animation.nameLine : animation.headerLine;
            int last = animation.lastLine;
            if (last + 1 < lines.size() && lines.at(last + 1).trimmed().isEmpty())
                ++last;
            work.ranges.append({first, last - first + 1});
        }
    }
    editLines(file.document(), work.rewrites, work.ranges);
}

} // namespace

QString editorOf(const Project& project, const OptimizeItem& item)
{
    if (inSprites(item.kind))
        return EditorId::Sprites;
    if (inSounds(item.kind))
        return EditorId::Sounds;
    switch (item.kind) {
    case Kind::Animation:
    case Kind::SameFrames:
    case Kind::CommentedAnimation:
    case Kind::RepeatedBoxes:
        return EditorId::Animations;
    case Kind::File:
        return {};
    default:
        // A controller's state may be in the commands file.
        return project.editorFiles(EditorId::Commands).contains(item.filePath, Qt::CaseInsensitive) ? EditorId::Commands
                                                                                                    : EditorId::States;
    }
}

namespace {

QString editorAt(const Project& project, const QString& path, Kind kind)
{
    OptimizeItem item;
    item.kind = kind;
    item.filePath = path;
    return editorOf(project, item);
}

} // namespace

void openFiles(Project& project, const QList<OptimizeItem>& items)
{
    for (const OptimizeItem& item : items) {
        if (item.kind == Kind::File)
            continue;
        QStringList own{item.filePath};
        QStringList code;
        for (const OptimizeFreed& sprite : item.freed) {
            if (item.withSprites)
                project.spriteFile(sprite.filePath, EditorId::Sprites);
        }
        for (const OptimizeCopy& copy : item.copies) {
            own << copy.filePath;
            for (const OptimizeReference& reference : copy.references)
                code << reference.filePath;
        }
        own.removeDuplicates();
        code.removeDuplicates();
        for (const QString& path : std::as_const(own)) {
            if (inSprites(item.kind))
                project.spriteFile(path, EditorId::Sprites);
            else if (inSounds(item.kind))
                project.soundFile(path, EditorId::Sounds);
            else
                project.codeFile(path, editorAt(project, path, item.kind));
        }
        for (const QString& path : std::as_const(code))
            project.codeFile(path, editorAt(project, path, Kind::State));
    }
}

namespace {

void applyGroup(const Project& project, const OptimizeItem& item, QMap<QString, SpriteWork>& sprites,
                QMap<QString, SoundWork>& sounds, QMap<QString, TextWork>& texts)
{
    const OptimizeCopy& staying = item.copies.at(item.stays);
    const auto text = [&project, &texts](const QString& path, Kind kind) -> TextWork& {
        TextWork& work = texts[path];
        if (work.editor.isEmpty())
            work.editor = editorAt(project, path, kind);
        return work;
    };
    for (int i = 0; i < item.copies.size(); ++i) {
        if (!item.goes(i))
            continue;
        const OptimizeCopy& copy = item.copies.at(i);
        switch (item.kind) {
        case Kind::Sprite:
            sprites[copy.filePath].removed << copy.position;
            break;
        case Kind::SameColors:
            sprites[copy.filePath].palettes.append({copy.position, staying.position});
            break;
        case Kind::Sound:
        case Kind::SameSound:
            sounds[copy.filePath].removed << copy.position;
            break;
        case Kind::Animation:
        case Kind::SameFrames:
            text(copy.filePath, Kind::Animation).animations << copy.position;
            break;
        case Kind::State:
            text(copy.filePath, Kind::State).ranges.append({copy.position, copy.length});
            break;
        default:
            break;
        }
        if (item.kind == Kind::SameSound || item.kind == Kind::SameFrames) {
            for (const OptimizeReference& reference : copy.references)
                text(reference.filePath, Kind::State)
                    .renames.append({reference.line, reference.start, reference.end, item.kind == Kind::SameSound,
                                     staying.number, staying.index});
        }
    }
    // A sprite that stays instead of the one the engine shows now can take its axis and palette.
    if (item.kind == Kind::Sprite && item.stays != 0 && item.goes(0))
        sprites[staying.filePath].takeOvers.append(
            {staying.position, item.copies.at(0).position, item.takeAxis, item.takePalette});
}

} // namespace

void apply(Project& project, const QList<OptimizeItem>& items)
{
    QMap<QString, SpriteWork> sprites;
    QMap<QString, SoundWork> sounds;
    QMap<QString, TextWork> texts;
    // Sprites only unused animations show go with them, once every animation that shows one goes.
    QSet<int> goneAnimations;
    for (const OptimizeItem& item : items) {
        if (item.kind == Kind::Animation && !item.isGroup() && item.withSprites)
            goneAnimations.insert(item.number);
    }
    for (const OptimizeItem& item : items) {
        if (item.kind != Kind::Animation || item.isGroup() || !item.withSprites)
            continue;
        for (const OptimizeFreed& sprite : item.freed) {
            const bool all = std::all_of(sprite.alsoShownBy.cbegin(), sprite.alsoShownBy.cend(),
                                         [&goneAnimations](int other) { return goneAnimations.contains(other); });
            if (all)
                sprites[sprite.filePath].removed += sprite.positions;
        }
    }
    for (const OptimizeItem& item : items) {
        if (!item.canApply())
            continue;
        if (item.isGroup()) {
            applyGroup(project, item, sprites, sounds, texts);
            continue;
        }
        switch (item.kind) {
        case Kind::Sprite:
            sprites[item.filePath].removed << item.position;
            break;
        case Kind::SharedPicture:
            sprites[item.filePath].links.append({item.usedPosition, item.position});
            break;
        case Kind::Border:
            sprites[item.filePath].crops << item.position;
            break;
        case Kind::Palette:
            sprites[item.filePath].palettes.append({item.position, -1});
            break;
        case Kind::Sound:
            sounds[item.filePath].removed << item.position;
            break;
        case Kind::MonoSound:
            sounds[item.filePath].mono << item.position;
            break;
        case Kind::Animation:
            texts[item.filePath].unusedNumbers.insert(item.number);
            break;
        case Kind::CommentedAnimation:
        case Kind::RepeatedBoxes:
            texts[item.filePath].ranges += rangesOf(item.lines);
            texts[item.filePath].rewrites += item.rewrites;
            break;
        case Kind::State:
        case Kind::Controller:
        case Kind::Command:
        case Kind::CommentedCode:
            texts[item.filePath].ranges.append({item.position, item.length});
            break;
        default:
            break;
        }
        if (texts.contains(item.filePath) && texts[item.filePath].editor.isEmpty())
            texts[item.filePath].editor = editorAt(project, item.filePath, item.kind);
    }
    for (auto it = sprites.cbegin(); it != sprites.cend(); ++it) {
        if (SpriteFile* file = project.spriteFile(it.key(), EditorId::Sprites))
            applySprites(*file, it.value());
    }
    for (auto it = sounds.cbegin(); it != sounds.cend(); ++it) {
        if (SoundFile* file = project.soundFile(it.key(), EditorId::Sounds))
            applySounds(*file, it.value());
    }
    for (auto it = texts.cbegin(); it != texts.cend(); ++it) {
        if (CodeFile* file = project.codeFile(it.key(), it.value().editor))
            applyText(*file, it.value());
    }
}

} // namespace OFS::OptimizeApply
