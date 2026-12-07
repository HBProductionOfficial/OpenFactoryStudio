#include "GuiTestSupport.h"
#include "core/actions/ActionRegistry.h"
#include "core/editors/EditorInfo.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/settings/KeptItems.h"
#include "core/sounds/SoundDocument.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/SpriteFile.h"
#include "core/widgets/GraphicsView.h"
#include "core/widgets/PaletteWidget.h"
#include "core/widgets/WaveformView.h"
#include "formats/snd/SndDocument.h"
#include "formats/wav/WavFile.h"
#include "shell/MainWindow.h"
#include "shell/ProjectView.h"
#include "shell/SoundPage.h"
#include "shell/dialogs/AnimationPlayer.h"
#include "shell/dialogs/LinkIdenticalDialog.h"
#include "shell/dialogs/OptimizeAnimationsDialog.h"
#include "shell/dialogs/OptimizeProjectDialog.h"

#include <QAction>
#include <QCheckBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QToolButton>
#include <QTreeWidget>
#include <QUndoStack>

#include <functional>

using namespace OFS;
using namespace OFS::GuiTest;

namespace {

struct Sprite
{
    int group;
    int number;
    std::uint8_t shade;
    int axisX = 0;
    int axisY = 0;
    int palette = 0; // its place among the palettes
};

// Every palette has the same colors as the first, 1,1.
void writeSprites(const QString& path, const QList<Sprite>& sprites, const QList<std::pair<int, int>>& more = {})
{
    SpriteDocument doc;
    doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
    for (const auto& [group, number] : more)
        doc.palettes() << SpriteDocument::makePalette(group, number, Formats::grayscalePalette(256));
    for (const Sprite& sprite : sprites) {
        SpriteEntry entry;
        entry.header.group = std::uint16_t(sprite.group);
        entry.header.number = std::uint16_t(sprite.number);
        entry.header.axisX = std::int16_t(sprite.axisX);
        entry.header.axisY = std::int16_t(sprite.axisY);
        entry.pixels =
            SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, sprite.shade)));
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

int channelsOf(const SoundFile& file, int index)
{
    const auto decoded = SoundEdits::decode(file.document().sounds().at(index));
    return decoded ? int(decoded.value().buffer.channels()) : 0;
}

QStringList rowsOf(const QTreeWidget* tree)
{
    QStringList rows;
    const std::function<void(const QTreeWidgetItem*, int)> add = [&rows, &add](const QTreeWidgetItem* row, int depth) {
        rows << QString(depth * 2, QLatin1Char(' ')) + row->text(0);
        for (int i = 0; i < row->childCount(); ++i)
            add(row->child(i), depth + 1);
    };
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        add(tree->topLevelItem(i), 0);
    return rows;
}

QStringList changesOf(const QTreeWidget* tree)
{
    QStringList out;
    for (int a = 0; a < tree->topLevelItemCount(); ++a) {
        for (int c = 0; c < tree->topLevelItem(a)->childCount(); ++c) {
            const QTreeWidgetItem* check = tree->topLevelItem(a)->child(c);
            for (int r = 0; r < check->childCount(); ++r)
                out << check->child(r)->text(0) + QStringLiteral(": ") + check->child(r)->text(3);
        }
    }
    return out;
}

// Only checks that found something have a row.
QTreeWidgetItem* itemRow(const QTreeWidget* tree, int area, int check, int item = 0)
{
    return tree->topLevelItem(area)->child(check)->child(item);
}

} // namespace

class CleanupToolsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { m_context = makeContext(); }

    void cleanupTestCase() { delete m_context; }

    void linkIdenticalSprites()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("p.def"),
                  "[Info]\nname = \"P\"\nmugenversion = 1.0\n[Files]\ncns = p.cns\nsprite = p.sff\n");
        writeFile(dir.filePath("p.cns"), "[Data]\nlife = 1000\n");
        // 3,0 has the picture of 1,0 at another axis.
        writeSprites(dir.filePath("p.sff"), {{0, 0, 1}, {1, 0, 2}, {2, 0, 1}, {3, 0, 2, 4, 5}, {4, 0, 3}});
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("p.def")));
        m_context->actions().action("editor_spr")->trigger();
        auto* file = qobject_cast<SpriteFile*>(window.currentProjectView()->project()->file(dir.filePath("p.sff")));
        QVERIFY(file);

        QStringList groups;
        QStringList checks;
        bool boldAxis = false;
        whenModal<LinkIdenticalDialog>([&](LinkIdenticalDialog* dialog) {
            auto* tree = dialog->findChild<QTreeWidget*>("linkGroups");
            for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                groups << tree->topLevelItem(i)->text(0);
                checks << tree->topLevelItem(i)->text(4);
            }
            boldAxis = tree->topLevelItem(1)->child(1)->font(2).bold();
            QVERIFY(!dialog->findChild<QLabel*>("linkPicture")->pixmap().isNull());
            tree->topLevelItem(1)->setCheckState(0, Qt::Unchecked);
            dialog->findChild<QPushButton*>("linkChecked")->click();
        });
        m_context->actions().action("spr_link_identical")->trigger();
        QCOMPARE(groups, (QStringList{"0,0 and 1 more", "1,0 and 1 more"}));
        QCOMPARE(checks, (QStringList{"Same axis and palette.", "Other axes: each sprite keeps its own."}));
        QVERIFY(boldAxis);
        QCOMPARE(file->document().linkedSprites(0), (QList<int>{0, 2}));
        QCOMPARE(file->document().linkedSprites(1), (QList<int>{1}));

        // Linked, 3,0 keeps its own axis.
        whenModal<LinkIdenticalDialog>(
            [](LinkIdenticalDialog* dialog) { dialog->findChild<QPushButton*>("linkChecked")->click(); });
        m_context->actions().action("spr_link_identical")->trigger();
        QCOMPARE(file->document().linkedSprites(1), (QList<int>{1, 3}));
        QCOMPARE(file->document().sprites()[3].header.axisX, std::int16_t(4));

        QStringList texts;
        answerBoxes({QMessageBox::Ok}, &texts);
        m_context->actions().action("spr_link_identical")->trigger();
        QTRY_COMPARE(texts.size(), qsizetype(1));
        QCOMPARE(texts.last(), QStringLiteral("Every picture is stored once already."));

        file->undoStack()->undo();
        file->undoStack()->undo();
        QCOMPARE(file->document().linkedSprites(0), (QList<int>{0}));
        QVERIFY(!file->isModified());
    }

    void optimizeProject()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("spare.def"),
                  "[Info]\nname = \"Spare\"\nmugenversion = 1.0\n[Files]\ncns = spare.cns\n"
                  "st = spare.cns\nst1 = more.cns\nsprite = spare.sff\nanim = spare.air\nsound = spare.snd\n");
        writeFile(dir.filePath("spare.cns"), "[Data]\nlife = 1000\n\n[Statedef 200]\ntype = S\nanim = 200\n"
                                             "[State 200, 1]\ntype = PlaySnd\ntrigger1 = time = 0\nvalue = 1, 0\n"
                                             "[State 200, 2]\ntype = Null\ntriggerall = 0\ntrigger1 = 1\n");
        // A second [Statedef 200], which the engine never runs.
        writeFile(dir.filePath("more.cns"), "[Statedef 200]\ntype = S\nanim = 210\n");
        writeFile(dir.filePath("spare.air"), "[Begin Action 0]\n0,0, 0,0, 5\n\n[Begin Action 200]\n200,0, 0,0, "
                                             "5\n\n[Begin Action 300]\n300,0, 0,0, 5\n");
        writeSprites(dir.filePath("spare.sff"), {{0, 0, 1}, {200, 0, 2}, {300, 0, 3}, {400, 0, 4}});
        writeSounds(dir.filePath("spare.snd"), {{1, 0, 0.1}, {2, 0, 0.2}});
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("spare.def")));
        ProjectView* view = window.currentProjectView();
        Project* project = view->project();

        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        QVERIFY(dialog->isVisible());
        QCOMPARE(dialog->report().items.size(), qsizetype(6));
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        QVERIFY(tree);
        QCOMPARE(rowsOf(tree), (QStringList{"Sprites (1)", "  Unused (1)", "    400,0", "Animations (1)",
                                            "  Unused (1)", "    300", "Sounds (1)", "  Unused (1)", "    2,0",
                                            "Palettes (0)", "Code (3)", "  States nothing goes to (1)", "    200",
                                            "  States used more than once (1)", "    200 (copies: 2)",
                                            "  Controllers that never run (1)", "    State 200, 2", "Files (0)"}));
        QVERIFY(!(tree->topLevelItem(3)->flags() & Qt::ItemIsUserCheckable));
        QVERIFY(tree->topLevelItem(4)->flags() & Qt::ItemIsUserCheckable);

        auto* check = dialog->findChild<QLabel*>("optimizeCheck");
        QVERIFY(check);
        QTreeWidgetItem* copies = itemRow(tree, 4, 1);
        QCOMPARE(copies->text(1), QStringLiteral("spare.cns"));
        QCOMPARE(copies->text(2), QStringLiteral("3 lines")); // the copy that goes
        tree->setCurrentItem(copies);
        QCOMPARE(check->text(),
                 QStringLiteral("Reason: [Statedef 200] comes twice, and the engine runs the first one."));
        auto* first = dialog->findChild<QPlainTextEdit*>("optimizeText0");
        auto* second = dialog->findChild<QPlainTextEdit*>("optimizeText1");
        QVERIFY(first && second);
        QVERIFY(first->toPlainText().startsWith(QStringLiteral("[Statedef 200]\ntype = S\nanim = 200\n")));
        QCOMPARE(second->toPlainText(), QStringLiteral("[Statedef 200]\ntype = S\nanim = 210"));
        QCOMPARE(second->extraSelections().size(), 1);
        QCOMPARE(second->extraSelections().first().cursor.block().text(), QStringLiteral("anim = 210"));
        QCOMPARE(dialog->findChild<QLabel*>("optimizeInfo1")->text(), QStringLiteral("<b>Lines that differ: 9</b>"));
        QVERIFY(dialog->findChild<QRadioButton*>("optimizeStays0")->isChecked());
        QCOMPARE(dialog->findChild<QLabel*>("optimizeCardTitle1")->text(), QStringLiteral("more.cns, line 1 (goes)"));
        tree->setCurrentItem(itemRow(tree, 4, 0));
        QCOMPARE(check->text(), QStringLiteral("Reason: Nothing in the code goes to this state."));
        QVERIFY(!dialog->findChild<QRadioButton*>("optimizeStays0"));
        tree->setCurrentItem(itemRow(tree, 0, 0));
        QVERIFY(dialog->findChild<GraphicsView*>("optimizeSprite0"));
        QCOMPARE(dialog->findChild<QLabel*>("optimizeInfo0")->text(), QString());
        tree->setCurrentItem(itemRow(tree, 1, 0));
        auto* player = dialog->findChild<AnimationPlayer*>("optimizePlayer0");
        QVERIFY(player && player->isVisible());
        QCOMPARE(player->animation().number, 300);
        auto* withSprites = dialog->findChild<QCheckBox*>("optimizeWithSprites");
        QVERIFY(withSprites && withSprites->isVisible() && withSprites->isChecked());
        QCOMPARE(withSprites->text(), QStringLiteral("Also remove its sprites: 1"));
        tree->setCurrentItem(itemRow(tree, 2, 0));
        QVERIFY(dialog->findChild<WaveformView*>("optimizeWave0"));
        auto* play = dialog->findChild<QToolButton*>("optimizePlay0");
        QVERIFY(play);
        play->click();

        Q_EMIT tree->itemDoubleClicked(itemRow(tree, 2, 0), 0);
        QCOMPARE(view->currentEditor(), EditorId::Sounds);
        auto* sounds = qobject_cast<SoundPage*>(view->fileTabs(EditorId::Sounds)->currentWidget());
        QVERIFY(sounds);
        QCOMPARE(sounds->current(), 1);

        // When a file changes after the search, the places in the list may be other items, so nothing changes.
        SpriteFile* spriteFile = project->spriteFile(dir.filePath("spare.sff"), EditorId::Sprites);
        QVERIFY(spriteFile);
        SpriteDocument moved = spriteFile->document();
        moved.sprites().move(3, 0);
        spriteFile->apply(QStringLiteral("Move"), moved);
        dialog->checkAll(true);
        QStringList texts;
        answerBoxes({QMessageBox::Ok}, &texts);
        QCOMPARE(dialog->applyChecked(false), 0);
        QCOMPARE(texts.size(), qsizetype(1));
        QVERIFY2(texts.first().startsWith(QStringLiteral("The files changed")), qPrintable(texts.first()));
        QCOMPARE(spriteFile->document().sprites().size(), qsizetype(4));
        spriteFile->undoStack()->undo();
        dialog->refresh();

        auto* apply = dialog->findChild<QPushButton*>("applyChecked");
        auto* count = dialog->findChild<QLabel*>("optimizeCount");
        QVERIFY(apply && count);
        QVERIFY(!apply->isEnabled());
        QCOMPARE(count->text(), QStringLiteral("Check what to change. Each file gets one undo step."));
        tree->topLevelItem(4)->setCheckState(0, Qt::Checked);
        QCOMPARE(itemRow(tree, 4, 2)->checkState(0), Qt::Checked);
        QCOMPARE(count->text(),
                 QStringLiteral("Checked: 3. This removes 1 state, 1 controller and 1 extra copy. It saves 18 lines."));
        dialog->checkAll(true);
        QVERIFY(apply->isEnabled());
        // The controller is inside state 200, which goes too.
        QCOMPARE(dialog->applyChecked(false), 6);
        // Sprite 300,0 went with animation 300. With state 200 gone, animation 200 and sound 1,0 are next.
        QCOMPARE(dialog->report().items.size(), qsizetype(2));

        auto* soundFile = qobject_cast<SoundFile*>(project->file(dir.filePath("spare.snd")));
        auto* airFile = qobject_cast<CodeFile*>(project->file(dir.filePath("spare.air")));
        auto* spareCns = qobject_cast<CodeFile*>(project->file(dir.filePath("spare.cns")));
        auto* moreCns = qobject_cast<CodeFile*>(project->file(dir.filePath("more.cns")));
        QVERIFY(soundFile && airFile && spareCns && moreCns);
        QCOMPARE(spriteFile->document().sprites().size(), qsizetype(2));
        QCOMPARE(soundFile->document().sounds().size(), qsizetype(1));
        // The empty line above the last animation goes with it, and the files still end with a line break.
        QCOMPARE(airFile->document()->toPlainText(),
                 QStringLiteral("[Begin Action 0]\n0,0, 0,0, 5\n\n[Begin Action 200]\n200,0, 0,0, 5\n"));
        QCOMPARE(spareCns->document()->toPlainText(), QStringLiteral("[Data]\nlife = 1000\n"));
        QCOMPARE(moreCns->document()->toPlainText(), QString());

        spriteFile->undoStack()->undo();
        soundFile->undoStack()->undo();
        airFile->document()->undo();
        spareCns->document()->undo();
        moreCns->document()->undo();
        QCOMPARE(spriteFile->document().sprites().size(), qsizetype(4));
        QVERIFY(airFile->document()->toPlainText().contains(QStringLiteral("Action 300")));
        QCOMPARE(moreCns->document()->toPlainText(), QStringLiteral("[Statedef 200]\ntype = S\nanim = 210\n"));
        QPushButton* again = dialog->findChild<QPushButton*>("optimizeAgain");
        QVERIFY(again);
        again->click();
        QCOMPARE(dialog->report().items.size(), qsizetype(6));
        dialog->close();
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
                               ";[State 100, 7]\n;type = Null\n;trigger1 = 1\n";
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

        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("store.def")));
        Project* project = window.currentProjectView()->project();
        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        QVERIFY(tree);
        QCOMPARE(rowsOf(tree), (QStringList{"Sprites (2)",
                                            "  Pictures stored twice (1)",
                                            "    11,0",
                                            "  Transparent borders (1)",
                                            "    50,0",
                                            "Animations (2)",
                                            "  Commented out (1)",
                                            "    44",
                                            "  Repeated boxes (1)",
                                            "    200, Clsn2",
                                            "Sounds (2)",
                                            "  Two channels that are the same (1)",
                                            "    1,0",
                                            "  Same sound, other numbers (1)",
                                            "    2,0, 3,0",
                                            "Palettes (1)",
                                            "  Same colors (1)",
                                            "    2,1, 3,1",
                                            "Code (1)",
                                            "  Commented out (1)",
                                            "    [State 100, 7]",
                                            "Files (0)"}));
        QCOMPARE(changesOf(tree),
                 (QStringList{"11,0: Stores the picture once", "50,0: Crops it to 2 x 2",
                              "44: Removes the commented lines", "200, Clsn2: Makes one default block",
                              "1,0: Stores it in mono", "2,0, 3,0: Merges into 2,0, changes 1 place in the code",
                              "2,1, 3,1: Merges into 2,1", "[State 100, 7]: Removes the commented lines"}));

        QTreeWidgetItem* soundsArea = tree->topLevelItem(2);
        soundsArea->setCheckState(0, Qt::Checked);
        QCOMPARE(itemRow(tree, 2, 0)->checkState(0), Qt::Checked);
        QCOMPARE(itemRow(tree, 2, 1)->checkState(0), Qt::Checked);
        itemRow(tree, 0, 0)->setCheckState(0, Qt::Checked);
        QCOMPARE(tree->topLevelItem(0)->checkState(0), Qt::PartiallyChecked);
        dialog->checkAll(false);
        QCOMPARE(tree->topLevelItem(0)->checkState(0), Qt::Unchecked);

        tree->setCurrentItem(itemRow(tree, 0, 1));
        QVERIFY(dialog->findChild<GraphicsView*>("optimizeSprite0"));
        QCOMPARE(dialog->findChild<QLabel*>("optimizeInfo0")->text(), QStringLiteral("4 x 4 becomes 2 x 2"));
        tree->setCurrentItem(itemRow(tree, 0, 0));
        QVERIFY(dialog->findChild<GraphicsView*>("optimizeSprite1"));
        QCOMPARE(dialog->findChild<QLabel*>("optimizeInfo1")->text(), QStringLiteral("Same"));
        tree->setCurrentItem(itemRow(tree, 3, 0));
        QVERIFY(dialog->findChild<PaletteWidget*>("optimizePalette1"));
        QCOMPARE(dialog->findChild<QLabel*>("optimizeInfo1")->text(), QStringLiteral("Sprites: 1"));
        tree->setCurrentItem(itemRow(tree, 2, 1));
        QVERIFY(dialog->findChild<WaveformView*>("optimizeWave1"));
        QVERIFY(dialog->findChild<QRadioButton*>("optimizeStays0")->isChecked());
        QCOMPARE(dialog->findChild<QLabel*>("optimizeInfo1")->text(), QStringLiteral("Places in the code: 1"));
        tree->setCurrentItem(itemRow(tree, 4, 0));
        auto* now = dialog->findChild<QPlainTextEdit*>("optimizeText0");
        auto* after = dialog->findChild<QPlainTextEdit*>("optimizeText1");
        QVERIFY(now && after);
        QCOMPARE(now->extraSelections().size(), 3);
        QVERIFY(!after->toPlainText().contains(QStringLiteral(";[State 100, 7]")));
        auto* showCode = dialog->findChild<QPushButton*>("optimizeShowCode");
        QVERIFY(showCode);
        tree->setCurrentItem(itemRow(tree, 1, 1));
        auto* player = dialog->findChild<AnimationPlayer*>("optimizePlayer0");
        QVERIFY(player && player->isVisible() && showCode->isVisible());
        QCOMPARE(player->animation().number, 200);
        QCOMPARE(player->animation().frames.size(), qsizetype(2));
        QVERIFY(player->isPlaying());
        showCode->click();
        QVERIFY(!dialog->findChild<AnimationPlayer*>("optimizePlayer0"));
        auto* boxesAfter = dialog->findChild<QPlainTextEdit*>("optimizeText1");
        QVERIFY(boxesAfter);
        QVERIFY2(boxesAfter->toPlainText().contains(QStringLiteral("Clsn2Default: 1")),
                 qPrintable(boxesAfter->toPlainText()));
        showCode->click();
        tree->setCurrentItem(itemRow(tree, 1, 0));
        player = dialog->findChild<AnimationPlayer*>("optimizePlayer0");
        QVERIFY(player);
        QCOMPARE(player->animation().number, 44);
        QCOMPARE(player->animation().frames.size(), qsizetype(1));
        tree->setCurrentItem(itemRow(tree, 0, 1));
        QVERIFY(!showCode->isVisible());

        SpriteFile* sprites = project->spriteFile(dir.filePath("store.sff"), EditorId::Sprites);
        SoundFile* sounds = project->soundFile(dir.filePath("store.snd"), EditorId::Sounds);
        CodeFile* air = project->codeFile(dir.filePath("store.air"), EditorId::Animations);
        CodeFile* states = project->codeFile(dir.filePath("store.cns"), EditorId::States);
        QVERIFY(sprites && sounds && air && states);
        const QString airBefore = air->document()->toPlainText();
        const QString cnsBefore = states->document()->toPlainText();

        dialog->checkAll(true);
        QCOMPARE(dialog->applyChecked(false), 8);
        QCOMPARE(dialog->report().items.size(), qsizetype(0));

        const SpriteDocument& edited = sprites->document();
        QCOMPARE(edited.linkedSprites(1), (QList<int>{1, 2}));
        QCOMPARE(edited.sprites()[6].width(), 2);
        QCOMPARE(edited.sprites()[6].height(), 2);
        QCOMPARE(edited.sprites()[6].header.axisX, std::int16_t(-1));
        QCOMPARE(edited.sprites()[6].header.axisY, std::int16_t(-1));
        QCOMPARE(edited.palettes().size(), qsizetype(3));
        QCOMPARE(edited.findPalette(3, 1), -1);
        QVERIFY(edited.sprites()[4].palette == edited.palettes()[1]); // 30,0 moved to 2,1
        QVERIFY(edited.findPalette(4, 1) >= 0);
        // Sound 3,0 merged into 2,0: it went, and the code plays 2,0 instead.
        QCOMPARE(sounds->document().count(), 3);
        QCOMPARE(channelsOf(*sounds, 0), 1);
        const QString airAfter = air->document()->toPlainText();
        QVERIFY(!airAfter.contains(QStringLiteral(";[Begin Action 44]")));
        QVERIFY(airAfter.contains(QStringLiteral("Clsn2Default: 1")));
        QVERIFY(airAfter.endsWith(QStringLiteral("[Begin Action 202]\n50,0, 0,0, 5\n")));
        QString expected = cnsBefore;
        expected.remove(QStringLiteral(";[State 100, 7]\n;type = Null\n;trigger1 = 1\n"));
        expected.replace(QStringLiteral("value = 3, 0"), QStringLiteral("value = 2, 0"));
        QCOMPARE(states->document()->toPlainText(), expected);

        sprites->undoStack()->undo();
        sounds->undoStack()->undo();
        air->document()->undo();
        states->document()->undo();
        QCOMPARE(sprites->document().linkedSprites(1), (QList<int>{1}));
        QCOMPARE(sprites->document().sprites()[6].width(), 4);
        QCOMPARE(sprites->document().palettes().size(), qsizetype(4));
        QCOMPARE(sounds->document().count(), 4);
        QCOMPARE(channelsOf(*sounds, 0), 2);
        QCOMPARE(air->document()->toPlainText(), airBefore);
        QCOMPARE(states->document()->toPlainText(), cnsBefore);
        dialog->close();
    }

    void chooseWhichStays()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("k.def"), "[Info]\nname = \"K\"\nmugenversion = 1.0\n[Files]\ncns = k.cns\nst = k.cns\n"
                                         "sprite = k.sff\nanim = k.air\nsound = k.snd\n");
        writeFile(dir.filePath("k.cns"), "[Data]\nlife = 1000\n\n[Statedef 150]\ntype = S\nanim = 10\n"
                                         "[State 150, 1]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 1, 0\n\n"
                                         "[Statedef 150]\ntype = S\nanim = 0\n");
        writeFile(dir.filePath("k.air"), "[Begin Action 0]\n10,0, 0,0, 5\n\n[Begin Action 10]\n0,0, 0,0, 5\n\n"
                                         "[Begin Action 10]\n0,0, 0,0, 7\n");
        // Three pictures with the number 10,0. The third has another axis and palette.
        writeSprites(dir.filePath("k.sff"), {{0, 0, 1}, {10, 0, 2}, {10, 0, 3, 4, 5}, {10, 0, 4, 6, 7, 1}}, {{2, 1}});
        writeSounds(dir.filePath("k.snd"), {{1, 0, 0.1}, {1, 0, 0.2}});
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("k.def")));
        Project* project = window.currentProjectView()->project();
        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        QCOMPARE(rowsOf(tree),
                 (QStringList{"Sprites (1)", "  Numbers used more than once (1)", "    10,0 (copies: 3)",
                              "Animations (1)", "  Numbers used more than once (1)", "    10 (copies: 2)", "Sounds (1)",
                              "  Numbers used more than once (1)", "    1,0 (copies: 2)", "Palettes (0)", "Code (1)",
                              "  States used more than once (1)", "    150 (copies: 2)", "Files (0)"}));
        auto* takeAxis = dialog->findChild<QCheckBox*>("optimizeTakeAxis");
        auto* takePalette = dialog->findChild<QCheckBox*>("optimizeTakePalette");
        QVERIFY(takeAxis && takePalette);
        const auto stays = [dialog](int card) {
            return dialog->findChild<QRadioButton*>(QStringLiteral("optimizeStays%1").arg(card));
        };

        tree->setCurrentItem(itemRow(tree, 0, 0));
        QVERIFY(stays(0) && stays(0)->isChecked() && stays(2));
        QVERIFY(takeAxis->isHidden());
        QCOMPARE(dialog->findChild<QLabel*>("optimizeInfo1")->text(),
                 QStringLiteral("<b>other picture</b>, <b>axis 4,5</b>"));
        stays(2)->click();
        QVERIFY(stays(2)->isChecked());
        QCOMPARE(dialog->report().items.at(0).stays, 2);
        QCOMPARE(dialog->findChild<QLabel*>("optimizeCardTitle0")->text(), QStringLiteral("Index 1 (goes)"));
        QCOMPARE(dialog->findChild<QLabel*>("optimizeCardTitle2")->text(), QStringLiteral("Index 3"));
        QVERIFY(takeAxis->isVisible() && takeAxis->isChecked());
        QVERIFY(takePalette->isVisible() && takePalette->isChecked());
        // The animation, the sound and the state keep their second copy.
        for (int area : {1, 2, 4}) {
            tree->setCurrentItem(itemRow(tree, area, 0));
            QVERIFY(stays(1));
            stays(1)->click();
        }
        tree->setCurrentItem(tree->topLevelItem(0));
        QVERIFY(!stays(0));

        SpriteFile* sprites = project->spriteFile(dir.filePath("k.sff"), EditorId::Sprites);
        SoundFile* sounds = project->soundFile(dir.filePath("k.snd"), EditorId::Sounds);
        CodeFile* air = project->codeFile(dir.filePath("k.air"), EditorId::Animations);
        CodeFile* states = project->codeFile(dir.filePath("k.cns"), EditorId::States);
        QVERIFY(sprites && sounds && air && states);
        const Formats::Bytes secondSound = *sounds->document().sounds().at(1).data;
        dialog->checkAll(true);
        QCOMPARE(dialog->applyChecked(false), 4);

        // The third picture stays, where the first one was shown, with its colors.
        const SpriteDocument& doc = sprites->document();
        QCOMPARE(doc.spriteCount(), 2);
        QCOMPARE(doc.findSprite(10, 0), 1);
        QCOMPARE(doc.image(1).indexAt(0, 0), std::uint8_t(4));
        QCOMPARE(doc.sprites()[1].header.axisX, std::int16_t(0));
        QCOMPARE(doc.sprites()[1].header.axisY, std::int16_t(0));
        QVERIFY(doc.sprites()[1].palette == doc.palettes()[0]);
        QCOMPARE(sounds->document().count(), 1);
        QVERIFY(*sounds->document().sounds().at(0).data == secondSound);
        QCOMPARE(air->document()->toPlainText(),
                 QStringLiteral("[Begin Action 0]\n10,0, 0,0, 5\n\n[Begin Action 10]\n0,0, 0,0, 7\n"));
        QCOMPARE(states->document()->toPlainText(),
                 QStringLiteral("[Data]\nlife = 1000\n\n[Statedef 150]\ntype = S\nanim = 0\n"));
        for (const OptimizeItem& item : dialog->report().items)
            QVERIFY2(!item.isGroup(), qPrintable(item.note));

        // Without the axis, the copy that stays keeps its own.
        sprites->undoStack()->undo();
        dialog->refresh();
        tree->setCurrentItem(itemRow(tree, 0, 0));
        stays(2)->click();
        takeAxis->click();
        QVERIFY(!takeAxis->isChecked());
        dialog->checkAll(false);
        itemRow(tree, 0, 0)->setCheckState(0, Qt::Checked);
        QCOMPARE(dialog->applyChecked(false), 1);
        QCOMPARE(sprites->document().spriteCount(), 2);
        QCOMPARE(sprites->document().sprites()[1].header.axisX, std::int16_t(6));
        dialog->close();
    }

    void mergeRules()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("m.def"), "[Info]\nname = \"M\"\nmugenversion = 1.0\n[Files]\ncns = m.cns\nst = m.cns\n"
                                         "sprite = m.sff\nanim = m.air\nsound = m.snd\n");
        writeFile(dir.filePath("m.cns"),
                  "[Data]\nlife = 1000\n\n[Statedef 200]\ntype = S\nanim = 300\n"
                  "[State 200, 1]\ntype = PlaySnd\ntrigger1 = 1\nvalue = S1, 0\n"
                  "[State 200, 2]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 2, ifelse(var(1), 0, 1)\n"
                  "[State 200, 3]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 3,0\n"
                  "[State 200, 4]\ntype = ChangeAnim\ntrigger1 = anim = 301\nvalue = 302\n"
                  "[State 200, 5]\ntype = ChangeAnim\ntrigger1 = anim = [310, 320]\nvalue = 311\n"
                  "[State 200, 6]\ntype = ChangeAnim\ntrigger1 = time = 5\nvalue = 330\n"
                  "[State 200, 7]\ntype = ChangeState\ntrigger1 = 1\nvalue = 200\n");
        writeFile(dir.filePath("m.air"), "[Begin Action 300]\n0,0, 0,0, 5\n\n[Begin Action 301]\n0,0, 0,0, 5\n\n"
                                         "[Begin Action 302]\n0,0, 0,0, 5\n\n[Begin Action 311]\n0,0, 0,0, 7\n\n"
                                         "[Begin Action 330]\n0,0, 0,0, 7\n");
        writeSprites(dir.filePath("m.sff"), {{0, 0, 1}});
        writeSounds(dir.filePath("m.snd"), {{1, 0, 0.3}, {2, 0, 0.3}, {3, 0, 0.3}});
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("m.def")));
        Project* project = window.currentProjectView()->project();
        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        // The code checks for 301 and for the range of 311, so they keep their own frames.
        // A sound group the code works out must stay, and the first copy that must stay is the one that stays.
        QCOMPARE(rowsOf(tree), (QStringList{"Sprites (0)", "Animations (1)", "  Same frames, other numbers (1)",
                                            "    300, 302", "Sounds (1)", "  Same sound, other numbers (1)",
                                            "    1,0, 2,0, 3,0", "Palettes (0)", "Code (0)", "Files (0)"}));
        const QList<OptimizeItem>& items = dialog->report().items;
        QCOMPARE(items.at(1).copies.at(1).mustStay, QStringLiteral("The code picks a sound of group 2 in m.cns"));
        QCOMPARE(items.at(1).stays, 1);
        tree->setCurrentItem(itemRow(tree, 2, 0));
        QCOMPARE(dialog->findChild<QLabel*>("optimizeCardTitle1")->text(), QStringLiteral("Sound 2,0"));
        QCOMPARE(dialog->findChild<QLabel*>("optimizeCardTitle0")->text(), QStringLiteral("Sound 1,0 (goes)"));
        QVERIFY(dialog->findChild<QLabel*>("optimizeInfo1")->text().contains(QStringLiteral("group 2")));

        CodeFile* states = project->codeFile(dir.filePath("m.cns"), EditorId::States);
        CodeFile* air = project->codeFile(dir.filePath("m.air"), EditorId::Animations);
        SoundFile* sounds = project->soundFile(dir.filePath("m.snd"), EditorId::Sounds);
        QVERIFY(states && air && sounds);
        dialog->checkAll(true);
        QCOMPARE(dialog->applyChecked(false), 2);
        const QString code = states->document()->toPlainText();
        QVERIFY2(code.contains(QStringLiteral("trigger1 = anim = 301\nvalue = 300\n")), qPrintable(code));
        QVERIFY2(code.contains(QStringLiteral("trigger1 = anim = [310, 320]\nvalue = 311\n")), qPrintable(code));
        QVERIFY2(code.contains(QStringLiteral("trigger1 = time = 5\nvalue = 330\n")), qPrintable(code));
        QVERIFY2(code.contains(QStringLiteral("value = S2, 0\n")), qPrintable(code));
        QVERIFY2(code.contains(QStringLiteral("value = 2,0\n")), qPrintable(code));
        QVERIFY2(code.contains(QStringLiteral("value = 2, ifelse(var(1), 0, 1)\n")), qPrintable(code));
        QCOMPARE(air->document()->toPlainText(),
                 QStringLiteral("[Begin Action 300]\n0,0, 0,0, 5\n\n[Begin Action 301]\n0,0, 0,0, 5\n\n"
                                "[Begin Action 311]\n0,0, 0,0, 7\n\n[Begin Action 330]\n0,0, 0,0, 7\n"));
        QCOMPARE(sounds->document().count(), 1);
        QCOMPARE(sounds->document().sounds().at(0).group, 2);
        dialog->close();
    }

    void keepAlways()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("k.def"), "[Info]\nname = \"K\"\nmugenversion = 1.0\n[Files]\ncns = k.cns\nst = k.cns\n"
                                         "anim = k.air\nsprite = k.sff\n");
        writeFile(dir.filePath("k.cns"), "[Data]\nlife = 1000\n\n[Statedef 190]\ntype = S\n"
                                         "[State 190, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 200\n");
        writeFile(dir.filePath("k.air"), "[Begin Action 200]\n1,0, 0,0, 5\n\n[Begin Action 9020]\n20,0, 0,0, 5\n\n"
                                         "[Begin Action 9021]\n21,0, 0,0, 5\n");
        writeSprites(dir.filePath("k.sff"), {{1, 0, 1}, {20, 0, 2}, {21, 0, 3}});
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("k.def")));
        const QString path = window.currentProjectView()->project()->filePath();
        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        auto* keep = dialog->findChild<QAction*>("optimizeKeep");
        auto* stop = dialog->findChild<QAction*>("optimizeStopKeeping");
        QVERIFY(keep && stop);
        const QStringList before{"Sprites (0)", "Animations (2)", "  Unused (2)", "    9020", "    9021",
                                 "Sounds (0)",  "Palettes (0)",   "Code (0)",     "Files (0)"};
        QCOMPARE(rowsOf(tree), before);
        QVERIFY(!keep->isEnabled());
        tree->topLevelItem(1)->setSelected(true); // an area has nothing to keep
        QVERIFY(!keep->isEnabled());
        tree->clearSelection();
        itemRow(tree, 1, 0)->setSelected(true);
        QVERIFY(keep->isEnabled());
        QVERIFY(!stop->isEnabled());
        itemRow(tree, 1, 0, 1)->setCheckState(0, Qt::Checked); // 9021, which stays ticked

        keep->trigger();
        QCOMPARE(rowsOf(tree),
                 (QStringList{"Sprites (0)", "Animations (2)", "  Unused (1)", "    9021", "  Kept by you (1)",
                              "    9020", "Sounds (0)", "Palettes (0)", "Code (0)", "Files (0)"}));
        QCOMPARE(m_context->keptItems().of(path),
                 (QList<OptimizeKept>{OptimizeKept{OptimizeItem::Kind::Animation, 9020, 0}}));
        QTreeWidgetItem* kept = itemRow(tree, 1, 1);
        QCOMPARE(kept->text(4), QStringLiteral("You chose to always keep it."));
        QCOMPARE(kept->text(3), QStringLiteral("Stays"));
        QVERIFY(!(kept->flags() & Qt::ItemIsUserCheckable));
        QCOMPARE(itemRow(tree, 1, 0)->checkState(0), Qt::Checked);
        QCOMPARE(tree->topLevelItem(1)->checkState(0), Qt::Checked);
        QCOMPARE(dialog->applyChecked(false), 1); // 9021 goes, and 9020 stays
        QVERIFY(window.currentProjectView()
                    ->project()
                    ->codeFile(dir.filePath("k.air"), EditorId::Animations)
                    ->document()
                    ->toPlainText()
                    .contains(QStringLiteral("Action 9020")));

        itemRow(tree, 1, 0)->setSelected(true);
        QVERIFY(!keep->isEnabled());
        QVERIFY(stop->isEnabled());
        stop->trigger();
        QVERIFY(m_context->keptItems().of(path).isEmpty());
        QCOMPARE(rowsOf(tree), (QStringList{"Sprites (0)", "Animations (1)", "  Unused (1)", "    9020", "Sounds (0)",
                                            "Palettes (0)", "Code (0)", "Files (0)"}));
        dialog->close();
    }

    void searchWindow()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("s.def"), "[Info]\nname = \"S\"\nmugenversion = 1.0\n[Files]\ncns = s.cns\nst = s.cns\n"
                                         "anim = s.air\n");
        writeFile(dir.filePath("s.cns"), "[Data]\nlife = 1000\n\n[Statedef 190]\ntype = S\n"
                                         "[State 190, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 200\n");
        writeFile(dir.filePath("s.air"), "[Begin Action 200]\n1,0, 0,0, 5\n\n[Begin Action 300]\n2,0, 0,0, 5\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("s.def")));
        Project* project = window.currentProjectView()->project();
        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        QCOMPARE(rowsOf(tree).mid(1, 3), (QStringList{"Animations (1)", "  Unused (1)", "    300"}));
        for (QWidget* searching : dialog->findChildren<QWidget*>("optimizeSearching"))
            QVERIFY(!searching->isVisible());

        CodeFile* air = project->codeFile(dir.filePath("s.air"), EditorId::Animations);
        QTextCursor end(air->document());
        end.movePosition(QTextCursor::End);
        end.insertText("\n[Begin Action 400]\n3,0, 0,0, 5\n");
        dialog->findChild<QPushButton*>("optimizeAgain")->click();
        QCOMPARE(rowsOf(tree).mid(1, 4), (QStringList{"Animations (2)", "  Unused (2)", "    300", "    400"}));
        air->document()->setModified(false);
        dialog->close();
    }

    // An animation the code may still play is ticked only on its own: Check all leaves it out.
    void cautiousItems()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("q.def"), "[Info]\nname = \"Q\"\nmugenversion = 1.0\n[Files]\ncns = q.cns\nst = q.cns\n"
                                         "anim = q.air\nsound = q.snd\n");
        writeFile(dir.filePath("q.cns"), "[Data]\nlife = 1000\n\n[Statedef 190]\ntype = S\n"
                                         "[State 190, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 200\n"
                                         "[State 190, 2]\ntype = ChangeAnim\ntrigger1 = time = 9\nvalue = anim * 2\n");
        writeFile(dir.filePath("q.air"), "[Begin Action 200]\n0,0, 0,0, 5\n\n[Begin Action 300]\n0,0, 0,0, 5\n");
        writeSounds(dir.filePath("q.snd"), {{1, 0, 0.3}});
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("q.def")));
        Project* project = window.currentProjectView()->project();
        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        QCOMPARE(rowsOf(tree), (QStringList{"Sprites (0)", "Animations (1)", "  Unused (1)", "    300", "Sounds (1)",
                                            "  Unused (1)", "    1,0", "Palettes (0)", "Code (0)", "Files (0)"}));
        QTreeWidgetItem* animation = itemRow(tree, 1, 0);
        QVERIFY(animation->text(4).contains(QStringLiteral("q.cns, line 13: anim * 2")));
        QCOMPARE(animation->text(3), QStringLiteral("Removes it"));
        dialog->checkAll(true);
        QCOMPARE(animation->checkState(0), Qt::Unchecked);
        QCOMPARE(tree->topLevelItem(1)->checkState(0), Qt::Unchecked);
        QCOMPARE(itemRow(tree, 2, 0)->checkState(0), Qt::Checked);
        dialog->checkAll(false);
        animation->setCheckState(0, Qt::Checked);
        QCOMPARE(dialog->applyChecked(false), 1);
        QVERIFY(!project->codeFile(dir.filePath("q.air"), EditorId::Animations)
                     ->document()
                     ->toPlainText()
                     .contains(QStringLiteral("Action 300")));
        dialog->close();
    }

    void unusedAnimationSprites()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("u.def"), "[Info]\nname = \"U\"\nmugenversion = 1.0\n[Files]\ncns = u.cns\nst = u.cns\n"
                                         "sprite = u.sff\nanim = u.air\n");
        writeFile(dir.filePath("u.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("u.air"), "[Begin Action 0]\n1,0, 0,0, 5\n\n[Begin Action 300]\n30,0, 0,0, 5\n"
                                         "31,0, 0,0, 5\n\n[Begin Action 301]\n31,0, 0,0, 5\n");
        writeSprites(dir.filePath("u.sff"), {{0, 0, 1}, {1, 0, 2}, {30, 0, 3}, {31, 0, 4}, {32, 0, 5}});
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("u.def")));
        Project* project = window.currentProjectView()->project();
        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        QCOMPARE(rowsOf(tree),
                 (QStringList{"Sprites (1)", "  Unused (1)", "    32,0", "Animations (2)", "  Unused (2)", "    300",
                              "    301", "Sounds (0)", "Palettes (0)", "Code (0)", "Files (0)"}));
        tree->setCurrentItem(itemRow(tree, 1, 0, 0));
        auto* withSprites = dialog->findChild<QCheckBox*>("optimizeWithSprites");
        QVERIFY(withSprites && withSprites->isVisible());
        QCOMPARE(withSprites->text(), QStringLiteral("Also remove its sprites: 2"));
        SpriteFile* sprites = project->spriteFile(dir.filePath("u.sff"), EditorId::Sprites);
        QVERIFY(sprites);
        const auto only = [dialog](QList<QTreeWidgetItem*> rows) {
            dialog->checkAll(false);
            for (QTreeWidgetItem* row : rows)
                row->setCheckState(0, Qt::Checked);
            return dialog->applyChecked(false);
        };
        // 31,0 stays, because animation 301 still shows it.
        QCOMPARE(only({itemRow(tree, 1, 0, 0)}), 1);
        QCOMPARE(sprites->document().spriteCount(), 4);
        QCOMPARE(sprites->document().findSprite(30, 0), -1);
        sprites->undoStack()->undo();
        project->codeFile(dir.filePath("u.air"), EditorId::Animations)->document()->undo();
        dialog->refresh();
        QCOMPARE(only({itemRow(tree, 1, 0, 0), itemRow(tree, 1, 0, 1)}), 2);
        QCOMPARE(sprites->document().spriteCount(), 3);
        QCOMPARE(sprites->document().findSprite(31, 0), -1);
        sprites->undoStack()->undo();
        project->codeFile(dir.filePath("u.air"), EditorId::Animations)->document()->undo();
        dialog->refresh();
        tree->setCurrentItem(itemRow(tree, 1, 0, 0));
        withSprites->click();
        QVERIFY(!dialog->report().items.at(1).withSprites);
        QCOMPARE(only({itemRow(tree, 1, 0, 0)}), 1);
        QCOMPARE(sprites->document().spriteCount(), 5);
        dialog->close();
    }

    void optimizeAnimations()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("o.def"), "[Info]\nname = \"O\"\nmugenversion = 1.0\n[Files]\ncns = o.cns\n"
                                         "anim = o.air\n");
        writeFile(dir.filePath("o.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("o.air"), "[Begin Action 1]\nClsn1: 1\n  Clsn1[0] = 0, 0, 5, 5\n0,0, 0,0, 5\n"
                                         "Clsn1: 1\n  Clsn1[0] = 0, 0, 5, 5\n0,1, 0,0, 5\n\n"
                                         "; Old\n;[Begin Action 44]\n;0,0, 0,0, 3\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("o.def")));
        Project* project = window.currentProjectView()->project();
        m_context->actions().action("editor_anim")->trigger();
        auto* air = qobject_cast<CodeFile*>(project->file(dir.filePath("o.air")));
        QVERIFY(air);
        const QString original = air->document()->toPlainText();

        QStringList rows;
        QString before;
        QString after;
        int marked = 0;
        QString count;
        whenModal<OptimizeAnimationsDialog>([&](OptimizeAnimationsDialog* dialog) {
            auto* tree = dialog->findChild<QTreeWidget*>("optimizeChanges");
            for (int t = 0; t < tree->topLevelItemCount(); ++t) {
                rows << tree->topLevelItem(t)->text(0);
                for (int c = 0; c < tree->topLevelItem(t)->childCount(); ++c)
                    rows << tree->topLevelItem(t)->child(c)->text(0);
            }
            tree->setCurrentItem(tree->topLevelItem(1)->child(0));
            before = dialog->findChild<QPlainTextEdit*>("optimizeBefore")->toPlainText();
            after = dialog->findChild<QPlainTextEdit*>("optimizeAfter")->toPlainText();
            marked = int(dialog->findChild<QPlainTextEdit*>("optimizeBefore")->extraSelections().size());
            tree->topLevelItem(0)->setCheckState(0, Qt::Unchecked);
            count = dialog->findChild<QLabel*>("optimizeCount")->text();
            dialog->findChild<QPushButton*>("applyOptimize")->click();
        });
        QStringList texts;
        answerBoxes({QMessageBox::Ok}, &texts);
        m_context->actions().action("anim_optimize")->trigger();
        QCOMPARE(rows, (QStringList{"Commented-out animations (1)", "Action 44", "Boxes that frames in a row share (1)",
                                    "Action 1: Clsn1 of frames 1 to 2"}));
        QVERIFY2(before.contains("Clsn1: 1\n  Clsn1[0] = 0, 0, 5, 5\n0,0, 0,0, 5\nClsn1: 1"), qPrintable(before));
        QVERIFY2(after.startsWith("[Begin Action 1]\nClsn1Default: 1\n  Clsn1[0] = 0, 0, 5, 5\n0,0, 0,0, 5\n0,1"),
                 qPrintable(after));
        QCOMPARE(marked, 3); // the header that becomes a default, and the two lines that go
        QCOMPARE(count, QStringLiteral("Checked changes: 1. Lines removed: 2."));
        QTRY_COMPARE(texts.size(), qsizetype(1));
        QCOMPARE(texts.first(), QStringLiteral("Code clean, and 2 line(s) were removed in the optimization!"));
        const QString text = air->document()->toPlainText();
        QVERIFY(text.contains("Clsn1Default: 1"));
        QVERIFY(text.contains(";[Begin Action 44]"));
        air->document()->undo();
        QCOMPARE(air->document()->toPlainText(), original);
    }

    void palettesTheCodeNames()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("p.def"), "[Info]\nname = \"P\"\nmugenversion = 1.0\n[Files]\ncns = p.cns\nst = p.cns\n"
                                         "sprite = p.sff\n");
        writeFile(dir.filePath("p.cns"), "[Data]\nlife = 1000\n[Statedef 200]\ntype = S\n"
                                         "[State 200, 1]\ntype = RemapPal\ntrigger1 = 1\nsource = 1,1\ndest = 2,1\n");
        writeSprites(dir.filePath("p.sff"), {{0, 0, 1}}, {{2, 1}, {3, 1}});
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("p.def")));
        Project* project = window.currentProjectView()->project();
        m_context->actions().action("editor_spr")->trigger();
        SpriteFile* file = project->spriteFile(dir.filePath("p.sff"), EditorId::Sprites);
        QVERIFY(file);
        QCOMPARE(file->document().palettes().size(), qsizetype(3));

        m_context->actions().action("pal_clear_unused")->trigger();
        QCOMPARE(file->document().palettes().size(), qsizetype(2));
        QVERIFY(file->document().findPalette(2, 1) >= 0);
        QCOMPARE(file->document().findPalette(3, 1), -1);
        file->undoStack()->undo();
        // All three have the same colors.
        m_context->actions().action("pal_delete_duplicates")->trigger();
        QCOMPARE(file->document().palettes().size(), qsizetype(2));
        QVERIFY(file->document().findPalette(2, 1) >= 0);
        file->undoStack()->undo();

        // When the code works the group out, any palette may be the one.
        auto* cns = qobject_cast<CodeFile*>(project->file(dir.filePath("p.cns")));
        QVERIFY(cns);
        cns->document()->setPlainText(cns->document()->toPlainText().replace("dest = 2,1", "dest = var(1),1"));
        QStringList texts;
        answerBoxes({QMessageBox::Ok}, &texts);
        m_context->actions().action("pal_clear_unused")->trigger();
        QTRY_COMPARE(texts.size(), qsizetype(1));
        QVERIFY2(texts.first().endsWith(QStringLiteral("Nothing was removed.")), qPrintable(texts.first()));
        QCOMPARE(file->document().palettes().size(), qsizetype(3));
    }

    void unnamedFiles()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("p.def"),
                  "[Info]\nname = \"P\"\nmugenversion = 1.0\n[Files]\ncns = p.cns\nst = p.cns\n");
        writeFile(dir.filePath("p.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("p-old.cns"), "[Data]\nlife = 900\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("p.def")));
        m_context->actions().action("tools_optimize")->trigger();
        auto* dialog = window.findChild<OptimizeProjectDialog*>();
        QVERIFY(dialog);
        auto* tree = dialog->findChild<QTreeWidget*>("optimizeItems");
        QTreeWidgetItem* files = tree->topLevelItem(5);
        QCOMPARE(files->text(0), QStringLiteral("Files (1)"));
        QCOMPARE(files->child(0)->text(0), QStringLiteral("Not named by a .def (only listed) (1)"));
        QTreeWidgetItem* file = itemRow(tree, 5, 0);
        QCOMPARE(file->text(0), QStringLiteral("p-old.cns"));
        QVERIFY(!(file->flags() & Qt::ItemIsUserCheckable));
        QVERIFY(!(files->flags() & Qt::ItemIsUserCheckable));
        tree->setCurrentItem(file);
        auto* folder = dialog->findChild<QPushButton*>("optimizeShowFolder");
        QVERIFY(folder && folder->isVisible());
        dialog->checkAll(true);
        QVERIFY(!dialog->findChild<QPushButton*>("applyChecked")->isEnabled());
        QCOMPARE(dialog->applyChecked(false), 0);
        QVERIFY(QFile::exists(dir.filePath("p-old.cns")));
        dialog->close();
    }

private:
    AppContext* m_context = nullptr;
};

QTEST_MAIN(CleanupToolsTest)
#include "CleanupToolsTest.moc"
