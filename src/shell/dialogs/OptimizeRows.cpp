#include "shell/dialogs/OptimizeRows.h"

#include "shell/dialogs/OptimizeProjectDialog.h"

#include <QCoreApplication>

namespace OFS::OptimizeRows {

namespace {

using Kind = OptimizeItem::Kind;

struct Noun
{
    const char* one;
    const char* many;
};

QString counted(int n, const Noun& noun)
{
    return n == 1 ? QCoreApplication::translate("OFS::OptimizeProjectDialog", noun.one)
                  : QCoreApplication::translate("OFS::OptimizeProjectDialog", noun.many).arg(n);
}

QString listed(const QStringList& parts)
{
    if (parts.size() < 2)
        return parts.value(0);
    return OptimizeProjectDialog::tr("%1 and %2")
        .arg(parts.mid(0, parts.size() - 1).join(QStringLiteral(", ")), parts.last());
}

bool sameCopies(const QList<OptimizeCopy>& a, const QList<OptimizeCopy>& b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        const OptimizeCopy& x = a.at(i);
        const OptimizeCopy& y = b.at(i);
        if (x.number != y.number || x.index != y.index || x.position != y.position || x.length != y.length ||
            x.filePath != y.filePath || x.mustStay != y.mustStay || x.references.size() != y.references.size())
            return false;
        for (int r = 0; r < x.references.size(); ++r) {
            const OptimizeReference& p = x.references.at(r);
            const OptimizeReference& q = y.references.at(r);
            if (p.filePath != q.filePath || p.line != q.line || p.start != q.start || p.end != q.end)
                return false;
        }
    }
    return true;
}

bool sameFreed(const QList<OptimizeFreed>& a, const QList<OptimizeFreed>& b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        if (a.at(i).filePath != b.at(i).filePath || a.at(i).positions != b.at(i).positions ||
            a.at(i).group != b.at(i).group || a.at(i).number != b.at(i).number)
            return false;
    }
    return true;
}

} // namespace

Place placeOf(const OptimizeItem& item)
{
    switch (item.kind) {
    case Kind::Sprite:
        return {0, item.isDuplicate() ? 1 : 0};
    case Kind::SharedPicture:
        return {0, 2};
    case Kind::Border:
        return {0, 3};
    case Kind::Animation:
        return {1, item.isDuplicate() ? 1 : 0};
    case Kind::CommentedAnimation:
        return {1, 2};
    case Kind::RepeatedBoxes:
        return {1, 3};
    case Kind::SameFrames:
        return {1, 4};
    case Kind::Sound:
        return {2, item.isDuplicate() ? 1 : 0};
    case Kind::MonoSound:
        return {2, 2};
    case Kind::SameSound:
        return {2, 3};
    case Kind::Palette:
        return {3, 0};
    case Kind::SameColors:
        return {3, 1};
    case Kind::State:
        return {4, item.isDuplicate() ? 1 : 0};
    case Kind::Controller:
        return {4, 2};
    case Kind::Command:
        return {4, 3};
    case Kind::CommentedCode:
        return {4, 4};
    case Kind::File:
        break;
    }
    return {5, 0};
}

QStringList areaTitles()
{
    return {OptimizeProjectDialog::tr("Sprites"), OptimizeProjectDialog::tr("Animations"),
            OptimizeProjectDialog::tr("Sounds"),  OptimizeProjectDialog::tr("Palettes"),
            OptimizeProjectDialog::tr("Code"),    OptimizeProjectDialog::tr("Files")};
}

QList<QStringList> checkTitles()
{
    return {{OptimizeProjectDialog::tr("Unused"), OptimizeProjectDialog::tr("Numbers used more than once"),
             OptimizeProjectDialog::tr("Pictures stored twice"), OptimizeProjectDialog::tr("Transparent borders")},
            {OptimizeProjectDialog::tr("Unused"), OptimizeProjectDialog::tr("Numbers used more than once"),
             OptimizeProjectDialog::tr("Commented out"), OptimizeProjectDialog::tr("Repeated boxes"),
             OptimizeProjectDialog::tr("Same frames, other numbers")},
            {OptimizeProjectDialog::tr("Unused"), OptimizeProjectDialog::tr("Numbers used more than once"),
             OptimizeProjectDialog::tr("Two channels that are the same"),
             OptimizeProjectDialog::tr("Same sound, other numbers")},
            {OptimizeProjectDialog::tr("Unused"), OptimizeProjectDialog::tr("Same colors")},
            {OptimizeProjectDialog::tr("States nothing goes to"),
             OptimizeProjectDialog::tr("States used more than once"),
             OptimizeProjectDialog::tr("Controllers that never run"),
             OptimizeProjectDialog::tr("Commands nothing checks"), OptimizeProjectDialog::tr("Commented out")},
            {OptimizeProjectDialog::tr("Not named by a .def (only listed)")}};
}

