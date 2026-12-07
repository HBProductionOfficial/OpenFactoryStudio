#include "engines/mugen/MugenOptimize.h"

#include "core/project/Project.h"
#include "core/project/ProjectSnapshot.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/SpriteEdits.h"
#include "core/sprites/SpriteFile.h"
#include "engines/mugen/runtime/Files.h"
#include "formats/image/ImageOps.h"
#include "formats/sff/SffDocument.h"
#include "formats/snd/SndDocument.h"
#include "formats/wav/WavFile.h"

#include <QCoreApplication>
#include <QHash>
#include <QSet>
#include <QtConcurrent/QtConcurrentMap>

#include <cmath>
#include <cstring>

namespace OFS::Mugen::Optimize {

namespace {

struct OptimizeTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::OptimizeTexts)
};

bool keptSprite(int group, int number)
{
    return (group == 0 && number == 0) || group == 9000 || (group >= 5000 && group <= 5999);
}

bool keptSound(int group, int number)
{
    return group == 11 && number == 0;
}

QString paletteId(const SpriteEntry& sprite)
{
    return sprite.palette
               ? QStringLiteral("%1,%2").arg(sprite.palette->palette.group).arg(sprite.palette->palette.number)
               : QString();
}

qint64 storedSize(const SpriteEntry& sprite)
{
    if (!sprite.pixels)
        return 0;
    const Formats::SffSprite& payload = sprite.pixels->payload;
    if (!payload.data.empty())
        return qint64(payload.data.size());
    return qint64(sprite.width()) * sprite.height() * std::max(1, payload.colorDepth / 8);
}

QString spriteCheck(const SpriteDocument& doc, int used, int listed)
{
    const SpriteEntry& a = doc.sprites().at(used);
    const SpriteEntry& b = doc.sprites().at(listed);
    if (!SpriteEdits::samePicture(doc, used, listed)) {
        if (a.width() == b.width() && a.height() == b.height())
            return OptimizeTexts::tr("Other picture, same size");
        return OptimizeTexts::tr("Other picture, %1 x %2").arg(b.width()).arg(b.height());
    }
    QStringList other;
    if (a.header.axisX != b.header.axisX || a.header.axisY != b.header.axisY)
        other << OptimizeTexts::tr("axis %1,%2").arg(b.header.axisX).arg(b.header.axisY);
    // In SFF v1 the palette is part of the picture.
    if (doc.version() != Formats::SffVersion::V1 && paletteId(a) != paletteId(b))
        other << OptimizeTexts::tr("palette %1").arg(paletteId(b));
    if (other.isEmpty())
        return OptimizeTexts::tr("Same as the first");
    return OptimizeTexts::tr("Same picture, other %1").arg(other.join(OptimizeTexts::tr(" and ")));
}

void sharedPictures(const QString& path, const SpriteDocument& doc, const QList<QList<int>>& identical,
                    const QSet<int>& listed, QList<OptimizeItem>& out)
{
    for (const QList<int>& group : identical) {
        const SpriteEntry& first = doc.sprites().at(group.first());
        for (qsizetype k = 1; k < group.size(); ++k) {
            const int i = group.at(k);
            if (listed.contains(i))
                continue;
            const SpriteEntry& sprite = doc.sprites().at(i);
            OptimizeItem item = itemOf(OptimizeItem::Kind::SharedPicture, sprite.group(), sprite.number(), i, path);
            item.usedFilePath = path;
            item.usedPosition = group.first();
            item.saves = storedSize(sprite);
            item.note = OptimizeTexts::tr("Same picture as sprite %1,%2. Linked, the file stores it once, and each "
                                          "sprite keeps its own axis and palette.")
                            .arg(first.group())
                            .arg(first.number());
            out << item;
        }
    }
}

