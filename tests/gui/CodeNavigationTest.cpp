#include "GuiTestSupport.h"
#include "core/actions/ActionRegistry.h"
#include "core/code/CodeEditor.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/sprites/SpriteDocument.h"
#include "formats/audio/AudioCodec.h"
#include "formats/palette/PaletteFormats.h"
#include "formats/snd/SndDocument.h"
#include "shell/AdvancedSearchPanel.h"
#include "shell/AnimationPage.h"
#include "shell/BottomDock.h"
#include "shell/CodeNavigator.h"
#include "shell/CodePage.h"
#include "shell/DocumentationPopup.h"
#include "shell/MainWindow.h"
#include "shell/ProjectView.h"
#include "shell/QuickPicker.h"
#include "shell/SoundPage.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCompleter>
#include <QDir>
#include <QFileInfo>
#include <QHelpEvent>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QToolTip>
#include <QTreeWidget>

using namespace OFS;
using namespace OFS::GuiTest;

namespace {

QByteArray spriteFile()
{
    SpriteDocument sprites;
    sprites.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
    const int ids[][4] = {{0, 0, 8, 4}, {0, 1, 4, 4}, {1, 0, 20, 10}};
    for (const auto& id : ids) {
        SpriteEntry entry;
        entry.header.group = std::uint16_t(id[0]);
        entry.header.number = std::uint16_t(id[1]);
        entry.pixels = SpriteDocument::makePixels(
            Formats::Image::indexed(id[2], id[3], std::vector<std::uint8_t>(std::size_t(id[2] * id[3]), 5)));
        entry.palette = sprites.palettes()[0];
        sprites.sprites() << entry;
    }
    const auto bytes = sprites.toSff().write();
    return bytes.ok() ? QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size()))
                      : QByteArray();
}

QByteArray soundFile()
{
    Formats::SndDocument snd;
    snd.sounds.push_back(Formats::SndSound{
        0, 0,
        Formats::encodeAudio(Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(11025, 5), 1, 11025)).value()});
    const auto bytes = snd.write();
    return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
}

QString tabPath(QTabWidget* tabs)
{
    return tabs && tabs->currentWidget() ? tabs->currentWidget()->property("filePath").toString() : QString();
}

} // namespace

class CodeNavigationTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        m_context = makeContext();
        QVERIFY(m_dir.isValid());
        writeFile(m_dir.filePath("nav.def"), "[Info]\nname = \"Nav\"\nmugenversion = 1.1\n"
                                             "[Files]\ncmd = nav.cmd\ncns = nav.cns\nst = nav.st\nanim = nav.air\n"
                                             "sprite = nav.sff\nsound = nav.snd\n");
        writeFile(m_dir.filePath("nav.cns"), "[Data]\nlife = 1000\n"
                                             "; Stand\n[Statedef 0]\ntype = S\nanim = 0\n"
                                             "[State 0, go]\ntype = ChangeState\ntrigger1 = command = \"x\"\n"
                                             "value = 200\n"
                                             "[State 0, nowhere]\ntype = ChangeState\ntrigger1 = 1\nvalue = 999\n"
                                             "[State 0, fx]\ntype = PalFX\ntrigger1 = 1\nadd = 255, 0, 0\n"
                                             "mul = 256, 256, 256\n"
                                             "[State 0, typo]\ntype = ChangeState\ntrigger1 = Tiem > 3\n"
                                             "value = 0\n");
        writeFile(m_dir.filePath("nav.st"), "; Light punch\n[Statedef 200]\ntype = S\nanim = 200\n"
                                            "[State 200, snd]\ntype = PlaySnd\ntrigger1 = 1\nvalue = 0, 0\n"
                                            "[State 200, end]\ntype = ChangeState\ntrigger1 = AnimTime = 0\n"
                                            "value = 0\n");
        writeFile(m_dir.filePath("nav.cmd"), "; Punch\n[Command]\nname = \"x\"\ncommand = x\n"
                                             "[Statedef -1]\n[State -1, punch]\ntype = ChangeState\n"
                                             "trigger1 = command = \"x\"\nvalue = 200\n");
        writeFile(m_dir.filePath("nav.air"), "; Stand\n[Begin Action 0]\n0,0, 0,0, 10\n\n"
                                             "; Light punch\n[Begin Action 200]\n1,0, 0,0, 5\n0,1, 0,0, 5\n");
        writeFile(m_dir.filePath("nav.sff"), spriteFile());
        writeFile(m_dir.filePath("nav.snd"), soundFile());
    }

    void cleanupTestCase() { delete m_context; }

    void init()
    {
        m_window = new MainWindow(*m_context);
        m_window->resize(1200, 800);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QVERIFY(m_window->openProject(m_dir.filePath("nav.def")));
        m_view = m_window->currentProjectView();
        QVERIFY(m_view);
    }

    void cleanup()
    {
        const QList<QWidget*> popups = QApplication::topLevelWidgets();
        for (QWidget* w : popups) {
            if (w->objectName() == QLatin1String("docPopup"))
                w->close();
        }
        if (m_view && m_view->project())
            m_view->project()->save();
        delete m_window;
        m_window = nullptr;
        m_view = nullptr;
    }

    void goToState()
    {
        CodeEditor* editor = openStates("nav.cns");
        placeCursor(editor, "value = 200", 9);
        const int from = editor->textCursor().position();
        trigger("code_goto_definition");
        QVERIFY(currentPath().endsWith(QLatin1String("nav.st")));
        QCOMPARE(m_view->currentCodeEditor()->cursorLine(), 2);

        m_view->navigator()->back();
        QVERIFY(currentPath().endsWith(QLatin1String("nav.cns")));
        QCOMPARE(m_view->currentCodeEditor()->textCursor().position(), from);
        m_view->navigator()->forward();
        QVERIFY(currentPath().endsWith(QLatin1String("nav.st")));
        m_view->navigator()->back();

        editor = m_view->currentCodeEditor();
        QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::ControlModifier, pointAt(editor, "value = 200", 9));
        QVERIFY(currentPath().endsWith(QLatin1String("nav.st")));
        QCOMPARE(m_view->currentCodeEditor()->cursorLine(), 2);

        // Alt+Left is a shortcut of the project view.
        m_window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(m_window));
        m_view->currentCodeEditor()->setFocus();
        QTest::keyClick(m_view->currentCodeEditor(), Qt::Key_Left, Qt::AltModifier);
        QVERIFY(currentPath().endsWith(QLatin1String("nav.cns")));
    }

    void missingState()
    {
        CodeEditor* editor = openStates("nav.cns");
        placeCursor(editor, "value = 999", 9);
        trigger("code_goto_definition");
        QVERIFY(currentPath().endsWith(QLatin1String("nav.cns")));
        QTRY_VERIFY(QToolTip::isVisible());
        QCOMPARE(QToolTip::text(), QStringLiteral("State 999 isn't defined in this project."));
        QVERIFY(!m_view->navigator()->canGoBack());
        QToolTip::hideText();

        const QString path = m_dir.filePath("nav.cns");
        auto warned = [this, &path] {
            for (const Issue& issue : m_view->issues().value(QDir::fromNativeSeparators(path))) {
                if (issue.message == QLatin1String("State 999 isn't defined in this character."))
                    return true;
            }
            return false;
        };
        QTRY_VERIFY(warned());
    }

    void goToCommandAnimationAndSound()
    {
        CodeEditor* editor = openStates("nav.cns");
        placeCursor(editor, "\"x\"", 1);
        trigger("code_goto_definition");
        QVERIFY(currentPath().endsWith(QLatin1String("nav.cmd")));
        QCOMPARE(m_view->currentCodeEditor()->cursorLine(), 3);

        editor = openStates("nav.st");
        placeCursor(editor, "anim = 200", 8);
        trigger("code_goto_definition");
        QCOMPARE(m_view->currentEditor(), QStringLiteral("animations"));
        auto* animation = qobject_cast<AnimationPage*>(m_view->fileTabs(QStringLiteral("animations"))->currentWidget());
        QVERIFY(animation);
        QCOMPARE(animation->document().animations().at(animation->current()).number, 200);

        editor = openStates("nav.st");
        placeCursor(editor, "value = 0, 0", 8);
        trigger("code_goto_definition");
        QCOMPARE(m_view->currentEditor(), QStringLiteral("sounds"));
        auto* sound = qobject_cast<SoundPage*>(m_view->fileTabs(QStringLiteral("sounds"))->currentWidget());
        QVERIFY(sound);
        QCOMPARE(sound->current(), 0);
    }

    void findReferences()
    {
        CodeEditor* editor = openStates("nav.st");
        placeCursor(editor, "Statedef 200", 10);
        trigger("code_find_references");
        const QList<SearchHit> hits = m_view->bottomDock()->advancedSearch()->hits();
        QStringList found;
        for (const SearchHit& hit : hits)
            found << QStringLiteral("%1:%2").arg(QFileInfo(hit.filePath).fileName()).arg(hit.line + 1);
        // The files the engine reads come first; nav.cns only gives the constants.
        QCOMPARE(found, (QStringList{"nav.cmd:9", "nav.cns:10"}));
        QCOMPARE(m_view->bottomDock()->currentPage(), int(BottomDock::AdvancedSearch));

        m_view->bottomDock()->advancedSearch()->showHits({}, {}, {});
        QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::ControlModifier, pointAt(editor, "Statedef 200", 10));
        QCOMPARE(m_view->bottomDock()->advancedSearch()->hits().size(), 2);
    }

    void tooltips()
    {
        CodeEditor* editor = openStates("nav.cns");
        CodeReference state = editor->referenceAt(position(editor, "value = 200", 9));
        const QString stateTip = m_view->navigator()->tooltip(state);
        QVERIFY2(stateTip.contains(QStringLiteral("State 200</b>: Light punch")), qPrintable(stateTip));
        QVERIFY(stateTip.contains(QStringLiteral("nav.st, line 2")));
        QVERIFY(m_view->navigator()
                    ->tooltip(editor->referenceAt(position(editor, "\"x\"", 1)))
                    .contains(QStringLiteral("Command &quot;x&quot;</b>: Punch")));

        editor = openStates("nav.st");
        const QString animTip = m_view->navigator()->tooltip(editor->referenceAt(position(editor, "anim = 200", 8)));
        QVERIFY2(animTip.contains(QStringLiteral("<img src=\"data:image/png;base64,")), qPrintable(animTip.left(200)));
        QVERIFY(animTip.contains(QStringLiteral("2 frames, 10 ticks")));
        const QString soundTip = m_view->navigator()->tooltip(editor->referenceAt(position(editor, "value = 0, 0", 8)));
        QVERIFY2(soundTip.contains(QStringLiteral("1.00 seconds")), qPrintable(soundTip));

        QHelpEvent help(QEvent::ToolTip, pointAt(editor, "anim = 200", 8),
                        editor->viewport()->mapToGlobal(pointAt(editor, "anim = 200", 8)));
        QApplication::sendEvent(editor->viewport(), &help);
        QTRY_VERIFY(QToolTip::isVisible());
        QVERIFY(QToolTip::text().contains(QStringLiteral("Light punch")));
        QToolTip::hideText();
    }

    void contextMenu()
    {
        CodeEditor* editor = openStates("nav.cns");
        QMenu* menu = editor->createContextMenu(pointAt(editor, "value = 200", 9));
        QStringList texts;
        for (QAction* action : menu->actions().mid(0, 4))
            texts << action->text().section(QLatin1Char('\t'), 0, 0);
        QCOMPARE(texts.mid(0, 3),
                 (QStringList{"Go to state 200", "Find references to state 200", "Rename state 200..."}));
        QCOMPARE(menu->actions().at(3)->text().section(QLatin1Char('	'), 0, 0), QStringLiteral("Search help..."));
        QCOMPARE(menu->actions().at(0)->text().section(QLatin1Char('	'), 1), QStringLiteral("F12"));
        QVERIFY(menu->actions().at(4)->isSeparator());
        editor->releaseContextMenu(menu);
    }

    void colorSwatches()
    {
        CodeEditor* editor = openStates("nav.cns");
        const int add = editor->document()->find(QStringLiteral("add = ")).blockNumber();
        const int mul = add + 1;
        editor->goToLine(add + 1);
        QVERIFY(!editor->swatchRect(add).isEmpty());
        QVERIFY(editor->swatchRect(add - 1).isEmpty());
        const CodeColor red = editor->colorsAt(add).value(0);
        QCOMPARE(red.color(), QColor(255, 0, 0));
        editor->setSwatchColor(add, red, QColor(0, 0, 255));
        QCOMPARE(editor->document()->findBlockByNumber(add).text(), QStringLiteral("add = 0, 0, 255"));
        editor->undo();
        QCOMPARE(editor->document()->findBlockByNumber(add).text(), QStringLiteral("add = 255, 0, 0"));
        editor->setSwatchColor(mul, editor->colorsAt(mul).value(0), QColor(255, 128, 0));
        QCOMPARE(editor->document()->findBlockByNumber(mul).text(), QStringLiteral("mul = 256, 129, 0"));
        editor->undo();
        const QRect rect = editor->swatchRect(add);
        const QImage shot = editor->viewport()->grab().toImage();
        QCOMPARE(shot.pixelColor(rect.center() * shot.devicePixelRatio()), QColor(255, 0, 0));
        editor->setColorSwatches(false);
        QVERIFY(editor->swatchRect(add).isEmpty());
        editor->setColorSwatches(true);
    }

    void searchHelp()
    {
        CodeEditor* editor = openStates("nav.cns");
        placeCursor(editor, "ChangeState", 3);
        trigger("help_search");
        DocumentationPopup* popup = nullptr;
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (w->objectName() == QLatin1String("docPopup") && w->isVisible())
                popup = qobject_cast<DocumentationPopup*>(w);
        }
        QVERIFY(popup);
        QCOMPARE(popup->searchBox()->text(), QStringLiteral("ChangeState"));
        QTreeWidget* results = popup->results();
        QVERIFY(results->isVisible());
        QCOMPARE(results->topLevelItem(0)->text(0), QStringLiteral("ChangeState"));
        QCOMPARE(results->topLevelItem(0)->text(1), QStringLiteral("State controller"));

        popup->searchBox()->setText(QStringLiteral("animel"));
        QStringList names;
        for (int i = 0; i < results->topLevelItemCount(); ++i)
            names << results->topLevelItem(i)->text(0);
        QVERIFY2(names.contains(QStringLiteral("AnimElem")), qPrintable(names.join(", ")));
        popup->searchBox()->setText(QStringLiteral("ChangeState"));
        QTest::keyClick(popup->searchBox(), Qt::Key_Return);
        QVERIFY(popup->browser()->isVisible());
        QVERIFY(popup->browser()->toPlainText().contains(QStringLiteral("ChangeState")));
        QVERIFY(popup->searchBox()->text().isEmpty());
        popup->close();
    }

    void defaultKeys()
    {
        ActionRegistry& actions = m_context->actions();
        const QList<std::pair<const char*, const char*>> keys = {{"code_goto_definition", "F12"},
                                                                 {"code_find_references", "Shift+F12"},
                                                                 {"code_rename", "Shift+F6"},
                                                                 {"code_bookmark_toggle", "Ctrl+F2"},
                                                                 {"code_bookmark_next", "F2"},
                                                                 {"code_bookmark_prev", "Shift+F2"},
                                                                 {"view_command_palette", "Ctrl+Shift+K"},
                                                                 {"view_quick_open", "Ctrl+Shift+G"},
                                                                 {"nav_back", "Alt+Left"},
                                                                 {"nav_forward", "Alt+Right"},
                                                                 {"help_search", "Shift+F1"}};
        const QStringList conflicts = actions.conflicts();
        for (const auto& [id, key] : keys) {
            QCOMPARE(actions.keys(QLatin1String(id)), QKeySequence(QLatin1String(key)));
            QVERIFY2(!conflicts.contains(QLatin1String(id)), id);
        }
    }

    void commandPalette()
    {
        CodeEditor* editor = openStates("nav.cns");
        editor->foldAll();
        const int header = editor->document()->find(QStringLiteral("[Statedef 0]")).blockNumber();
        QVERIFY(editor->isFolded(header));
        trigger("view_command_palette");
        QuickPicker* picker = openPicker();
        QVERIFY(picker);
        picker->filterBox()->setText(QStringLiteral("unfold all"));
        QCOMPARE(picker->list()->topLevelItem(0)->text(0), QStringLiteral("Unfold all code blocks"));
        QCOMPARE(picker->list()->topLevelItem(0)->text(2), keyText("Ctrl+{"));
        QTest::keyClick(picker->filterBox(), Qt::Key_Return);
        QTRY_VERIFY(!editor->isFolded(header));
    }

    void quickOpen()
    {
        openStates("nav.cns");
        QTRY_VERIFY(m_view->outlines().size() >= 3);
        trigger("view_quick_open");
        QuickPicker* picker = openPicker();
        QVERIFY(picker);
        picker->filterBox()->setText(QStringLiteral("punch"));
        QStringList texts;
        for (int i = 0; i < picker->list()->topLevelItemCount(); ++i)
            texts << picker->list()->topLevelItem(i)->text(0);
        QVERIFY2(texts.contains(QStringLiteral("200 - Light punch")), qPrintable(texts.join(", ")));
        QVERIFY(texts.contains(QStringLiteral("Animation 200 - Light punch")));
        picker->filterBox()->setText(QStringLiteral("sprite 0,1"));
        QCOMPARE(picker->list()->topLevelItem(0)->text(0), QStringLiteral("Sprite 0,1"));
        picker->filterBox()->setText(QStringLiteral("200 - Light"));
        QTest::keyClick(picker->filterBox(), Qt::Key_Return);
        QTRY_VERIFY(currentPath().endsWith(QLatin1String("nav.st")));
        QCOMPARE(m_view->currentCodeEditor()->cursorLine(), 2);
        m_view->navigator()->back();
        QVERIFY(currentPath().endsWith(QLatin1String("nav.cns")));
    }

    void bookmarks()
    {
        CodeEditor* editor = openStates("nav.cns");
        editor->goToLine(3);
        trigger("code_bookmark_toggle");
        editor->goToLine(8);
        trigger("code_bookmark_toggle");
        QCOMPARE(editor->bookmarks(), (QList<int>{2, 7}));
        editor->goToLine(1);
        trigger("code_bookmark_next");
        QCOMPARE(editor->cursorLine(), 3);
        trigger("code_bookmark_next");
        QCOMPARE(editor->cursorLine(), 8);
        trigger("code_bookmark_next");
        QCOMPARE(editor->cursorLine(), 3);
        trigger("code_bookmark_prev");
        QCOMPARE(editor->cursorLine(), 8);
        QTextCursor top(editor->document());
        top.insertText(QStringLiteral("; added\n"));
        QCOMPARE(editor->bookmarks(), (QList<int>{3, 8}));
        editor->undo();
        editor->goToLine(3);
        trigger("code_bookmark_toggle");
        editor->goToLine(8);
        trigger("code_bookmark_toggle");
        QVERIFY(editor->bookmarks().isEmpty());
    }

    void renameState()
    {
        CodeEditor* editor = openStates("nav.st");
        placeCursor(editor, "Statedef 200", 10);
        QString question;
        bool hasDetails = true;
        whenModal<QInputDialog>([](QInputDialog* dialog) {
            dialog->setIntValue(210);
            dialog->accept();
        });
        whenModal<QMessageBox>([&](QMessageBox* box) {
            question = box->text();
            hasDetails = !box->detailedText().isEmpty();
            box->button(QMessageBox::Ok)->click();
        });
        trigger("code_rename");
        QVERIFY2(question.startsWith(QStringLiteral("State 200 becomes 210 in 3 places:\n\n")), qPrintable(question));
        QVERIFY2(question.contains(QStringLiteral("nav.cmd, line 9: value = 200")), qPrintable(question));
        QVERIFY(!hasDetails);
        auto textOf = [this](const char* file) {
            return qobject_cast<CodeFile*>(m_view->project()->file(m_dir.filePath(file)))->document();
        };
        QVERIFY(textOf("nav.st")->toPlainText().contains(QStringLiteral("[Statedef 210]")));
        QVERIFY(textOf("nav.cns")->toPlainText().contains(QStringLiteral("value = 210")));
        QVERIFY(textOf("nav.cmd")->toPlainText().contains(QStringLiteral("value = 210")));
        for (const char* file : {"nav.st", "nav.cns", "nav.cmd"})
            textOf(file)->undo();
        QVERIFY(textOf("nav.cns")->toPlainText().contains(QStringLiteral("value = 200")));

        QString warning;
        whenModal<QInputDialog>([](QInputDialog* dialog) {
            dialog->setIntValue(0);
            dialog->accept();
        });
        whenModal<QMessageBox>([&warning](QMessageBox* box) {
            warning = box->text();
            box->button(QMessageBox::Ok)->click();
        });
        trigger("code_rename");
        QCOMPARE(warning, QStringLiteral("State 0 already exists."));
        QVERIFY(textOf("nav.st")->toPlainText().contains(QStringLiteral("[Statedef 200]")));
    }

    void completionDescriptions()
    {
        CodeEditor* editor = openStates("nav.cns");
        editor->setFocus();
        QTextCursor end(editor->document()->find(QStringLiteral("mul = 256")).block());
        end.movePosition(QTextCursor::EndOfBlock);
        editor->setTextCursor(end);
        QTest::keyClick(editor, Qt::Key_Return);
        QTest::keyClicks(editor, QStringLiteral("ti"));
        QTRY_VERIFY(editor->isCompleting());
        QStringList words;
        const QAbstractItemModel* model = editor->completer()->popup()->model();
        for (int row = 0; row < model->rowCount(); ++row)
            words << model->index(row, 0).data().toString();
        QVERIFY2(words.contains(QStringLiteral("time")), qPrintable(words.join(", ")));
        QVERIFY(!words.contains(QStringLiteral("add")));
        editor->completer()->popup()->hide(); // what Esc does in the list
        while (editor->document()->isUndoAvailable())
            editor->undo();
        end.movePosition(QTextCursor::End);
        editor->setTextCursor(end);

        QTest::keyClick(editor, Qt::Key_Return);
        QTest::keyClicks(editor, QStringLiteral("[State 0, next]"));
        QTest::keyClick(editor, Qt::Key_Return);
        QTest::keyClicks(editor, QStringLiteral("type = Chan"));
        QTRY_VERIFY(editor->isCompleting());
        QTRY_VERIFY(editor->completionDetail() && editor->completionDetail()->isVisible());
        QVERIFY(!editor->completionDetail()->text().isEmpty());
        editor->completer()->popup()->hide(); // what Esc does in the list
        QTRY_VERIFY(!editor->completionDetail()->isVisible());
        while (editor->document()->isUndoAvailable())
            editor->undo();
    }

    void typoFix()
    {
        CodeEditor* editor = openStates("nav.cns");
        const int line = editor->document()->find(QStringLiteral("Tiem")).blockNumber();
        QTRY_VERIFY(!editor->markerMessageAt(pointAt(editor, "Tiem", 2)).isEmpty());
        QVERIFY(editor->markerMessageAt(pointAt(editor, "Tiem", 2)).contains(QStringLiteral("Did you mean Time?")));
        QMenu* menu = editor->createContextMenu(pointAt(editor, "Tiem", 2));
        QAction* fix = menu->actions().value(0);
        QVERIFY(fix);
        QCOMPARE(fix->text(), QStringLiteral("Change to Time"));
        fix->trigger();
        editor->releaseContextMenu(menu);
        QCOMPARE(editor->document()->findBlockByNumber(line).text(), QStringLiteral("trigger1 = Time > 3"));
        editor->undo();
    }

    void fieldDescriptions()
    {
        m_context->actions().action("editor_anim")->trigger();
        auto* time = m_window->findChild<QWidget*>(QStringLiteral("anim_frame_time"));
        QVERIFY(time);
        QVERIFY2(time->toolTip().contains(QStringLiteral("ticks")), qPrintable(time->toolTip()));
    }