QString itemText(const OptimizeItem& item)
{
    if (item.kind == Kind::SameFrames || item.kind == Kind::SameSound || item.kind == Kind::SameColors) {
        QStringList numbers;
        for (const OptimizeCopy& copy : item.copies)
            numbers << (item.kind == Kind::SameFrames ? QString::number(copy.number)
                                                      : QStringLiteral("%1,%2").arg(copy.number).arg(copy.index));
        return numbers.join(QStringLiteral(", "));
    }
    if (item.isGroup()) {
        const QString number = item.kind == Kind::Animation || item.kind == Kind::State
                                   ? QString::number(item.number)
                                   : QStringLiteral("%1,%2").arg(item.number).arg(item.index);
        return OptimizeProjectDialog::tr("%1 (copies: %2)").arg(number).arg(item.copies.size());
    }
    switch (item.kind) {
    case Kind::Animation:
    case Kind::SameFrames:
    case Kind::State:
    case Kind::CommentedAnimation:
        return QString::number(item.number);
    case Kind::RepeatedBoxes:
        return OptimizeProjectDialog::tr("%1, Clsn%2").arg(item.number).arg(item.index);
    case Kind::Controller:
    case Kind::CommentedCode:
    case Kind::File:
        return item.name;
    case Kind::Command:
        return QLatin1Char('"') + item.name + QLatin1Char('"');
    default:
        return QStringLiteral("%1,%2").arg(item.number).arg(item.index);
    }
}

bool canKeep(const OptimizeItem& item)
{
    return !item.isDuplicate() && (item.kind == Kind::Sprite || item.kind == Kind::Animation ||
                                   item.kind == Kind::Sound || item.kind == Kind::State);
}

OptimizeKept keptOf(const OptimizeItem& item)
{
    const bool indexed = item.kind == Kind::Sprite || item.kind == Kind::Sound;
    return {item.kind, item.number, indexed ? item.index : 0};
}

int areaOf(const OptimizeKept& kept)
{
    OptimizeItem item;
    item.kind = kept.kind;
    return placeOf(item).area;
}

QString keptText(const OptimizeKept& kept)
{
    if (kept.kind == Kind::Sprite || kept.kind == Kind::Sound)
        return QStringLiteral("%1,%2").arg(kept.number).arg(kept.index);
    return QString::number(kept.number);
}

QString changeText(const OptimizeItem& item)
{
    if (!item.canApply())
        return OptimizeProjectDialog::tr("Only listed");
    int going = 0;
    int places = 0;
    for (int i = 0; i < item.copies.size(); ++i) {
        if (item.goes(i)) {
            ++going;
            places += int(item.copies.at(i).references.size());
        }
    }
    switch (item.kind) {
    case Kind::Sprite:
    case Kind::Animation:
    case Kind::Sound:
    case Kind::State: {
        if (item.isGroup())
            return OptimizeProjectDialog::tr("Keeps copy %1, removes %2").arg(item.stays + 1).arg(going);
        if (item.usedPosition >= 0)
            return OptimizeProjectDialog::tr("Removes the second copy");
        const int sprites =
            item.withSprites
                ? int(std::count_if(item.freed.cbegin(), item.freed.cend(),
                                    [](const OptimizeFreed& sprite) { return sprite.alsoShownBy.isEmpty(); }))
                : 0;
        if (sprites == 1)
            return OptimizeProjectDialog::tr("Removes it and 1 sprite");
        if (sprites > 1)
            return OptimizeProjectDialog::tr("Removes it and %1 sprites").arg(sprites);
        return OptimizeProjectDialog::tr("Removes it");
    }
    case Kind::SameFrames:
    case Kind::SameSound:
    case Kind::SameColors: {
        const OptimizeCopy& stays = item.copies.at(item.stays);
        const QString number = item.kind == Kind::SameFrames
                                   ? QString::number(stays.number)
                                   : QStringLiteral("%1,%2").arg(stays.number).arg(stays.index);
        if (places == 1)
            return OptimizeProjectDialog::tr("Merges into %1, changes 1 place in the code").arg(number);
        if (places > 1)
            return OptimizeProjectDialog::tr("Merges into %1, changes %2 places in the code").arg(number).arg(places);
        return OptimizeProjectDialog::tr("Merges into %1").arg(number);
    }
    case Kind::SharedPicture:
        return OptimizeProjectDialog::tr("Stores the picture once");
    case Kind::Border:
        return OptimizeProjectDialog::tr("Crops it to %1 x %2").arg(item.area.width()).arg(item.area.height());
    case Kind::MonoSound:
        return OptimizeProjectDialog::tr("Stores it in mono");
    case Kind::RepeatedBoxes:
        return OptimizeProjectDialog::tr("Makes one default block");
    case Kind::CommentedAnimation:
    case Kind::CommentedCode:
        return OptimizeProjectDialog::tr("Removes the commented lines");
    case Kind::Controller:
    case Kind::Command:
    case Kind::Palette:
        return OptimizeProjectDialog::tr("Removes it");
    case Kind::File:
        break;
    }
    return OptimizeProjectDialog::tr("Only listed");
}