void borders(const QString& path, const SpriteDocument& doc, const QList<QList<int>>& identical,
             const QSet<int>& listed, QList<OptimizeItem>& out)
{
    QHash<const SpritePixels*, const SpritePixels*> pictureOf;
    for (const QList<int>& group : identical) {
        const SpritePixels* first = doc.sprites().at(group.first()).pixels.get();
        for (int k : group)
            pictureOf.insert(doc.sprites().at(k).pixels.get(), first);
    }
    const auto picture = [&pictureOf](const SpriteEntry& sprite) {
        return pictureOf.value(sprite.pixels.get(), sprite.pixels.get());
    };
    // A screenpack shows the portraits in group 9000 as they are, so a picture one of them shows stays.
    QSet<const SpritePixels*> portraits;
    for (const SpriteEntry& sprite : doc.sprites()) {
        if (sprite.pixels && sprite.group() == 9000)
            portraits.insert(picture(sprite));
    }
    QSet<const SpritePixels*> seen;
    QList<int> candidates;
    for (int i = 0; i < doc.spriteCount(); ++i) {
        const SpriteEntry& sprite = doc.sprites().at(i);
        if (!sprite.pixels || listed.contains(i) || portraits.contains(picture(sprite)) ||
            seen.contains(picture(sprite)))
            continue;
        seen.insert(picture(sprite));
        candidates << i;
    }
    struct Found
    {
        int width = 0;
        int height = 0;
        Formats::Rect bounds;
    };
    const QList<Found> found = QtConcurrent::blockingMapped<QList<Found>>(candidates, [&doc](int i) {
        const Formats::Image image = doc.image(i);
        return image.isNull() ? Found{} : Found{image.width(), image.height(), Formats::contentBounds(image)};
    });
    for (int c = 0; c < candidates.size(); ++c) {
        const int i = candidates.at(c);
        const SpriteEntry& sprite = doc.sprites().at(i);
        const auto& [width, height, bounds] = found.at(c);
        if (width == 0 || bounds.isEmpty() || (bounds.width == width && bounds.height == height))
            continue;
        OptimizeItem item = itemOf(OptimizeItem::Kind::Border, sprite.group(), sprite.number(), i, path);
        item.area = QRect(bounds.x, bounds.y, bounds.width, bounds.height);
        const double kept = double(bounds.width) * bounds.height / (double(width) * height);
        item.saves = qint64(std::llround(double(storedSize(sprite)) * (1.0 - kept)));
        const int sharing = int(doc.linkedSprites(i).size());
        item.note =
            OptimizeTexts::tr("It has an empty border. Cropped, %1 x %2 becomes %3 x %4, and the sprite stays in the "
                              "same place.")
                .arg(width)
                .arg(height)
                .arg(bounds.width)
                .arg(bounds.height);
        if (sharing > 1)
            item.note += QLatin1Char(' ') +
                         OptimizeTexts::tr("Sprites that share the picture and change with it: %1.").arg(sharing);
        out << item;
    }
}

struct SoundInfo
{
    int group = 0;
    int number = 0;
    const Formats::Bytes* data = nullptr;
};

// The sounds of an open file, or of `disk`, which keeps them while they are compared.
QList<SoundInfo> soundsOf(const Project& project, const QString& path, Formats::SndDocument& disk)
{
    QList<SoundInfo> out;
    const ProjectSnapshot* snapshot = ProjectSnapshot::current();
    const auto* file = snapshot ? nullptr : qobject_cast<SoundFile*>(project.file(path));
    if (const SoundDocument* doc = snapshot ? snapshot->sounds(path) : file ? &file->document() : nullptr) {
        for (const SoundEntry& sound : doc->sounds())
            out.append({sound.group, sound.number, sound.data.get()});
        return out;
    }
    const QByteArray data = Runtime::readBytes(path);
    auto snd = Formats::SndDocument::read(Runtime::span(data));
    if (!snd)
        return out;
    disk = std::move(snd.value());
    for (const Formats::SndSound& sound : disk.sounds)
        out.append({int(sound.group), int(sound.number), &sound.data});
    return out;
}

bool sameData(const Formats::Bytes* a, const Formats::Bytes* b)
{
    return a == b || (a && b && *a == *b);
}

