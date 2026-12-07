#include "core/editors/EditorInfo.h"
#include "core/engine/Engine.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/sprites/SpriteDocument.h"
#include "engines/mugen/MugenEngine.h"
#include "formats/snd/SndDocument.h"
#include "formats/wav/WavFile.h"

#include <QDir>
#include <QFile>
#include <QRect>
#include <QTemporaryDir>
#include <QTest>
#include <QTextCursor>
#include <QTextDocument>

#include <memory>
#include <tuple>

using namespace OFS;

namespace {

void writeFile(const QString& path, const QByteArray& data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

struct Sprite
{
    int group;
    int number;
    std::uint8_t shade;
    int axisX = 0;
    int axisY = 0;
    int palette = 0; // of the palettes written
    int size = 2;
};

struct Palette
{
    int group;
    int number;
};

// Every sprite uses the first palette, 1,1.
void writeSprites(const QString& path, const QList<Sprite>& sprites, const QList<Palette>& more = {})
{
    SpriteDocument doc;
    doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
    for (const Palette& palette : more)
        doc.palettes() << SpriteDocument::makePalette(palette.group, palette.number, Formats::grayscalePalette(256));
    for (const Sprite& sprite : sprites) {
        SpriteEntry entry;
        entry.header.group = std::uint16_t(sprite.group);
        entry.header.number = std::uint16_t(sprite.number);
        entry.header.axisX = std::int16_t(sprite.axisX);
        entry.header.axisY = std::int16_t(sprite.axisY);
        entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(
            sprite.size, sprite.size, std::vector<std::uint8_t>(std::size_t(sprite.size * sprite.size), sprite.shade)));
        entry.palette = doc.palettes()[sprite.palette];
        doc.sprites() << entry;
    }
    QVERIFY(doc.toSff().save(path.toStdWString()).ok());
}

struct Sound
{
    int group;
    int number;
    double level;
    int channels = 1; // both channels get the same samples
};

void writeSounds(const QString& path, const QList<Sound>& sounds)
{
    Formats::SndDocument snd;
    for (const Sound& entry : sounds) {
        auto wav = Formats::WavFile::fromSamples(std::vector<double>(std::size_t(200 * entry.channels), entry.level),
                                                 std::uint16_t(entry.channels), 22050, 16, false);
        QVERIFY(wav);
        Formats::SndSound sound;
        sound.group = entry.group;
        sound.number = entry.number;
        sound.data = wav->write();
        snd.sounds.push_back(std::move(sound));
    }
    QVERIFY(snd.save(path.toStdWString()).ok());
}

QStringList listed(const OptimizeReport& content)
{
    QStringList out;
    for (const OptimizeItem& item : content.items) {
        QString text;
        switch (item.kind) {
        case OptimizeItem::Kind::Sprite:
            text = QStringLiteral("sprite %1,%2 @%3").arg(item.number).arg(item.index).arg(item.position);
            break;
        case OptimizeItem::Kind::Sound:
            text = QStringLiteral("sound %1,%2 @%3").arg(item.number).arg(item.index).arg(item.position);
            break;
        case OptimizeItem::Kind::Palette:
            text = QStringLiteral("palette %1,%2 @%3").arg(item.number).arg(item.index).arg(item.position);
            break;
        case OptimizeItem::Kind::Animation:
            text = QStringLiteral("animation %1 @%2").arg(item.number).arg(item.position);
            break;
        case OptimizeItem::Kind::State:
            text = QStringLiteral("state %1 @%2+%3").arg(item.number).arg(item.position).arg(item.length);
            break;
        case OptimizeItem::Kind::Command:
            text = QStringLiteral("command %1 @%2+%3").arg(item.name).arg(item.position).arg(item.length);
            break;
        case OptimizeItem::Kind::Controller:
            text = QStringLiteral("controller %1 @%2+%3").arg(item.name).arg(item.position).arg(item.length);
            break;
        case OptimizeItem::Kind::SameFrames:
            text = QStringLiteral("same frames %1 @%2").arg(item.number).arg(item.position);
            break;
        case OptimizeItem::Kind::File:
            text = QStringLiteral("file %1").arg(item.name);
            break;
        case OptimizeItem::Kind::SharedPicture:
            text = QStringLiteral("shared %1,%2 @%3").arg(item.number).arg(item.index).arg(item.position);
            break;
        case OptimizeItem::Kind::Border:
            text = QStringLiteral("border %1,%2 @%3 %4x%5")
                       .arg(item.number)
                       .arg(item.index)
                       .arg(item.position)
                       .arg(item.area.width())
                       .arg(item.area.height());
            break;
        case OptimizeItem::Kind::SameColors:
            text = QStringLiteral("same colors %1,%2 @%3").arg(item.number).arg(item.index).arg(item.position);
            break;
        case OptimizeItem::Kind::CommentedAnimation:
            text = QStringLiteral("commented animation %1").arg(item.number);
            break;
        case OptimizeItem::Kind::RepeatedBoxes:
            text = QStringLiteral("repeated boxes %1").arg(item.number);
            break;
        case OptimizeItem::Kind::MonoSound:
            text = QStringLiteral("mono %1,%2 @%3").arg(item.number).arg(item.index).arg(item.position);
            break;
        case OptimizeItem::Kind::SameSound:
            text = QStringLiteral("same sound %1,%2 @%3").arg(item.number).arg(item.index).arg(item.position);
            break;
        case OptimizeItem::Kind::CommentedCode:
            text = QStringLiteral("commented code %1 @%2+%3").arg(item.name).arg(item.position).arg(item.length);
            break;
        }
        if (item.isGroup()) {
            const bool numbered = item.kind == OptimizeItem::Kind::SameFrames ||
                                  item.kind == OptimizeItem::Kind::SameSound ||
                                  item.kind == OptimizeItem::Kind::SameColors;
            QStringList copies;
            for (const OptimizeCopy& copy : item.copies)
                copies << (numbered ? QStringLiteral("%1,%2@%3").arg(copy.number).arg(copy.index).arg(copy.position)
                                    : QStringLiteral("@%1").arg(copy.position));
            text += QStringLiteral(" [%1]").arg(copies.join(QLatin1Char(' ')));
        } else if (item.isDuplicate()) {
            text += QStringLiteral(" (second of @%1)").arg(item.usedPosition);
        }
        out << text;
    }
    return out;
}

QStringList copiesOf(const OptimizeReport& content, const QString& text)
{
    const qsizetype at = listed(content).indexOf(text);
    QStringList out;
    if (at < 0)
        return {QStringLiteral("<not listed>")};
    for (const OptimizeCopy& copy : content.items.at(at).copies)
        out << (copy.mustStay.isEmpty() ? copy.note : QStringLiteral("must stay: ") + copy.mustStay);
    return out;
}

QString noteOf(const OptimizeReport& content, const QString& text)
{
    const qsizetype at = listed(content).indexOf(text);
    return at >= 0 ? content.items.at(at).note : QStringLiteral("<not listed>");
}

const char* const SpareCns = "[Data]\n"
                             "life = 1000\n"
                             "sparkno = S7000\n"
                             "guard.sparkno = 7001\n"
                             "\n"
                             "[Statedef 200]\n" // line 5
                             "type = S\n"
                             "anim = 200\n"
                             "[State 200, 1]\ntype = PlaySnd\ntrigger1 = time = 0\nvalue = 1, 0\n"
                             "[State 200, 2]\ntype = Explod\ntrigger1 = 1\nanim = F300\n"
                             "[State 200, 3]\ntype = PlaySnd\ntrigger1 = 1\nvalue = F2, 0\n"
                             "[State 200, 4]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 3, random%2\n"
                             "[State 200, 5]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 400 + var(1)\n"
                             "[State 200, 6]\ntype = SuperPause\ntrigger1 = 1\nanim = S7002\nsound = S4, 0\n"
                             "[State 200, 7]\ntype = RemapPal\ntrigger1 = 1\nsource = 1,1\ndest = 2, var(5)\n"
                             "[State 200, 8]\ntype = RemapPal\ntrigger1 = 1\nsource = 1,1\ndest = 4,7\n"
                             "[State 200, 9]\ntype = ChangeState\ntrigger1 = 1\nvalue = ifelse(var(1), 300, 310)\n"
                             "\n"
                             "; Old idea\n" // 48
                             "[Statedef 1601]\n"
                             "type = S\n"
                             "\n"
                             "[Statedef 300]\n" // 52
                             "type = S\n"
                             "ctrl = 1 ; can move\n"
                             "\n"
                             "[Statedef 310]\n" // 56
                             "type = S\n";

const char* const MoreCns = "[Statedef 300]\n"
                            "type = S\n"
                            "ctrl = 0\n"
                            "\n"
                            "[Statedef 310]\n" // 4
                            "type   =   s      ; spaces, case and comments don't count\n"
                            "\n"
                            "[Statedef 1700]\n" // 7
                            "type = S\n";

const char* const SpareCmd =
    "[Command]\nname = \"x\"\ncommand = x\n"
    "\n"
    "; Spare input\n" // 4
    "[Command]\nname = \"unused_cmd\"\ncommand = y\n"
    "\n"
    "[Command]\nname = \"holdfwd\"\ncommand = /F\n" // 9
    "\n"
    "[Statedef -1]\n"
    "\n"
    "[State -1, x]\ntype = ChangeState\nvalue = 200\ntriggerall = command = \"x\"\ntrigger1 = ctrl\n"
    "[State -1, y]\ntype = Explod\ntrigger1 = var(0) = 99\nanim = 200\nremappal = 5,2\n"
    "[State -1, z]\ntype = PlaySnd\ntrigger1 = var(0) = 99\nvalue = ifelse(var(1), 10, 20), 0\n"
    "[State -1, t]\ntype = TagIn\ntrigger1 = var(0) = 99\nstateno = 1700\n"
    "[State -1, off]\ntype = ChangeState\ntriggerall = 0\ntrigger1 = 1\nvalue = 200\n" // 33
    "[State -1, two]\ntype = Null\ntrigger1 = 0\ntrigger2 = 1\n";

const char* const SpareAir = "[Begin Action 0]\n0,0, 0,0, 5\n\n"
                             "[Begin Action 200]\n200,0, 0,0, 5\n\n"
                             "[Begin Action 300]\n300,0, 0,0, 5\n\n"
                             "[Begin Action 5000]\n5000,0, 0,0, 5\n\n"
                             "[Begin Action 7000]\n200,0, 0,0, 5\n\n"
                             "[Begin Action 7001]\n200,0, 0,0, 5\n\n"
                             "[Begin Action 400]\n200,0, 0,0, 5\n\n"
                             "[Begin Action 7002]\n200,0, 0,0, 5\n\n"
                             "; the same again\n[Begin Action 200]\n200,0, 0,0, 5\n\n"
                             "[Begin Action 400]\n9000,0, 0,0, 5\n";

} // namespace

class OptimizeReportTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void character()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("spare.def"), "[Info]\nname = \"Spare\"\nmugenversion = 1.0\n[Files]\ncns = spare.cns\n"
                                             "st = spare.cns\nst1 = more.cns\ncmd = spare.cmd\nsprite = spare.sff\n"
                                             "anim = spare.air\nsound = spare.snd\n");
        writeFile(dir.filePath("spare.cns"), SpareCns);
        writeFile(dir.filePath("more.cns"), MoreCns);
        writeFile(dir.filePath("spare.cmd"), SpareCmd);
        writeFile(dir.filePath("spare.air"), SpareAir);
        writeSprites(dir.filePath("spare.sff"),
                     {{0, 0, 1},
                      {200, 0, 2},
                      {300, 0, 3},
                      {400, 0, 4},
                      {400, 0, 4},
                      {9000, 0, 5},
                      {5000, 0, 6},
                      {5100, 3, 7},
                      {200, 0, 8}},
                     {{2, 1}, {3, 1}, {4, 7}, {1, 5}, {5, 2}});
        writeSounds(dir.filePath("spare.snd"), {{1, 0, 0.1},
                                                {2, 0, 0.15},
                                                {11, 0, 0.2},
                                                {3, 0, 0.25},
                                                {3, 1, 0.3},
                                                {4, 0, 0.35},
                                                {1, 0, 0.1},
                                                {2, 0, 0.4},
                                                {10, 0, 0.45},
                                                {20, 0, 0.5}});
        // Not named by the .def: an old state file and a backup in a folder.
        writeFile(dir.filePath("old.cns"), "[Statedef 900]\n");
        QVERIFY(QDir(dir.path()).mkdir("backup"));
        writeFile(dir.filePath("backup/spare-old.sff"), "x");

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("spare.def"), &error));
        QVERIFY2(project, qPrintable(error));
        const OptimizeReport content = mugen.optimizeReport(*project);
        QVERIFY(content.supported);
        QCOMPARE(content.kept.size(), qsizetype(7));
        // 300,0 is drawn by animation 300, which nothing plays: removing the animation is the first step.
        QCOMPARE(
            listed(content),
            (QStringList{"sprite 200,0 @1 [@1 @8]", "sprite 400,0 @3 [@3 @4]", "sprite 400,0 @3",
                         "animation 200 @1 [@1 @8]", "animation 300 @2", "animation 7001 @5",
                         "animation 400 @6 [@6 @9]", "same frames 7000 @4 [7000,0@4 7002,0@7]", "sound 1,0 @0 [@0 @6]",
                         "sound 2,0 @1 [@1 @7]", "sound 2,0 @1", "palette 3,1 @2", "state 300 @52+4 [@52 @0]",
                         "state 310 @56+3 [@56 @4]", "state 1601 @48+4", "controller State -1, off @33+5",
                         "command unused_cmd @4+5", "file backup/spare-old.sff", "file old.cns"}));
        QCOMPARE(noteOf(content, "sprite 400,0 @3"),
                 QStringLiteral("No animation shows it, and the code doesn't name it."));
        QCOMPARE(noteOf(content, "sprite 400,0 @3 [@3 @4]"),
                 QStringLiteral("Sprite 400,0 comes twice, and the engine shows the first one."));
        QCOMPARE(copiesOf(content, "sprite 400,0 @3 [@3 @4]"),
                 (QStringList{"The engine shows this one", "Same as the first"}));
        QCOMPARE(copiesOf(content, "sprite 200,0 @1 [@1 @8]"),
                 (QStringList{"The engine shows this one", "Other picture, same size"}));
        QCOMPARE(copiesOf(content, "animation 200 @1 [@1 @8]"),
                 (QStringList{"The engine plays this one", "Same as the first"}));
        QCOMPARE(copiesOf(content, "animation 400 @6 [@6 @9]"),
                 (QStringList{"The engine plays this one", "Lines that differ: 1"}));
        QCOMPARE(copiesOf(content, "sound 1,0 @0 [@0 @6]"),
                 (QStringList{"The engine plays this one", "Same as the first"}));
        QCOMPARE(copiesOf(content, "sound 2,0 @1 [@1 @7]"), (QStringList{"The engine plays this one", "Other sound"}));
        QCOMPARE(noteOf(content, "state 300 @52+4 [@52 @0]"),
                 QStringLiteral("[Statedef 300] comes twice, and the engine runs the first one."));
        QCOMPARE(copiesOf(content, "state 300 @52+4 [@52 @0]"),
                 (QStringList{"The engine runs this one", "Lines that differ: 1"}));
        QCOMPARE(copiesOf(content, "state 310 @56+3 [@56 @4]"),
                 (QStringList{"The engine runs this one", "Same as the first"}));
        QCOMPARE(noteOf(content, "state 1601 @48+4"), QStringLiteral("Nothing in the code goes to this state."));
        QCOMPARE(noteOf(content, "command unused_cmd @4+5"), QStringLiteral("No trigger checks this command."));
        QCOMPARE(noteOf(content, "palette 3,1 @2"), QStringLiteral("No sprite uses it, and no RemapPal names it."));
        QCOMPARE(noteOf(content, "controller State -1, off @33+5"),
                 QStringLiteral("This ChangeState can never run, because triggerall = 0 is never true."));
        // 200 and 400 have the same frames too, but they come twice, so they wait until one copy of each is left.
        QCOMPARE(noteOf(content, "same frames 7000 @4 [7000,0@4 7002,0@7]"),
                 QStringLiteral("Animations 7000 and 7002 have the same frames."));

        const QStringList all = listed(content);
        const OptimizeItem& copy = content.items.at(all.indexOf("state 300 @52+4 [@52 @0]"));
        QCOMPARE(copy.copies.at(0).filePath, dir.filePath("spare.cns"));
        QCOMPARE(copy.copies.at(1).filePath, dir.filePath("more.cns"));
        QCOMPARE(copy.copies.at(0).length, 4);
        QCOMPARE(content.items.at(all.indexOf("state 1601 @48+4")).index, 49); // the header, below its comment
        QVERIFY(content.items.at(all.indexOf("same frames 7000 @4 [7000,0@4 7002,0@7]")).canApply());
    }

    // M.U.G.E.N reads st, then st0 to st9 by number, then the commands, and keeps the first [Statedef] with a number.
    // The cns file only gives the constants.
    void stateFileOrder()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("o.def"), "[Info]\nname = \"O\"\nmugenversion = 1.0\n[Files]\ncns = o.cns\n"
                                         "st1 = b.cns\nst = a.cns\ncmd = o.cmd\nanim = o.air\npal1 = pal\\p1.act\n"
                                         "[Arcade]\nintro.storyboard = intro.def\n");
        writeFile(dir.filePath("o.cns"), "[Data]\nlife = 1000\n\n[Statedef 300]\ntype = S\nctrl = 0\n");
        writeFile(dir.filePath("a.cns"), "[Statedef 300]\ntype = S\nctrl = 1\n\n"
                                         "[Statedef 400]\ntype = S\n[State 400, 1]\ntype = Null\ntrigger1 = 1\n"
                                         "[Sate 400, 2]\ntype = Null\n[State 400, 3]\ntype = Null\ntrigger1 = 1\n\n"
                                         "[Statedef -1]\n");
        writeFile(dir.filePath("b.cns"), "[Statedef 300]\ntype = A\n");
        writeFile(dir.filePath("o.cmd"),
                  "[Command]\nname = \"x\"\ncommand = x\n\n[Statedef -1]\n"
                  "[State -1, a]\ntype = ChangeState\nvalue = 300\ntriggerall = command = \"x\"\n"
                  "trigger1 = 1\n");
        // 10 and 11 hold boxes only, 12 and 13 the same frame.
        writeFile(dir.filePath("o.air"), "[Begin Action 10]\nClsn2Default: 1\n Clsn2[0] = 0,0,1,1\n\n"
                                         "[Begin Action 11]\nClsn2Default: 1\n Clsn2[0] = 0,0,1,1\n\n"
                                         "[Begin Action 12]\n1,0, 0,0, 5\n\n[Begin Action 13]\n1,0, 0,0, 5\n");
        writeFile(dir.filePath("intro.def"), "[SceneDef]\nspr = intro.sff\nsnd = intro.snd\n");
        writeFile(dir.filePath("intro.sff"), "x");
        writeFile(dir.filePath("intro.snd"), "x");
        QVERIFY(QDir(dir.path()).mkdir("pal"));
        writeFile(dir.filePath("pal/p1.act"), "x");

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("o.def"), &error));
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(mugen.ownStateFiles(*project),
                 (QStringList{dir.filePath("a.cns"), dir.filePath("b.cns"), dir.filePath("o.cmd")}));
        const OptimizeReport content = mugen.optimizeReport(*project);
        QCOMPARE(listed(content), (QStringList{"same frames 12 @2 [12,0@2 13,0@3]", "state 300 @0+4 [@0 @0]"}));
        QCOMPARE(copiesOf(content, "state 300 @0+4 [@0 @0]"),
                 (QStringList{"The engine runs this one", "Lines that differ: 2"}));
        QCOMPARE(content.items.at(1).copies.at(1).filePath, dir.filePath("b.cns"));
    }

    void duplicateSpriteChecks()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("d.def"),
                  "[Info]\nname = \"D\"\nmugenversion = 1.0\n[Files]\ncns = d.cns\nst = d.cns\nsprite = d.sff\n");
        writeFile(dir.filePath("d.cns"), "[Data]\nlife = 1000\n");
        writeSprites(dir.filePath("d.sff"),
                     {{0, 0, 1},
                      {0, 0, 1, 5, 6},
                      {1, 0, 1},
                      {1, 0, 1, 0, 0, 1},
                      {2, 0, 1},
                      {2, 0, 2},
                      {3, 0, 1},
                      {3, 0, 1, 0, 0, 0, 3},
                      {4, 0, 1},
                      {4, 0, 1, 7, 0, 1}},
                     {{2, 1}});
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("d.def"), &error));
        QVERIFY2(project, qPrintable(error));
        const OptimizeReport content = mugen.optimizeReport(*project);
        QCOMPARE(copiesOf(content, "sprite 0,0 @0 [@0 @1]"),
                 (QStringList{"The engine shows this one", "Same picture, other axis 5,6"}));
        QCOMPARE(copiesOf(content, "sprite 1,0 @2 [@2 @3]"),
                 (QStringList{"The engine shows this one", "Same picture, other palette 2,1"}));
        QCOMPARE(copiesOf(content, "sprite 2,0 @4 [@4 @5]"),
                 (QStringList{"The engine shows this one", "Other picture, same size"}));
        QCOMPARE(copiesOf(content, "sprite 3,0 @6 [@6 @7]"),
                 (QStringList{"The engine shows this one", "Other picture, 3 x 3"}));
        QCOMPARE(copiesOf(content, "sprite 4,0 @8 [@8 @9]"),
                 (QStringList{"The engine shows this one", "Same picture, other axis 7,0 and palette 2,1"}));
    }

    void storageChecks()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("store.def"),
                  "[Info]\nname = \"Store\"\nmugenversion = 1.0\n[Files]\ncns = store.cns\n"
                  "st = store.cns\nsprite = store.sff\nanim = store.air\nsound = store.snd\n");
        const QByteArray cns = "[Data]\nlife = 1000\n\n[Statedef 100]\ntype = S\nanim = 200\n"
                               "[State 100, 1]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 1, 0\n"
                               "[State 100, 2]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 2, 0\n"
                               "[State 100, 3]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 3, 0\n"
                               "[State 100, 4]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 201\n"
                               "[State 100, 5]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 202\n"
                               "[State 100, 6]\ntype = RemapPal\ntrigger1 = 1\nsource = 4,1\ndest = 1,1\n"
                               "\n;[State 100, 7]\n;type = Null\n;trigger1 = 1\n";
        writeFile(dir.filePath("store.cns"), cns);
        writeFile(dir.filePath("store.air"), "[Begin Action 0]\n0,0, 0,0, 5\n\n"
                                             "[Begin Action 200]\nClsn2: 1\n Clsn2[0] = 0,0,1,1\n10,0, 0,0, 5\n"
                                             "Clsn2: 1\n Clsn2[0] = 0,0,1,1\n11,0, 0,0, 5\n\n"
                                             "[Begin Action 201]\n20,0, 0,0, 5\n30,0, 0,0, 5\n40,0, 0,0, 5\n\n"
                                             "[Begin Action 202]\n50,0, 0,0, 5\n\n"
                                             "; Old\n;[Begin Action 44]\n;0,0, 0,0, 3\n");
        // Palettes 2,1, 3,1 and 4,1 have the same colors. RemapPal names 4,1, and group 1 is the character's.
        SpriteDocument doc;
        for (const auto& [group, number] : QList<std::pair<int, int>>{{1, 1}, {2, 1}, {3, 1}, {4, 1}})
            doc.palettes() << SpriteDocument::makePalette(group, number, Formats::grayscalePalette(256));
        const auto add = [&doc](int group, int number, int size, std::vector<std::uint8_t> pixels, int palette) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(group);
            entry.header.number = std::uint16_t(number);
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(size, size, std::move(pixels)));
            entry.palette = doc.palettes()[palette];
            doc.sprites() << entry;
        };
        add(0, 0, 2, std::vector<std::uint8_t>(4, 1), 0);
        add(10, 0, 2, std::vector<std::uint8_t>(4, 2), 0);
        add(11, 0, 2, std::vector<std::uint8_t>(4, 2), 0); // 10,0's picture again
        add(20, 0, 2, std::vector<std::uint8_t>(4, 3), 1);
        add(30, 0, 2, std::vector<std::uint8_t>(4, 4), 2);
        add(40, 0, 2, std::vector<std::uint8_t>(4, 5), 3);
        add(50, 0, 4, {0, 0, 0, 0, 0, 6, 6, 0, 0, 6, 6, 0, 0, 0, 0, 0}, 0); // a transparent border
        QVERIFY(doc.toSff().save(dir.filePath("store.sff").toStdWString()).ok());
        writeSounds(dir.filePath("store.snd"), {{1, 0, 0.1, 2}, {2, 0, 0.2}, {3, 0, 0.2}, {11, 0, 0.4}});

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("store.def"), &error));
        QVERIFY2(project, qPrintable(error));
        const OptimizeReport content = mugen.optimizeReport(*project);
        const int commented = int(QString::fromLatin1(cns).split(QLatin1Char('\n')).indexOf(";[State 100, 7]"));
        QCOMPARE(listed(content), (QStringList{"shared 11,0 @2 (second of @1)", "border 50,0 @6 2x2",
                                               "commented animation 44", "repeated boxes 200", "mono 1,0 @0",
                                               "same sound 2,0 @1 [2,0@1 3,0@2]", "same colors 2,1 @1 [2,1@1 3,1@2]",
                                               QStringLiteral("commented code [State 100, 7] @%1+3").arg(commented)}));
        QCOMPARE(noteOf(content, "border 50,0 @6 2x2"),
                 QStringLiteral(
                     "It has an empty border. Cropped, 4 x 4 becomes 2 x 2, and the sprite stays in the same place."));
        QCOMPARE(noteOf(content, "mono 1,0 @0"),
                 QStringLiteral("Both channels are the same. In mono it sounds the same and takes half the space."));
        QCOMPARE(noteOf(content, "same colors 2,1 @1 [2,1@1 3,1@2]"),
                 QStringLiteral("Palettes 2,1 and 3,1 have the same colors."));
        QCOMPARE(copiesOf(content, "same colors 2,1 @1 [2,1@1 3,1@2]"), (QStringList{"Sprites: 1", "Sprites: 1"}));
        QCOMPARE(noteOf(content, "repeated boxes 200"),
                 QStringLiteral("Frames 1 to 2 repeat the same Clsn2 boxes. One Clsn2Default can hold them."));
        for (const OptimizeItem& item : content.items)
            QVERIFY2(item.saves > 0, qPrintable(item.note));
        // The code plays each sound by a plain number, so they can merge.
        QCOMPARE(copiesOf(content, "same sound 2,0 @1 [2,0@1 3,0@2]"),
                 (QStringList{"Places in the code: 1", "Places in the code: 1"}));
        QVERIFY(content.items.at(5).canApply());
        QCOMPARE(content.items.at(1).area, QRect(1, 1, 2, 2));
    }

    // A picture stored twice gets one border item, and a picture a portrait shows gets none.
    void portraitBorders()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("p.def"), "[Info]\nname = \"P\"\nmugenversion = 1.0\n[Files]\ncns = p.cns\n"
                                         "sprite = p.sff\nanim = p.air\n");
        writeFile(dir.filePath("p.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("p.air"), "[Begin Action 0]\n60,0, 0,0, 5\n70,0, 0,0, 5\n71,0, 0,0, 5\n");
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        const std::vector<std::uint8_t> bordered{0, 0, 0, 0, 0, 6, 6, 0, 0, 6, 6, 0, 0, 0, 0, 0};
        for (const auto& [group, number, size] :
             QList<std::tuple<int, int, int>>{{0, 0, 2}, {9000, 1, 4}, {60, 0, 4}, {70, 0, 4}, {71, 0, 4}}) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(group);
            entry.header.number = std::uint16_t(number);
            entry.pixels = SpriteDocument::makePixels(
                Formats::Image::indexed(size, size, size == 4 ? bordered : std::vector<std::uint8_t>(4, 1)));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        doc.sprites()[3].pixels = SpriteDocument::makePixels(
            Formats::Image::indexed(4, 4, std::vector<std::uint8_t>{0, 0, 0, 0, 0, 7, 7, 0, 0, 7, 7, 0, 0, 0, 0, 0}));
        doc.sprites()[4].pixels = SpriteDocument::makePixels(
            Formats::Image::indexed(4, 4, std::vector<std::uint8_t>{0, 0, 0, 0, 0, 7, 7, 0, 0, 7, 7, 0, 0, 0, 0, 0}));
        QVERIFY(doc.toSff().save(dir.filePath("p.sff").toStdWString()).ok());

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("p.def"), &error));
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(listed(mugen.optimizeReport(*project)),
                 (QStringList{"shared 60,0 @2 (second of @1)", "shared 71,0 @4 (second of @3)", "border 70,0 @3 2x2"}));
    }

    // A RemapPal whose palette group is worked out could switch to any palette.
    void palettesWithWorkedOutGroups()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("p.def"),
                  "[Info]\nname = \"P\"\nmugenversion = 1.0\n[Files]\ncns = p.cns\nst = p.cns\nsprite = p.sff\n");
        writeFile(dir.filePath("p.cns"), "[Data]\nlife = 1000\n[Statedef 0]\ntype = S\n"
                                         "[State 0, 1]\ntype = RemapPal\ntrigger1 = 1\ndest = var(3), 1\n");
        writeSprites(dir.filePath("p.sff"), {{0, 0, 1}}, {{3, 1}});
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("p.def"), &error));
        QVERIFY2(project, qPrintable(error));
        const OptimizeReport content = mugen.optimizeReport(*project);
        QVERIFY(listed(content).isEmpty());
        QVERIFY(content.kept.last().startsWith(QStringLiteral("Every palette, because a RemapPal")));
    }

    void checksAndCopies()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("chars/m"));
        QVERIFY(QDir(dir.path()).mkpath("chars/m2"));
        const QString m = dir.filePath("chars/m/");
        writeFile(m + "m.def", "[Info]\nname = \"M\"\nmugenversion = 1.0\n[Files]\ncns = m.cns\nst = m.cns\n"
                               "anim = m.air\nsprite = m.sff\n");
        writeFile(m + "m.cns",
                  "[Data]\nlife = 1000\n\n"
                  "[Statedef 190]\ntype = S\n"
                  "[State 190, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 200\n"
                  "[State 190, 2]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 210\n"
                  "[State 190, 3]\ntype = ChangeState\ntrigger1 = 1\nvalue = ifelse(anim = 210, 700, 11)\n"
                  "[State 190, 4]\ntype = ChangeAnim\ntrigger1 = PrevAnim = 220\nvalue = 220\n"
                  "[State 190, 5]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 230\n"
                  "[State 190, 6]\ntype = ChangeAnim\ntrigger1 = 1\nanimplayerno = 2\nvalue = 800\n"
                  "[State 190, 7]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 801\n"
                  "[State 190, 8]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 240\n"
                  "\n"
                  "[Statedef 700]\ntype = S\nctrl = 0\n" // line 39
                  "\n"
                  "[Statedef 700]\ntype = S\n[State 700, 1]\ntype = Null\ntrigger1 = 1\n"
                  "[Sate 700, 2]\ntype = Null\n[State 700, 3]\ntype = Null\ntrigger1 = 1\n"
                  "\n"
                  "[Statedef 700]\ntype = S\nctrl = 1\n");
        // 240 is there twice, so it merges only once one copy is left.
        writeFile(m + "m.air", "[Begin Action 200]\n1,0, 0,0, 5\n\n[Begin Action 210]\n1,0, 0,0, 5\n\n"
                               "[Begin Action 220]\n1,0, 0,0, 5\n\n[Begin Action 230]\n1,0, 0,0, 5\n\n"
                               "[Begin Action 600]\n6,0, 0,0, 5\n\n[Begin Action 800]\n8,0, 0,0, 5\n\n"
                               "[Begin Action 801]\n8,0, 0,0, 5\n\n[Begin Action 600]\n7,0, 0,0, 5\n\n"
                               "[Begin Action 950]\n9,0, 0,0, 5\n\n[Begin Action 960]\n9,1, 0,0, 5\n\n"
                               "[Begin Action 970]\n9,2, 0,0, 5\n\n"
                               "[Begin Action 240]\n1,0, 0,0, 5\n\n"
                               "; the same, with empty fields at the end\n[Begin Action 240]\n1,0, 0,0, 5, ,\n\n"
                               "[Begin Action 980]\n9,3, 0,0, 5\n\n"
                               "[Begin Action 990]\n9,4, 0,0, 5\n\n[Begin Action 991]\n9,5, 0,0, 5\n");
        writeSprites(m + "m.sff", {{0, 0, 1},
                                   {1, 0, 2},
                                   {6, 0, 3},
                                   {7, 0, 4},
                                   {8, 0, 5},
                                   {9, 0, 6},
                                   {9, 1, 7},
                                   {9, 2, 8},
                                   {9, 3, 9},
                                   {9, 4, 10},
                                   {9, 5, 11}});
        // A character whose folder name starts with this one's.
        const QString m2 = dir.filePath("chars/m2/");
        writeFile(m2 + "m2.def", "[Info]\nname = \"M2\"\n[Files]\ncns = m2.cns\nst = m2.cns\nanim = m2.air\n");
        writeFile(m2 + "m2.cns", "[Statedef 300]\ntype = S\n[State 300, 1]\ntype = HitDef\ntrigger1 = 1\n"
                                 "p2stateno = 900\n\n"
                                 "[Statedef 900]\ntype = S\nmovetype = H\nanim = 950\n"
                                 "[State 900, 1]\ntype = Null\ntrigger1 = anim = 960\n"
                                 "[State 900, 2]\ntype = ChangeState\ntrigger1 = time = 9\nvalue = 901\n\n"
                                 // still on the opponent, which plays its own 970
                                 "[Statedef 901]\ntype = S\n"
                                 "[State 901, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 970\n"
                                 // the value above the type, and a check after a comma that isn't a redirection
                                 "[State 901, 3]\nvalue = 990\ntype = ChangeAnim\ntrigger1 = 1\n"
                                 "[State 901, 4]\ntype = Null\ntrigger1 = ifelse(time > 0, anim = 991, 0)\n"
                                 "[State 901, 2]\ntype = ChangeState\ntrigger1 = time = 20\nvalue = 0\n\n"
                                 // its own state 0: the chain ends there, so 980 isn't the opponent's
                                 "[Statedef 0]\ntype = S\n"
                                 "[State 0, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 980\n");
        writeFile(m2 + "m2.air", "[Begin Action 0]\n0,0, 0,0, 5\n");

        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(m + "m.def", &error));
        QVERIFY2(project, qPrintable(error));
        const OptimizeReport content = mugen.optimizeReport(*project);
        const QStringList all = listed(content);
        QCOMPARE(all, (QStringList{"animation 600 @4", "animation 240 @11 [@11 @12]", "animation 980 @13",
                                   "same frames 200 @0 [200,0@0 230,0@3]", "same frames 800 @5 [800,0@5 801,0@6]",
                                   "state 700 @39+4 [@39 @43 @54]"}));
        QCOMPARE(copiesOf(content, "animation 240 @11 [@11 @12]"),
                 (QStringList{"The engine plays this one", "Same as the first"}));
        QCOMPARE(noteOf(content, "animation 600 @4"), QStringLiteral("The code never plays it, so its 2 copies go."));
        QCOMPARE(content.items.at(all.indexOf("animation 600 @4")).saves, 4); // both copies
        QCOMPARE(copiesOf(content, "same frames 800 @5 [800,0@5 801,0@6]"),
                 (QStringList{"must stay: The code plays it with animplayerno, so it may be another player's",
                              "Places in the code: 1"}));
        QCOMPARE(copiesOf(content, "state 700 @39+4 [@39 @43 @54]"),
                 (QStringList{"The engine runs this one",
                              "must stay: Other sections sit between its controllers, so it can't go in one piece",
                              "Lines that differ: 1"}));
        // The third copy can't stay: the engine would run the second one.
        const OptimizeItem& state = content.items.at(all.indexOf("state 700 @39+4 [@39 @43 @54]"));
        QVERIFY(state.canStay(0) && state.canStay(1) && !state.canStay(2));
        QVERIFY(state.canApply());
    }

    // When the code works out an animation it can't follow, what is unused of that kind may still be used.
    void numbersThatCantBeFollowed()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("u.def"), "[Info]\nname = \"U\"\nmugenversion = 1.0\n[Files]\ncns = u.cns\nst = u.cns\n"
                                         "anim = u.air\n");
        writeFile(dir.filePath("u.cns"), "[Data]\nlife = 1000\n\n[Statedef 190]\ntype = S\n"
                                         "[State 190, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 200\n"
                                         "[State 190, 2]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 230\n"
                                         "[State 190, 3]\ntype = ChangeAnim\ntrigger1 = time = 9\nvalue = anim * 2\n");
        writeFile(dir.filePath("u.air"), "[Begin Action 200]\n1,0, 0,0, 5\n\n[Begin Action 201]\n2,0, 0,0, 5\n\n"
                                         "[Begin Action 230]\n1,0, 0,0, 5\n");
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("u.def"), &error));
        QVERIFY2(project, qPrintable(error));
        const OptimizeReport content = mugen.optimizeReport(*project);
        const QStringList all = listed(content);
        QCOMPARE(all, (QStringList{"animation 201 @1", "same frames 200 @0 [200,0@0 230,0@2]"}));
        const QString why =
            QStringLiteral("It may still be a number the code works out, like in u.cns, line 17: anim * 2.");
        for (const OptimizeItem& item : content.items) {
            QCOMPARE(item.caution, why);
            QVERIFY(item.canApply());
            QVERIFY(item.note.endsWith(why));
        }
        QVERIFY(content.kept.last().endsWith(QStringLiteral("u.cns, line 17: anim * 2")));
    }

    // What anim + 10 and StateNo + 1 reach is used; what they don't can still go.
    void countedFromThePlayingOne()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("c.def"), "[Info]\nname = \"C\"\nmugenversion = 1.0\n[Files]\ncns = c.cns\nst = c.cns\n"
                                         "anim = c.air\n");
        writeFile(dir.filePath("c.cns"),
                  "[Data]\nlife = 1000\n\n[Statedef 190]\ntype = S\n"
                  "[State 190, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 200\n"
                  "[State 190, 2]\ntype = ChangeAnim\ntrigger1 = time = 9\nvalue = anim + 10\n"
                  "[State 190, 3]\ntype = ChangeState\ntrigger1 = time = 20\nvalue = 400\n\n"
                  "[Statedef -3]\n"
                  "[State -3, 1]\ntype = ChangeState\ntrigger1 = time = 30\nvalue = stateno + 1\n\n"
                  "[Statedef 400]\ntype = S\n\n[Statedef 401]\ntype = S\n\n"
                  "[Statedef 402]\ntype = S\n\n[Statedef 500]\ntype = S\n");
        writeFile(dir.filePath("c.air"), "[Begin Action 200]\n1,0, 0,0, 5\n\n[Begin Action 210]\n2,0, 0,0, 5\n\n"
                                         "[Begin Action 220]\n3,0, 0,0, 5\n\n[Begin Action 300]\n4,0, 0,0, 5\n");
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("c.def"), &error));
        QVERIFY2(project, qPrintable(error));
        const OptimizeReport content = mugen.optimizeReport(*project);
        QCOMPARE(listed(content), (QStringList{"animation 300 @3", "state 500 @33+3"}));
        for (const OptimizeItem& item : content.items)
            QVERIFY(item.canApply());
    }

    void keptByTheUser()
    {
        using Kind = OptimizeItem::Kind;
        QTemporaryDir dir;
        writeFile(dir.filePath("k.def"), "[Info]\nname = \"K\"\nmugenversion = 1.0\n[Files]\ncns = k.cns\nst = k.cns\n"
                                         "anim = k.air\nsprite = k.sff\nsound = k.snd\n");
        writeFile(dir.filePath("k.cns"), "[Data]\nlife = 1000\n\n[Statedef 190]\ntype = S\n"
                                         "[State 190, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 200\n"
                                         "[State 190, 2]\ntype = ChangeAnim\ntrigger1 = time = 9\nvalue = anim + 10\n"
                                         "[State 190, 3]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 1, 0\n\n"
                                         "[Statedef 600]\ntype = S\n\n[Statedef 601]\ntype = S\n");
        writeFile(dir.filePath("k.air"), "[Begin Action 200]\n1,0, 0,0, 5\n\n[Begin Action 300]\n1,0, 0,0, 5\n\n"
                                         "[Begin Action 9020]\n20,0, 0,0, 5\n\n"
                                         "[Begin Action 9021]\n20,0, 0,0, 5\n21,0, 0,0, 5\n\n"
                                         "[Begin Action 9030]\n30,0, 0,0, 5\n");
        writeSprites(dir.filePath("k.sff"), {{1, 0, 1}, {20, 0, 2}, {21, 0, 3}, {30, 0, 4}, {40, 0, 5}, {50, 0, 6}});
        writeSounds(dir.filePath("k.snd"), {{1, 0, 0.1}, {2, 0, 0.2}, {3, 0, 0.3}});
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("k.def"), &error));
        QVERIFY2(project, qPrintable(error));

        const OptimizeReport all = mugen.optimizeReport(*project);
        QCOMPARE(listed(all), (QStringList{"sprite 40,0 @4", "sprite 50,0 @5", "animation 300 @1", "animation 9020 @2",
                                           "animation 9021 @3", "animation 9030 @4", "sound 2,0 @1", "sound 3,0 @2",
                                           "state 600 @18+3", "state 601 @21+3"}));
        QCOMPARE(all.items.at(4).freed.size(), 2);

        const QList<OptimizeKept> kept{{Kind::Animation, 300, 0}, {Kind::Animation, 9020, 0}, {Kind::Sprite, 21, 0},
                                       {Kind::Sprite, 40, 0},     {Kind::Sound, 2, 0},        {Kind::State, 600, 0}};
        const OptimizeReport content = mugen.optimizeReport(*project, OptimizeOptions{kept});
        QCOMPARE(listed(content),
                 (QStringList{"sprite 50,0 @5", "animation 9021 @3", "same frames 200 @0 [200,0@0 300,0@1]",
                              "sound 3,0 @2", "state 601 @21+3"}));
        // 9020 shows 20,0 and the user keeps 21,0, so neither goes with 9021.
        QVERIFY(content.items.at(1).freed.isEmpty());
        QCOMPARE(copiesOf(content, "same frames 200 @0 [200,0@0 300,0@1]").last(),
                 QStringLiteral("must stay: You chose to always keep it"));
    }

    // A file of the folder, an edit in an open file, what the user keeps or `fresh` makes it search again.
    void reportsGivenAgain()
    {
        using Kind = OptimizeItem::Kind;
        QTemporaryDir dir;
        writeFile(dir.filePath("r.def"), "[Info]\nname = \"R\"\nmugenversion = 1.0\n[Files]\ncns = r.cns\nst = r.cns\n"
                                         "anim = r.air\n");
        writeFile(dir.filePath("r.cns"), "[Data]\nlife = 1000\n\n[Statedef 190]\ntype = S\n"
                                         "[State 190, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 200\n");
        writeFile(dir.filePath("r.air"), "[Begin Action 200]\n1,0, 0,0, 5\n\n[Begin Action 300]\n2,0, 0,0, 5\n");
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("r.def"), &error));
        QVERIFY2(project, qPrintable(error));
        const auto report = [&mugen, &project](OptimizeOptions options, int* lastStep = nullptr) {
            OptimizeProgress progress;
            options.progress = &progress;
            const OptimizeReport out = mugen.optimizeReport(*project, options);
            if (lastStep)
                *lastStep = progress.step;
            return out;
        };
        int step = 0;
        QCOMPARE(listed(report({}, &step)), QStringList{"animation 300 @1"});
        QCOMPARE(step, 6);
        QCOMPARE(listed(report({}, &step)), QStringList{"animation 300 @1"});
        QCOMPARE(step, 1); // given again after looking at what changed
        report(OptimizeOptions{{}, true}, &step);
        QCOMPARE(step, 6);

        writeFile(dir.filePath("r.air"), "[Begin Action 200]\n1,0, 0,0, 5\n\n[Begin Action 300]\n2,0, 0,0, 5\n\n"
                                         "[Begin Action 400]\n3,0, 0,0, 5\n");
        QCOMPARE(listed(report({})), (QStringList{"animation 300 @1", "animation 400 @2"}));
        CodeFile* air = project->codeFile(dir.filePath("r.air"), EditorId::Animations);
        QVERIFY(air);
        // An open file counts by what the editor holds, which needn't be what's on disk.
        QCOMPARE(listed(report({}, &step)), (QStringList{"animation 300 @1", "animation 400 @2"}));
        QCOMPARE(step, 6);
        QCOMPARE(listed(report({}, &step)), (QStringList{"animation 300 @1", "animation 400 @2"}));
        QCOMPARE(step, 1);
        QTextCursor end(air->document());
        end.movePosition(QTextCursor::End);
        end.insertText("\n[Begin Action 500]\n4,0, 0,0, 5\n");
        QCOMPARE(listed(report({})), (QStringList{"animation 300 @1", "animation 400 @2", "animation 500 @3"}));
        QCOMPARE(listed(report(OptimizeOptions{{{Kind::Animation, 300, 0}}})),
                 (QStringList{"animation 400 @2", "animation 500 @3"}));
        writeFile(dir.filePath("old.cns"), "[Statedef 1]\n");
        QVERIFY(listed(report({})).contains(QStringLiteral("file old.cns")));

        OptimizeProgress canceled;
        canceled.canceled = true;
        const OptimizeReport stopped = mugen.optimizeReport(*project, OptimizeOptions{{}, true, &canceled});
        QVERIFY(stopped.canceled);
        QVERIFY(stopped.items.isEmpty());
        QVERIFY(listed(report({})).contains(QStringLiteral("file old.cns")));
    }

    void fileListsCount()
    {
        QTemporaryDir dir;
        const auto def = [&dir](const char* air) {
            writeFile(dir.filePath("f.def"),
                      QByteArray("[Info]\nname = \"F\"\nmugenversion = 1.0\n[Files]\ncns = f.cns\n"
                                 "st = f.cns\nanim = ") +
                          air + "\n");
        };
        def("a.air");
        writeFile(dir.filePath("f.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("a.air"), "[Begin Action 300]\n1,0, 0,0, 5\n");
        writeFile(dir.filePath("b.air"), "[Begin Action 400]\n1,0, 0,0, 5\n");
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("f.def"), &error));
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(listed(mugen.optimizeReport(*project)).filter("animation"), QStringList{"animation 300 @0"});
        def("b.air");
        // Still the a.air of the open project, now with the new .def on disk.
        QCOMPARE(listed(mugen.optimizeReport(*project)).filter("animation"), QStringList{"animation 300 @0"});
        project.reset(mugen.openProject(dir.filePath("f.def"), &error));
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(listed(mugen.optimizeReport(*project)).filter("animation"), QStringList{"animation 400 @0"});
    }

    void otherCharactersReadAgain()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("chars/a"));
        QVERIFY(QDir(dir.path()).mkpath("chars/b"));
        const QString a = dir.filePath("chars/a/");
        writeFile(a + "a.def",
                  "[Info]\nname = \"A\"\nmugenversion = 1.0\n[Files]\ncns = a.cns\nst = a.cns\nanim = a.air\n");
        writeFile(a + "a.cns", "[Data]\nlife = 1000\n");
        writeFile(a + "a.air", "[Begin Action 300]\n1,0, 0,0, 5\n\n[Begin Action 310]\n2,0, 0,0, 5\n");
        const QString b = dir.filePath("chars/b/");
        writeFile(b + "b.def", "[Info]\nname = \"B\"\n[Files]\ncns = b.cns\nst = b.cns\nanim = b.air\n");
        const auto customState = [&b](int animation, const char* more) {
            writeFile(b + "b.cns", QByteArray("[Statedef 200]\ntype = S\n[State 200, 1]\ntype = HitDef\ntrigger1 = 1\n"
                                              "p2stateno = 900\n\n[Statedef 900]\ntype = S\nmovetype = H\nanim = ") +
                                       QByteArray::number(animation) + more + "\n");
        };
        customState(300, "");
        writeFile(b + "b.air", "[Begin Action 0]\n0,0, 0,0, 5\n");
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(a + "a.def", &error));
        QVERIFY2(project, qPrintable(error));
        QCOMPARE(listed(mugen.optimizeReport(*project)), QStringList{"animation 310 @1"});
        customState(310, " ; now this one");
        QCOMPARE(listed(mugen.optimizeReport(*project)), QStringList{"animation 300 @0"});
    }

    void groupsThatChangeNothing()
    {
        OptimizeItem item;
        item.kind = OptimizeItem::Kind::SameFrames;
        OptimizeCopy kept;
        kept.mustStay = QStringLiteral("x");
        item.copies << kept << OptimizeCopy();
        QVERIFY(item.canApply());
        item.stays = 1; // the only copy that could go
        QVERIFY(!item.canApply());
        item.kind = OptimizeItem::Kind::Sprite;
        item.stays = 0;
        QVERIFY(item.canApply());
        QVERIFY(!item.canStay(1));
    }

    void stage()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("yard.def"), "[Info]\nname = \"Yard\"\n[Camera]\nstartx = 0\n[BGdef]\nspr = yard.sff\n"
                                            "[BG a]\ntype = normal\nspriteno = 1, 0\n"
                                            "[BG b]\ntype = anim\nactionno = 10\n"
                                            "[BGCtrlDef b]\nctrlid = 1\n"
                                            "[BGCtrl swap]\ntype = Anim\ntime = 60\nvalue = 12\n"
                                            "[Begin Action 10]\n2,0, 0,0, 5\n\n[Begin Action 11]\n3,0, 0,0, 5\n\n"
                                            "[Begin Action 12]\n2,0, 0,0, 5\n");
        writeSprites(dir.filePath("yard.sff"), {{1, 0, 1}, {2, 0, 2}, {3, 0, 3}, {4, 0, 4}, {9000, 0, 5}});
        Mugen::MugenEngine mugen;
        QString error;
        std::unique_ptr<Project> project(mugen.openProject(dir.filePath("yard.def"), &error));
        QVERIFY2(project, qPrintable(error));
        const OptimizeReport content = mugen.optimizeReport(*project);
        QVERIFY(content.supported);
        // A screenpack can show the stage's sprites in group 9000.
        QCOMPARE(content.kept.size(), qsizetype(1));
        QCOMPARE(listed(content),
                 (QStringList{"sprite 4,0 @3", "animation 11 @1", "same frames 10 @0 [10,0@0 12,0@2]"}));
    }
};

QTEST_MAIN(OptimizeReportTest)
#include "OptimizeReportTest.moc"