private:
    void trigger(const char* id)
    {
        QAction* action = m_context->actions().action(id);
        QVERIFY2(action && action->isEnabled(), id);
        action->trigger();
    }

    CodeEditor* openStates(const char* file)
    {
        m_context->actions().action("editor_st")->trigger();
        QTabWidget* tabs = m_view->fileTabs(QStringLiteral("states"));
        for (int i = 0; tabs && i < tabs->count(); ++i) {
            if (tabs->widget(i)->property("filePath").toString().endsWith(QLatin1String(file)))
                tabs->setCurrentIndex(i);
        }
        if (QString(file).endsWith(QLatin1String(".cmd")))
            m_context->actions().action("editor_cmd")->trigger();
        return m_view->currentCodeEditor();
    }

    static QuickPicker* openPicker()
    {
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (auto* picker = qobject_cast<QuickPicker*>(w); picker && picker->isVisible())
                return picker;
        }
        return nullptr;
    }

    QString currentPath() const { return tabPath(m_view->fileTabs(m_view->currentEditor())); }

    static int position(CodeEditor* editor, const char* text, int skip)
    {
        return int(editor->toPlainText().indexOf(QLatin1String(text))) + skip;
    }

    static void placeCursor(CodeEditor* editor, const char* text, int skip)
    {
        QTextCursor cursor = editor->textCursor();
        cursor.setPosition(position(editor, text, skip));
        editor->setTextCursor(cursor);
    }

    static QPoint pointAt(CodeEditor* editor, const char* text, int skip)
    {
        QTextCursor cursor(editor->document());
        cursor.setPosition(position(editor, text, skip));
        editor->setTextCursor(cursor);
        editor->ensureCursorVisible();
        return editor->cursorRect(cursor).center() + QPoint(2, 0);
    }

    AppContext* m_context = nullptr;
    QTemporaryDir m_dir;
    MainWindow* m_window = nullptr;
    ProjectView* m_view = nullptr;
};

QTEST_MAIN(CodeNavigationTest)
#include "CodeNavigationTest.moc"