int channelsOf(const Formats::Bytes& data)
{
    const auto word = [&data](std::size_t at) {
        return std::to_integer<quint32>(data[at]) | std::to_integer<quint32>(data[at + 1]) << 8;
    };
    if (data.size() < 12 || std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WAVE", 4) != 0)
        return 0;
    for (std::size_t at = 12; at + 8 <= data.size();) {
        const quint32 size = word(at + 4) | word(at + 6) << 16;
        if (std::memcmp(data.data() + at, "fmt ", 4) == 0)
            return at + 12 <= data.size() ? int(word(at + 10)) : 0;
        at += 8 + std::size_t(size) + (size & 1);
    }
    return 0;
}

bool sameChannels(const Formats::Bytes* data)
{
    if (!data || data->empty() || channelsOf(*data) != 2)
        return false;
    auto wav = Formats::WavFile::parse(Formats::ByteSpan(data->data(), data->size()));
    if (!wav || wav->format.channels != 2 || wav->format.sampleFormat() != Formats::kWavFormatPcm ||
        (wav->format.bitsPerSample != 8 && wav->format.bitsPerSample != 16))
        return false;
    const std::size_t bytes = wav->format.bitsPerSample / 8;
    const Formats::Bytes& samples = wav->samples;
    if (samples.size() < bytes * 2)
        return false;
    for (std::size_t frame = 0; frame + bytes * 2 <= samples.size(); frame += bytes * 2) {
        for (std::size_t b = 0; b < bytes; ++b) {
            if (samples[frame + b] != samples[frame + bytes + b])
                return false;
        }
    }
    return true;
}

} // namespace

qint64 spriteSize(const SpriteEntry& sprite)
{
    return storedSize(sprite);
}

SpriteDocument spritesOf(const Project& project, const QString& path)
{
    // On the thread of a report the open files come from its snapshot.
    if (const ProjectSnapshot* snapshot = ProjectSnapshot::current()) {
        if (const SpriteDocument* doc = snapshot->sprites(path))
            return *doc;
    } else if (const auto* file = qobject_cast<SpriteFile*>(project.file(path))) {
        return file->document();
    }
    const QByteArray data = Runtime::readBytes(path);
    auto sff = Formats::SffDocument::read(Runtime::span(data));
    return sff ? SpriteDocument::fromSff(sff.value()) : SpriteDocument();
}

void listSprites(const SpriteFiles& files, const Used& used, bool character, QList<OptimizeItem>& out)
{
    const auto kept = [character](int group, int number) {
        // A screenpack can show a stage's sprites in group 9000 as its picture.
        return character ? keptSprite(group, number) : group == 9000;
    };
    for (const auto& [path, doc] : files) {
        QHash<const SpritePixels*, int> users;
        for (const SpriteEntry& sprite : doc.sprites())
            ++users[sprite.pixels.get()];
        const auto saves = [&users](const SpriteEntry& sprite) {
            return users.value(sprite.pixels.get()) > 1 ? 0 : storedSize(sprite);
        };
        // The engine finds the first sprite with a number, so the others are never shown.
        QHash<qint64, QList<int>> byNumber;
        for (int i = 0; i < doc.spriteCount(); ++i)
            byNumber[pair(doc.sprites().at(i).group(), doc.sprites().at(i).number())] << i;
        QSet<int> listed;
        for (int i = 0; i < doc.spriteCount(); ++i) {
            const SpriteEntry& sprite = doc.sprites().at(i);
            const int group = sprite.group();
            const int number = sprite.number();
            const qint64 key = pair(group, number);
            const QList<int>& at = byNumber[key];
            if (at.first() != i)
                continue;
            if (at.size() > 1) {
                OptimizeItem item = itemOf(OptimizeItem::Kind::Sprite, group, number, i, path);
                item.usedFilePath = path;
                item.usedPosition = i;
                for (int c : at) {
                    OptimizeCopy copy;
                    copy.number = group;
                    copy.index = number;
                    copy.position = c;
                    copy.filePath = path;
                    copy.saves = saves(doc.sprites().at(c));
                    copy.note = c == i ? OptimizeTexts::tr("The engine shows this one") : spriteCheck(doc, i, c);
                    if (doc.version() == Formats::SffVersion::V1 && c == 0)
                        copy.mustStay = OptimizeTexts::tr("In SFF v1 the first sprite holds the palette of the others");
                    item.copies << copy;
                    if (c != i)
                        listed.insert(c);
                }
                item.note =
                    at.size() == 2
                        ? OptimizeTexts::tr("Sprite %1,%2 comes twice, and the engine shows the first one.")
                              .arg(group)
                              .arg(number)
                        : OptimizeTexts::tr("Sprite %1,%2 is in the file %3 times, and the engine shows the first one.")
                              .arg(group)
                              .arg(number)
                              .arg(at.size());
                item.saves = item.groupSaves();
                out << item;
            }
            if (!used.sprites.contains(key) && !used.spriteGroups.contains(group) && !kept(group, number)) {
                OptimizeItem item = itemOf(OptimizeItem::Kind::Sprite, group, number, i, path);
                item.saves = saves(sprite);
                item.note = OptimizeTexts::tr("No animation shows it, and the code doesn't name it.");
                caution(item, used.unknownSprites.note());
                out << item;
                listed.insert(i);
            }
        }
        const QList<QList<int>> identical = SpriteEdits::identicalGroups(doc);
        sharedPictures(path, doc, identical, listed, out);
        // A stage's tiled backgrounds are spaced by the size of their sprites.
        if (character)
            borders(path, doc, identical, listed, out);
    }
}