QString changesText(const QList<OptimizeItem>& items)
{
    enum Count
    {
        Sprites,
        Animations,
        Sounds,
        Palettes,
        States,
        Controllers,
        Commands,
        Copies,
        Commented,
        Groups,
        Cropped,
        Shared,
        Mono,
        Blocks,
        CountKinds
    };
    int counts[CountKinds] = {};
    for (const OptimizeItem& item : items) {
        int going = 0;
        for (int i = 0; i < item.copies.size(); ++i)
            going += item.goes(i) ? 1 : 0;
        switch (item.kind) {
        case Kind::Sprite:
        case Kind::Animation:
        case Kind::Sound:
        case Kind::State:
            if (item.isGroup()) {
                counts[Copies] += going;
            } else if (item.usedPosition >= 0) {
                ++counts[Copies];
            } else {
                ++counts[item.kind == Kind::Sprite      ? Sprites
                         : item.kind == Kind::Animation ? Animations
                         : item.kind == Kind::Sound     ? Sounds
                                                        : States];
                if (item.withSprites) {
                    counts[Sprites] +=
                        int(std::count_if(item.freed.cbegin(), item.freed.cend(),
                                          [](const OptimizeFreed& f) { return f.alsoShownBy.isEmpty(); }));
                }
            }
            break;
        case Kind::Palette:
            ++counts[Palettes];
            break;
        case Kind::Controller:
            ++counts[Controllers];
            break;
        case Kind::Command:
            ++counts[Commands];
            break;
        case Kind::CommentedAnimation:
        case Kind::CommentedCode:
            ++counts[Commented];
            break;
        case Kind::SameFrames:
        case Kind::SameSound:
        case Kind::SameColors:
            ++counts[Groups];
            break;
        case Kind::Border:
            ++counts[Cropped];
            break;
        case Kind::SharedPicture:
            ++counts[Shared];
            break;
        case Kind::MonoSound:
            ++counts[Mono];
            break;
        case Kind::RepeatedBoxes:
            ++counts[Blocks];
            break;
        case Kind::File:
            break;
        }
    }
    static const Noun removed[] = {
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 sprite"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 sprites")},
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 animation"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 animations")},
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 sound"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 sounds")},
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 palette"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 palettes")},
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 state"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 states")},
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 controller"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 controllers")},
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 command"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 commands")},
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 extra copy"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 extra copies")},
        Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 commented-out part"),
             QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 commented-out parts")},
    };
    QStringList removes;
    for (int kind = Sprites; kind <= Commented; ++kind) {
        if (counts[kind] > 0)
            removes << counted(counts[kind], removed[kind]);
    }
    QStringList parts;
    if (!removes.isEmpty())
        parts << OptimizeProjectDialog::tr("removes %1").arg(listed(removes));
    if (counts[Groups] > 0)
        parts << OptimizeProjectDialog::tr("merges %1")
                     .arg(counted(counts[Groups], Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 group"),
                                                       QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 groups")}));
    if (counts[Cropped] > 0)
        parts << OptimizeProjectDialog::tr("crops %1")
                     .arg(
                         counted(counts[Cropped], Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 sprite"),
                                                       QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 sprites")}));
    if (counts[Shared] > 0)
        parts << OptimizeProjectDialog::tr("stores %1 once")
                     .arg(
                         counted(counts[Shared], Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 picture"),
                                                      QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 pictures")}));
    if (counts[Mono] > 0)
        parts << OptimizeProjectDialog::tr("stores %1 in mono")
                     .arg(counted(counts[Mono], Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 sound"),
                                                     QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 sounds")}));
    if (counts[Blocks] > 0)
        parts << OptimizeProjectDialog::tr("makes %1")
                     .arg(counted(counts[Blocks],
                                  Noun{QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "1 default block"),
                                       QT_TRANSLATE_NOOP("OFS::OptimizeProjectDialog", "%1 default blocks")}));
    return parts.isEmpty() ? QString() : OptimizeProjectDialog::tr("This %1.").arg(listed(parts));
}

QString savesText(const OptimizeItem& item)
{
    Total total;
    total.add(item);
    return total.text();
}

bool sameItem(const OptimizeItem& a, const OptimizeItem& b)
{
    return a.kind == b.kind && a.number == b.number && a.index == b.index && a.position == b.position &&
           a.length == b.length && a.name == b.name && a.filePath == b.filePath && a.usedPosition == b.usedPosition &&
           a.usedFilePath == b.usedFilePath && a.usedLength == b.usedLength && a.lines == b.lines &&
           a.rewrites == b.rewrites && a.area == b.area && sameCopies(a.copies, b.copies) &&
           sameFreed(a.freed, b.freed);
}

} // namespace OFS::OptimizeRows