void listPalettes(const SpriteFiles& files, const KeptPalettes& kept, QList<OptimizeItem>& out)
{
    if (kept.all)
        return;
    for (const auto& [path, doc] : files) {
        // In SFF v1 a palette is part of its sprite.
        if (doc.version() == Formats::SffVersion::V1)
            continue;
        QSet<const SpritePalette*> taken;
        QSet<const SpritePalette*> linked;
        for (const SpriteEntry& sprite : doc.sprites())
            taken.insert(sprite.palette.get());
        for (const SpritePalettePtr& palette : doc.palettes()) {
            if (const auto shared = palette->link.lock()) {
                taken.insert(shared.get());
                linked.insert(shared.get());
                linked.insert(palette.get());
            }
        }
        QList<QList<int>> sameColors;
        for (int i = 0; i < doc.palettes().size(); ++i) {
            const SpritePalettePtr& palette = doc.palettes().at(i);
            const int group = palette->palette.group;
            const int number = palette->palette.number;
            if (kept.keeps(group, number))
                continue;
            if (!taken.contains(palette.get())) {
                OptimizeItem item = itemOf(OptimizeItem::Kind::Palette, group, number, i, path);
                item.saves = qint64(palette->palette.colors.size()) * 4;
                item.note = OptimizeTexts::tr("No sprite uses it, and no RemapPal names it.");
                out << item;
                continue;
            }
            if (linked.contains(palette.get()))
                continue;
            const auto same = std::find_if(sameColors.begin(), sameColors.end(), [&doc, &palette](const QList<int>& g) {
                return doc.palettes().at(g.first())->palette.colors == palette->palette.colors;
            });
            if (same != sameColors.end())
                *same << i;
            else
                sameColors.append(QList<int>{i});
        }
        for (const QList<int>& same : std::as_const(sameColors)) {
            if (same.size() < 2)
                continue;
            const SpritePalette& first = *doc.palettes().at(same.first());
            OptimizeItem item =
                itemOf(OptimizeItem::Kind::SameColors, first.palette.group, first.palette.number, same.first(), path);
            item.usedFilePath = path;
            item.usedPosition = same.first();
            QStringList numbers;
            for (int i : same) {
                const SpritePalette& palette = *doc.palettes().at(i);
                numbers << QStringLiteral("%1,%2").arg(palette.palette.group).arg(palette.palette.number);
                OptimizeCopy copy;
                copy.number = palette.palette.group;
                copy.index = palette.palette.number;
                copy.position = i;
                copy.filePath = path;
                copy.saves = qint64(palette.palette.colors.size()) * 4;
                int sprites = 0;
                for (const SpriteEntry& sprite : doc.sprites())
                    sprites += sprite.palette.get() == &palette ? 1 : 0;
                copy.note = OptimizeTexts::tr("Sprites: %1").arg(sprites);
                item.copies << copy;
            }
            item.note = OptimizeTexts::tr("Palettes %1 have the same colors.").arg(joined(numbers));
            item.saves = item.groupSaves();
            out << item;
        }
    }
}

void listSounds(const Project& project, const Used& used, const Names& names, bool character, QList<OptimizeItem>& out)
{
    for (const QString& path : project.editorFiles(EditorId::Sounds)) {
        Formats::SndDocument disk;
        const QList<SoundInfo> sounds = soundsOf(project, path, disk);
        QHash<qint64, QList<int>> byNumber;
        for (int i = 0; i < sounds.size(); ++i)
            byNumber[pair(sounds.at(i).group, sounds.at(i).number)] << i;
        QList<QList<int>> sameGroups;
        QMultiHash<size_t, int> byData;
        for (int i = 0; i < sounds.size(); ++i) {
            const SoundInfo& sound = sounds.at(i);
            const qint64 key = pair(sound.group, sound.number);
            const QList<int>& at = byNumber[key];
            if (at.first() != i)
                continue;
            const qint64 size = sound.data ? qint64(sound.data->size()) : 0;
            if (at.size() > 1) {
                // The engine plays the first sound with a number.
                OptimizeItem item = itemOf(OptimizeItem::Kind::Sound, sound.group, sound.number, i, path);
                item.usedFilePath = path;
                item.usedPosition = i;
                for (int c : at) {
                    OptimizeCopy copy;
                    copy.number = sound.group;
                    copy.index = sound.number;
                    copy.position = c;
                    copy.filePath = path;
                    copy.saves = sounds.at(c).data ? qint64(sounds.at(c).data->size()) : 0;
                    copy.note = c == i ? OptimizeTexts::tr("The engine plays this one")
                                : sameData(sound.data, sounds.at(c).data) ? OptimizeTexts::tr("Same as the first")
                                                                          : OptimizeTexts::tr("Other sound");
                    item.copies << copy;
                }
                item.note =
                    at.size() == 2
                        ? OptimizeTexts::tr("Sound %1,%2 comes twice, and the engine plays the first one.")
                              .arg(sound.group)
                              .arg(sound.number)
                        : OptimizeTexts::tr("Sound %1,%2 is in the file %3 times, and the engine plays the first one.")
                              .arg(sound.group)
                              .arg(sound.number)
                              .arg(at.size());
                item.saves = item.groupSaves();
                out << item;
            }
            if (!used.sounds.contains(key) && !used.soundGroups.contains(sound.group) &&
                !(character && keptSound(sound.group, sound.number))) {
                OptimizeItem item = itemOf(OptimizeItem::Kind::Sound, sound.group, sound.number, i, path);
                item.saves = size;
                item.note = OptimizeTexts::tr("The code never plays it.");
                caution(item, used.unknownSounds.note());
                out << item;
                continue;
            }
            const size_t hash = sound.data ? qHashBits(sound.data->data(), sound.data->size()) : size_t(0);
            int same = -1;
            for (auto it = byData.constFind(hash); it != byData.cend() && it.key() == hash && same < 0; ++it) {
                if (sameData(sounds.at(sameGroups.at(it.value()).first()).data, sound.data))
                    same = it.value();
            }
            if (same >= 0) {
                sameGroups[same] << i;
                continue;
            }
            byData.insert(hash, int(sameGroups.size()));
            sameGroups.append(QList<int>{i});
            if (sameChannels(sound.data)) {
                OptimizeItem mono = itemOf(OptimizeItem::Kind::MonoSound, sound.group, sound.number, i, path);
                mono.saves = size / 2;
                mono.note = OptimizeTexts::tr(
                    "Both channels are the same. In mono it sounds the same and takes half the space.");
                out << mono;
            }
        }
        for (const QList<int>& same : std::as_const(sameGroups)) {
            if (same.size() < 2)
                continue;
            const SoundInfo& first = sounds.at(same.first());
            OptimizeItem item = itemOf(OptimizeItem::Kind::SameSound, first.group, first.number, same.first(), path);
            item.usedFilePath = path;
            item.usedPosition = same.first();
            QStringList numbers;
            for (int i : same) {
                const SoundInfo& sound = sounds.at(i);
                numbers << QStringLiteral("%1,%2").arg(sound.group).arg(sound.number);
                OptimizeCopy copy;
                copy.number = sound.group;
                copy.index = sound.number;
                copy.position = i;
                copy.filePath = path;
                copy.saves = sound.data ? qint64(sound.data->size()) : 0;
                copy.references = names.sounds.value(pair(sound.group, sound.number));
                copy.mustStay = names.soundMustStay(sound.group, sound.number, character);
                copy.note = OptimizeTexts::tr("Places in the code: %1").arg(copy.references.size());
                item.copies << copy;
            }
            item.stays = firstStaying(item.copies);
            item.note = OptimizeTexts::tr("Sounds %1 have the same data.").arg(joined(numbers));
            caution(item, used.unknownSounds.note());
            item.saves = item.groupSaves();
            out << item;
        }
    }
}

} // namespace OFS::Mugen::Optimize
