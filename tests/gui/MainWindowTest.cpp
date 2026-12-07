#include "shell/MainWindow.h"
#include "GuiTestSupport.h"
#include "core/actions/ActionRegistry.h"
#include "core/app/AppContext.h"
#include "core/app/Messages.h"
#include "core/app/Paths.h"
#include "core/code/CodeEditor.h"
#include "core/debug/Breakpoints.h"
#include "core/debug/ProcessMemory.h"
#include "core/engine/Engine.h"
#include "core/engine/EngineDebugSession.h"
#include "core/engine/EngineWorkspace.h"
#include "core/engine/RunConfiguration.h"
#include "core/project/Archives.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/project/ZipArchive.h"
#include "core/settings/Config.h"
#include "core/settings/History.h"
#include "core/sounds/SoundDocument.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/PaletteEdits.h"
#include "core/sprites/SpriteDocument.h"
#include "core/sprites/SpriteFile.h"
#include "core/theme/ColorSet.h"
#include "core/theme/ThemeManager.h"
#include "core/widgets/EPanelWidget.h"
#include "core/widgets/GraphicsView.h"
#include "core/widgets/ImageCanvas.h"
#include "core/widgets/PaletteWidget.h"
#include "core/widgets/TimelineWidget.h"
#include "core/widgets/WaveformView.h"
#include "formats/codecs/Png.h"
#include "formats/snd/SndDocument.h"
#include "formats/wav/WavFile.h"
#include "shell/AdvancedPaletteEditor.h"
#include "shell/AdvancedSearchPanel.h"
#include "shell/AnimationPage.h"
#include "shell/AnimationsEditor.h"
#include "shell/BackgroundsEditor.h"
#include "shell/BackgroundsPage.h"
#include "shell/BottomDock.h"
#include "shell/BusyWindow.h"
#include "shell/CodePage.h"
#include "shell/ControllerTemplatesWidget.h"
#include "shell/DebuggerPanels.h"
#include "shell/FileDialogs.h"
#include "shell/ImageEditor.h"
#include "shell/OrganizerBinding.h"
#include "shell/ProjectView.h"
#include "shell/QuickFindBar.h"
#include "shell/SoundPage.h"
#include "shell/SoundsEditor.h"
#include "shell/SpritePage.h"
#include "shell/SpritesEditor.h"
#include "shell/StatusBar.h"
#include "shell/dialogs/FirstRunDialog.h"
#include "shell/dialogs/PaletteDialogs.h"
#include "shell/dialogs/ScriptEditorDialog.h"
#include "shell/dialogs/SnippetEditorDialog.h"
#include "shell/dialogs/StateControllerDialog.h"
#include "stubs/FakeEngineMemory.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QCommandLinkButton>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDropEvent>
#include <QFile>
#include <QHelpEvent>
#include <QInputDialog>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTextEdit>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>
#include <QTreeView>
#include <QUndoStack>
#include <QUrl>
#include <QWizard>

#include <cstdlib>

using namespace OFS;
using namespace OFS::GuiTest;

namespace {

// Answers Project > New with the template at `row` of the first tab, or with none when row is -1.
void chooseTemplate(int row)
{
    whenModal<QDialog>([row](QDialog* dialog) {
        QCOMPARE(dialog->objectName(), QStringLiteral("ProjDlg"));
        auto* tabs = dialog->findChild<QTabWidget*>("tabs");
        QVERIFY(tabs);
        if (row >= 0)
            qobject_cast<QListWidget*>(tabs->widget(0))->setCurrentRow(row);
        dialog->findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok)->click();
    });
}

void answerEmptyWizard(const QString& choice)
{
    whenModal<QWizard>([choice](QWizard* wizard) {
        QCOMPARE(wizard->windowTitle(), QStringLiteral("Empty project"));
        // Not Windows' own look, which ignores the theme.
        QCOMPARE(wizard->wizardStyle(), QWizard::ModernStyle);
        for (QRadioButton* radio : wizard->currentPage()->findChildren<QRadioButton*>()) {
            if (radio->text() == choice)
                radio->setChecked(true);
        }
        wizard->button(QWizard::FinishButton)->click();
    });
}

} // namespace

class UrlRecorder : public QObject
{
    Q_OBJECT

public:
    QList<QUrl> urls;

public Q_SLOTS:
    void open(const QUrl& url) { urls << url; }
};

class MainWindowTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        m_context = makeContext();
        QVERIFY(m_dir.isValid());

        writeFile(m_dir.filePath("fighter.def"), "; test character\n"
                                                 "[Info]\nname = \"Test Fighter\"\nmugenversion = 1.0\n"
                                                 "[Files]\ncmd = fighter.cmd\ncns = fighter.cns\nst = fighter.cns\n"
                                                 "sprite = fighter.sff\nanim = fighter.air\nsound = fighter.snd\n");
        writeFile(m_dir.filePath("fighter.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        writeFile(m_dir.filePath("fighter.cns"), "[Data]\nlife = 1000\n");
        writeFile(m_dir.filePath("fighter.air"), "[Begin Action 0]\n0,0, 0,0, 10\n");
        writeFile(m_dir.filePath("stage.def"), "[Info]\nname = \"Test Stage\"\n[Camera]\nstartx = 0\n"
                                               "[BGdef]\nspr = stage.sff\n[BG 1]\ntype = normal\n");
    }

    void cleanupTestCase() { delete m_context; }
    void cleanup() { dropPendingAnswers(); }

    void noProject()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCOMPARE(window.windowTitle(), QStringLiteral("Open Factory Studio"));
        QCOMPARE(visibleMenuTitles(window), (QStringList{"Project", "Edit", "View", "Debug", "Tools", "Help"}));
        QCOMPARE(toolBarIds(window.mainToolBar()),
                 (QStringList{"file_new", "file_close", "file_open", "file_save", "|", "file_load_backup",
                              "file_backup", "|", "file_run", "|", "tools_options"}));
        QVERIFY(!window.extraToolBar()->isVisible());

        ActionRegistry& actions = m_context->actions();
        QCOMPARE(actions.action("file_new")->text(), "New\t (" + keyText("Ctrl+N") + ')');
        QCOMPARE(actions.action("file_open")->text(), "Open...\t (" + keyText("Ctrl+O") + ')');
        QVERIFY(!actions.action("file_save")->isEnabled());
        QVERIFY(actions.action("edit_find_replace_multi")->isEnabled());
        QVERIFY(!actions.action("edit_undo")->isEnabled());
        QVERIFY(actions.action("breakpoint_add")->isEnabled());
        QVERIFY(!actions.action("debug_step_over")->isEnabled());

        QStringList project;
        for (QAction* a : menu(window, "menu_project")->actions())
            project << (a->isSeparator() ? QStringLiteral("|") : a->text().section(QLatin1Char('\t'), 0, 0));
        QCOMPARE(project, (QStringList{"New",
                                       "Open...",
                                       "Open from archive...",
                                       "Open single file...",
                                       "Open recent",
                                       "Save",
                                       "Save as...",
                                       "|",
                                       "Close",
                                       "Close all",
                                       "Close others",
                                       "|",
                                       "Create backup",
                                       "Load backup",
                                       "|",
                                       "Run in engine...",
                                       "|",
                                       "Welcome screen",
                                       "|",
                                       "Exit"}));
    }

    void openingShowsNoStrayWindows()
    {
        struct Watcher : QObject
        {
            QWidget* main = nullptr;
            QStringList shown;
            QString loading;
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                auto* widget = qobject_cast<QWidget*>(watched);
                if (event->type() == QEvent::Hide && widget && widget->objectName() == QLatin1String("busyWindow")) {
                    if (auto* busy = qobject_cast<QProgressDialog*>(widget))
                        loading =
                            QStringLiteral("%1 %2/%3").arg(busy->windowTitle()).arg(busy->value()).arg(busy->maximum());
                }
                if (event->type() == QEvent::Show && widget && widget->isWindow() && widget != main &&
                    widget->objectName() != QLatin1String("busyWindow") && !qobject_cast<QMenu*>(widget) &&
                    !widget->inherits("QTipLabel"))
                    shown << QStringLiteral("%1 '%2' %3x%4")
                                 .arg(QLatin1String(widget->metaObject()->className()), widget->objectName())
                                 .arg(widget->width())
                                 .arg(widget->height());
                return false;
            }
        };
        MainWindow window(*m_context);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        Watcher watcher;
        watcher.main = &window;
        qApp->installEventFilter(&watcher);
        const bool opened = window.openProject(m_dir.filePath("fighter.def"));
        QTest::qWait(200);
        qApp->removeEventFilter(&watcher);
        QVERIFY(opened);
        QVERIFY2(watcher.shown.isEmpty(), qPrintable(watcher.shown.join(QLatin1String(", "))));
        // One step per editor and file, so more than 8 for this character.
        QVERIFY2(watcher.loading.startsWith(QLatin1String("Loading project... ")), qPrintable(watcher.loading));
        const QStringList steps = watcher.loading.section(QLatin1Char(' '), -1).split(QLatin1Char('/'));
        QCOMPARE(steps.value(0), steps.value(1));
        QVERIFY(steps.value(1).toInt() > 8);
    }

    void dialogHelpButtons()
    {
        installDialogHelpButtons(*qobject_cast<QApplication*>(qApp));
        QDialog dialog;
        dialog.show();
        QVERIFY(dialog.windowFlags().testFlag(Qt::WindowContextHelpButtonHint));
        QMessageBox box;
        box.show();
        QVERIFY(!box.windowFlags().testFlag(Qt::WindowContextHelpButtonHint));
    }

    // Text from files that looks like HTML shows as written, so it can't load images.
    void plainTextMessages()
    {
        showPlainTextMessages(*qobject_cast<QApplication*>(qApp));
        const QString text = QStringLiteral("<img src=\"//server/share/x.png\"> is not a project.");
        Qt::TextFormat format = Qt::AutoText;
        QTimer::singleShot(0, this, [&format] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            format = box->findChild<QLabel*>("qt_msgbox_label")->textFormat();
            box->accept();
        });
        QMessageBox::warning(nullptr, QStringLiteral("Open archive"), text);
        QCOMPARE(format, Qt::PlainText);

        QCOMPARE(asPlainText(QStringLiteral("Animation 810")), QStringLiteral("Animation 810"));
        QVERIFY(asPlainText(text).contains(QStringLiteral("&lt;img")));
    }

    void characterProject()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        QCOMPARE(window.windowTitle(), QStringLiteral("Test Fighter - Open Factory Studio"));
        QCOMPARE(visibleMenuTitles(window),
                 (QStringList{"Project", "Edit", "View", "Debug", "Palettes", "Backgrounds", "Sprites", "Animations",
                              "Commands", "States", "Sounds", "Tools", "Help"}));

        ActionRegistry& actions = m_context->actions();
        QVERIFY(actions.action("editor_def")->isChecked());
        QVERIFY(actions.action("editor_cmd")->isVisible());
        QVERIFY(!actions.action("editor_bg")->isVisible());
        QVERIFY(actions.action("file_save")->isEnabled());
        QVERIFY(!actions.action("bgs_add")->isEnabled());
        QVERIFY(actions.action("st_throw")->isEnabled());

        QCOMPARE(toolBarIds(window.extraToolBar()).first(), QStringLiteral("editor_new"));
        QVERIFY(toolBarIds(window.extraToolBar()).contains(QStringLiteral("code_comment")));
        QCOMPARE(window.ofsStatusBar()->section(3), QStringLiteral("Project: Character, M.U.G.E.N 1.0"));
        QVERIFY(window.ofsStatusBar()->section(0).startsWith(QStringLiteral("Line: 1, Column: 1, Line count: ")));

        ProjectView* view = window.currentProjectView();
        QVERIFY(view);
        QCOMPARE(view->editorIds(),
                 (QStringList{"definitions", "sprites", "animations", "commands", "states", "emulator"}));
        // fighter.snd does not exist, so there is no Sounds editor.
        auto* left = view->findChild<EPanelWidget*>("leftPanel");
        auto* right = view->findChild<EPanelWidget*>("rightPanel");
        QCOMPARE(left->title(), QStringLiteral("Definitions"));
        QVERIFY(!right->isVisible());

        actions.action("editor_spr")->trigger();
        QCOMPARE(view->currentEditor(), QStringLiteral("sprites"));
        QCOMPARE(left->title(), QStringLiteral("Sprites"));
        QVERIFY(right->isVisible());
        QCOMPARE(right->title(), QStringLiteral("Palettes"));
        QVERIFY(!actions.action("code_comment")->isEnabled());
        QVERIFY(toolBarIds(window.extraToolBar()).contains(QStringLiteral("view_zoomin")));
        QCOMPARE(window.ofsStatusBar()->section(0), QStringLiteral("Position: 0, 0"));

        QVERIFY(view->findChild<QScrollBar*>("spr_sel"));
        QVERIFY(view->findChild<QToolButton*>("spr_add"));
        QCOMPARE(view->findChild<QLabel*>("spr_grp_lb")->text(), QStringLiteral("Group:"));

        QCOMPARE(actions.action("spr_add")->shortcut(), QKeySequence("Ctrl+A"));
        QVERIFY(actions.action("anim_add")->shortcut().isEmpty());
        actions.action("editor_anim")->trigger();
        QVERIFY(actions.action("spr_add")->shortcut().isEmpty());
        QCOMPARE(actions.action("anim_add")->shortcut(), QKeySequence("Ctrl+A"));
        QCOMPARE(right->title(), QStringLiteral("Sprite explorer"));

        actions.action("file_close")->trigger();
        QCOMPARE(window.windowTitle(), QStringLiteral("Open Factory Studio"));
        QVERIFY(!window.currentProjectView());
    }

    void stageProject()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("stage.def")));
        ActionRegistry& actions = m_context->actions();
        QVERIFY(actions.action("editor_bg")->isVisible());
        QVERIFY(!actions.action("editor_cmd")->isVisible());
        QVERIFY(!actions.action("editor_snd")->isVisible());
        QVERIFY(actions.action("bgs_add")->isEnabled());
        QVERIFY(!actions.action("st_throw")->isEnabled());
        QCOMPARE(window.ofsStatusBar()->section(3), QStringLiteral("Project: Stage, DOS M.U.G.E.N beta"));
    }

    void encodingMenu()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        m_context->actions().action("editor_def")->trigger();
        QMenu* encodings = menu(window, "menu_encoding");
        QVERIFY(encodings);
        QVERIFY(encodings->menuAction()->isEnabled());
        auto find = [encodings](const QString& text) -> QAction* {
            Q_EMIT encodings->aboutToShow();
            for (QAction* a : encodings->actions()) {
                if (a->text() == text)
                    return a;
            }
            return nullptr;
        };
        QAction* utf8 = find("Unicode\tUTF-8");
        QVERIFY(utf8);
        QVERIFY(utf8->isChecked());
        const auto listed = encodings->actions();
        QCOMPARE(std::count_if(listed.begin(), listed.end(), [](QAction* a) { return a->isVisible(); }), 60);

        Config& config = m_context->config();
        config.setValue("showmsg_enc_reload", "1"); // Always
        find("Latin/Western European\twindows-1252, CP1252")->trigger();
        QCOMPARE(window.ofsStatusBar()->section(2), QStringLiteral("Encoding: windows-1252"));
        QVERIFY(find("Latin/Western European\twindows-1252, CP1252")->isChecked());
        QVERIFY(!window.currentProjectView()->project()->isModified());

        config.setValue("showmsg_enc_reload", "2"); // Never
        find("Unicode\tUTF-8")->trigger();
        QCOMPARE(window.ofsStatusBar()->section(2), QStringLiteral("Encoding: UTF-8"));
        QVERIFY(window.currentProjectView()->project()->isModified());

        config.setValue("showmsg_enc_reload", "1");
        find("Unicode\tUTF-8")->trigger();
        QVERIFY(window.currentProjectView()->project()->isModified());
        find("System default\tSystem")->trigger();
        QVERIFY(!window.currentProjectView()->project()->isModified());
        config.setValue("showmsg_enc_reload", "");

        m_context->actions().action("editor_spr")->trigger();
        QVERIFY(!encodings->menuAction()->isEnabled());
    }

    void searchTools()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_def")->trigger();
        CodeEditor* editor = window.currentProjectView()->currentCodeEditor();
        QVERIFY(editor);
        Config& config = m_context->config();

        auto* bar = window.findChild<QWidget*>("quickFind");
        QVERIFY(bar);
        QVERIFY(!bar->isVisible());
        actions.action("edit_find_replace")->trigger();
        QVERIFY(bar->isVisible());
        QVERIFY(config.boolValue("show_quicksearch"));
        auto* find = bar->findChild<QLineEdit*>("quickSearchFind");
        auto* replace = bar->findChild<QLineEdit*>("quickSearchReplace");
        find->setText("fighter");
        bar->findChild<QPushButton*>("quickSearchFindBut")->click();
        QCOMPARE(editor->textCursor().selectedText(), QStringLiteral("Fighter"));
        QCOMPARE(editor->cursorLine(), 3);
        bar->findChild<QPushButton*>("quickSearchFindBut")->click();
        QCOMPARE(editor->cursorLine(), 6); // cmd = fighter.cmd
        bar->findChild<QToolButton*>("quickSearchCase")->setChecked(true);
        QVERIFY(config.boolValue("quicksearch_case"));
        find->setText("Fighter");
        bar->findChild<QPushButton*>("quickSearchFindBut")->click(); // wraps around to line 3
        QCOMPARE(editor->cursorLine(), 3);
        replace->setText("Brawler");
        bar->findChild<QPushButton*>("quickSearchReplaceBut")->click();
        QVERIFY(editor->toPlainText().contains("name = \"Test Brawler\""));
        bar->findChild<QToolButton*>("quickSearchCase")->setChecked(false);
        find->setText("fighter\\.(\\w+)");
        replace->setText("%1.fighter");
        bar->findChild<QToolButton*>("quickSearchRegExp")->setChecked(true);
        bar->findChild<QPushButton*>("quickSearchReplaceAllBut")->click();
        QVERIFY(editor->toPlainText().contains("cmd = cmd.fighter"));
        QVERIFY(editor->toPlainText().contains("anim = air.fighter"));
        bar->findChild<QToolButton*>("quickSearchRegExp")->setChecked(false);
        find->setText("no such text");
        QString message;
        QTimer::singleShot(0, this, [&message] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            message = box->windowTitle() + QLatin1Char('|') + box->text();
            box->accept();
        });
        bar->findChild<QPushButton*>("quickSearchFindBut")->click();
        QCOMPARE(message, boxTitle("Find") + "|Nothing found!");
        QVERIFY(find->property("notFound").toBool());
        bar->findChild<QToolButton*>("quickSearchClose")->click();
        QVERIFY(!bar->isVisible());
        QVERIFY(!config.boolValue("show_quicksearch"));

        actions.action("edit_find_replace_multi")->trigger();
        auto* dialog = window.findChild<QDialog*>("FindDlgMlt");
        QVERIFY(dialog);
        QVERIFY(dialog->isVisible());
        QCOMPARE(dialog->windowTitle(), QStringLiteral("Find/Replace (multi-line)"));
        QVERIFY(config.boolValue("show_find_multi"));
        dialog->findChild<QPlainTextEdit*>("findTxt")->setPlainText("[Info]\nname");
        editor->moveCursor(QTextCursor::End);
        dialog->findChild<QPushButton*>("next_but")->click();
        QCOMPARE(editor->textCursor().selectedText(), QString("[Info]") + QChar::ParagraphSeparator + "name");
        dialog->findChild<QPlainTextEdit*>("replaceTxt")->setPlainText("[Info]\n; renamed\nname");
        dialog->findChild<QPushButton*>("all_but")->click();
        QVERIFY(editor->toPlainText().contains("[Info]\n; renamed\nname = "));
        dialog->close();
        QVERIFY(!config.boolValue("show_find_multi"));

        QTimer::singleShot(0, this, [] {
            auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(input);
            QCOMPARE(input->objectName(), QStringLiteral("GoToDlg"));
            QCOMPARE(input->windowTitle(), QStringLiteral("Number"));
            QCOMPARE(input->intMaximum(), 99999999);
            input->setIntValue(5);
            input->accept();
        });
        actions.action("code_goto")->trigger();
        QCOMPARE(editor->cursorLine(), 5);

        editor->document()->setModified(false);
    }

    void welcomeTabAndHistory()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        QVERIFY(window.openProject(m_dir.filePath("stage.def")));
        QCOMPARE(window.projectViews().size(), 2);
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        QCOMPARE(window.projectViews().size(), 2);
        QCOMPARE(window.currentProjectView()->project()->name(), QStringLiteral("Test Fighter"));

        window.showWelcomeTab();
        QVERIFY(window.isWelcomeCurrent());
        QCOMPARE(window.windowTitle(), QStringLiteral("Open Factory Studio"));
        QVERIFY(!window.extraToolBar()->isVisible());

        window.closeAllProjects();
        QVERIFY(window.projectViews().isEmpty());
        QCOMPARE(m_context->history().entries().size(), 2);
        QCOMPARE(m_context->history().entries().first().name, QStringLiteral("Test Stage"));
    }

    // A sprite file that can't be read says why in the Issues panel instead of leaving an empty editor.
    void unreadableSpriteFile()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("u.def"), "[Info]\nname = \"U\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = u.cns\nsprite = u.sff\nsound = gone.snd\n");
        writeFile(dir.filePath("u.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("u.sff"), QByteArray("ElecbyteSpr\0broken", 18));
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("u.def")));
        m_context->actions().action("editor_spr")->trigger();
        ProjectView* view = window.currentProjectView();
        const QString sffPath = QDir::fromNativeSeparators(dir.filePath("u.sff"));
        QTRY_COMPARE(view->issues().value(sffPath).size(), 1);
        QVERIFY(view->issues().value(sffPath).first().message.contains(QStringLiteral("u.sff is not a sprite file")));
        // A file the project names but that isn't there says so too.
        m_context->actions().action("editor_snd")->trigger();
        const QString sndPath = QDir::fromNativeSeparators(dir.filePath("gone.snd"));
        QTRY_COMPARE(view->issues().value(sndPath).size(), 1);
        QCOMPARE(view->issues().value(sndPath).first().message,
                 QStringLiteral("gone.snd is named in the project, but the file isn't there."));
    }

    void validationIssues()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("bad.def"), "[Info]\nname = \"Bad\"\nmugenversion = 1.0\n"
                                           "[Files]\ncmd = bad.cmd\ncns = bad.cns\nsprite = bad.sff\n"
                                           "anim = bad.air\n");
        const Formats::Bytes sff = Formats::SffDocument().write().value();
        writeFile(dir.filePath("bad.sff"),
                  QByteArray(reinterpret_cast<const char*>(sff.data()), qsizetype(sff.size())));
        writeFile(dir.filePath("bad.air"), "");
        writeFile(dir.filePath("bad.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        writeFile(dir.filePath("bad.cns"), "[Data]\nlife = 1000\n"
                                           "[Statedef 200]\ntype = Q\n"
                                           "[State 200, 1]\ntype = ChangeState\ntrigger1 = 1\nvalue = 0\nbogus = 1\n");
        MainWindow window(*m_context);
        window.show();
        auto* bottomTabs = window.findChild<QTabBar*>("bottomTabs");
        QVERIFY(bottomTabs);
        QCOMPARE(bottomTabs->tabToolTip(0), QStringLiteral("No issues found!"));
        QVERIFY(window.openProject(dir.filePath("bad.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_st")->trigger();
        ProjectView* view = window.currentProjectView();
        QCOMPARE(view->currentEditor(), QStringLiteral("states"));

        auto* issues = window.findChild<QTableView*>("issuesView");
        QVERIFY(issues);
        QTRY_COMPARE(issues->model()->rowCount(), 2);
        QStringList messages;
        for (int row = 0; row < 2; ++row)
            messages << issues->model()->index(row, 0).data().toString();
        messages.sort();
        QCOMPARE(messages, (QStringList{"Unknown keyword 'Q'", "Unknown parameter 'bogus' for 'ChangeState' block"}));
        QCOMPARE(issues->model()->index(0, 1).data().toString(), QStringLiteral("bad.cns"));
        QCOMPARE(window.ofsStatusBar()->section(1), QStringLiteral("Syntax error count: 2"));
        QCOMPARE(bottomTabs->tabToolTip(0), QStringLiteral("2 error(s) found!"));

        CodeEditor* editor = view->currentCodeEditor();
        // Resting on the underlined word shows its message.
        {
            QTextCursor q(editor->document()->findBlockByNumber(3));
            q.setPosition(q.position() + int(q.block().text().indexOf(QLatin1Char('Q'))));
            editor->setTextCursor(q);
            editor->ensureCursorVisible();
            const QRect r = editor->cursorRect(q);
            QCOMPARE(editor->markerMessageAt(QPoint(r.left() + 2, r.center().y())),
                     QStringLiteral("Unknown keyword 'Q'"));
        }
        editor->goToLine(1);
        actions.action("code_next_error")->trigger();
        QCOMPARE(editor->cursorLine(), 4);
        actions.action("code_next_error")->trigger();
        QCOMPARE(editor->cursorLine(), 9);
        actions.action("code_prev_error")->trigger();
        QCOMPARE(editor->cursorLine(), 4);
        actions.action("editor_cmd")->trigger();
        int row = 0;
        while (row < 2 && !issues->model()->index(row, 0).data().toString().startsWith("Unknown parameter"))
            ++row;
        Q_EMIT issues->doubleClicked(issues->model()->index(row, 2));
        QCOMPARE(view->currentEditor(), QStringLiteral("states"));
        QCOMPARE(view->currentCodeEditor()->cursorLine(), 9);

        // The issues update after the edit pause.
        QTextCursor cursor(editor->document()->findBlockByNumber(8));
        cursor.select(QTextCursor::LineUnderCursor);
        cursor.insertText("ctrl = 1");
        QTRY_COMPARE(issues->model()->rowCount(), 1);
        QTRY_COMPARE(window.ofsStatusBar()->section(1), QStringLiteral("Syntax error count: 1"));
        QCOMPARE(bottomTabs->tabToolTip(0), QStringLiteral("1 error(s) found!"));
        editor->document()->setModified(false);
    }

    void menuTitleTips()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QMenuBar* bar = window.menuBar();
        if (bar->isNativeMenuBar())
            QSKIP("The menu bar belongs to the system");
        QAction* project = bar->actions().first();
        const QPoint at = bar->actionGeometry(project).center();
        QHelpEvent help(QEvent::ToolTip, at, bar->mapToGlobal(at));
        QApplication::sendEvent(bar, &help);
        QTRY_COMPARE(QToolTip::text(), QStringLiteral("Project"));
        QToolTip::hideText();
    }

    void documentationPopup()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("doc.def"), "[Info]\nname = \"Doc\"\nmugenversion = 1.1\n"
                                           "[Files]\ncns = doc.cns\nsprite = doc.sff\nanim = doc.air\n");
        writeFile(dir.filePath("doc.cns"),
                  "[Statedef 0]\ntype = S\n"
                  "[State 0, a]\ntype = ChangeState\ntrigger1 = AnimTime = 0\nvalue = 0 ; Time\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("doc.def")));
        m_context->actions().action("editor_st")->trigger();
        ProjectView* view = window.currentProjectView();
        CodeEditor* editor = view->currentCodeEditor();
        QVERIFY(editor);
        const QString text = editor->toPlainText();
        auto target = [&](const char* word, int skip = 0) {
            return editor->documentationTarget(int(text.indexOf(QLatin1String(word))) + skip);
        };
        QCOMPARE(target("ChangeState", 3), (std::pair<QString, QString>{"sctrl", "ChangeState"}));
        QCOMPARE(target("AnimTime"), (std::pair<QString, QString>{"trigger", "AnimTime"}));
        QCOMPARE(target("type = S").first, QStringLiteral("statedef"));
        QCOMPARE(target("Time\n").first, QString());               // inside a comment
        QCOMPARE(target("S\n").first, QStringLiteral("statedef")); // a value opens its key
        QVERIFY(editor->documentationTopic(int(text.indexOf("S\n"))).weak);

        // A number that points somewhere goes there, though its key has documentation too.
        {
            QSignalSpy docs(editor, &CodeEditor::documentationRequested);
            QSignalSpy goes(editor, &CodeEditor::referenceRequested);
            QTextCursor at(editor->document());
            at.setPosition(int(text.indexOf("0 ; Time")));
            QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::ControlModifier, editor->cursorRect(at).center());
            QCOMPARE(goes.size(), 1);
            QCOMPARE(docs.size(), 0);
        }

        Engine* engine = view->engine();
        QVERIFY(engine->documentationPage(*view->project(), "sctrl", "Explod").endsWith("/1.1/sctrl.explod.html"));
        QVERIFY(engine->documentationPage(*view->project(), "sctrl", "changestate")
                    .endsWith("/common/sctrl.changestate.html"));
        QVERIFY(engine->documentationPage(*view->project(), "sctrl", "NoSuchController").isEmpty());

        QTextCursor cursor(editor->document());
        cursor.setPosition(int(text.indexOf("ChangeState")) + 2);
        const QPoint point = editor->cursorRect(cursor).center();
        QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::ControlModifier, point);
        QFrame* popup = nullptr;
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (w->objectName() == QLatin1String("docPopup") && w->isVisible())
                popup = qobject_cast<QFrame*>(w);
        }
        QVERIFY(popup);
        QCOMPARE(popup->size(), QSize(640, 480));
        QVERIFY(!(popup->windowFlags() & Qt::WindowStaysOnTopHint));
        QVERIFY(popup->findChild<QTextBrowser*>("docBrowser")->toPlainText().contains("ChangeState"));
        QTest::keyClick(popup, Qt::Key_Escape);
        QTRY_VERIFY(!popup->isVisible());

        // Two rounds, because the Code submenu must survive being shown.
        for (int round = 0; round < 2; ++round) {
            QStringList captions;
            QTimer::singleShot(0, this, [&captions] {
                auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                QVERIFY(menu);
                for (QAction* a : menu->actions())
                    captions << (a->isSeparator() ? QStringLiteral("|") : a->text().section('\t', 0, 0));
                menu->close();
            });
            QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(5, 5),
                                    editor->viewport()->mapToGlobal(QPoint(5, 5)));
            QApplication::sendEvent(editor->viewport(), &event);
            QCOMPARE(captions.last(), QStringLiteral("Code"));
            QCOMPARE(captions.at(captions.size() - 2), QStringLiteral("|"));
        }
        QVERIFY(window.findChild<QMenu*>("menu_code"));
        QVERIFY(window.findChild<QMenu*>("menu_code")->menuAction()->isVisible());
    }

    void elecbyteDocumentation()
    {
        QTemporaryDir engine;
        for (const char* folder : {"data", "docs", "chars/doc"})
            QVERIFY(QDir(engine.path()).mkpath(QString::fromLatin1(folder)));
        writeFile(engine.filePath("data/common1.cns"), "[Statedef 0]\ntype = S\n");
        writeFile(engine.filePath("docs/sctrls.html"),
                  "<div class=\"section\" id=\"hitdef\"><h2>HitDef</h2><p>Starts an attack here. More.</p>"
                  "<dl><dt>pausetime = <em>p1</em>, <em>p2</em> (int)</dt><dd>How long both players stop.</dd></dl>"
                  "<p>See <a href=\"#changestate\">ChangeState</a>.</p></div>"
                  "<div class=\"section\" id=\"changestate\"><h2>ChangeState</h2><p>Goes to a state.</p></div>");
        writeFile(engine.filePath("docs/trigger.html"),
                  "<div class=\"section\" id=\"animelem\"><h2>AnimElem</h2><p>The element test.</p></div>");
        writeFile(engine.filePath("docs/cns.html"), "<div class=\"section\" id=\"movetype\"><h4>movetype</h4>"
                                                    "<p>What the player does.</p></div>");
        writeFile(engine.filePath("chars/doc/doc.def"), "[Info]\nname = \"Doc\"\nmugenversion = 1.1\n"
                                                        "[Files]\ncns = doc.cns\nsprite = doc.sff\nanim = doc.air\n");
        writeFile(engine.filePath("chars/doc/doc.cns"),
                  "[Statedef 200]\ntype = S\nmovetype = A\n"
                  "[State 200, a]\ntype = HitDef\ntrigger1 = AnimElem = 2\npausetime = 10, 10\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(engine.filePath("chars/doc/doc.def")));
        m_context->actions().action("editor_st")->trigger();
        ProjectView* view = window.currentProjectView();
        CodeEditor* editor = view->currentCodeEditor();
        QVERIFY(editor);
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QString text = editor->toPlainText();
        auto pointAt = [&](const char* word, int skip = 2) {
            QTextCursor cursor(editor->document());
            cursor.setPosition(int(text.indexOf(QLatin1String(word))) + skip);
            return editor->cursorRect(cursor).center();
        };

        const DocPage page = view->engine()->documentation(
            *view->project(), editor->documentationTopic(int(text.indexOf("pausetime")) + 2));
        QCOMPARE(page.title, QStringLiteral("HitDef"));
        QCOMPARE(page.anchor, QStringLiteral("param-pausetime"));
        QCOMPARE(page.summary, QStringLiteral("How long both players stop."));
        QVERIFY(page.source.contains(QDir::toNativeSeparators(engine.filePath("docs"))));
        QCOMPARE(view->engine()
                     ->documentation(*view->project(), editor->documentationTopic(int(text.indexOf("movetype")) + 2))
                     .summary,
                 QStringLiteral("What the player does."));

        QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::ControlModifier, pointAt("pausetime"));
        QFrame* popup = nullptr;
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (w->objectName() == QLatin1String("docPopup") && w->isVisible())
                popup = qobject_cast<QFrame*>(w);
        }
        QVERIFY(popup);
        auto* browser = popup->findChild<QTextBrowser*>("docBrowser");
        QVERIFY(browser->toPlainText().contains(QStringLiteral("Starts an attack here.")));
        QVERIFY(popup->findChild<QLabel*>("docSource")->text().contains(QStringLiteral("Elecbyte")));
        Q_EMIT browser->anchorClicked(QUrl(QStringLiteral("ofsdoc:sctrls/changestate")));
        QVERIFY(browser->toPlainText().contains(QStringLiteral("Goes to a state.")));
        QTest::keyClick(popup, Qt::Key_Backspace);
        QVERIFY(browser->toPlainText().contains(QStringLiteral("Starts an attack here.")));
        QTest::keyClick(popup, Qt::Key_Escape);
        QTRY_VERIFY(!popup->isVisible());

        QTest::mouseMove(editor->viewport(), pointAt("AnimElem"));
        QMouseEvent move(QEvent::MouseMove, pointAt("AnimElem"), editor->viewport()->mapToGlobal(pointAt("AnimElem")),
                         Qt::NoButton, Qt::NoButton, Qt::ControlModifier);
        QApplication::sendEvent(editor->viewport(), &move);
        bool underlined = false;
        for (const QTextEdit::ExtraSelection& s : editor->extraSelections()) {
            if (s.format.fontUnderline() && s.cursor.selectedText() == QLatin1String("AnimElem"))
                underlined = true;
        }
        QVERIFY(underlined);
        QCOMPARE(editor->viewport()->cursor().shape(), Qt::PointingHandCursor);
        QTest::keyRelease(editor, Qt::Key_Control);
        for (const QTextEdit::ExtraSelection& s : editor->extraSelections())
            QVERIFY(!s.format.fontUnderline());

        QHelpEvent help(QEvent::ToolTip, pointAt("AnimElem"), editor->viewport()->mapToGlobal(pointAt("AnimElem")));
        QApplication::sendEvent(editor->viewport(), &help);
        QTRY_VERIFY(QToolTip::isVisible());
        QVERIFY(QToolTip::text().contains(QStringLiteral("The element test.")));
        QToolTip::hideText();
    }

    void ikemenDocumentation()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("ik.def"), "[Info]\nname = \"Ik\"\nikemenversion = 1.0\n"
                                          "[Files]\ncns = ik.cns\nsprite = ik.sff\nanim = ik.air\n");
        writeFile(dir.filePath("ik.cns"), "[Statedef 200]\ntype = S\n"
                                          "[State 200, a]\ntype = MapSet\ntrigger1 = AILevelF > 1\nmap = \"m\"\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("ik.def")));
        ProjectView* view = window.currentProjectView();
        QCOMPARE(view->project()->versionId(), QStringLiteral("ikemen"));
        const QString cache = view->engine()->userDataDir() + QStringLiteral("/docs-cache/ikemen");
        QVERIFY(QDir().mkpath(cache));
        writeFile(cache + QStringLiteral("/State-controllers-(new).md"),
                  "## <a name=\"new_mapset\">MapSet</a>\nSets a map value. More text.\n## Next\nOther.\n");
        writeFile(cache + QStringLiteral("/Character-features.md"),
                  "### <a name=\"def_info_ikemenversion\">IkemenVersion</a>\nThe Ikemen GO version.\n");
        QFile::remove(cache + QStringLiteral("/Triggers-(new).md"));

        m_context->actions().action("editor_st")->trigger();
        CodeEditor* editor = view->currentCodeEditor();
        QVERIFY(editor);
        QString text = editor->toPlainText();
        DocPage page = view->engine()->documentation(*view->project(),
                                                     editor->documentationTopic(int(text.indexOf("MapSet")) + 2));
        QCOMPARE(page.title, QStringLiteral("MapSet"));
        QVERIFY(page.html.contains(QStringLiteral("Sets a map value.")));
        QVERIFY(!page.html.contains(QStringLiteral("Other.")));
        QCOMPARE(page.summary, QStringLiteral("Sets a map value."));
        QCOMPARE(page.source, QStringLiteral("From the Ikemen GO wiki"));

        // A hover never fetches: without a saved page the description says where the text is.
        DocTopic trigger = editor->documentationTopic(int(text.indexOf("AILevelF")) + 2);
        trigger.forTooltip = true;
        page = view->engine()->documentation(*view->project(), trigger);
        QVERIFY(!page.pending);
        QVERIFY(page.summary.contains(QStringLiteral("Ikemen GO wiki")));

        m_context->actions().action("editor_def")->trigger();
        editor = view->currentCodeEditor();
        QVERIFY(editor);
        text = editor->toPlainText();
        page = view->engine()->documentation(*view->project(),
                                             editor->documentationTopic(int(text.indexOf("ikemenversion")) + 2));
        QCOMPARE(page.title, QStringLiteral("IkemenVersion"));
        QVERIFY(page.html.contains(QStringLiteral("The Ikemen GO version.")));
    }

    void codeBlockTree()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("tree.def"), "[Info]\nname = \"Tree\"\nmugenversion = 1.0\n"
                                            "[Files]\ncns = tree.cns\nsprite = t.sff\nanim = t.air\n");
        writeFile(dir.filePath("tree.cns"), "[Data]\nlife = 1000\n; Stand\n[Statedef 0]\ntype = S\n"
                                            "[State 0, 1]\ntype = ChangeAnim\ntrigger1 = 1\nvalue = 0\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("tree.def")));
        m_context->actions().action("editor_st")->trigger();
        ProjectView* view = window.currentProjectView();
        QTreeView* tree = view->outlineTree("states");
        QVERIFY(tree);
        QCOMPARE(tree->objectName(), QStringLiteral("st_tree"));
        QTRY_COMPARE(tree->model() ? tree->model()->rowCount() : 0, 2);
        QCOMPARE(tree->model()->index(1, 0).data().toString(), QStringLiteral("0 - Stand"));

        const QModelIndex stateDef = tree->model()->index(1, 0);
        tree->setExpanded(stateDef, true);
        Q_EMIT tree->clicked(stateDef);
        CodeEditor* editor = view->currentCodeEditor();
        QCOMPARE(editor->cursorLine(), 4);
        QTextCursor cursor(editor->document()->findBlockByNumber(2));
        cursor.select(QTextCursor::LineUnderCursor);
        cursor.insertText("; Standing");
        QTRY_COMPARE(tree->model()->index(1, 0).data().toString(), QStringLiteral("0 - Standing"));
        QVERIFY(tree->isExpanded(tree->model()->index(1, 0)) == false); // new text makes it a new node

        m_context->config().setValue("auto_expand_tree", true);
        tree->expand(tree->model()->index(0, 0));
        editor->goToLine(9); // value = 0, in [State 0, 1]
        const QModelIndex current = tree->currentIndex();
        QCOMPARE(current.data().toString(), QStringLiteral("value"));
        QCOMPARE(current.parent().data().toString(), QStringLiteral("0 - 1"));
        QVERIFY(tree->isExpanded(current.parent().parent()));
        QVERIFY(!tree->isExpanded(tree->model()->index(0, 0))); // [Data]
        m_context->config().setValue("auto_expand_tree", false);
        editor->document()->setModified(false);
    }

    void snippetEditor()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_cmd")->trigger();
        ProjectView* view = window.currentProjectView();
        CodePage* page = view->currentCodePage();
        const QString userDir = view->engine()->userSnippetDir();

        QTimer::singleShot(0, this, [userDir] {
            auto* dialog = qobject_cast<SnippetEditorDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("SnipDlg"));
            dialog->findChild<QPlainTextEdit*>("snipEdit")->setPlainText("[Command]\nname = \"CURSOR\"");
            QVERIFY(dialog->saveTo(QDir(userDir).filePath("Zz test.xml")));
            dialog->reject();
        });
        actions.action("code_snippet_new")->trigger();
        QCOMPARE(page->currentSnippet(), QStringLiteral("Zz test"));

        CodeEditor* editor = page->editor();
        editor->moveCursor(QTextCursor::End);
        actions.action("code_snippet_insert")->trigger(); // no fields, so no dialog
        QVERIFY(editor->toPlainText().endsWith("[Command]\nname = \"\"\n"));
        QCOMPARE(editor->textCursor().block().text(), QStringLiteral("name = \"\""));

        QFile::remove(QDir(userDir).filePath("Zz test.xml"));
        editor->document()->setModified(false);
    }

    void advancedSearch()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("adv.def"), "[Info]\nname = \"Adv\"\nmugenversion = 1.0\n"
                                           "[Files]\ncmd = adv.cmd\ncns = adv.cns\nsprite = a.sff\nanim = a.air\n");
        writeFile(dir.filePath("adv.cmd"), "[Command]\nname = \"x\"\ncommand = x\n; ChangeState here\n");
        writeFile(dir.filePath("adv.cns"), "[Statedef 0]\ntype = S\n[State 0, 1]\ntype = ChangeState\n"
                                           "trigger1 = 1\nvalue = 0\n[State 0, 2]\ntype = HitDef\ntrigger1 = 1\n"
                                           "attr = S, NA\nanimtype = Med\n[State 0, 3]\ntype = ChangeState\n"
                                           "trigger1 = 1\nvalue = 1\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("adv.def")));
        auto* panel = window.findChild<AdvancedSearchPanel*>("advancedSearch");
        QVERIFY(panel);
        auto* scope = panel->findChild<QComboBox*>("advsearch_scope");
        auto* type = panel->findChild<QComboBox*>("advsearch_type");
        auto* text = panel->findChild<QLineEdit*>("advsearch_text");
        QVERIFY(!panel->findChild<QPushButton*>("advsearch_search")->isEnabled());

        scope->setCurrentIndex(AdvancedSearchPanel::CurrentProject);
        text->setText("changestate");
        panel->search(false);
        QVERIFY(panel->isShowingResults());
        QCOMPARE(panel->hits().size(), 3);
        const QAbstractItemModel* model = panel->resultsView()->model();
        QCOMPARE(model->rowCount(), 2); // grouped by file
        QCOMPARE(panel->findChild<QLabel*>("advsearch_count")->text(), QStringLiteral("3 matches found."));

        ProjectView* view = window.currentProjectView();
        QModelIndex cnsRow;
        for (int row = 0; row < model->rowCount(); ++row) {
            if (model->index(row, 0).data().toString().endsWith("adv.cns"))
                cnsRow = model->index(row, 0);
        }
        QVERIFY(cnsRow.isValid());
        Q_EMIT panel->resultsView()->doubleClicked(model->index(1, 0, cnsRow));
        QCOMPARE(view->currentEditor(), QStringLiteral("states"));
        QCOMPARE(view->currentCodeEditor()->cursorLine(), 13);
        QCOMPARE(view->currentCodeEditor()->textCursor().positionInBlock(), 7);

        panel->search(true);
        auto* replaceModel = qobject_cast<QStandardItemModel*>(panel->resultsView()->model());
        QStandardItem* cnsFile = nullptr;
        for (int row = 0; row < replaceModel->rowCount(); ++row) {
            if (replaceModel->item(row)->text().endsWith("adv.cns"))
                cnsFile = replaceModel->item(row);
        }
        QVERIFY(cnsFile);
        replaceModel->setData(cnsFile->child(1)->index(), Qt::Unchecked, Qt::CheckStateRole); // as a click does
        QCOMPARE(cnsFile->checkState(), Qt::PartiallyChecked);
        panel->findChild<QLineEdit*>("advsearch_replacement")->setText("SelfState");
        QCOMPARE(panel->replaceChecked(), 2);
        QVERIFY(!panel->isShowingResults());
        CodeEditor* cns = view->currentCodeEditor();
        QVERIFY(cns->toPlainText().contains("type = SelfState\ntrigger1 = 1\nvalue = 0"));
        QVERIFY(cns->toPlainText().contains("type = ChangeState\ntrigger1 = 1\nvalue = 1"));
        cns->undo();
        QCOMPARE(cns->toPlainText().count("ChangeState"), 2);

        type->setCurrentIndex(1);
        QVERIFY(!text->isVisible());
        scope->setCurrentIndex(AdvancedSearchPanel::CurrentFile);
        panel->search(true);
        QCOMPARE(panel->hits().size(), 1);
        QCOMPARE(panel->hits().first().matched, QStringLiteral("Med"));
        QCOMPARE(panel->hits().first().replacement, QStringLiteral("Medium"));
        panel->replaceChecked();
        QVERIFY(cns->toPlainText().contains("animtype = Medium"));

        for (ProjectView* v : window.projectViews()) {
            for (CodeEditor* e : v->codeEditors())
                e->document()->setModified(false);
        }
    }

    void runInEngine()
    {
        QTemporaryDir engineDir;
#ifdef Q_OS_WIN
        const QString suffix = QStringLiteral(".exe");
#else
        const QString suffix;
#endif
        const QString exe = engineDir.filePath("mugen" + suffix);
        QVERIFY(QFile::copy(QCoreApplication::applicationDirPath() + "/fake_mugen" + suffix, exe));
        QDir().mkpath(engineDir.filePath("chars/kfm"));
        writeFile(engineDir.filePath("chars/kfm/kfm.def"), "[Files]\ncns = kfm.cns\n");

        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        Config& engineConfig = m_context->engineConfig("mugen");
        auto expectMessage = [this](const QString& title, const QString& text) {
            QTimer::singleShot(0, this, [title, text] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                QCOMPARE(box->windowTitle(), boxTitle(title));
                QCOMPARE(box->text(), text);
                box->accept();
            });
        };

        RunConfiguration::save(engineConfig, {});
        expectMessage("Warning!", "Oops, you need to add an engine first. Do it in Tools / Options.");
        window.runInEngine();
        RunConfiguration::save(engineConfig, {{"Missing", engineDir.filePath("nothing.exe"), "", "%0 kfm"}});
        expectMessage("Error!", "Executable not found!");
        window.runInEngine();

        RunConfiguration::save(engineConfig, {{"Test engine", QDir::toNativeSeparators(exe), "", "%0 kfm"}});
        window.runInEngine();
        QVERIFY(window.isEngineRunning() || QFileInfo::exists(engineDir.filePath("mugen.log")));
        QTRY_VERIFY_WITH_TIMEOUT(!window.isEngineRunning(), 15000);
        auto* output = window.findChild<QTextEdit*>("engineOutput");
        QVERIFY(output);
        const QString log = output->toPlainText();
        QVERIFY2(log.contains("Arguments: ofs_0 kfm"), qPrintable(log));
        QVERIFY2(log.contains("Character definition: found"), qPrintable(log));
        // Compare canonical paths so short names (RUNNER~1) and symlinks (/private/var) match.
        const QString folderLine = log.section("Working folder: ", 1).section('\n', 0, 0);
        QVERIFY2(!folderLine.isEmpty(), qPrintable(log));
        QCOMPARE(QFileInfo(folderLine).canonicalFilePath(), QFileInfo(engineDir.path()).canonicalFilePath());
        QVERIFY(!QFileInfo::exists(engineDir.filePath("chars/ofs_0")));
        QVERIFY(QFileInfo::exists(engineDir.filePath("chars")));

        // A character run in place keeps its folder name as one argument, spaces and all.
        const QString spaced = engineDir.filePath("chars/My Fighter/My Fighter.def");
        QDir().mkpath(QFileInfo(spaced).absolutePath());
        writeFile(spaced, "[Info]\nname = \"My Fighter\"\nmugenversion = 1.0\n[Files]\ncmd = my.cmd\n");
        writeFile(engineDir.filePath("chars/My Fighter/my.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        QVERIFY(window.openProject(spaced));
        output->clear();
        window.runInEngine();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isEngineRunning(), 15000);
        QVERIFY2(output->toPlainText().contains("Arguments: My Fighter kfm"), qPrintable(output->toPlainText()));
        QVERIFY2(output->toPlainText().contains("Character definition: found"), qPrintable(output->toPlainText()));
        window.closeCurrentProject();

        QTemporaryDir ikemenDir;
        const QString ikemen = ikemenDir.filePath("Ikemen_GO" + suffix);
        QVERIFY(QFile::copy(QCoreApplication::applicationDirPath() + "/fake_mugen" + suffix, ikemen));
        QDir().mkpath(ikemenDir.filePath("chars/kfm"));
        writeFile(ikemenDir.filePath("chars/kfm/kfm.def"), "[Files]\ncns = kfm.cns\n");
        RunConfiguration::save(engineConfig, {{"Ikemen GO", QDir::toNativeSeparators(ikemen), "", "%0 kfm"}});
        output->clear();
        window.runInEngine();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isEngineRunning(), 15000);
        QVERIFY2(output->toPlainText().contains("Arguments: ofs_0 kfm"), qPrintable(output->toPlainText()));
        QVERIFY(!QFileInfo::exists(ikemenDir.filePath("mugen.log")));
        QVERIFY(!QFileInfo::exists(ikemenDir.filePath("chars/ofs_0")));

        RunConfiguration::save(engineConfig, {});
    }

    void runStageWithPlayers()
    {
        QTemporaryDir engineDir;
#ifdef Q_OS_WIN
        const QString suffix = QStringLiteral(".exe");
#else
        const QString suffix;
#endif
        const QString exe = engineDir.filePath("mugen" + suffix);
        QVERIFY(QFile::copy(QCoreApplication::applicationDirPath() + "/fake_mugen" + suffix, exe));
        for (const char* name : {"kfm", "Goku"}) {
            QDir().mkpath(engineDir.filePath(QStringLiteral("chars/%1").arg(QLatin1String(name))));
            writeFile(engineDir.filePath(QStringLiteral("chars/%1/%1.def").arg(QLatin1String(name))),
                      "[Files]\ncns = x.cns\n");
        }
        QTemporaryDir stageDir;
        writeFile(stageDir.filePath("ball.def"), "[Info]\nname = \"Ball\"\n[Camera]\nstartx = 0\n"
                                                 "[StageInfo]\nzoffset = 200\n[BGdef]\nspr = ball.sff\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(stageDir.filePath("ball.def")));
        QCOMPARE(window.currentProjectView()->project()->typeId(), QStringLiteral("stage"));
        Config& engineConfig = m_context->engineConfig("mugen");
        RunConfiguration::save(engineConfig, {{"Test engine", QDir::toNativeSeparators(exe), "", "%0 %0"}});
        m_context->config().setValue("run_players", "Goku|nobody");
        auto* output = window.findChild<QTextEdit*>("engineOutput");
        QVERIFY(output);

        // The stage's sprite file isn't there, so the engine would stop: that is asked first.
        m_context->config().setValue("run_check_problems", true);
        QString problems;
        QTimer::singleShot(0, this, [&problems] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            QCOMPARE(box->objectName(), QStringLiteral("runProblems"));
            problems = box->informativeText();
            box->button(QMessageBox::Cancel)->click();
        });
        window.runInEngine();
        QVERIFY2(problems.contains(QStringLiteral("spr = ball.sff")), qPrintable(problems));
        QVERIFY(!window.isEngineRunning());
        QVERIFY(!QFileInfo::exists(engineDir.filePath("stages/ofs_0.def")));

        QString asked;
        QTimer::singleShot(0, this, [this, &asked] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            box->findChild<QCheckBox*>("runProblemsQuiet")->setChecked(true);
            QTimer::singleShot(0, this, [&asked] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                QCOMPARE(dialog->objectName(), QStringLiteral("runPlayers"));
                asked = dialog->findChild<QLabel*>("runPlayersText")->text();
                dialog->reject();
            });
            for (QAbstractButton* button : box->buttons()) {
                if (button->text() == QLatin1String("Run anyway"))
                    button->click();
            }
        });
        window.runInEngine();
        QVERIFY(!m_context->config().boolValue("run_check_problems", true));
        QCOMPARE(asked, QStringLiteral("Pick the characters that fight on the stage."));
        QVERIFY(!window.isEngineRunning());
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY(!QFileInfo::exists(engineDir.filePath("stages/ofs_0.def")));

        // Player 1 starts at the last pick, player 2 at the first character, since its last pick isn't there.
        QStringList offered;
        QTimer::singleShot(0, this, [&offered] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto* first = dialog->findChild<QComboBox*>("runPlayer1");
            auto* second = dialog->findChild<QComboBox*>("runPlayer2");
            QVERIFY(first && second);
            offered << first->currentText() << second->currentText() << QString::number(second->count());
            second->setCurrentText(QStringLiteral("kfm"));
            dialog->accept();
        });
        output->clear();
        window.runInEngine();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isEngineRunning(), 15000);
        QCOMPARE(offered, (QStringList{"Goku", "Goku", "2"}));
        QVERIFY2(output->toPlainText().contains("Arguments: Goku kfm -s ofs_0"), qPrintable(output->toPlainText()));
        QVERIFY2(output->toPlainText().contains("Character definition: found"), qPrintable(output->toPlainText()));
        QCOMPARE(m_context->config().value("run_players"), QStringLiteral("Goku|kfm"));
        QVERIFY(!QFileInfo::exists(engineDir.filePath("stages/ofs_0.def")));

        auto pickAndRun = [this] {
            QTimer::singleShot(0, this, [] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                dialog->accept();
            });
        };

        auto* dock = window.findChild<BottomDock*>();
        QVERIFY(dock);
        dock->showPage(BottomDock::Issues);
        dock->setExpanded(false);
        qputenv("OFS_FAKE_ENGINE_FAIL", "1");
        pickAndRun();
        window.runInEngine();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isEngineRunning(), 15000);
        qunsetenv("OFS_FAKE_ENGINE_FAIL");
        QCOMPARE(dock->currentPage(), int(BottomDock::EngineOutput));
        QVERIFY(dock->isExpanded());
        QVERIFY2(window.statusBar()->currentMessage().contains(QStringLiteral("stopped with an error")),
                 qPrintable(window.statusBar()->currentMessage()));

        RunConfiguration::save(
            engineConfig,
            {{"Test engine", QDir::toNativeSeparators(engineDir.filePath("old/mugen.exe")), "", "%0 %0"}});
        FileDialogs::setOpenPromptOverride([&exe](const QString&, const QString&, const QString&) { return exe; });
        QString missing;
        QTimer::singleShot(0, this, [&missing, pickAndRun] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            missing = box->text();
            pickAndRun();
            for (QAbstractButton* button : box->buttons()) {
                if (button->text() == QLatin1String("Find it..."))
                    button->click();
            }
        });
        window.runInEngine();
        FileDialogs::setOpenPromptOverride({});
        QCOMPARE(missing, QStringLiteral("Executable not found!"));
        QVERIFY(window.isEngineRunning());
        QTRY_VERIFY_WITH_TIMEOUT(!window.isEngineRunning(), 15000);
        QCOMPARE(RunConfiguration::load(engineConfig).value(0).executable, QDir::toNativeSeparators(exe));

        // Without characters nothing can be picked, so Run waits for one to be added.
        QVERIFY(QDir(engineDir.filePath("chars")).removeRecursively());
        QString warning;
        QTimer::singleShot(0, this, [&warning] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            warning = dialog->findChild<QLabel*>("runPlayersText")->text();
            auto* buttons = dialog->findChild<QDialogButtonBox*>("buttonBox");
            warning += buttons->button(QDialogButtonBox::Ok)->isEnabled() ? "|run" : "|no run";
            dialog->reject();
        });
        window.runInEngine();
        QVERIFY2(warning.contains(QStringLiteral("has no characters in its chars folder")), qPrintable(warning));
        QVERIFY2(warning.endsWith(QStringLiteral("|no run")), qPrintable(warning));
        QVERIFY(!window.isEngineRunning());
        QVERIFY(!QFileInfo::exists(engineDir.filePath("stages/ofs_0.def")));
        RunConfiguration::save(engineConfig, {});
    }

    void runAddsWhatIsMissing()
    {
#ifdef Q_OS_WIN
        const QString suffix = QStringLiteral(".exe");
#else
        const QString suffix;
#endif
        // A test build without kfm or stage0, and the main engine that has both.
        QTemporaryDir testBuild;
        QTemporaryDir mainEngine;
        const QString exe = testBuild.filePath("mugen" + suffix);
        QVERIFY(QFile::copy(QCoreApplication::applicationDirPath() + "/fake_mugen" + suffix, exe));
        QDir().mkpath(testBuild.filePath("chars/other"));
        writeFile(testBuild.filePath("chars/other/other.def"), "[Files]\ncns = other.cns\n");
        const QString mainExe = mainEngine.filePath("mugen" + suffix);
        writeFile(mainExe, "");
        QDir().mkpath(mainEngine.filePath("chars/kfm"));
        QDir().mkpath(mainEngine.filePath("stages"));
        writeFile(mainEngine.filePath("chars/kfm/kfm.def"), "[Files]\ncns = kfm.cns\n");
        writeFile(mainEngine.filePath("chars/kfm/kfm.cns"), "[Data]\nlife = 1000\n");
        writeFile(mainEngine.filePath("stages/stage0.def"), "[BGdef]\nspr = stage0.sff\n");
        writeFile(mainEngine.filePath("stages/stage0.sff"), "sprites");

        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        Config& engineConfig = m_context->engineConfig("mugen");
        RunConfiguration::save(engineConfig, {{"Test build", QDir::toNativeSeparators(exe), "", "%0 kfm -s stage0"},
                                              {"Main", QDir::toNativeSeparators(mainExe), "", "%0 kfm"}});
        m_context->config().setValue("run_check_problems", false);
        auto* output = window.findChild<QTextEdit*>("engineOutput");
        QVERIFY(output);
        output->clear();

        auto addFrom = [](QDialog* dialog, const char* name, const QString& pick) {
            auto* button = dialog->findChild<QToolButton*>(name);
            if (!button || !button->menu())
                return QStringLiteral("no button");
            QMenu* menu = button->menu();
            Q_EMIT menu->aboutToShow();
            QStringList offered;
            QAction* chosen = nullptr;
            for (QAction* action : menu->actions()) {
                if (action->isSeparator())
                    continue;
                offered << action->text();
                if (action->text() == pick)
                    chosen = action;
            }
            if (chosen)
                chosen->trigger();
            return offered.join(QLatin1Char('|'));
        };
        QStringList seen;
        QTimer::singleShot(0, this, [this, &seen, addFrom] {
            auto* chooser = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(chooser);
            QCOMPARE(chooser->objectName(), QStringLiteral("RunDlg"));
            chooser->findChild<QListWidget*>("list")->setCurrentRow(0);
            QTimer::singleShot(0, this, [&seen, addFrom] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                QCOMPARE(dialog->objectName(), QStringLiteral("runPlayers"));
                seen << dialog->findChild<QLabel*>("runPlayersText")->text().section(QLatin1Char(' '), 0, 6);
                seen << addFrom(dialog, "runAddPlayer2", "Copy kfm from Main");
                seen << addFrom(dialog, "runAddStage", "Copy stage0 from Main");
                seen << dialog->findChild<QComboBox*>("runPlayer2")->currentText();
                seen << dialog->findChild<QComboBox*>("runStage")->currentText();
                for (const QString& line :
                     dialog->findChild<QLabel*>("runPlayersNote")->text().split(QLatin1Char('\n')))
                    seen << line.section(QLatin1Char(' '), 0, 2);
                dialog->accept();
            });
            chooser->accept();
        });
        window.runInEngine();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isEngineRunning(), 15000);
        QCOMPARE(seen,
                 (QStringList{"These characters and the stage aren't in", "Copy kfm from Main|Character from a file...",
                              "Copy stage0 from Main|Stage from a file...", "kfm", "stage0", "Copied kfm to",
                              "Copied stage0 to"}));
        QVERIFY2(output->toPlainText().contains("Arguments: ofs_0 kfm -s stage0"), qPrintable(output->toPlainText()));
        QCOMPARE(readFile(testBuild.filePath("chars/kfm/kfm.cns")), QByteArray("[Data]\nlife = 1000\n"));
        QCOMPARE(readFile(testBuild.filePath("stages/stage0.sff")), QByteArray("sprites"));
        QCOMPARE(m_context->config().value("run_stage"), QStringLiteral("stage0"));

        // The next run finds both, so nothing is asked.
        output->clear();
        QTimer::singleShot(0, this, [] {
            auto* chooser = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(chooser);
            chooser->findChild<QListWidget*>("list")->setCurrentRow(0);
            chooser->accept();
        });
        window.runInEngine();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isEngineRunning(), 15000);
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY2(output->toPlainText().contains("Arguments: ofs_0 kfm -s stage0"), qPrintable(output->toPlainText()));
        RunConfiguration::save(engineConfig, {});
    }

    void closingWithChanges()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        m_context->actions().action("editor_st")->trigger();
        CodeEditor* editor = window.currentProjectView()->currentCodeEditor();
        editor->insertPlainText("; edited\n");
        m_context->config().setValue("showmsg_discard", QString());

        QString asked;
        auto answer = [this, &asked](QMessageBox::StandardButton button) {
            QTimer::singleShot(0, this, [&asked, button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                asked = box->windowTitle() + "|" + box->text() + "|" + box->checkBox()->text();
                box->button(button)->click();
            });
        };
        answer(QMessageBox::No);
        m_context->actions().action("file_close")->trigger();
        QCOMPARE(asked, boxTitle("Discard changes?") +
                            "|Do you want to discard the changes made in states?|Don't show this again");
        QVERIFY(window.currentProjectView());

        m_context->config().setValue("confirm_close", true);
        answer(QMessageBox::No);
        window.close();
        QCOMPARE(asked.section('|', 0, 1), boxTitle("Close") + "|Do you really want to close Open Factory Studio?");
        QVERIFY(window.isVisible());

        editor->document()->setModified(false);
        m_context->config().setValue("confirm_close", false);
    }

    void projectExplorer()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        ProjectView* view = window.currentProjectView();
        auto* explorer = view->findChild<QTreeView*>("projectExplorer");
        QVERIFY(explorer);
        QStringList names;
        for (int row = 0; row < explorer->model()->rowCount(); ++row)
            names << explorer->model()->index(row, 0).data().toString();
        QCOMPARE(names, (QStringList{"fighter.air", "fighter.cmd", "fighter.cns", "fighter.def"}));
        m_context->actions().action("editor_def")->trigger();
        Q_EMIT explorer->doubleClicked(explorer->model()->index(1, 0));
        QCOMPARE(view->currentEditor(), QStringLiteral("commands"));
        Q_EMIT explorer->doubleClicked(explorer->model()->index(0, 0));
        QCOMPARE(view->currentEditor(), QStringLiteral("animations"));
    }

    void variableUsage()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("vars.def"), "[Info]\nname = \"Vars\"\nmugenversion = 1.0\n"
                                            "[Files]\ncns = vars.cns\nsprite = v.sff\nanim = v.air\n");
        QByteArray cns = "[Data]\nlife = 1000\n";
        for (int i = 0; i < 100; ++i)
            cns += "; filler\n";
        cns += "; Throw\n[Statedef 810]\ntype = S\n[State 810, 1]\ntype = VarSet\ntrigger1 = 1\nv = 2\n"
               "[State 810, 2]\ntype = Null\ntrigger1 = (fvar(5) := 1.5)\n";
        for (int i = 0; i < 100; ++i)
            cns += "; filler\n";
        writeFile(dir.filePath("vars.cns"), cns);
        MainWindow window(*m_context);
        window.resize(1000, 700);
        window.show();
        QVERIFY(window.openProject(dir.filePath("vars.def")));
        m_context->actions().action("editor_st")->trigger();
        ProjectView* view = window.currentProjectView();
        QTreeView* tree = view->outlineTree("states");
        QVERIFY(tree);
        QTRY_COMPARE(tree->model() ? tree->model()->rowCount() : 0, 2);
        QCOMPARE(tree->model()->index(1, 0).data().toString(), QStringLiteral("810 - Throw"));
        tree->expand(tree->model()->index(0, 0)); // [Data], checked again later

        QAction* toggle = m_context->actions().action("st_var_list");
        QVERIFY(toggle->isCheckable());
        toggle->trigger();
        QVERIFY(toggle->isChecked());
        QAbstractItemModel* model = tree->model();
        QCOMPARE(model->rowCount(), 2);
        const QModelIndex integers = model->index(0, 0);
        const QModelIndex floats = model->index(1, 0);
        QCOMPARE(integers.data().toString(), QStringLiteral("Integer"));
        QCOMPARE(floats.data().toString(), QStringLiteral("Float"));
        QVERIFY(!tree->isExpanded(integers));
        QCOMPARE(model->rowCount(integers), 60);
        QCOMPARE(model->rowCount(floats), 40);
        QCOMPARE(model->index(2, 0, integers).data().toString(), QStringLiteral("2"));
        const QModelIndex throwState = model->index(0, 0, model->index(2, 0, integers));
        QCOMPARE(throwState.data().toString(), QStringLiteral("810 - Throw"));
        QCOMPARE(model->index(0, 0, model->index(5, 0, floats)).data().toString(), QStringLiteral("810 - Throw"));
        QCOMPARE(model->rowCount(model->index(1, 0, integers)), 0);

        CodeEditor* editor = view->currentCodeEditor();
        tree->expand(integers);
        tree->expand(model->index(2, 0, integers));
        Q_EMIT tree->clicked(model->index(3, 0, integers));
        QCOMPARE(editor->cursorLine(), 1);
        Q_EMIT tree->clicked(throwState);
        QCOMPARE(editor->cursorLine(), 104);
        QCOMPARE(editor->textCursor().positionInBlock(), 0);
        QVERIFY2(editor->cursorRect().top() < editor->fontMetrics().height() * 2,
                 qPrintable(QString::number(editor->cursorRect().top())));

        QTextCursor end(editor->document());
        end.movePosition(QTextCursor::End);
        end.insertText("[State 810, 3]\ntype = VarAdd\ntrigger1 = 1\nv = 7\n");
        QTRY_COMPARE(tree->model()->rowCount(tree->model()->index(7, 0, tree->model()->index(0, 0))), 1);

        toggle->trigger();
        QCOMPARE(tree->model()->index(1, 0).data().toString(), QStringLiteral("810 - Throw"));
        QVERIFY(tree->isExpanded(tree->model()->index(0, 0)));
        toggle->trigger();
        QCOMPARE(tree->model()->index(0, 0).data().toString(), QStringLiteral("Integer"));
        QVERIFY(tree->isExpanded(tree->model()->index(0, 0)));
        QVERIFY(tree->isExpanded(tree->model()->index(2, 0, tree->model()->index(0, 0))));

        editor->goToLine(1);
        const QString before = editor->toPlainText();
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("VarDlg"));
            QCOMPARE(dialog->windowTitle(), QStringLiteral("Options"));
            QVERIFY(dialog->findChild<QRadioButton*>("radioButton")->isChecked());
            QVERIFY(dialog->findChild<QCheckBox*>("checkBox_3")->isChecked());
            QVERIFY(!dialog->findChild<QCheckBox*>("checkBox_4")->isChecked());
            dialog->findChild<QRadioButton*>("radioButton_3")->setChecked(true);
            dialog->accept();
        });
        m_context->actions().action("st_var_log")->trigger();
        const QString log = QStringLiteral(";---------------------- Integer variable list ----------------------\n\n"
                                           "; var(2):= 810 - Throw\n"
                                           "; var(7):= 810 - Throw\n\n"
                                           ";---------------------- Float variable list ----------------------\n\n"
                                           "; fvar(5):= 810 - Throw\n\n");
        QCOMPARE(editor->toPlainText(), log + before);
        QCOMPARE(editor->textCursor().position(), log.size());
        editor->undo();
        QCOMPARE(editor->toPlainText(), before);

        toggle->trigger();
        QVERIFY(!toggle->isChecked());
        editor->document()->setModified(false);
    }

    void throwCreator()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("thrower.def"), "[Info]\nname = \"Thrower\"\nmugenversion = 1.0\n"
                                               "[Files]\ncns = thrower.cns\nsprite = t.sff\nanim = thrower.air\n");
        writeFile(dir.filePath("thrower.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("thrower.air"), "; Standing\n[Begin Action 0]\n0,0, 0,0, -1\n\n"
                                               "; Throw Attempt\n[Begin Action 800]\n800,0, 0,0, 3\n800,1, 0,0, 3\n"
                                               "800,2, 0,0, 3\n\n"
                                               "; Throw\n[Begin Action 810]\n810,0, 0,0, 5\n810,1, 0,0, 5\n"
                                               "810,2, 0,0, 5\n810,3, 0,0, 5\n\n"
                                               "; Thrown\n[Begin Action 820]\n5000,0, 0,0, 5\n5010,0, 4,0, 5, H\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("thrower.def")));
        m_context->actions().action("editor_st")->trigger();
        CodeEditor* editor = window.currentProjectView()->currentCodeEditor();
        QVERIFY(editor);
        editor->moveCursor(QTextCursor::End);
        const QString before = editor->toPlainText();

        bool checked = false;
        QTimer::singleShot(0, this, [&checked] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("ThrowDlg"));
            QCOMPARE(dialog->windowTitle(), QStringLiteral("Throw Creator"));
            auto combo = [dialog](const char* name) {
                return dialog->findChild<QComboBox*>(name);
            };
            auto spin = [dialog](const char* name) {
                return dialog->findChild<QSpinBox*>(name);
            };
            auto real = [dialog](const char* name) {
                return dialog->findChild<QDoubleSpinBox*>(name);
            };
            QCOMPARE(combo("p1AnimStart")->currentText(), QStringLiteral("800 - Throw Attempt"));
            QCOMPARE(combo("p1Anim")->currentText(), QStringLiteral("810 - Throw"));
            QCOMPARE(combo("p1Anim")->count(), 4);
            QCOMPARE(spin("p1SDef")->value(), 0);
            QCOMPARE(spin("elem")->value(), 4);
            auto* slider = dialog->findChild<QSlider*>("horizontalSlider");
            QCOMPARE(slider->maximum(), 3);
            QCOMPARE(real("bindX")->value(), 75.0);
            QCOMPARE(real("bindX")->decimals(), 3);
            QCOMPARE(combo("res")->currentText(), QStringLiteral("640x480"));
            QCOMPARE(combo("res")->count(), 6);
            QCOMPARE(combo("projs")->currentText(), QStringLiteral("Thrower"));
            QCOMPARE(combo("p2Anim")->currentText(), QStringLiteral("820 - Thrown"));
            QCOMPARE(spin("grp")->value(), 5000);
            QCOMPARE(combo("flipList")->currentText(), QStringLiteral("No Flip"));

            QVERIFY(dialog->findChild<QWidget*>("render"));
            slider->setValue(1);
            QCOMPARE(spin("grp")->value(), 5010);
            QCOMPARE(combo("flipList")->currentText(), QStringLiteral("Flip H"));
            real("bindX")->setValue(60);
            spin("bindPriority")->setValue(2);
            slider->setValue(0);
            QCOMPARE(real("bindX")->value(), 75.0);
            QCOMPARE(spin("bindPriority")->value(), 0);
            slider->setValue(1);
            QCOMPARE(real("bindX")->value(), 60.0);

            spin("elem")->setValue(2);
            QCOMPARE(slider->maximum(), 1);
            dialog->findChild<QPushButton*>("ins")->click();
            checked = true;
        });
        m_context->actions().action("st_throw")->trigger();
        QVERIFY(checked);
        const QString inserted = editor->toPlainText().mid(before.size());
        QVERIFY2(inserted.startsWith("[Statedef 0]\ntype = S\nmovetype= A\nphysics = S\njuggle = 0\nvelset = 0, 0\n"
                                     "anim = 800\n"),
                 qPrintable(inserted.left(200)));
        QVERIFY(inserted.contains("[Statedef 10]\ntype = S\nmovetype= A\nphysics = N\nanim = 810\n"));
        QVERIFY(inserted.contains("[State 10, Bind 1]\ntype = TargetBind\ntrigger1 = AnimElem = 1\npos = 75.0, 0.0\n"));
        QVERIFY(inserted.contains("[State 10, SprPriority]\ntype = SprPriority\ntrigger1 = AnimElem = 2\nvalue = 2\n\n"
                                  "[State 10, Bind 2]\ntype = TargetBind\ntrigger1 = AnimElem = 2\npos = 60.0, 0.0\n"));
        QVERIFY(!inserted.contains("Bind 3"));
        QVERIFY(inserted.contains("[State 10, Hurt]\ntype = TargetLifeAdd\ntrigger1 = AnimElem = 2\n"));
        QVERIFY(inserted.contains("[State 20, 1]\ntype = ChangeAnim2\ntrigger1 = Time = 0\nvalue = 820\n"));
        QCOMPARE(editor->textCursor().position(), editor->document()->characterCount() - 1);

        const QString after = editor->toPlainText();
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QPushButton*>("close")->click();
        });
        m_context->actions().action("st_throw")->trigger();
        QCOMPARE(editor->toPlainText(), after);
        editor->document()->setModified(false);
    }

    void offsetViewer()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        m_context->actions().action("editor_st")->trigger();
        CodeEditor* editor = window.currentProjectView()->currentCodeEditor();
        const QString before = editor->toPlainText();
        bool shown = false;
        QTimer::singleShot(0, this, [&shown] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("OffsetDlg"));
            QVERIFY(dialog->findChild<QWidget*>("render"));
            QVERIFY(!dialog->findChild<QPushButton*>());
            shown = true;
            dialog->reject();
        });
        m_context->actions().action("st_offset")->trigger();
        QVERIFY(shown);
        QCOMPARE(editor->toPlainText(), before);
    }

    void editorFiles()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("files.def"), "[Info]\nname = \"Files\"\nmugenversion = 1.0\n"
                                             "[Files]\ncmd = files.cmd\ncns = files.cns\n");
        writeFile(dir.filePath("files.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        writeFile(dir.filePath("files.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("other.st"), "[Statedef 5]\ntype = S\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("files.def")));
        ProjectView* view = window.currentProjectView();
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_st")->trigger();
        auto* tabs = view->findChild<QTabWidget*>("fileTabs_states");
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 1);

        actions.action("st_new")->trigger();
        QCOMPARE(tabs->count(), 2);
        QCOMPARE(tabs->currentIndex(), 1);
        QCOMPARE(tabs->tabText(1), QStringLiteral("untitled1.cns"));
        ProjectFile* created = view->currentFile();
        QVERIFY(created && created->isUntitled());
        CodeEditor* editor = view->currentCodeEditor();
        editor->insertPlainText("[Statedef 0]\ntype = S\n");

        QStringList prompts;
        QString answer;
        FileDialogs::setSavePromptOverride([&](const QString& caption, const QString& path, const QString& filter) {
            prompts << caption + "|" + QFileInfo(path).fileName() + "|" + filter;
            return answer;
        });
        actions.action("st_save")->trigger();
        QCOMPARE(prompts.size(), 1);
        QCOMPARE(prompts[0],
                 QStringLiteral("Save states as...|untitled1.cns|States (*.cns *.st *.*);;All files (*.*)"));
        QVERIFY(created->isUntitled());
        answer = dir.filePath("brand.cns");
        actions.action("st_save")->trigger();
        QVERIFY(!created->isUntitled());
        QVERIFY(QFileInfo::exists(dir.filePath("brand.cns")));
        QCOMPARE(tabs->tabText(1), QStringLiteral("brand.cns"));
        QCOMPARE(tabs->tabToolTip(1), QDir::fromNativeSeparators(dir.filePath("brand.cns")));
        QVERIFY(view->project()->editorFiles("states").contains(QDir::fromNativeSeparators(dir.filePath("brand.cns"))));

        editor->moveCursor(QTextCursor::End);
        editor->insertPlainText("[State 0, 1]\ntype = NoSuchController\ntrigger1 = 1\n");
        const QString brand = QDir::fromNativeSeparators(dir.filePath("brand.cns"));
        QTRY_VERIFY(!view->issues().value(brand).isEmpty());

        QString openDir;
        FileDialogs::setOpenPromptOverride([&](const QString&, const QString& path, const QString&) {
            openDir = path;
            return dir.filePath("other.st");
        });
        actions.action("st_open")->trigger();
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("other.st"));
        QCOMPARE(QDir(openDir), QDir(dir.path()));
        actions.action("st_open")->trigger();
        QCOMPARE(tabs->count(), 3);

        answer = dir.filePath("other2.st");
        actions.action("st_saveas")->trigger();
        QVERIFY(QFileInfo::exists(dir.filePath("other2.st")));
        QVERIFY(QFileInfo::exists(dir.filePath("other.st")));
        QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("other2.st"));

        actions.action("cmd_new")->trigger();
        QCOMPARE(view->currentEditor(), QStringLiteral("commands"));
        view->currentCodeEditor()->insertPlainText("[Command]\n");
        answer = dir.filePath("more.cmd");
        actions.action("file_save")->trigger();
        QVERIFY(QFileInfo::exists(dir.filePath("more.cmd")));
        QVERIFY(!view->project()->isModified());

        FileDialogs::setSavePromptOverride({});
        FileDialogs::setOpenPromptOverride({});
    }

    void spritesWorkspace()
    {
        QTemporaryDir dir;
        // Two sprites: 0,0 (6x4, axis 3,4) and 0,1.
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        for (int n = 0; n < 2; ++n) {
            SpriteEntry entry;
            entry.header.number = std::uint16_t(n);
            entry.header.axisX = 3;
            entry.header.axisY = 4;
            entry.pixels = SpriteDocument::makePixels(
                Formats::Image::indexed(6, 4, std::vector<std::uint8_t>(24, std::uint8_t(n + 5))));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        Formats::SffDocument sff = doc.toSff();
        sff.version = Formats::SffVersion::V2;
        const auto bytes = sff.write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("spr.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("spr.def"), "[Info]\nname = \"Spr\"\nmugenversion = 1.0\n"
                                           "[Files]\ncns = spr.cns\nsprite = spr.sff\n");
        writeFile(dir.filePath("spr.cns"), "[Data]\nlife = 1000\n");

        MainWindow window(*m_context);
        window.resize(1000, 700);
        window.show();
        QVERIFY(window.openProject(dir.filePath("spr.def")));
        m_context->actions().action("editor_spr")->trigger();
        ProjectView* view = window.currentProjectView();
        auto* page = view->findChild<SpritePage*>();
        QVERIFY(page);
        QCOMPARE(page->file()->document().spriteCount(), 2);
        GraphicsView* workspace = page->view();
        QCOMPARE(workspace->images().size(), 1);
        QCOMPARE(workspace->images()[0].topLeft, QPoint(-3, -4));
        QCOMPARE(workspace->images()[0].image.size(), QSize(6, 4));

        QVERIFY(QTest::qWaitForWindowExposed(&window));
        // Center the axis and scale the drag by the zoom, so distances are in sprite pixels.
        workspace->centerOrigin();
        const QPoint on = workspace->toWidget(QPointF(0.5, -1.5)).toPoint();
        const auto by = [workspace, on](double dx, double dy) {
            return on + QPointF(dx * workspace->zoom(), dy * workspace->zoom()).toPoint();
        };
        QTest::mousePress(workspace, Qt::LeftButton, {}, on);
        QTest::mouseMove(workspace, by(2, 0));
        QCOMPARE(workspace->images().last().topLeft, QPoint(-1, -4));
        QTest::mouseMove(workspace, by(4, 1));
        QTest::mouseRelease(workspace, Qt::LeftButton, {}, by(4, 1));
        const auto& moved = page->file()->document().sprites()[0].header;
        QCOMPARE(int(moved.axisX), -1);
        QCOMPARE(int(moved.axisY), 3);
        QVERIFY(page->file()->isModified());
        workspace->setFocus();
        m_context->actions().action("edit_undo")->trigger();
        QCOMPARE(int(page->file()->document().sprites()[0].header.axisX), 3);
        QVERIFY(!page->file()->isModified());
        m_context->actions().action("edit_redo")->trigger();
        QCOMPARE(int(page->file()->document().sprites()[0].header.axisX), -1);
        page->file()->undoStack()->undo();

        page->setCurrent(1);
        page->setOnionSkin(0, 0.5);
        QCOMPARE(workspace->images().size(), 2);
        QCOMPARE(workspace->images()[0].opacity, 0.5);
        page->setCurrent(7); // clamped
        QCOMPARE(page->current(), 1);
        page->setOnionSkin(-1, 1.0);

        auto* status = window.findChild<StatusBar*>();
        QVERIFY(status);
        workspace->setGuides(QPoint(7, -3));
        QTRY_COMPARE(status->section(1), QStringLiteral("Horizontal guide: -3, Vertical guide: 7"));
        QCOMPARE(status->section(2), QStringLiteral("Version: 2.0.1.0"));
        QVERIFY(status->section(0).startsWith(QStringLiteral("Position: ")));

        auto* group = view->findChild<QSpinBox*>("spr_grp");
        auto* number = view->findChild<QSpinBox*>("spr_num");
        auto* axisX = view->findChild<QSpinBox*>("spr_xaxis");
        auto* selector = view->findChild<QScrollBar*>("spr_sel");
        QVERIFY(group && number && axisX && selector);
        QCOMPARE(number->value(), 1);
        QCOMPARE(selector->maximum(), 1);
        QCOMPARE(selector->value(), 1);
        selector->setValue(0);
        QCOMPARE(page->current(), 0);
        QCOMPARE(number->value(), 0);
        axisX->setValue(10);
        QCOMPARE(int(page->file()->document().sprites()[0].header.axisX), 10);
        QCOMPARE(workspace->images().last().topLeft, QPoint(-10, -4));

        ActionRegistry& actions = m_context->actions();
        actions.action("spr_next")->trigger();
        QCOMPARE(page->current(), 1);
        actions.action("spr_prev_grp")->trigger(); // already in the first group
        QCOMPARE(page->current(), 1);
        actions.action("spr_next_grp")->trigger(); // wraps to the first sprite
        QCOMPARE(page->current(), 0);
        actions.action("spr_pos_left")->trigger(); // moving the sprite left grows the axis
        QCOMPARE(int(page->file()->document().sprites()[0].header.axisX), 11);
        QCOMPARE(axisX->value(), 11);
        actions.action("spr_duplicate")->trigger();
        QCOMPARE(page->file()->document().spriteCount(), 3);
        QCOMPARE(page->current(), 1);
        QCOMPARE(number->value(), 0);
        const QString sffPath = QDir::fromNativeSeparators(dir.filePath("spr.sff"));
        QTRY_COMPARE(view->issues().value(sffPath).size(), 1);
        QCOMPARE(view->issues().value(sffPath).first().line, 1);
        page->setCurrent(0);
        QVERIFY(view->showFileLine(sffPath, 2));
        QCOMPARE(page->current(), 1);

        auto* organizer = view->findChild<QListView*>("org_list");
        QVERIFY(organizer);
        QCOMPARE(organizer->model()->rowCount(), 3);
        QCOMPARE(organizer->model()->index(2, 0).data().toString(), QStringLiteral("0, 1"));
        organizer->selectionModel()->select(organizer->model()->index(2, 0), QItemSelectionModel::ClearAndSelect);
        actions.action("org_top")->trigger();
        QCOMPARE(page->file()->document().sprites()[0].number(), 1);
        page->file()->undoStack()->undo();
        QCOMPARE(page->file()->document().sprites()[2].number(), 1);
        QVERIFY(organizer->viewport()->acceptDrops());
        organizer->selectionModel()->select(organizer->model()->index(2, 0), QItemSelectionModel::ClearAndSelect);
        view->spritesEditor()->dropOrganizerRows(0);
        QCOMPARE(page->file()->document().sprites()[0].number(), 1);
        QCOMPARE(organizer->selectionModel()->selectedRows().first().row(), 0);
        page->file()->undoStack()->undo();

        m_context->config().setValue("confirm_delete", false);
        actions.action("spr_delete")->trigger();
        m_context->config().setValue("confirm_delete", true);
        QCOMPARE(page->file()->document().spriteCount(), 2);
        while (page->file()->isModified())
            page->file()->undoStack()->undo();
    }

    void spritesImageEditor()
    {
        QTemporaryDir dir;
        // 0,0 and 0,1: 4x3, palette index 5 everywhere, axis 1,2.
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        for (int n = 0; n < 2; ++n) {
            SpriteEntry entry;
            entry.header.number = std::uint16_t(n);
            entry.header.axisX = 1;
            entry.header.axisY = 2;
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(4, 3, std::vector<std::uint8_t>(12, 5)));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        const auto bytes = doc.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("img.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("img.def"), "[Info]\nname = \"Img\"\nmugenversion = 1.0\n"
                                           "[Files]\ncns = img.cns\nsprite = img.sff\n");
        writeFile(dir.filePath("img.cns"), "[Data]\nlife = 1000\n");

        MainWindow window(*m_context);
        window.resize(1000, 700);
        window.show();
        QVERIFY(window.openProject(dir.filePath("img.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        ProjectView* view = window.currentProjectView();
        auto* page = view->findChild<SpritePage*>();
        QVERIFY(page);
        SpriteFile* file = page->file();
        ImageEditor* editor = page->imageEditor();
        auto* layers = view->findChild<QListView*>("spr_layers_list");
        auto* blend = view->findChild<QComboBox*>("spr_layers_blendmode");
        auto* group = view->findChild<QSpinBox*>("spr_grp");
        QVERIFY(layers && blend && group);
        QVERIFY(layers->isHidden());
        QVERIFY(!group->isHidden());
        QVERIFY(!actions.action("spr_saveimg")->isEnabled());
        auto answer = [this](QMessageBox::StandardButton button, QString* asked = nullptr) {
            QTimer::singleShot(0, this, [button, asked] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                if (asked)
                    *asked = box->windowTitle() + "|" + box->text();
                box->button(button)->click();
            });
        };

        actions.action("spr_edit_img")->trigger();
        QVERIFY(page->imageMode());
        QVERIFY(actions.action("spr_edit_img")->isChecked());
        QVERIFY(actions.action("spr_saveimg")->isEnabled());
        QVERIFY(!actions.action("spr_align")->isEnabled());
        QVERIFY(!layers->isHidden());
        QVERIFY(group->isHidden());
        QVERIFY(actions.action("spr_tool_canvasmove")->isChecked());
        QCOMPARE(layers->model()->rowCount(), 1);
        QCOMPARE(layers->model()->index(0, 0).data().toString(), QStringLiteral("0,0"));
        QVERIFY(!blend->isEnabled()); // 8-bit canvas

        auto* paletteGrid = window.findChild<PaletteWidget*>();
        QVERIFY(paletteGrid);
        actions.action("spr_tool_pen")->trigger();
        Q_EMIT paletteGrid->slotPressed(5, Qt::LeftButton);
        QCOMPARE(editor->foreground().index, 5);
        Q_EMIT paletteGrid->slotPressed(6, Qt::RightButton);
        QCOMPARE(editor->background().index, 6);
        actions.action("spr_tool_remap_pen")->trigger();
        Q_EMIT paletteGrid->slotPressed(9, Qt::LeftButton);
        Q_EMIT paletteGrid->slotPressed(10, Qt::RightButton);
        const ImageEditor::RemapSlot& slot = editor->remapSlots()[std::size_t(editor->currentSlot())];
        QVERIFY(slot.source && slot.replacement);
        QCOMPARE(slot.source->index, 9);
        QCOMPARE(slot.replacement->index, 10);
        QCOMPARE(editor->foreground().index, 5);
        QCOMPARE(editor->background().index, 6);

        QVERIFY(QTest::qWaitForWindowExposed(&window));
        actions.action("spr_tool_pen")->trigger();
        QCOMPARE(editor->tool(), ImageEditor::Tool::Pen);
        editor->setForeground(PaintColor{7, {}});
        ImageCanvas* canvas = editor->canvas();
        canvas->setZoom(20);
        const QPoint pixel11 = canvas->toWidget(QPointF(1.5, 1.5)).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, pixel11);
        QCOMPARE(editor->document().pixel(1, 1).index, 7);
        QCOMPARE(editor->undoStack()->count(), 1);
        QVERIFY(editor->isModified());
        QVERIFY(!file->isModified());
        canvas->setFocus();
        actions.action("edit_undo")->trigger();
        QCOMPARE(editor->document().pixel(1, 1).index, 5);
        actions.action("edit_redo")->trigger();
        QCOMPARE(editor->document().pixel(1, 1).index, 7);
        actions.action("view_zoomin")->trigger();
        QCOMPARE(canvas->zoom(), 21.0);

        auto* model = qobject_cast<QStandardItemModel*>(layers->model());
        QVERIFY(model);
        actions.action("spr_layer_add")->trigger();
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(model->item(0)->text(), QStringLiteral("Layer 2"));
        QCOMPARE(editor->document().current, 1);
        model->item(0)->setText("0,1");
        QCOMPARE(editor->document().layers[1].name, QStringLiteral("0,1"));
        const int steps = editor->undoStack()->count();
        model->item(0)->setCheckState(Qt::Unchecked);
        QVERIFY(!editor->document().layers[1].visible);
        QCOMPARE(editor->undoStack()->count(), steps);
        model->item(0)->setCheckState(Qt::Checked);
        actions.action("spr_layer_add")->trigger();
        model->item(0)->setText("5,3");
        editor->setForeground(PaintColor{9, {}});
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->toWidget(QPointF(0.5, 0.5)).toPoint());
        QCOMPARE(editor->document().layers[2].image.indexAt(0, 0), 9);
        QCOMPARE(editor->document().layers[0].image.indexAt(0, 0), 5);

        QString asked;
        answer(QMessageBox::Yes, &asked);
        actions.action("spr_layer_save")->trigger();
        QCOMPARE(asked, boxTitle("Replace sprite") + "|The sprite 0,1 already exists. Do you want to replace it?");
        const SpriteDocument& saved = file->document();
        QCOMPARE(saved.spriteCount(), 3);
        QCOMPARE(saved.sprites()[1].group(), 5);
        QCOMPARE(saved.sprites()[1].number(), 3);
        QCOMPARE(saved.image(1).indexAt(0, 0), 9);
        QCOMPARE(saved.image(0).indexAt(1, 1), 7);
        QCOMPARE(saved.image(2).indexAt(1, 1), 0); // 0,1 took the empty layer
        QCOMPARE(model->rowCount(), 3);
        QCOMPARE(page->current(), 0);

        QTimer::singleShot(0, this, [] {
            QWidget* dialog = QApplication::activeModalWidget();
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("ImgInfoDlg"));
            QCOMPARE(dialog->findChild<QComboBox*>("fmt")->currentText(), QStringLiteral("RGBA (indexed color)"));
            dialog->findChild<QSpinBox*>("wid")->setValue(6);
            dialog->findChild<QSpinBox*>("hei")->setValue(5);
            qobject_cast<QDialog*>(dialog)->accept();
        });
        actions.action("spr_image_properties")->trigger();
        QCOMPARE(editor->document().width, 6);
        QCOMPARE(editor->document().origin, QPoint(1, 1));
        actions.action("spr_saveimg")->trigger();
        QCOMPARE(file->document().sprites()[0].width(), 6);
        QCOMPARE(file->document().sprites()[0].height(), 5);
        QCOMPARE(int(file->document().sprites()[0].header.axisX), 2);
        QCOMPARE(int(file->document().sprites()[0].header.axisY), 3);
        QCOMPARE(file->document().image(0).indexAt(2, 2), 7);
        QVERIFY(!editor->isModified());
        QCOMPARE(model->rowCount(), 3);

        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->toWidget(QPointF(3.5, 3.5)).toPoint());
        QVERIFY(editor->isModified());
        answer(QMessageBox::No, &asked);
        actions.action("spr_next")->trigger();
        QCOMPARE(asked,
                 boxTitle("Discard changes?") + "|Do you want to discard the changes made in the current sprite?");
        QCOMPARE(page->current(), 0);
        answer(QMessageBox::No);
        actions.action("editor_def")->trigger();
        QCOMPARE(view->currentEditor(), QStringLiteral("sprites"));
        QVERIFY(actions.action("editor_spr")->isChecked());
        answer(QMessageBox::No);
        actions.action("spr_edit_img")->trigger();
        QVERIFY(page->imageMode());
        QVERIFY(actions.action("spr_edit_img")->isChecked());
        answer(QMessageBox::Yes);
        actions.action("spr_next")->trigger();
        QCOMPARE(page->current(), 1);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->item(0)->text(), QStringLiteral("5,3"));
        QVERIFY(!editor->isModified());

        actions.action("spr_select_all")->trigger();
        actions.action("edit_copy")->trigger();
        actions.action("edit_paste")->trigger();
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(editor->document().layers[1].image.indexAt(0, 0), 9);

        QTimer::singleShot(0, this, [] {
            QWidget* dialog = QApplication::activeModalWidget();
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("RotImgDlg"));
            dialog->findChild<QDoubleSpinBox*>("angle")->setValue(90);
            qobject_cast<QDialog*>(dialog)->accept();
        });
        actions.action("spr_image_rotate")->trigger();
        QCOMPARE(editor->document().width, 3);
        QCOMPARE(editor->document().height, 4);

        answer(QMessageBox::Yes);
        actions.action("spr_edit_img")->trigger();
        QVERIFY(!page->imageMode());
        QVERIFY(!actions.action("spr_edit_img")->isChecked());
        QVERIFY(layers->isHidden());
        QVERIFY(!group->isHidden());
        QVERIFY(actions.action("spr_align")->isEnabled());
        while (file->isModified())
            file->undoStack()->undo();
    }

    void spritesExplorer()
    {
        QTemporaryDir dir;
        // 0,0 is 4x3 with axis 1,2. 0,1 is 2x2 with axis 0,0. 10,0 is 3x3.
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        const int sprites[][5] = {{0, 0, 4, 3, 1}, {0, 1, 2, 2, 0}, {10, 0, 3, 3, 0}};
        for (const auto& s : sprites) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(s[0]);
            entry.header.number = std::uint16_t(s[1]);
            entry.header.axisX = std::int16_t(s[4]);
            entry.header.axisY = std::int16_t(s[4] * 2);
            entry.pixels = SpriteDocument::makePixels(
                Formats::Image::indexed(s[2], s[3], std::vector<std::uint8_t>(std::size_t(s[2] * s[3]), 6)));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        const auto bytes = doc.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("ex.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("ex.def"), "[Info]\nname = \"Ex\"\nmugenversion = 1.0\n"
                                          "[Files]\ncns = ex.cns\nsprite = ex.sff\n");
        writeFile(dir.filePath("ex.cns"), "[Data]\nlife = 1000\n");

        MainWindow window(*m_context);
        window.resize(1000, 700);
        window.show();
        QVERIFY(window.openProject(dir.filePath("ex.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        ProjectView* view = window.currentProjectView();
        auto* page = view->findChild<SpritePage*>();
        auto* right = view->findChild<EPanelWidget*>("rightPanel");
        QVERIFY(page && right);
        ImageEditor* editor = page->imageEditor();

        QVERIFY(!actions.action("spr_explorer")->isEnabled());
        actions.action("spr_edit_img")->trigger();
        QVERIFY(actions.action("spr_explorer")->isEnabled());
        actions.action("spr_explorer")->trigger();
        QVERIFY(actions.action("spr_explorer")->isChecked());
        QCOMPARE(right->title(), QStringLiteral("Sprite explorer"));
        auto* groups = view->findChild<QComboBox*>("thumb_grp_list");
        auto* thumbnails = view->findChild<QListView*>("thumb_view");
        auto* addSelected = view->findChild<QToolButton*>("thumb_action1");
        auto* addAllAligned = view->findChild<QToolButton*>("thumb_action4");
        QVERIFY(groups && thumbnails && addSelected && addAllAligned);
        QCOMPARE(groups->count(), 2);
        QCOMPARE(groups->itemText(1), QStringLiteral("10"));
        QCOMPARE(groups->currentText(), QStringLiteral("0"));
        QCOMPARE(thumbnails->model()->rowCount(), 2);
        QCOMPARE(thumbnails->model()->index(1, 0).data().toString(), QStringLiteral("1"));
        QCOMPARE(addSelected->text(), QStringLiteral("Add selected as layers"));

        thumbnails->selectionModel()->select(thumbnails->model()->index(1, 0), QItemSelectionModel::ClearAndSelect);
        addSelected->click();
        QCOMPARE(editor->document().layers.size(), 2);
        QCOMPARE(editor->document().layers[0].name, QStringLiteral("0,1"));
        QCOMPARE(editor->document().current, 1);
        QCOMPARE(editor->document().width, 4);
        QCOMPARE(editor->document().height, 3);
        QCOMPARE(editor->undoStack()->count(), 1);
        addAllAligned->click();
        QCOMPARE(editor->document().layers.size(), 4);
        QCOMPARE(editor->document().height, 4); // 0,1 sits at the axis (1,2)
        QCOMPARE(editor->document().layers[1].image.indexAt(1, 3), 6);
        QCOMPARE(editor->undoStack()->count(), 2);

        FileDialogs::setSavePromptOverride([&dir](const QString& caption, const QString&, const QString& filter) {
            return caption == QLatin1String("Save sprites") && filter.startsWith("Portable Network Graphic")
                       ? dir.filePath("thumbs.png")
                       : QString();
        });
        actions.action("thumb_save")->trigger();
        FileDialogs::setSavePromptOverride({});
        QVERIFY(QFileInfo::exists(dir.filePath("thumbs_1.png")));

        groups->setCurrentIndex(1);
        QCOMPARE(thumbnails->model()->rowCount(), 1);

        answerDiscard(QMessageBox::Yes);
        actions.action("spr_edit_img")->trigger();
        QVERIFY(!page->imageMode());
        QCOMPARE(right->title(), QStringLiteral("Palettes"));
        QVERIFY(!actions.action("spr_explorer")->isChecked());
    }

    void spritesImport()
    {
        // Project a has 0,0 and 1,0. Project b ("Other") has 9,0, 0,0 and 9,1.
        QTemporaryDir a;
        QTemporaryDir b;
        auto writeProject = [](const QTemporaryDir& dir, const QString& name, const QList<QPair<int, int>>& ids,
                               int fill) {
            SpriteDocument doc;
            doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
            for (const auto& id : ids) {
                SpriteEntry entry;
                entry.header.group = std::uint16_t(id.first);
                entry.header.number = std::uint16_t(id.second);
                entry.pixels = SpriteDocument::makePixels(
                    Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, std::uint8_t(id.first + fill))));
                entry.palette = doc.palettes()[0];
                doc.sprites() << entry;
            }
            const auto bytes = doc.toSff().write();
            QVERIFY(bytes.ok());
            writeFile(dir.filePath("p.sff"),
                      QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
            writeFile(dir.filePath("p.def"), "[Info]\nname = \"" + name.toUtf8() +
                                                 "\"\nmugenversion = 1.0\n[Files]\ncns = p.cns\nsprite = p.sff\n");
            writeFile(dir.filePath("p.cns"), "[Data]\nlife = 1000\n");
        };
        writeProject(a, "Mine", {{0, 0}, {1, 0}}, 1);
        writeProject(b, "Other", {{9, 0}, {0, 0}, {9, 1}}, 20);

        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(b.filePath("p.def")));
        m_context->actions().action("editor_spr")->trigger();
        QVERIFY(window.openProject(a.filePath("p.def")));
        m_context->actions().action("editor_spr")->trigger();
        auto* page = window.currentProjectView()->findChild<SpritePage*>();
        QVERIFY(page);

        QStringList asked;
        QTimer::singleShot(0, this, [this, &asked] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("ProjImportDlg"));
            auto* projects = dialog->findChild<QComboBox*>("projList");
            QCOMPARE(projects->count(), 1); // the current project is not listed
            QCOMPARE(projects->currentText(), QStringLiteral("Other"));
            auto* source = dialog->findChild<QListWidget*>("list");
            auto* destination = dialog->findChild<QListWidget*>("destList");
            QCOMPARE(source->count(), 3);
            QCOMPARE(source->item(0)->text(), QStringLiteral("9, 0"));
            dialog->findChild<QCheckBox*>("sorted")->setChecked(true);
            QCOMPARE(source->item(0)->text(), QStringLiteral("0, 0"));
            source->item(1)->setSelected(true); // 9, 0
            source->item(0)->setSelected(true); // 0, 0
            dialog->findChild<QPushButton*>("addBut")->click();
            QCOMPARE(destination->count(), 2); // in the order of selection
            QCOMPARE(destination->item(0)->text(), QStringLiteral("9,0"));
            destination->item(0)->setText("7,7");
            QVERIFY(dialog->findChild<QRadioButton*>("ask")->isChecked());
            QTimer::singleShot(0, this, [this, &asked] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                asked << box->windowTitle() + "|" + box->text();
                box->button(QMessageBox::Yes)->click();
                QTimer::singleShot(0, this, [&asked] {
                    auto* info = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    QVERIFY(info);
                    asked << info->windowTitle() + "|" + info->text();
                    info->accept();
                });
            });
            dialog->accept();
        });
        m_context->actions().action("spr_import_proj")->trigger();
        QCOMPARE(asked, (QStringList{boxTitle("Conflict resolution!") +
                                         "|Sprite '0,0' already exists, do you want to replace it?",
                                     boxTitle("Import from another project...") + "|1 new sprite(s) were imported!"}));
        const SpriteDocument& doc = page->file()->document();
        QCOMPARE(doc.spriteCount(), 3);
        QCOMPARE(doc.sprites()[1].group(), 7);
        QCOMPARE(page->current(), 1);
        QCOMPARE(doc.image(0).indexAt(0, 0), 20); // replaced in place by Other's 0,0
        QCOMPARE(doc.image(1).indexAt(0, 0), 29);
        page->file()->undoStack()->undo();
        QCOMPARE(page->file()->document().spriteCount(), 2);
    }

    void spritesNewOpen()
    {
        QTemporaryDir dir;
        auto writeSff = [](const QString& path, int count) {
            SpriteDocument doc;
            doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
            for (int n = 0; n < count; ++n) {
                SpriteEntry entry;
                entry.header.number = std::uint16_t(n);
                entry.pixels =
                    SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
                entry.palette = doc.palettes()[0];
                doc.sprites() << entry;
            }
            const auto bytes = doc.toSff().write();
            QVERIFY(bytes.ok());
            writeFile(path,
                      QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        };
        writeSff(dir.filePath("n.sff"), 1);
        writeSff(dir.filePath("other.sff"), 3);
        writeFile(dir.filePath("n.def"), "[Info]\nname = \"N\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = n.cns\nsprite = n.sff\n");
        writeFile(dir.filePath("n.cns"), "[Data]\nlife = 1000\n");

        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("n.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        ProjectView* view = window.currentProjectView();
        auto* tabs = view->findChild<QTabWidget*>("fileTabs_sprites");
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 1);

        actions.action("spr_new")->trigger();
        QCOMPARE(tabs->count(), 2);
        QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("untitled1.sff"));
        auto* page = qobject_cast<SpritePage*>(tabs->currentWidget());
        QVERIFY(page);
        QVERIFY(page->file()->isUntitled());
        QCOMPARE(page->file()->document().spriteCount(), 0);
        QCOMPARE(page->file()->document().version(), Formats::SffVersion::V2);
        QCOMPARE(view->spritesEditor()->page(), page);
        actions.action("spr_edit_img")->trigger();
        actions.action("spr_layer_add")->trigger();
        actions.action("spr_saveimg")->trigger();
        QCOMPARE(page->file()->document().spriteCount(), 0);
        actions.action("spr_edit_img")->trigger();
        QVERIFY(!page->imageMode());

        FileDialogs::setOpenPromptOverride([&dir](const QString&, const QString&, const QString& filter) {
            return filter.startsWith("Sprites (*.sff)") ? dir.filePath("other.sff") : QString();
        });
        actions.action("spr_open")->trigger();
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("other.sff"));
        page = qobject_cast<SpritePage*>(tabs->currentWidget());
        QVERIFY(page);
        QCOMPARE(page->file()->document().spriteCount(), 3);
        tabs->setCurrentIndex(0);
        actions.action("spr_open")->trigger();
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->currentIndex(), 2);
        FileDialogs::setOpenPromptOverride({});
    }

    void spritesClipboard()
    {
        QTemporaryDir dir;
        // 3,0 (2x2, axis 1,1) and 3,1.
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        for (int n = 0; n < 2; ++n) {
            SpriteEntry entry;
            entry.header.group = 3;
            entry.header.number = std::uint16_t(n);
            entry.header.axisX = 1;
            entry.header.axisY = 1;
            entry.pixels = SpriteDocument::makePixels(
                Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, std::uint8_t(n + 4))));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        const auto bytes = doc.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("c.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("c.def"), "[Info]\nname = \"C\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = c.cns\nsprite = c.sff\n");
        writeFile(dir.filePath("c.cns"), "[Data]\nlife = 1000\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("c.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        auto* page = window.currentProjectView()->findChild<SpritePage*>();
        QVERIFY(page);
        page->view()->setFocus();
        SpriteFile* file = page->file();

        actions.action("edit_copy")->trigger();
        QVERIFY(QApplication::clipboard()->mimeData()->hasImage());
        page->setCurrent(1);
        actions.action("edit_paste")->trigger();
        QCOMPARE(file->document().spriteCount(), 3);
        QCOMPARE(page->current(), 2);
        QCOMPARE(file->document().sprites()[2].number(), 0);
        QCOMPARE(int(file->document().sprites()[2].header.axisX), 1);
        QCOMPARE(file->document().image(2).indexAt(0, 0), 4);
        QCOMPARE(file->document().sprites()[2].palette, file->document().palettes()[0]);
        m_context->config().setValue("confirm_delete", false);
        actions.action("edit_cut")->trigger();
        m_context->config().setValue("confirm_delete", true);
        QCOMPARE(file->document().spriteCount(), 2);
        QImage red(3, 1, QImage::Format_RGBA8888);
        red.fill(Qt::red);
        QApplication::clipboard()->setImage(red);
        page->setCurrent(0);
        actions.action("edit_paste")->trigger();
        QCOMPARE(file->document().spriteCount(), 3);
        QCOMPARE(page->current(), 1);
        QCOMPARE(file->document().sprites()[1].group(), 3);
        QCOMPARE(file->document().sprites()[1].number(), 2);
        QCOMPARE(file->document().sprites()[1].width(), 3);
        QVERIFY(!file->document().image(1).isIndexed());
        while (file->isModified())
            file->undoStack()->undo();
    }

    void animationsEditor()
    {
        QTemporaryDir dir;
        // Sprites 0,0, 0,1 and 5,0 (4x4, axis 2,4). Animations 0 "Stand" and 20 "Walk".
        SpriteDocument sprites;
        sprites.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        const int ids[][2] = {{0, 0}, {0, 1}, {5, 0}};
        for (const auto& id : ids) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(id[0]);
            entry.header.number = std::uint16_t(id[1]);
            entry.header.axisX = 2;
            entry.header.axisY = 4;
            entry.pixels = SpriteDocument::makePixels(
                Formats::Image::indexed(4, 4, std::vector<std::uint8_t>(16, std::uint8_t(id[0] + id[1] + 3))));
            entry.palette = sprites.palettes()[0];
            sprites.sprites() << entry;
        }
        const auto bytes = sprites.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("a.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("a.air"), "; Stand\n[Begin Action 0]\nClsn2Default: 1\n Clsn2[0] = -2, -4, 2, 0\n"
                                         "0,0, 0,0, 4\n0,1, 0,0, 3\n\n; Walk\n[Begin Action 20]\n0,1, 0,0, 5\n"
                                         "5,0, 0,0, -1\n");
        writeFile(dir.filePath("a.def"), "[Info]\nname = \"A\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = a.cns\nsprite = a.sff\nanim = a.air\n");
        writeFile(dir.filePath("a.cns"), "[Data]\nlife = 1000\n");

        MainWindow window(*m_context);
        window.resize(1100, 800);
        window.show();
        QVERIFY(window.openProject(dir.filePath("a.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_anim")->trigger();
        ProjectView* view = window.currentProjectView();
        QCOMPARE(view->currentEditor(), QStringLiteral("animations"));
        auto* page = view->findChild<AnimationPage*>();
        QVERIFY(page);
        QTextDocument* text = page->file()->document();
        auto line = [text](int n) {
            return text->findBlockByNumber(n).text();
        };
        auto* label = view->findChild<QLabel*>("anim_sel_lb");
        auto* frameLabel = view->findChild<QLabel*>("anim_frame_sel_lb");
        auto* time = view->findChild<QSpinBox*>("anim_frame_time");
        auto* flip = view->findChild<QComboBox*>("anim_frame_flip");
        auto* transparency = view->findChild<QComboBox*>("anim_frame_trans");
        auto* name = view->findChild<QLineEdit*>("anim_name");
        auto* loop = view->findChild<QCheckBox*>("anim_frame_loop");
        QVERIFY(label && frameLabel && time && flip && transparency && name && loop);
        QCOMPARE(label->text(), QStringLiteral("1 / 2"));
        QCOMPARE(frameLabel->text(), QStringLiteral("1 / 2 - 4 ticks"));
        QCOMPARE(page->view()->images().size(), 1);
        QCOMPARE(page->view()->boxes().size(), 1);
        QVERIFY(page->view()->boxes().first().editable);

        // The box is written back with top above bottom.
        auto setLine = [text](int n, const QString& value) {
            QTextCursor cursor(text->findBlockByNumber(n));
            cursor.select(QTextCursor::LineUnderCursor);
            cursor.insertText(value);
        };
        setLine(3, QStringLiteral(" Clsn2[0] = -2, 0, 2,-4"));
        QApplication::processEvents(); // let the page read the text again
        page->setSelectedBox({0, 0});
        page->view()->setFocus();
        QTest::keyClick(page->view(), Qt::Key_Right);
        QCOMPARE(line(3), QStringLiteral("  Clsn2[0] = -1, -4, 3, 0"));
        QTest::keyClick(page->view(), Qt::Key_Down);
        QCOMPARE(line(3), QStringLiteral("  Clsn2[0] = -1, -3, 3, 1"));
        page->setSelectedBox({});
        setLine(3, QStringLiteral(" Clsn2[0] = -2, -4, 2, 0"));

        time->setValue(6);
        QCOMPARE(line(4), QStringLiteral("0,0, 0,0, 6"));
        QCOMPARE(frameLabel->text(), QStringLiteral("1 / 2 - 6 ticks"));
        flip->setCurrentIndex(1);
        QCOMPARE(line(4), QStringLiteral("0,0, 0,0, 6, H"));
        transparency->setCurrentIndex(2); // Addition 50%
        QCOMPARE(line(4), QStringLiteral("0,0, 0,0, 6, H, A1"));
        name->setFocus();
        name->end(false);
        QTest::keyClicks(name, "X");
        QCOMPARE(line(0), QStringLiteral("; StandX"));
        page->view()->setFocus();
        actions.action("edit_undo")->trigger();
        QCOMPARE(line(0), QStringLiteral("; Stand"));
        actions.action("anim_frameall_time")->trigger();
        QCOMPARE(line(5), QStringLiteral("0,1, 0,0, 6"));
        actions.action("anim_frameall_flip")->trigger();
        QCOMPARE(line(5), QStringLiteral("0,1, 0,0, 6, H"));
        actions.action("edit_undo")->trigger();
        actions.action("edit_undo")->trigger();
        QCOMPARE(line(5), QStringLiteral("0,1, 0,0, 3"));
        actions.action("anim_next_frame")->trigger();
        QCOMPARE(page->currentFrame(), 1);
        loop->setChecked(true);
        QCOMPARE(line(5), QStringLiteral("LoopStart"));
        QCOMPARE(line(6), QStringLiteral("0,1, 0,0, 3"));

        actions.action("anim_next_anim")->trigger();
        QCOMPARE(page->current(), 1);
        QCOMPARE(page->currentFrame(), 0);
        actions.action("anim_prev_anim")->trigger();
        QCOMPARE(page->currentFrame(), 1);
        actions.action("anim_frame_add")->trigger();
        QCOMPARE(page->currentFrame(), 2);
        QCOMPARE(line(7), QStringLiteral("-1,0, 0,0, 10"));

        QVERIFY(QTest::qWaitForWindowExposed(&window));
        actions.action("anim_box_add_attack")->trigger();
        QVERIFY(actions.action("anim_box_add_attack")->isChecked());
        GraphicsView* canvas = page->view();
        canvas->centerOrigin();
        const QPoint from = canvas->toWidget(QPointF(-5.5, -9.5)).toPoint();
        const QPoint to = canvas->toWidget(QPointF(3.5, -2.5)).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, from);
        QTest::mouseMove(canvas, (from + to) / 2);
        QTest::mouseMove(canvas, to);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        QCOMPARE(line(7), QStringLiteral("Clsn1: 1"));
        QCOMPARE(line(8), QStringLiteral("  Clsn1[0] = -6, -10, 3, -3"));
        QCOMPARE(line(9), QStringLiteral("-1,0, 0,0, 10"));
        QVERIFY(page->selectedBox().isValid());
        QTest::mouseClick(canvas, Qt::RightButton, {}, to);
        QVERIFY(!actions.action("anim_box_add_attack")->isChecked());
        actions.action("anim_box_type")->trigger();
        QCOMPARE(line(7), QStringLiteral("Clsn2: 1"));
        QVERIFY(page->selectedBox().isValid());

        actions.action("anim_editcode")->trigger();
        QVERIFY(page->textMode());
        QVERIFY(actions.action("anim_editcode")->isChecked());
        QVERIFY(!actions.action("anim_box_add_attack")->isEnabled());
        QCOMPARE(view->currentCodeEditor(), page->codePage()->editor());
        QTRY_VERIFY(window.ofsStatusBar()->section(0).startsWith(QStringLiteral("Line: ")));
        page->codePage()->editor()->goToLine(15); // "5,0, 0,0, -1"
        QCOMPARE(page->current(), 1);
        QCOMPARE(page->currentFrame(), 1);
        QCOMPARE(frameLabel->text(), QStringLiteral("2 / 2 - -1 ticks"));
        actions.action("anim_editcode")->trigger();
        QVERIFY(!page->textMode());

        actions.action("editor_spr")->trigger();
        auto* spritePage = view->findChild<SpritePage*>();
        QVERIFY(spritePage);
        QCOMPARE(spritePage->current(), 2); // 5,0
        actions.action("editor_anim")->trigger();

        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("AddAnim"));
            dialog->findChild<QLineEdit*>("name")->setText("Jump");
            dialog->findChild<QSpinBox*>("number")->setValue(40);
            dialog->findChild<QSpinBox*>("time")->setValue(3);
            dialog->accept();
        });
        actions.action("anim_add")->trigger();
        QCOMPARE(page->document().count(), 3);
        QCOMPARE(page->current(), 2);
        QCOMPARE(page->animation()->number, 40);
        QCOMPARE(page->animation()->name, QStringLiteral("Jump"));
        QCOMPARE(page->animation()->frames.first().time, 3);
        // showmsg_anim_clone 2 answers No, so the copy keeps number 40.
        m_context->config().setValue("showmsg_anim_clone", "2");
        actions.action("anim_duplicate")->trigger();
        QCOMPARE(page->document().count(), 4);
        QCOMPARE(page->document().animations().at(3).number, 40);
        const QString airPath = QDir::fromNativeSeparators(dir.filePath("a.air"));
        auto reportsTwice = [view, airPath] {
            const IssueList issues = view->issues().value(airPath);
            return std::any_of(issues.cbegin(), issues.cend(), [](const Issue& issue) {
                return issue.message == QStringLiteral("Animation 40 is already defined at line 18");
            });
        };
        QTRY_VERIFY(reportsTwice());
        m_context->config().setValue("showmsg_anim_clone", QString());
        m_context->config().setValue("confirm_delete", false);
        actions.action("anim_delete")->trigger();
        m_context->config().setValue("confirm_delete", true);
        QCOMPARE(page->document().count(), 3);

        page->setCurrent(0);
        actions.action("anim_play")->trigger();
        QVERIFY(page->isPlaying());
        QVERIFY(actions.action("anim_play")->isChecked());
        QVERIFY(!actions.action("anim_frame_delete")->isEnabled());
        QVERIFY(!time->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(page->currentFrame() > 0, 2000);
        actions.action("anim_stop")->trigger();
        QVERIFY(!page->isPlaying());
        QVERIFY(actions.action("anim_frame_delete")->isEnabled());

        FileDialogs::setSavePromptOverride([&dir](const QString& caption, const QString&, const QString&) {
            return caption == QLatin1String("Save as animated GIF...") ? dir.filePath("walk.gif") : QString();
        });
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("GIFDialog"));
            dialog->accept();
        });
        actions.action("anim_save_gif")->trigger();
        FileDialogs::setSavePromptOverride({});
        QFile gif(dir.filePath("walk.gif"));
        QVERIFY(gif.open(QIODevice::ReadOnly));
        QCOMPARE(gif.read(6), QByteArray("GIF89a"));
        gif.close();

        QString asked;
        QTimer::singleShot(0, this, [&asked] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            asked = box->windowTitle() + "|" + box->text();
            box->accept();
        });
        actions.action("anim_optimize")->trigger();
        QCOMPARE(asked, boxTitle("Optimize done!") + "|Code clean, and 0 line(s) were removed in the optimization!");

        text->setModified(false);
        page->file()->document()->clearUndoRedoStacks();
    }

    void animationsFilesAndExplorer()
    {
        QTemporaryDir dir;
        // Sprites 0,0, 0,1 and 3,0. One animation uses 0,0.
        SpriteDocument sprites;
        sprites.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        const int ids[][2] = {{0, 0}, {0, 1}, {3, 0}};
        for (const auto& id : ids) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(id[0]);
            entry.header.number = std::uint16_t(id[1]);
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 5)));
            entry.palette = sprites.palettes()[0];
            sprites.sprites() << entry;
        }
        const auto bytes = sprites.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("e.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("e.air"), "[Begin Action 0]\n0,0, 0,0, 5\n");
        writeFile(dir.filePath("other.air"), "[Begin Action 7]\n3,0, 0,0, 2\n[Begin Action 8]\n3,0, 0,0, 2\n");
        writeFile(dir.filePath("e.def"), "[Info]\nname = \"E\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = e.cns\nsprite = e.sff\nanim = e.air\n");
        writeFile(dir.filePath("e.cns"), "[Data]\nlife = 1000\n");
        MainWindow window(*m_context);
        window.resize(1100, 800);
        window.show();
        QVERIFY(window.openProject(dir.filePath("e.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_anim")->trigger();
        ProjectView* view = window.currentProjectView();
        auto* tabs = view->findChild<QTabWidget*>("fileTabs_animations");
        QVERIFY(tabs);
        auto* page = qobject_cast<AnimationPage*>(tabs->currentWidget());
        QVERIFY(page);

        auto* right = view->findChild<EPanelWidget*>("rightPanel");
        QCOMPARE(right->title(), QStringLiteral("Sprite explorer"));
        auto* thumbnails = view->findChild<QListView*>("thumb_view");
        auto* addSelected = view->findChild<QToolButton*>("thumb_action1");
        QVERIFY(thumbnails && addSelected);
        QCOMPARE(addSelected->text(), QStringLiteral("Add selected to the current animation"));
        QTRY_COMPARE(thumbnails->model()->rowCount(), 2);
        thumbnails->selectionModel()->select(thumbnails->model()->index(1, 0), QItemSelectionModel::ClearAndSelect);
        addSelected->click();
        QCOMPARE(page->animation()->frames.size(), 2);
        QCOMPARE(page->animation()->frames.at(1).number, 1);
        QCOMPARE(page->animation()->frames.at(1).time, 10);
        QCOMPARE(page->currentFrame(), 1);
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QSpinBox*>("number")->setValue(9);
            dialog->findChild<QSpinBox*>("time")->setValue(4);
            dialog->accept();
        });
        view->findChild<QToolButton*>("thumb_action4")->click();
        QCOMPARE(page->document().count(), 2);
        QCOMPARE(page->animation()->number, 9);
        QCOMPARE(page->animation()->frames.size(), 2);
        QCOMPARE(page->animation()->frames.at(0).time, 4);

        actions.action("anim_new")->trigger();
        QCOMPARE(tabs->count(), 2);
        QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("untitled1.air"));
        auto* fresh = qobject_cast<AnimationPage*>(tabs->currentWidget());
        QVERIFY(fresh);
        QCOMPARE(fresh->document().count(), 0);
        QVERIFY(fresh->file()->isUntitled());
        FileDialogs::setOpenPromptOverride([&dir](const QString&, const QString&, const QString& filter) {
            return filter.startsWith("Animations (*.air)") ? dir.filePath("other.air") : QString();
        });
        actions.action("anim_open")->trigger();
        FileDialogs::setOpenPromptOverride({});
        QCOMPARE(tabs->count(), 3);
        auto* opened = qobject_cast<AnimationPage*>(tabs->currentWidget());
        QVERIFY(opened);
        QCOMPARE(opened->document().count(), 2);

        for (int i = 0; i < tabs->count(); ++i) {
            if (auto* p = qobject_cast<AnimationPage*>(tabs->widget(i)))
                p->file()->document()->setModified(false);
        }
    }

    void soundsEditor()
    {
        QTemporaryDir dir;
        // Sounds 0,0 (0.2 seconds), 0,1 (1000 frames) and 5,2 (2 seconds), mono 16-bit at 11025 Hz.
        auto wav = [](std::size_t frames, std::int16_t value) {
            auto bytes = Formats::encodeAudio(
                Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(frames, value), 1, 11025));
            return bytes ? bytes.value() : Formats::Bytes();
        };
        auto toBytes = [](const Formats::Bytes& bytes) {
            return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        };
        Formats::SndDocument snd;
        snd.sounds.push_back(Formats::SndSound{0, 0, wav(2205, 1000)});
        snd.sounds.push_back(Formats::SndSound{0, 1, wav(1000, -2000)});
        snd.sounds.push_back(Formats::SndSound{5, 2, wav(22050, 500)});
        writeFile(dir.filePath("s.snd"), toBytes(snd.write()));
        writeFile(dir.filePath("s.def"), "[Info]\nname = \"S\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = s.cns\nsound = s.snd\n");
        writeFile(dir.filePath("s.cns"), "[Data]\nlife = 1000\n");

        MainWindow window(*m_context);
        window.resize(1100, 800);
        window.show();
        QVERIFY(window.openProject(dir.filePath("s.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_snd")->trigger();
        ProjectView* view = window.currentProjectView();
        QCOMPARE(view->currentEditor(), QStringLiteral("sounds"));
        auto* page = view->findChild<SoundPage*>();
        QVERIFY(page);
        SoundFile* file = page->file();
        auto* label = view->findChild<QLabel*>("snd_sel_lb");
        auto* group = view->findChild<QSpinBox*>("snd_grp");
        auto* number = view->findChild<QSpinBox*>("snd_num");
        auto* info = view->findChild<QLabel*>("snd_info_lb");
        auto* start = view->findChild<QSpinBox*>("snd_sel_start");
        auto* end = view->findChild<QSpinBox*>("snd_sel_end");
        auto* volume = view->findChild<QSlider*>("snd_volume");
        QVERIFY(label && group && number && info && start && end && volume);
        StatusBar* status = window.ofsStatusBar();
        QCOMPARE(label->text(), QStringLiteral("1 / 3"));
        QCOMPARE(info->text(), QStringLiteral("Channels: 1 (Mono)\nSample rate: 11025 Hz\nBits per sample: 16 bits\n"
                                              "Duration: 0.2 seconds\nTick count: 12 at 60Hz"));
        QCOMPARE(volume->value(), 55);
        QCOMPARE(status->section(0), QStringLiteral("Sample: 0/2205, Selection: 0/0"));
        QCOMPARE(status->section(1), QStringLiteral("Time: 0.000/0.200s, Selection: 0.000/0.000s"));
        QCOMPARE(status->section(2), QStringLiteral("Status: Stopped"));
        QVERIFY(actions.action("snd_stop")->isChecked());
        QVERIFY(actions.action("snd_tool_select")->isChecked());

        actions.action("snd_next")->trigger();
        QCOMPARE(page->current(), 1);
        QCOMPARE(label->text(), QStringLiteral("2 / 3"));
        actions.action("snd_next_grp")->trigger();
        QCOMPARE(page->current(), 2);
        QCOMPARE(group->value(), 5);
        QCOMPARE(number->value(), 2);
        actions.action("snd_next")->trigger();
        QCOMPARE(page->current(), 2);
        actions.action("snd_prev_grp")->trigger();
        QCOMPARE(page->current(), 0);
        actions.action("snd_prev")->trigger();
        QCOMPARE(page->current(), 0);

        number->setValue(3);
        QCOMPARE(file->document().sounds().at(0).number, 3);
        QVERIFY(file->isModified());
        actions.action("edit_undo")->trigger();
        QCOMPARE(file->document().sounds().at(0).number, 0);
        QCOMPARE(number->value(), 0);
        QVERIFY(!file->isModified());

        actions.action("snd_select_all")->trigger();
        QCOMPARE(end->value(), 2205);
        QCOMPARE(status->section(0), QStringLiteral("Sample: 0/2205, Selection: 0/2205"));
        start->setValue(100);
        end->setValue(300);
        QCOMPARE(page->view()->selection().start, std::size_t(100));
        QCOMPARE(page->view()->selection().count, std::size_t(200));
        QCOMPARE(status->section(1), QStringLiteral("Time: 0.000/0.200s, Selection: 0.009/0.027s"));

        actions.action("snd_remove_selected")->trigger();
        QVERIFY(page->hasChanges());
        QCOMPARE(page->samples().frameCount(), std::size_t(2005));
        QVERIFY(info->text().contains(QStringLiteral("Duration: 0.181859 seconds")));
        QVERIFY(!file->isModified());
        actions.action("snd_discard_changes")->trigger();
        QVERIFY(!page->hasChanges());
        QCOMPARE(page->samples().frameCount(), std::size_t(2205));
        end->setValue(205);
        actions.action("snd_remove_selected")->trigger();
        QCOMPARE(page->samples().frameCount(), std::size_t(2000));
        answerDiscard(QMessageBox::No);
        actions.action("snd_next")->trigger();
        QCOMPARE(page->current(), 0);
        QVERIFY(page->hasChanges());
        answerDiscard(QMessageBox::No);
        actions.action("editor_def")->trigger();
        QCOMPARE(view->currentEditor(), QStringLiteral("sounds"));
        QVERIFY(actions.action("editor_snd")->isChecked());
        actions.action("snd_save_changes")->trigger();
        QVERIFY(!page->hasChanges());
        QVERIFY(file->isModified());
        QCOMPARE(SoundEdits::decode(file->document().sounds().at(0)).value().buffer.frameCount(), std::size_t(2000));
        actions.action("edit_undo")->trigger();
        QCOMPARE(page->samples().frameCount(), std::size_t(2205));
        actions.action("edit_redo")->trigger();
        QCOMPARE(page->samples().frameCount(), std::size_t(2000));

        actions.action("snd_next")->trigger();
        QCOMPARE(page->current(), 1);
        page->view()->setFocus();
        end->setValue(10);
        actions.action("edit_copy")->trigger();
        actions.action("snd_select_none")->trigger();
        actions.action("edit_paste")->trigger();
        QCOMPARE(page->samples().frameCount(), std::size_t(1010));
        QCOMPARE(page->view()->selection().count, std::size_t(10));
        actions.action("edit_cut")->trigger();
        QCOMPARE(page->samples().frameCount(), std::size_t(1000));
        end->setValue(100);
        actions.action("snd_fill_silence")->trigger();
        QCOMPARE(page->samples().sample(50, 0), 0.0f);
        QVERIFY(page->samples().sample(150, 0) < 0.0f);
        actions.action("snd_discard_changes")->trigger();
        end->setValue(100);
        actions.action("snd_fade_in")->trigger();
        QVERIFY(std::abs(page->samples().sample(0, 0)) < std::abs(page->samples().sample(99, 0)));
        actions.action("snd_discard_changes")->trigger();

        actions.action("snd_next")->trigger();
        QCOMPARE(page->current(), 2);
        page->view()->setCursor(1000);
        actions.action("snd_play")->trigger();
        QCOMPARE(page->state(), SoundPage::State::Playing);
        QVERIFY(actions.action("snd_play")->isChecked());
        QCOMPARE(status->section(2), QStringLiteral("Status: Playing"));
        actions.action("snd_pause")->trigger();
        QCOMPARE(page->state(), SoundPage::State::Paused);
        QVERIFY(actions.action("snd_pause")->isChecked());
        QCOMPARE(status->section(2), QStringLiteral("Status: Paused"));
        actions.action("snd_play")->trigger();
        QCOMPARE(page->state(), SoundPage::State::Playing);
        actions.action("snd_stop")->trigger();
        QCOMPARE(page->state(), SoundPage::State::Stopped);
        QVERIFY(actions.action("snd_stop")->isChecked());
        QCOMPARE(page->view()->cursor(), 0);
        actions.action("snd_play_loop")->trigger();
        QVERIFY(actions.action("snd_play_loop")->isChecked());
        actions.action("snd_stop")->trigger();
        actions.action("snd_prev")->trigger();
        page->view()->setCursor(500);
        actions.action("snd_play")->trigger();
        QTRY_COMPARE(page->state(), SoundPage::State::Stopped);
        QCOMPARE(page->view()->cursor(), 0);
        QVERIFY(actions.action("snd_stop")->isChecked());
        auto* currentSample = window.findChild<QSpinBox*>("snd_curr_sample");
        QVERIFY(currentSample);
        currentSample->setValue(300);
        QCOMPARE(page->view()->cursor(), 300);
        QCOMPARE(page->state(), SoundPage::State::Paused);
        QCOMPARE(status->section(2), QStringLiteral("Status: Paused"));
        actions.action("snd_play")->trigger();
        QCOMPARE(page->state(), SoundPage::State::Playing);
        actions.action("snd_stop")->trigger();

        actions.action("snd_tool_zoom")->trigger();
        QCOMPARE(page->view()->tool(), WaveformView::Tool::Zoom);
        QVERIFY(!actions.action("snd_tool_select")->isChecked());
        actions.action("snd_tool_select")->trigger();
        QCOMPARE(page->view()->tool(), WaveformView::Tool::Select);

        auto* issues = window.findChild<QTableView*>("issuesView");
        QVERIFY(issues);
        auto issueMessages = [issues] {
            QStringList messages;
            for (int row = 0; row < issues->model()->rowCount(); ++row)
                messages << issues->model()->index(row, 0).data().toString();
            return messages;
        };
        const QString duplicateIssue = QStringLiteral("The group 0, index 1 is already in use by sound #2!");
        actions.action("snd_duplicate")->trigger();
        QCOMPARE(file->document().count(), 4);
        QCOMPARE(page->current(), 2);
        QTRY_VERIFY(issueMessages().contains(duplicateIssue));
        number->setValue(7);
        QTRY_VERIFY(!issueMessages().contains(duplicateIssue));
        m_context->config().setValue(QStringLiteral("confirm_delete"), false);
        actions.action("snd_delete")->trigger();
        QCOMPARE(file->document().count(), 3);

        writeFile(dir.filePath("9-4.wav"), toBytes(wav(300, 100)));
        FileDialogs::setOpenPromptOverride(
            [&dir](const QString&, const QString&, const QString&) { return dir.filePath("9-4.wav"); });
        QTimer::singleShot(0, this, [] {
            auto* add = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(add);
            QCOMPARE(add->objectName(), QStringLiteral("AddSom"));
            add->findChild<QCheckBox*>("detect")->setChecked(true);
            add->accept();
        });
        actions.action("snd_add")->trigger();
        QCOMPARE(file->document().count(), 4);
        QCOMPARE(group->value(), 9);
        QCOMPARE(number->value(), 4);

        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("ResampleDlg"));
            auto* rate = dialog->findChild<QComboBox*>("rate");
            QCOMPARE(rate->currentData().toInt(), 11025);
            rate->setCurrentIndex(rate->findData(22050));
            dialog->accept();
        });
        actions.action("snd_resample")->trigger();
        QCOMPARE(page->samples().sampleRate(), 22050u);
        QVERIFY(std::abs(int(page->samples().frameCount()) - 600) <= 2);

        QVERIFY(QDir(dir.path()).mkdir("out"));
        FileDialogs::setSavePromptOverride(
            [&dir](const QString&, const QString&, const QString&) { return dir.filePath("out/list.ffe"); });
        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("ExpDlg"));
            dialog->accept();
        });
        actions.action("snd_export")->trigger();
        QVERIFY(QFile::exists(dir.filePath("out/list.ffe")));
        QVERIFY(QFile::exists(dir.filePath("out/9-4.wav")));
        actions.action("snd_delete")->trigger();
        QCOMPARE(file->document().count(), 3);
        FileDialogs::setOpenPromptOverride(
            [&dir](const QString&, const QString&, const QString&) { return dir.filePath("out/list.ffe"); });
        QTimer::singleShot(0, this, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            QCOMPARE(box->windowTitle(), boxTitle("Conflict!"));
            box->button(QMessageBox::NoToAll)->click();
        });
        actions.action("snd_import")->trigger();
        FileDialogs::setOpenPromptOverride({});
        QCOMPARE(file->document().count(), 4);
        QCOMPARE(group->value(), 9);
        QCOMPARE(page->samples().sampleRate(), 22050u);

        QTemporaryDir outside;
        FileDialogs::setSavePromptOverride(
            [&outside](const QString&, const QString&, const QString&) { return outside.filePath("copy.snd"); });
        QTimer::singleShot(0, this, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            QCOMPARE(box->windowTitle(), boxTitle("External file!"));
            box->button(QMessageBox::Yes)->click();
        });
        actions.action("editor_saveas")->trigger();
        FileDialogs::setSavePromptOverride({});
        QVERIFY(QFile::exists(outside.filePath("copy.snd")));
        QCOMPARE(file->path(), dir.filePath("s.snd"));
        QVERIFY(file->isModified());

        // Save runs in the background.
        actions.action("file_save")->trigger();
        QTRY_VERIFY(!file->isModified());
        SoundFile reread(dir.filePath("s.snd"), "sounds");
        QString error;
        QVERIFY2(reread.load(&error), qPrintable(error));
        QCOMPARE(reread.document().count(), 4);
        QCOMPARE(reread.document().sounds().at(3).group, 9);
    }

    void palettesPanel()
    {
        QTemporaryDir dir;
        // Palettes 1,1 (slot i = i,0,0) and 1,2 (slot i = 0,i,0). Sprites 0,0 and 0,1 use 1,1 and 5,0
        // uses 1,2. Pixel (x, y) of every sprite is palette index x + 4y.
        auto ramp = [](int channel) {
            Formats::Palette colors(256);
            for (int i = 0; i < 256; ++i) {
                std::uint8_t c[3] = {0, 0, 0};
                c[channel] = std::uint8_t(i);
                colors[std::size_t(i)] = Formats::Rgba{c[0], c[1], c[2], std::uint8_t(i == 0 ? 0 : 255)};
            }
            return colors;
        };
        SpriteDocument sprites;
        sprites.palettes() << SpriteDocument::makePalette(1, 1, ramp(0)) << SpriteDocument::makePalette(1, 2, ramp(1));
        std::vector<std::uint8_t> pixels(16);
        for (int i = 0; i < 16; ++i)
            pixels[std::size_t(i)] = std::uint8_t(i);
        const int ids[][3] = {{0, 0, 0}, {0, 1, 0}, {5, 0, 1}};
        for (const auto& id : ids) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(id[0]);
            entry.header.number = std::uint16_t(id[1]);
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(4, 4, pixels));
            entry.palette = sprites.palettes()[id[2]];
            sprites.sprites() << entry;
        }
        const auto bytes = sprites.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("p.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("p.def"), "[Info]\nname = \"P\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = p.cns\nsprite = p.sff\n");
        writeFile(dir.filePath("p.cns"), "[Data]\nlife = 1000\n");

        MainWindow window(*m_context);
        window.resize(1100, 800);
        window.show();
        QVERIFY(window.openProject(dir.filePath("p.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        ProjectView* view = window.currentProjectView();
        auto* page = view->findChild<SpritePage*>();
        QVERIFY(page);
        SpriteFile* file = page->file();
        auto* label = view->findChild<QLabel*>("pal_sel_lb");
        auto* group = view->findChild<QSpinBox*>("pal_grp");
        auto* number = view->findChild<QSpinBox*>("pal_num");
        auto* grid = view->findChild<PaletteWidget*>("pal_view");
        auto* follow = view->findChild<QCheckBox*>("spr_switch_pal");
        QVERIFY(label && group && number && grid && follow);
        auto colors = [file](int palette) {
            return file->document().palettes()[palette]->palette.colors;
        };
        // The color the current sprite shows at pixel (x, 0).
        auto shown = [page](int x) {
            return page->view()->images().last().image.pixelColor(x, 0);
        };
        auto modal = [] {
            return QApplication::activeModalWidget();
        };
        auto answerColor = [this, modal](QColor color) {
            QTimer::singleShot(0, this, [modal, color] {
                auto* dialog = qobject_cast<QColorDialog*>(modal());
                QVERIFY(dialog);
                QCOMPARE(dialog->windowTitle(), QStringLiteral("Color"));
                QVERIFY(dialog->testOption(QColorDialog::ShowAlphaChannel));
                dialog->setCurrentColor(color);
                dialog->accept();
            });
        };
        auto answerBox = [this, modal](const QString& title, QMessageBox::StandardButton button) {
            QTimer::singleShot(0, this, [modal, title, button] {
                auto* box = qobject_cast<QMessageBox*>(modal());
                QVERIFY(box);
                QCOMPARE(box->windowTitle(), boxTitle(title));
                box->button(button)->click();
            });
        };
        QCOMPARE(label->text(), QStringLiteral("1 / 2"));
        QCOMPARE(group->value(), 1);
        QCOMPARE(number->value(), 1);
        QCOMPARE(grid->colors(), ramp(0));
        QVERIFY(follow->isChecked());
        QCOMPARE(shown(1), QColor(1, 0, 0));
        // Choosing another palette draws the sprite with it, also with the switch on.
        actions.action("pal_next")->trigger();
        QCOMPARE(label->text(), QStringLiteral("2 / 2"));
        QCOMPARE(shown(1), QColor(0, 1, 0));

        actions.action("spr_next")->trigger();
        actions.action("spr_next")->trigger();
        QCOMPARE(label->text(), QStringLiteral("2 / 2"));
        actions.action("spr_prev")->trigger();
        QCOMPARE(label->text(), QStringLiteral("1 / 2"));
        follow->setChecked(false);
        actions.action("pal_next")->trigger();
        QCOMPARE(label->text(), QStringLiteral("2 / 2"));
        QCOMPARE(shown(1), QColor(0, 1, 0));
        actions.action("pal_next")->trigger();
        QCOMPARE(label->text(), QStringLiteral("2 / 2"));
        follow->setChecked(true);
        QCOMPARE(label->text(), QStringLiteral("1 / 2"));
        QCOMPARE(shown(1), QColor(1, 0, 0));

        auto* issues = window.findChild<QTableView*>("issuesView");
        auto issueMessages = [issues] {
            QStringList messages;
            for (int row = 0; row < issues->model()->rowCount(); ++row)
                messages << issues->model()->index(row, 0).data().toString();
            return messages;
        };
        number->setValue(2);
        QCOMPARE(file->document().palettes()[0]->palette.number, std::uint16_t(2));
        QTRY_VERIFY(issueMessages().contains(QStringLiteral("The group 1, index 2 is already in use by palette #1!")));
        actions.action("edit_undo")->trigger();
        QCOMPARE(number->value(), 1);
        QTRY_VERIFY(issueMessages().isEmpty());

        answerBox("Add palette", QMessageBox::No);
        actions.action("pal_add")->trigger();
        QCOMPARE(file->document().palettes().size(), 3);
        QCOMPARE(label->text(), QStringLiteral("2 / 3"));
        QCOMPARE(group->value(), 0);
        QCOMPARE(grid->slotCount(), 32);
        QCOMPARE(grid->colors().at(5), (Formats::Rgba{0, 0, 0, 0}));
        actions.action("edit_undo")->trigger();
        QCOMPARE(file->document().palettes().size(), 2);
        QCOMPARE(label->text(), QStringLiteral("2 / 2"));
        actions.action("pal_prev")->trigger();

        grid->setSelection({1, 5});
        actions.action("pal_switch_color")->trigger();
        QCOMPARE(colors(0)[1], ramp(0)[5]);
        QCOMPARE(colors(0)[5], ramp(0)[1]);
        QCOMPARE(grid->selection(), (QList<int>{1, 5}));
        QCOMPARE(shown(1), QColor(5, 0, 0));
        actions.action("pal_undo")->trigger();
        QCOMPARE(colors(0), ramp(0));
        actions.action("pal_redo")->trigger();
        QCOMPARE(colors(0)[1], ramp(0)[5]);
        actions.action("edit_undo")->trigger();
        QCOMPARE(colors(0), ramp(0));
        QVERIFY(grid->selection().isEmpty());

        grid->setSelection({2, 3});
        answerColor(QColor(200, 100, 0, 128));
        actions.action("pal_set_color")->trigger();
        QCOMPARE(colors(0)[2], (Formats::Rgba{200, 100, 0, 128}));
        QCOMPARE(colors(0)[3], (Formats::Rgba{200, 100, 0, 128}));
        QCOMPARE(shown(2).red(), 200);
        answerColor(QColor(1, 2, 3));
        QTest::mouseDClick(grid, Qt::LeftButton, {}, grid->cellRect(4).center());
        QCOMPARE(colors(0)[4], (Formats::Rgba{1, 2, 3, 255}));
        // Dragging slot 4 to 9 moves its color there and shifts the slots between down by one.
        Q_EMIT grid->slotMoved(4, 9);
        QCOMPARE(colors(0)[9], (Formats::Rgba{1, 2, 3, 255}));
        QCOMPARE(colors(0)[4], ramp(0)[5]);
        actions.action("pal_undo")->trigger();
        QCOMPARE(colors(0)[4], (Formats::Rgba{1, 2, 3, 255}));
        actions.action("pal_undo")->trigger();
        actions.action("pal_undo")->trigger();
        QCOMPARE(colors(0), ramp(0));

        // Change... loads an ACT file, which is read in reverse.
        QByteArray act;
        for (int i = 0; i < 256; ++i) {
            act += char(0);
            act += char(0);
            act += char(i);
        }
        writeFile(dir.filePath("blue.act"), act);
        FileDialogs::setOpenPromptOverride([&dir](const QString& caption, const QString& folder, const QString&) {
            [&] {
                QCOMPARE(caption, QStringLiteral("Open palette"));
                QCOMPARE(QDir(folder), QDir(dir.path()));
            }();
            return dir.filePath("blue.act");
        });
        actions.action("pal_open")->trigger();
        FileDialogs::setOpenPromptOverride({});
        QCOMPARE(colors(0)[255], (Formats::Rgba{0, 0, 0, 255}));
        QCOMPARE(colors(0)[1], (Formats::Rgba{0, 0, 254, 255}));
        QCOMPARE(colors(0)[0].a, std::uint8_t(0));
        actions.action("edit_undo")->trigger();

        QTimer::singleShot(0, this, [modal] {
            QWidget* items = modal();
            QVERIFY(items);
            QCOMPARE(items->objectName(), QStringLiteral("ItemsDlg"));
            QCOMPARE(items->findChild<QListWidget*>("list")->item(1)->text(), QStringLiteral("1, 2"));
            items->findChild<QPushButton*>("allBut")->click();
            qobject_cast<QDialog*>(items)->accept();
        });
        FileDialogs::setSavePromptOverride([&dir](const QString& caption, const QString&, const QString& filter) {
            [&] {
                QCOMPARE(caption, QStringLiteral("Save palette"));
                QCOMPARE(filter, QStringLiteral("Adobe Color Table (*.act)"));
            }();
            return dir.filePath("multi.act");
        });
        actions.action("pal_save")->trigger();
        FileDialogs::setSavePromptOverride({});
        QVERIFY(QFile::exists(dir.filePath("multi_1-1.act")));
        QVERIFY(QFile::exists(dir.filePath("multi_1-2.act")));

        actions.action("pal_switch_count")->trigger();
        QCOMPARE(grid->slotCount(), 32);
        actions.action("pal_switch_count")->trigger();
        QCOMPARE(colors(0), ramp(0));

        answerBox("Delete", QMessageBox::Yes);
        actions.action("pal_delete")->trigger();
        QCOMPARE(file->document().palettes().size(), 1);
        QCOMPARE(label->text(), QStringLiteral("1 / 1"));
        QCOMPARE(file->document().sprites()[0].palette, file->document().palettes()[0]);
        QCOMPARE(shown(1), QColor(0, 1, 0));
        actions.action("edit_undo")->trigger();
        QCOMPARE(file->document().palettes().size(), 2);

        actions.action("pal_next")->trigger();
        FileDialogs::setOpenPromptOverride(
            [&dir](const QString&, const QString&, const QString&) { return dir.filePath("blue.act"); });
        actions.action("pal_open")->trigger();
        actions.action("pal_prev")->trigger();
        actions.action("pal_open")->trigger();
        FileDialogs::setOpenPromptOverride({});
        QCOMPARE(colors(0), colors(1));
        // The character's colors in group 1 stay, though two are the same: each is a color the player can pick.
        actions.action("pal_delete_duplicates")->trigger();
        QCOMPARE(file->document().palettes().size(), 2);
        for (int i = 0; i < 2; ++i)
            actions.action("edit_undo")->trigger();
        QCOMPARE(colors(1), ramp(1));

        // Clear all unused keeps the character palettes (group 1).
        answerBox("Add palette", QMessageBox::No);
        actions.action("pal_add")->trigger();
        number->setValue(9);
        QCOMPARE(file->document().palettes().size(), 3);
        actions.action("pal_clear_unused")->trigger();
        QCOMPARE(file->document().palettes().size(), 2);

        m_context->config().setValue(QStringLiteral("confirm_delete"), true);
        answerBox("Clear", QMessageBox::Yes);
        actions.action("pal_clear")->trigger();
        QVERIFY(file->document().palettes().isEmpty());
        QCOMPARE(label->text(), QStringLiteral("0 / 0"));
        QCOMPARE(grid->slotCount(), 256);
        QVERIFY(!group->isEnabled());
        QVERIFY(!actions.action("pal_switch_count")->isEnabled());
        QTRY_VERIFY(issueMessages().contains(QStringLiteral("Indexed sprite without palette!")));
        actions.action("edit_undo")->trigger();
        QCOMPARE(label->text(), QStringLiteral("1 / 2"));
        QVERIFY(actions.action("pal_switch_count")->isEnabled());
        m_context->config().setValue(QStringLiteral("confirm_delete"), false);

        actions.action("pal_remap")->trigger();
        auto* remap = window.findChild<RemapDialog*>("RemapDlg");
        QVERIFY(remap && remap->isVisible() && !remap->isModal());
        QCOMPARE(remap->table()->model()->rowCount(), 1);
        remap->table()->model()->setData(remap->table()->model()->index(0, 3), 2);
        QCOMPARE(shown(1), QColor(0, 1, 0));
        QCOMPARE(label->text(), QStringLiteral("1 / 2"));
        remap->findChild<QPushButton*>("pushButton_3")->click(); // Clear
        QCOMPARE(shown(1), QColor(1, 0, 0));
        remap->findChild<QPushButton*>("pushButton")->click();
        QCOMPARE(remap->rows().size(), 1);
        remap->close();

        grid->setSelection({7});
        actions.action("pal_pick_color")->trigger();
        QVERIFY(page->colorPicker());
        Q_EMIT page->view()->pressed(QPointF(1.5, 2.5)); // pixel (1, 2): index 9
        Q_EMIT page->view()->pressed(QPointF(3.2, 0.1)); // index 3
        QCOMPARE(grid->selection(), (QList<int>{3, 7, 9}));
        actions.action("pal_pick_color")->trigger();
        QVERIFY(!page->colorPicker());

        QTimer::singleShot(0, this, [modal] {
            QWidget* items = modal();
            QVERIFY(items);
            auto* list = items->findChild<QListWidget*>("list");
            list->clearSelection();
            list->item(2)->setSelected(true); // 5,0
            qobject_cast<QDialog*>(items)->accept();
        });
        actions.action("pal_apply_sprite")->trigger();
        QCOMPARE(file->document().sprites()[2].palette, file->document().palettes()[0]);
    }

    void advancedPaletteEditor()
    {
        QTemporaryDir dir;
        // Palettes 1,1 (slot i = i,0,0) and 1,2 (slot i = 0,i,0). Sprite 0,0 uses 1,1 and 5,0 uses
        // 1,2. Pixel (x, y) is palette index x + 4y.
        auto ramp = [](int channel) {
            Formats::Palette colors(256);
            for (int i = 0; i < 256; ++i) {
                std::uint8_t c[3] = {0, 0, 0};
                c[channel] = std::uint8_t(i);
                colors[std::size_t(i)] = Formats::Rgba{c[0], c[1], c[2], std::uint8_t(i == 0 ? 0 : 255)};
            }
            return colors;
        };
        SpriteDocument sprites;
        sprites.palettes() << SpriteDocument::makePalette(1, 1, ramp(0)) << SpriteDocument::makePalette(1, 2, ramp(1));
        std::vector<std::uint8_t> pixels(16);
        for (int i = 0; i < 16; ++i)
            pixels[std::size_t(i)] = std::uint8_t(i);
        const int ids[][3] = {{0, 0, 0}, {5, 0, 1}};
        for (const auto& id : ids) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(id[0]);
            entry.header.number = std::uint16_t(id[1]);
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(4, 4, pixels));
            entry.palette = sprites.palettes()[id[2]];
            sprites.sprites() << entry;
        }
        const auto bytes = sprites.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("e.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("e.def"), "[Info]\nname = \"E\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = e.cns\nsprite = e.sff\n");
        writeFile(dir.filePath("e.cns"), "[Data]\nlife = 1000\n");

        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("e.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        auto* page = window.currentProjectView()->findChild<SpritePage*>();
        QVERIFY(page);
        SpriteFile* file = page->file();
        auto modal = [] {
            return QApplication::activeModalWidget();
        };

        QTimer::singleShot(0, this, [modal] {
            auto* editor = qobject_cast<AdvancedPaletteEditor*>(modal());
            QVERIFY(editor);
            QCOMPARE(editor->windowTitle(), QStringLiteral("Advanced palette editor"));
            QCOMPARE(editor->findChild<QLabel*>("imgSelLb")->text(), QStringLiteral("0,0"));
            QCOMPARE(editor->findChild<QLabel*>("palSelLb")->text(), QStringLiteral("1,1"));
            editor->reject();
        });
        actions.action("tools_pal_editor")->trigger();

        AdvancedPaletteEditor editor(*m_context, file, 1, 0, &window); // sprite 5,0
        editor.show();
        auto button = [&editor](const char* name) {
            auto* b = editor.findChild<QToolButton*>(name);
            [&] {
                QVERIFY2(b, name);
            }();
            return b;
        };
        auto left = [&editor] {
            return editor.column(AdvancedPaletteEditor::Character).palette;
        };
        QCOMPARE(editor.findChild<QLabel*>("imgSelLb")->text(), QStringLiteral("5,0"));
        QCOMPARE(editor.findChild<QLabel*>("palSelLb")->text(), QStringLiteral("1,2"));
        QCOMPARE(left(), ramp(1));
        QCOMPARE(editor.checkedColumn(), AdvancedPaletteEditor::Character);
        QCOMPARE(editor.findChild<QComboBox*>("effects")->currentText(), QStringLiteral("Blue to Red"));
        QVERIFY(!editor.hasChanges());

        PaletteWidget* grid = editor.grid(AdvancedPaletteEditor::Character);
        grid->setSelection({1, 5});
        button("swPos")->click();
        QCOMPARE(left()[1], ramp(1)[5]);
        QCOMPARE(grid->selection(), (QList<int>{1, 5}));
        QVERIFY(editor.hasChanges());
        QVERIFY(!file->isModified());
        button("undo")->click();
        QCOMPARE(left(), ramp(1));
        button("redo")->click();
        QCOMPARE(left()[1], ramp(1)[5]);
        editor.setCheckedColumn(AdvancedPaletteEditor::ImageOrPalette);
        button("undo")->click(); // the other column's history is empty
        QCOMPARE(left()[1], ramp(1)[5]);
        editor.setCheckedColumn(AdvancedPaletteEditor::Character);

        button("zoomIn")->click();
        QCOMPARE(editor.zoom(AdvancedPaletteEditor::Character), 2.0);
        for (int i = 0; i < 6; ++i)
            button("zoomOut")->click();
        QCOMPARE(editor.zoom(AdvancedPaletteEditor::Character), 0.25);

        grid->setSelection({2});
        editor.findChild<QComboBox*>("effects")->setCurrentIndex(8); // Monochrome: (0+2+0)/3 = 0
        button("effApply")->click();
        QCOMPARE(left()[2], (Formats::Rgba{0, 0, 0, 255}));
        grid->setSelection({3});
        auto* red = editor.findChild<QSlider*>("rgbR");
        red->setValue(50);
        QCOMPARE(left()[3], (Formats::Rgba{50, 3, 0, 255}));
        QCOMPARE(editor.findChild<QLabel*>("rLb")->text(), QStringLiteral("50"));
        button("rgbNo")->click();
        QCOMPARE(left()[3], ramp(1)[3]);
        QCOMPARE(red->value(), 0);
        const int steps = editor.undoStack(AdvancedPaletteEditor::Character)->count();
        editor.findChild<QSlider*>("hueHue")->setValue(120); // green -> blue
        button("hueYes")->click();
        QCOMPARE(left()[3], (Formats::Rgba{0, 0, 3, 255}));
        QCOMPARE(editor.findChild<QSlider*>("hueHue")->value(), 0);
        QCOMPARE(editor.undoStack(AdvancedPaletteEditor::Character)->count(), steps + 1);

        grid->setSelection({10, 11, 12});
        QTimer::singleShot(0, this, [modal, this] {
            auto* start = qobject_cast<QColorDialog*>(modal());
            QVERIFY(start);
            QCOMPARE(start->windowTitle(), QStringLiteral("Start color"));
            start->setCurrentColor(QColor(0, 0, 255));
            QTimer::singleShot(0, this, [modal] {
                auto* end = qobject_cast<QColorDialog*>(modal());
                QVERIFY(end);
                QCOMPARE(end->windowTitle(), QStringLiteral("End color"));
                QCOMPARE(end->currentColor(), QColor(255, 255, 255));
                end->setCurrentColor(QColor(255, 0, 0));
                end->accept();
            });
            start->accept();
        });
        button("corGrad")->click();
        QCOMPARE(left()[10], (Formats::Rgba{0, 0, 255, 255}));
        QCOMPARE(left()[11], (Formats::Rgba{127, 0, 128, 255}));
        QCOMPARE(left()[12], (Formats::Rgba{255, 0, 0, 255}));

        auto* paletteSelector = editor.findChild<QScrollBar*>("palSel");
        answerDiscard(QMessageBox::No);
        paletteSelector->setValue(0);
        QCOMPARE(editor.findChild<QLabel*>("palSelLb")->text(), QStringLiteral("1,2"));
        QCOMPARE(paletteSelector->value(), 1);

        button("commChanges")->click();
        QCOMPARE(file->document().palettes()[1]->palette.colors, left());
        QVERIFY(!editor.hasChanges());
        actions.action("edit_undo")->trigger();
        QCOMPARE(file->document().palettes()[1]->palette.colors, ramp(1));
        paletteSelector->setValue(0); // nothing uncommitted, so no question
        QCOMPARE(left(), ramp(0));

        QByteArray act;
        for (int i = 0; i < 256; ++i) {
            act += char(i);
            act += char(i);
            act += char(i);
        }
        writeFile(dir.filePath("gray.act"), act);
        editor.setCheckedColumn(AdvancedPaletteEditor::ImageOrPalette);
        FileDialogs::setOpenPromptOverride(
            [&dir](const QString&, const QString&, const QString&) { return dir.filePath("gray.act"); });
        button("openPal")->click();
        FileDialogs::setOpenPromptOverride({});
        const Formats::Palette right = editor.column(AdvancedPaletteEditor::ImageOrPalette).palette;
        QCOMPARE(right[1], (Formats::Rgba{254, 254, 254, 255})); // ACT read in reverse
        editor.grid(AdvancedPaletteEditor::ImageOrPalette)->setSelection({1, 2});
        button("selRL")->click();
        QCOMPARE(grid->selection(), (QList<int>{1, 2}));
        grid->setSelection({7, 8, 9});
        button("corRL")->click(); // two colors into the first two target slots
        QCOMPARE(left()[7], right[1]);
        QCOMPARE(left()[8], right[2]);
        QCOMPARE(left()[9], ramp(0)[9]);
        editor.setCheckedColumn(AdvancedPaletteEditor::Character);

        QTimer::singleShot(0, this, [modal] {
            auto* dialog = qobject_cast<CommitSpriteDialog*>(modal());
            QVERIFY(dialog);
            QCOMPARE(dialog->windowTitle(), QStringLiteral("Palette"));
            QCOMPARE(dialog->palettes(), QList<int>{0});
            dialog->findChild<QPushButton*>("okBut")->click();
        });
        button("commSprChanges")->click();
        QCOMPARE(file->document().palettes().size(), 3);
        QCOMPARE(file->document().sprites()[1].palette, file->document().palettes()[2]);
        QCOMPARE(file->document().palettes()[2]->palette.colors, left());
        actions.action("edit_undo")->trigger();
        QCOMPARE(file->document().palettes().size(), 2);

        answerDiscard(QMessageBox::No);
        editor.reject();
        QVERIFY(editor.isVisible());
        answerDiscard(QMessageBox::Yes);
        editor.reject();
        QVERIFY(!editor.isVisible());
    }

    void backgroundsEditor()
    {
        QTemporaryDir dir;
        // Sprites 0,0 (8x4) and 0,1 (4x4). The stage has two elements and one controller.
        SpriteDocument sprites;
        sprites.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        const int ids[][3] = {{0, 0, 8}, {0, 1, 4}};
        for (const auto& id : ids) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(id[0]);
            entry.header.number = std::uint16_t(id[1]);
            entry.pixels = SpriteDocument::makePixels(
                Formats::Image::indexed(id[2], 4, std::vector<std::uint8_t>(std::size_t(id[2] * 4), 5)));
            entry.palette = sprites.palettes()[0];
            sprites.sprites() << entry;
        }
        const auto bytes = sprites.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("b.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("b.def"), "[Info]\nname = \"Bg Test\"\nmugenversion = 1.0\n"
                                         "[Camera]\nstartx = 0\nstarty = 0\nboundleft = -100\nboundright = 100\n"
                                         "boundhigh = -25\nboundlow = 0\n"
                                         "[PlayerInfo]\np1startx = -70\np1starty = 0\np2startx = 70\np2starty = 0\n"
                                         "[StageInfo]\nzoffset = 190\nlocalcoord = 320, 240\n"
                                         "[BGdef]\nspr = b.sff\n\n;----\n[BG 0]\ntype  = normal\nspriteno = 0, 0\n"
                                         "layerno = 0 ; Back\nstart = 10, 20\ntile = 1, 0\n\n"
                                         "[BG Sky]\ntype = normal\nspriteno = 0, 1\nid = 7\n"
                                         "[BGCtrlDef Mover]\nlooptime = 120\nctrlID = 7\n"
                                         "[BGCtrl Shift]\ntype = PosAdd\ntime = 30\nx = 20\n");

        MainWindow window(*m_context);
        window.resize(1100, 800);
        window.show();
        QVERIFY(window.openProject(dir.filePath("b.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_bg")->trigger();
        ProjectView* view = window.currentProjectView();
        QCOMPARE(view->currentEditor(), QStringLiteral("backgrounds"));
        auto* page = view->findChild<BackgroundsPage*>();
        QVERIFY(page);
        QTextDocument* text = page->file()->document();
        auto has = [text](const QString& line) {
            return text->toPlainText().split(QLatin1Char('\n')).contains(line);
        };
        auto* label = view->findChild<QLabel*>("bgs_sel_lb");
        auto* name = view->findChild<QLineEdit*>("bgs_name");
        auto* type = view->findChild<QComboBox*>("bgs_type");
        auto* startX = view->findChild<QDoubleSpinBox*>("bgs_start_x");
        auto* startY = view->findChild<QDoubleSpinBox*>("bgs_start_y");
        auto* deltaX = view->findChild<QDoubleSpinBox*>("bgs_delta_x");
        auto* layer = view->findChild<QSpinBox*>("bgs_layer");
        auto* trans = view->findChild<QComboBox*>("bgs_trans");
        auto* source = view->findChild<QSpinBox*>("bgs_transsrc");
        auto* parallax = view->findChild<QComboBox*>("bgs_parallax_mode");
        auto* windowMode = view->findChild<QComboBox*>("bgs_window_mode");
        QVERIFY(label && name && type && startX && startY && deltaX && layer && trans && source && parallax &&
                windowMode);
        auto choose = [](QComboBox* combo, int index) {
            combo->setCurrentIndex(index);
            Q_EMIT combo->activated(index);
        };
        QCOMPARE(label->text(), QStringLiteral("1 / 2"));
        QCOMPARE(name->text(), QStringLiteral("0"));
        QCOMPARE(type->currentText(), QStringLiteral("Normal"));
        QCOMPARE(startX->value(), 10.0);
        QCOMPARE(trans->currentText(), QStringLiteral("Default"));

        QCOMPARE(page->view()->frames().first().rect, QRectF(-160, 0, 320, 240));
        QVERIFY(page->view()->images().size() > 30); // the tiled floor covers the screen
        QCOMPARE(page->view()->images().first().topLeft.y(), 20);

        startX->setValue(30);
        QVERIFY(has("start = 30, 20"));
        startX->setValue(0);
        startY->setValue(0);
        QVERIFY(!text->toPlainText().contains("start ="));
        page->view()->setFocus();
        actions.action("edit_undo")->trigger();
        QVERIFY(has("start = 0, 20"));
        layer->setValue(1);
        QVERIFY(has("layerno = 1 ; Back"));
        deltaX->setValue(0.5);
        QVERIFY(has("delta = 0.5, 1"));
        QCOMPARE(text->findBlockByNumber(28).text(), QStringLiteral("delta = 0.5, 1"));

        choose(trans, 2);
        QVERIFY(has("trans = Add"));
        choose(trans, 3);
        QVERIFY(has("trans = Add1"));
        choose(trans, 1);
        QVERIFY(!text->toPlainText().contains("trans ="));
        source->setValue(200);
        QVERIFY(has("trans = AddAlpha"));
        QVERIFY(has("alpha = 200, 256"));
        choose(trans, 1);

        choose(type, 3);
        QVERIFY(has("type = Parallax"));
        QVERIFY(has("width = 8, 8"));
        QVERIFY(has("spriteno = 0, 0"));
        choose(parallax, 2);
        QVERIFY(has("xscale = 1, 1"));
        QVERIFY(!text->toPlainText().contains("width ="));
        choose(type, 1);
        QVERIFY(has("type = Normal"));
        // No mask window before 1.1. The window counts from the screen's top-left.
        QCOMPARE(windowMode->count(), 2);
        choose(windowMode, 1);
        QVERIFY(has("window = 0, 0, 319, 239"));
        choose(windowMode, 0);
        QVERIFY(!text->toPlainText().contains("window ="));

        name->setFocus();
        name->selectAll();
        QTest::keyClicks(name, "Floor");
        QVERIFY(has("[BG Floor]"));

        QTimer::singleShot(0, this, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("AddBG"));
            QCOMPARE(dialog->windowTitle(), QStringLiteral("Add background"));
            dialog->findChild<QLineEdit*>("name")->setText("New");
            dialog->findChild<QComboBox*>("type")->setCurrentIndex(1);
            dialog->accept();
        });
        page->view()->setFocus();
        actions.action("bgs_add")->trigger();
        QCOMPARE(label->text(), QStringLiteral("2 / 3"));
        QVERIFY(text->toPlainText().contains("[BG New]\ntype = Anim\nactionno = -1\n\n[BG Sky]"));
        actions.action("bgs_duplicate")->trigger();
        QCOMPARE(label->text(), QStringLiteral("3 / 4"));
        QCOMPARE(text->toPlainText().count("[BG New]"), 2);
        m_context->config().setValue(QStringLiteral("confirm_delete"), true);
        QTimer::singleShot(0, this, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            QCOMPARE(box->windowTitle(), boxTitle("Remove"));
            QCOMPARE(box->text(), QStringLiteral("Do you really want to delete the background?"));
            box->button(QMessageBox::Yes)->click();
        });
        actions.action("bgs_delete")->trigger();
        m_context->config().setValue(QStringLiteral("confirm_delete"), false);
        QCOMPARE(label->text(), QStringLiteral("3 / 3"));
        page->setCurrent(1);
        actions.action("bgs_delete")->trigger();
        QCOMPARE(label->text(), QStringLiteral("2 / 2"));
        QVERIFY(!text->toPlainText().contains("[BG New]"));

        auto* defLabel = view->findChild<QLabel*>("bgctrls_def_sel_lb");
        auto* defName = view->findChild<QLineEdit*>("bgctrls_def_name");
        auto* loop = view->findChild<QSpinBox*>("bgctrls_def_loop");
        auto* id1 = view->findChild<QSpinBox*>("bgctrls_def_id_1");
        auto* id2 = view->findChild<QSpinBox*>("bgctrls_def_id_2");
        auto* id3 = view->findChild<QSpinBox*>("bgctrls_def_id_3");
        auto* ctrlName = view->findChild<QLineEdit*>("bgctrls_name");
        auto* ctrlType = view->findChild<QComboBox*>("bgctrls_type");
        auto* xOn = view->findChild<QCheckBox*>("bgctrls_x_lb");
        auto* x = view->findChild<QDoubleSpinBox*>("bgctrls_x");
        auto* end = view->findChild<QSpinBox*>("bgctrls_end_time");
        QVERIFY(defLabel && defName && loop && id1 && id2 && id3 && ctrlName && ctrlType && xOn && x && end);
        QCOMPARE(defLabel->text(), QStringLiteral("1 / 1"));
        QCOMPARE(defName->text(), QStringLiteral("Mover"));
        QCOMPARE(loop->value(), 120);
        QCOMPARE(id1->value(), 7);
        QVERIFY(id2->isEnabled());
        QVERIFY(!id3->isEnabled()); // after the first unused slot
        QCOMPARE(ctrlName->text(), QStringLiteral("Shift"));
        QCOMPARE(ctrlType->currentText(), QStringLiteral("Add position"));
        QVERIFY(xOn->isChecked());
        QCOMPARE(x->value(), 20.0);

        // PosAdd x 20 at time 30 shows from tick 31.
        auto skyLeft = [page] {
            for (const GraphicsView::Image& image : page->view()->images()) {
                if (image.image.width() == 4)
                    return image.topLeft.x();
            }
            return -9999;
        };
        const int before = skyLeft();
        page->setTick(30);
        QCOMPARE(skyLeft(), before);
        page->setTick(31);
        QCOMPARE(skyLeft(), before + 20);
        page->setTick(0);

        id2->setValue(3);
        QVERIFY(has("ctrlID = 7, 3"));
        QVERIFY(id3->isEnabled());
        id2->setValue(-1);
        QVERIFY(has("ctrlID = 7"));
        xOn->setChecked(false);
        QVERIFY(!text->toPlainText().contains("x = 20"));
        QVERIFY(!text->toPlainText().contains("nan"));
        end->setValue(40);
        QVERIFY(has("time = 30, 40"));
        end->setValue(30);
        QVERIFY(has("time = 30"));
        defName->setFocus();
        defName->selectAll();
        QTest::keyClicks(defName, "Go");
        QVERIFY(has("[BGCtrlDef Go]"));
        choose(ctrlType, 2);
        QVERIFY(has("type = Visible"));
        QVERIFY(has("value = 1"));

        page->view()->setFocus();
        actions.action("bgs_play")->trigger();
        QCOMPARE(page->mode(), BackgroundsPage::Mode::Playing);
        QVERIFY(actions.action("bgs_play")->isChecked());
        QVERIFY(!actions.action("bgs_delete")->isEnabled());
        QVERIFY(actions.action("bgs_add")->isEnabled());
        QVERIFY(!startX->isEnabled());
        QCOMPARE(window.ofsStatusBar()->section(0), QStringLiteral("60 FPS"));
        QTest::keyClick(page->view(), Qt::Key_Right, Qt::AltModifier);
        QTest::keyClick(page->view(), Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(page->camera(), QPointF(12, 0));
        for (int i = 0; i < 20; ++i)
            QTest::keyClick(page->view(), Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(page->camera(), QPointF(100, 0));
        QTRY_VERIFY(page->tick() > 0);
        actions.action("bgs_pause")->trigger();
        QCOMPARE(page->mode(), BackgroundsPage::Mode::Paused);
        QVERIFY(actions.action("bgs_pause")->isChecked());
        actions.action("bgs_stop")->trigger();
        QCOMPARE(page->mode(), BackgroundsPage::Mode::Stopped);
        QCOMPARE(page->tick(), 0);
        QCOMPARE(page->camera(), QPointF());
        QVERIFY(actions.action("bgs_stop")->isChecked());

        actions.action("view_organizer")->setChecked(true);
        Q_EMIT actions.action("view_organizer")->triggered(true);
        auto* organizer = view->findChild<QListView*>("org_list");
        QVERIFY(organizer);
        QCOMPARE(organizer->model()->rowCount(), 2);
        QCOMPARE(organizer->model()->index(0, 0).data().toString(), QStringLiteral("Floor"));
        auto* rows = qobject_cast<QStandardItemModel*>(organizer->model());
        QVERIFY(rows);
        const int shown = int(page->view()->images().size());
        rows->item(0)->setCheckState(Qt::Unchecked);
        QCOMPARE(page->view()->images().size(), 1); // only the sky
        rows->item(0)->setCheckState(Qt::Checked);
        QCOMPARE(page->view()->images().size(), shown);
        organizer->selectionModel()->select(organizer->model()->index(1, 0), QItemSelectionModel::ClearAndSelect);
        actions.action("org_up")->trigger();
        QVERIFY(text->toPlainText().indexOf("[BG Sky]") < text->toPlainText().indexOf("[BG Floor]"));
        QCOMPARE(organizer->model()->index(0, 0).data().toString(), QStringLiteral("Sky"));
        page->view()->setFocus();
        actions.action("edit_undo")->trigger();
        QVERIFY(text->toPlainText().indexOf("[BG Floor]") < text->toPlainText().indexOf("[BG Sky]"));
        organizer->selectionModel()->select(organizer->model()->index(0, 0), QItemSelectionModel::ClearAndSelect);
        view->backgroundsEditor()->dropElements(2);
        QVERIFY(text->toPlainText().indexOf("[BG Sky]") < text->toPlainText().indexOf("[BG Floor]"));
        actions.action("edit_undo")->trigger();
        QVERIFY(text->toPlainText().indexOf("[BG Floor]") < text->toPlainText().indexOf("[BG Sky]"));
        actions.action("view_organizer")->setChecked(false);
        Q_EMIT actions.action("view_organizer")->triggered(false);

        QMenu* bgMenu = menu(window, "menu_backgrounds");
        QVERIFY(bgMenu);
        Q_EMIT bgMenu->aboutToShow();
        QAction* groupItem = nullptr;
        for (QAction* a : bgMenu->actions()) {
            if (a->text() == QLatin1String("BG"))
                groupItem = a;
        }
        QVERIFY(groupItem && groupItem->isCheckable() && groupItem->isChecked());
    }

    void closeFileTabs()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("t.def"), "[Info]\nname = \"T\"\nmugenversion = 1.0\n"
                                         "[Files]\ncmd = t.cmd\ncns = t.cns\nst = t.cns\n");
        writeFile(dir.filePath("t.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        writeFile(dir.filePath("t.cns"), "[Data]\nlife = 1000\n");
        auto readFile = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        Config& config = m_context->config();
        config.setValue("can_close_editor", true);
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("t.def")));
        ProjectView* view = window.currentProjectView();
        view->setCurrentEditor("commands");
        auto* tabs = view->findChild<QTabWidget*>("fileTabs_commands");
        QVERIFY(tabs);
        QVERIFY(!tabs->tabBarAutoHide());
        CodeEditor* editor = view->currentCodeEditor();
        editor->insertPlainText("; edited\n");
        auto* projectTabs = window.findChild<QTabBar*>();
        QVERIFY(projectTabs);
        QCOMPARE(projectTabs->tabText(projectTabs->currentIndex()), QStringLiteral("T"));
        QVERIFY(tabs->tabText(0).endsWith('*'));

        QStringList texts;
        answerBoxes({QMessageBox::Cancel}, &texts);
        QVERIFY(!view->closeFileTab("commands", tabs, 0));
        QCOMPARE(texts.size(), 1);
        QVERIFY(texts[0].contains("t.cmd"));
        QCOMPARE(tabs->count(), 1);
        answerBoxes({QMessageBox::Save}, nullptr);
        QVERIFY(view->closeFileTab("commands", tabs, 0));
        QVERIFY(readFile(dir.filePath("t.cmd")).startsWith("; edited"));
        QCOMPARE(tabs->count(), 0);
        QVERIFY(!view->editorIds().contains("commands"));
        QVERIFY(!m_context->actions().action("editor_cmd")->isVisible());
        QCOMPARE(view->currentEditor(), QStringLiteral("definitions"));

        view->setCurrentEditor("states");
        auto* states = view->findChild<QTabWidget*>("fileTabs_states");
        view->currentCodeEditor()->insertPlainText("; dropped\n");
        ProjectFile* cns = view->project()->file(dir.filePath("t.cns"));
        QVERIFY(cns && cns->isModified());
        answerBoxes({QMessageBox::Discard}, nullptr);
        QVERIFY(view->closeFileTab("states", states, 0));
        QVERIFY(!cns->isModified());
        QCOMPARE(readFile(dir.filePath("t.cns")), QByteArray("[Data]\nlife = 1000\n"));

        config.setValue("can_close_editor", false);
        view->reconfigureEditors();
        QVERIFY(view->findChild<QTabWidget*>("fileTabs_definitions")->tabBarAutoHide());
        config.setValue("can_close_editor", true);
        view->reconfigureEditors();
    }

    void emptyListsDisableCommands()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        SpriteEntry entry;
        entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
        entry.palette = doc.palettes()[0];
        doc.sprites() << entry;
        const auto bytes = doc.toSff().write();
        writeFile(dir.filePath("e.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        Formats::SndDocument snd;
        snd.sounds.push_back(Formats::SndSound{
            0, 0,
            Formats::encodeAudio(Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(100, 5), 1, 11025))
                .value()});
        const auto sndBytes = snd.write();
        writeFile(dir.filePath("e.snd"),
                  QByteArray(reinterpret_cast<const char*>(sndBytes.data()), qsizetype(sndBytes.size())));
        writeFile(dir.filePath("e.def"), "[Info]\nname = \"E\"\nmugenversion = 1.0\n"
                                         "[Files]\nsprite = e.sff\nsound = e.snd\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("e.def")));
        ActionRegistry& actions = m_context->actions();
        auto enabled = [&actions](const char* id) {
            return actions.action(QString::fromLatin1(id))->isEnabled();
        };

        actions.action("editor_spr")->trigger();
        SpriteFile* sprites = window.currentProjectView()->findChild<SpritePage*>()->file();
        QVERIFY(enabled("spr_delete") && enabled("spr_export"));
        SpriteDocument none = sprites->document();
        none.sprites().clear();
        sprites->apply("Delete", none);
        QTRY_VERIFY(!enabled("spr_delete"));
        for (const char* id : {"spr_duplicate", "spr_openimg", "spr_resize", "spr_crop", "spr_export"})
            QVERIFY2(!enabled(id), id);
        for (const char* id : {"spr_add", "spr_save", "spr_saveas", "spr_import", "spr_align", "spr_edit_img"})
            QVERIFY2(enabled(id), id);
        sprites->undoStack()->undo();
        QTRY_VERIFY(enabled("spr_delete"));

        actions.action("editor_snd")->trigger();
        SoundFile* sounds = window.currentProjectView()->findChild<SoundPage*>()->file();
        QVERIFY(enabled("snd_play"));
        SoundDocument silent = sounds->document();
        silent.sounds().clear();
        sounds->apply("Delete", silent);
        QTRY_VERIFY(!enabled("snd_play"));
        for (const char* id : {"snd_play_loop", "snd_export", "snd_open_sample", "snd_save_sample", "snd_delete"})
            QVERIFY2(!enabled(id), id);
        for (const char* id : {"snd_add", "snd_save", "snd_saveas", "snd_import"})
            QVERIFY2(enabled(id), id);
        sounds->undoStack()->undo();
        QTRY_VERIFY(enabled("snd_play"));
    }

    void codeColorsFollowTheme()
    {
        Config& config = m_context->config();
        const QStringList keys{"preset", "iconset", "stylesheet", "colorset"};
        QStringList before;
        for (const QString& key : keys)
            before << config.value(key);
        auto apply = [&](const FirstRunDialog::Theme& theme, MainWindow& window) {
            config.setValue("preset", theme.preset);
            config.setValue("iconset", theme.iconset);
            config.setValue("stylesheet", theme.stylesheet);
            config.setValue("colorset", theme.colorset);
            window.applyInterface();
        };
        const QList<FirstRunDialog::Theme> themes = FirstRunDialog::themes();
        MainWindow window(*m_context);
        window.resize(1000, 700);
        apply(themes.first(), window);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        m_context->actions().action("editor_st")->trigger();
        CodeEditor* editor = nullptr;
        for (CodeEditor* e : window.currentProjectView()->findChildren<CodeEditor*>()) {
            if (e->isVisible())
                editor = e;
        }
        QVERIFY(editor);
        for (const FirstRunDialog::Theme& theme : themes) {
            apply(theme, window);
            const QColor expected = m_context->theme().colorSet().color(QStringLiteral("background"));
            QVERIFY2(expected.isValid(), qPrintable(theme.name));
            QWidget* area = editor->viewport();
            const QImage shown = window.grab(QRect(area->mapTo(&window, QPoint(0, 0)), area->size())).toImage();
            const QColor painted = shown.pixelColor(shown.width() - 20, shown.height() - 10).toRgb();
            QVERIFY2(
                painted == expected,
                qPrintable(QStringLiteral("%1: %2 instead of %3").arg(theme.name, painted.name(), expected.name())));
            QCOMPARE(editor->palette().color(QPalette::Text),
                     m_context->theme().colorSet().color(QStringLiteral("foreground")));
            // The widgets that draw themselves (rulers, timelines) get the style's colors.
            const bool darkStyle = theme.stylesheet == QLatin1String("Dark");
            QVERIFY2((QApplication::palette().color(QPalette::Window).lightness() < 128) == darkStyle,
                     qPrintable(theme.name));
            QVERIFY2((QApplication::palette().color(QPalette::WindowText).lightness() < 128) == !darkStyle,
                     qPrintable(theme.name));
        }
        m_context->actions().action("file_close")->trigger();
        for (int i = 0; i < keys.size(); ++i)
            config.setValue(keys[i], before[i]);
        window.applyInterface();
    }

    void workspaceColorsFollowTheme()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        SpriteEntry entry;
        entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
        entry.palette = doc.palettes()[0];
        doc.sprites() << entry;
        const auto bytes = doc.toSff().write();
        writeFile(dir.filePath("w.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("w.air"), "[Begin Action 0]\n0,0, 0,0, 10\n");
        writeFile(dir.filePath("w.def"),
                  "[Info]\nname = \"W\"\nmugenversion = 1.0\n[Files]\nsprite = w.sff\nanim = w.air\n");
        Config& config = m_context->config();
        const QStringList keys{"preset", "iconset", "stylesheet", "colorset"};
        QStringList before;
        for (const QString& key : keys)
            before << config.value(key);
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("w.def")));
        m_context->actions().action("editor_anim")->trigger();
        auto* sprites = window.currentProjectView()->findChild<SpritePage*>();
        auto* animations = window.currentProjectView()->findChild<AnimationPage*>();
        QVERIFY(sprites && animations);
        for (const FirstRunDialog::Theme& theme : FirstRunDialog::themes()) {
            config.setValue("preset", theme.preset);
            config.setValue("iconset", theme.iconset);
            config.setValue("stylesheet", theme.stylesheet);
            config.setValue("colorset", theme.colorset);
            window.applyInterface();
            const ColorSet& colors = m_context->theme().colorSet();
            for (GraphicsView* view : {sprites->view(), animations->view()}) {
                QCOMPARE(view->backgroundColor(), colors.color(QStringLiteral("back_start")));
                QCOMPARE(view->backgroundEnd(), colors.color(QStringLiteral("back_end")));
            }
        }
        m_context->actions().action("file_close")->trigger();
        for (int i = 0; i < keys.size(); ++i)
            config.setValue(keys[i], before[i]);
        window.applyInterface();
    }

    void spriteDialogIcons()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        SpriteEntry entry;
        entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
        entry.palette = doc.palettes()[0];
        doc.sprites() << entry;
        const auto bytes = doc.toSff().write();
        writeFile(dir.filePath("i.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("i.def"), "[Info]\nname = \"I\"\nmugenversion = 1.0\n[Files]\nsprite = i.sff\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("i.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        for (const char* id : {"spr_crop", "spr_saveimg_aligned"}) {
            qint64 shown = 0;
            whenModal<QDialog>([&shown](QDialog* dialog) {
                shown = dialog->windowIcon().cacheKey();
                dialog->reject();
            });
            actions.action(id)->trigger();
            QCOMPARE(shown, actions.action(id)->icon().cacheKey());
        }
        const bool askAdd = m_context->config().boolValue("show_addsprite_dialog", true);
        m_context->config().setValue("show_addsprite_dialog", true);
        FileDialogs::setOpenPromptOverride(
            [&dir](const QString&, const QString&, const QString&) { return dir.filePath("i.sff"); });
        qint64 added = 0;
        whenModal<QDialog>([&added](QDialog* dialog) {
            added = dialog->windowIcon().cacheKey();
            dialog->reject();
        });
        actions.action("spr_add")->trigger();
        QCOMPARE(added, actions.action("spr_add")->icon().cacheKey());
        FileDialogs::setOpenPromptOverride({});
        m_context->config().setValue("show_addsprite_dialog", askAdd);
        actions.action("file_close")->trigger();
    }

    void runConfigurationIcons()
    {
        MainWindow window(*m_context); // loads the icon set
        auto pixels = [](const QIcon& icon) {
            return icon.pixmap(16, 16).toImage();
        };
        const QImage run = pixels(m_context->theme().iconSet().icon(QStringLiteral("file_run")));
        QVERIFY(!run.isNull());
        RunConfiguration plain;
        plain.name = QStringLiteral("Plain");
        QCOMPARE(pixels(plain.displayIcon()), run);
        plain.icon = m_dir.filePath("missing.png");
        QCOMPARE(pixels(plain.displayIcon()), run);
        QImage own(16, 16, QImage::Format_ARGB32);
        own.fill(QColor(255, 0, 255));
        QVERIFY(own.save(m_dir.filePath("own.png")));
        plain.icon = m_dir.filePath("own.png");
        QCOMPARE(pixels(plain.displayIcon()).pixelColor(8, 8), QColor(255, 0, 255));
    }

    void actionListPlace()
    {
        Config& config = m_context->config();
        const QString area = config.value("action_list_area");
        const QString width = config.value("action_list_width");
        const QString shown = config.value("show_action_list");
        config.setValue("show_action_list", false);
        config.setValue("action_list_area", int(Qt::LeftDockWidgetArea));
        config.setValue("action_list_width", 230);
        {
            MainWindow window(*m_context);
            window.resize(1200, 800);
            window.show();
            auto* dock = window.findChild<QDockWidget*>("actionListDock");
            QVERIFY(dock);
            QCOMPARE(window.dockWidgetArea(dock), Qt::LeftDockWidgetArea);
            QAction* view = m_context->actions().action("view_actions");
            if (!view->isChecked())
                view->trigger();
            QTRY_VERIFY(dock->isVisible());
            QTRY_VERIFY(std::abs(dock->width() - 230) <= 2);
            window.addDockWidget(Qt::RightDockWidgetArea, dock);
            QCOMPARE(config.intValue("action_list_area"), int(Qt::RightDockWidgetArea));
            window.resizeDocks({dock}, {190}, Qt::Horizontal);
            QTRY_VERIFY(std::abs(dock->width() - 190) <= 2);
            window.close();
            QVERIFY(std::abs(config.intValue("action_list_width") - 190) <= 2);
            if (view->isChecked())
                view->trigger();
        }
        config.setValue("show_action_list", shown);
        config.setValue("action_list_area", area);
        config.setValue("action_list_width", width);
    }

    void tabOrderParity()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        for (int n = 0; n < 4; ++n) {
            SpriteEntry entry;
            entry.header.number = std::uint16_t(n);
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        auto toBytes = [](const Formats::Bytes& bytes) {
            return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        };
        writeFile(dir.filePath("k.sff"), toBytes(doc.toSff().write().value()));
        Formats::SndDocument snd;
        const auto wav =
            Formats::encodeAudio(Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(500, 100), 1, 11025));
        snd.sounds.push_back(Formats::SndSound{0, 0, wav.value()});
        writeFile(dir.filePath("k.snd"), toBytes(snd.write()));
        writeFile(dir.filePath("k.air"), "[Begin Action 0]\n0,0, 0,0, 4\n0,1, 0,0, 4\n");
        writeFile(dir.filePath("k.cns"),
                  "[Data]\nlife = 1000\n[Statedef 0]\n[State 0, 1]\ntype = Null\ntrigger1 = 1\n");
        writeFile(dir.filePath("k.def"), "[Info]\nname = \"K\"\nmugenversion = 1.0\n[Files]\nsprite = k.sff\n"
                                         "sound = k.snd\nanim = k.air\ncns = k.cns\nst = k.cns\n");
        MainWindow window(*m_context);
        window.resize(1200, 800);
        window.show();
        window.activateWindow();
        QVERIFY(window.openProject(dir.filePath("k.def")));
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        ActionRegistry& actions = m_context->actions();
        ProjectView* view = window.currentProjectView();
        auto tab = [&](const char* from, bool back) -> QString {
            QWidget* w = nullptr;
            for (QWidget* c : view->findChildren<QWidget*>(QLatin1String(from)))
                if (c->isVisible())
                    w = c;
            if (!w)
                return QStringLiteral("<no %1>").arg(QLatin1String(from));
            w->setFocus(Qt::TabFocusReason);
            QTest::keyClick(w, Qt::Key_Tab, back ? Qt::ShiftModifier : Qt::NoModifier);
            QWidget* f = QApplication::focusWidget();
            return f ? f->objectName() + QLatin1Char('/') + QLatin1String(f->metaObject()->className())
                     : QStringLiteral("<none>");
        };
        struct Step
        {
            const char* editor;
            const char* from;
            bool back;
            const char* to;
        };
        const Step steps[] = {
            {"editor_spr", "spr_sel", false, "spr_prev_grp"},
            {"editor_spr", "spr_sel", true, "spr_edit_img"},
            {"editor_spr", "spr_grp", false, "spr_next_grp"},
            {"editor_spr", "spr_num", false, "spr_xaxis"},
            {"editor_spr", "spr_xaxis", false, "spr_yaxis"},
            {"editor_spr", "spr_yaxis", false, "spr_pos_left"},
            {"editor_spr", "spr_dec_load", true, "spr_pos_down"},
            {"editor_spr", "spr_dec_load", false, "spr_trans_color"},
            {"editor_spr", "spr_trans_color", false, "spr_onion_skin"},
            {"editor_spr", "spr_onion_skin", false, "spr_onion_sel"},
            {"editor_spr", "spr_onion_sel", false, "pal_add"},
            {"editor_spr", "pal_sel", false, "spr_switch_pal"},
            {"editor_spr", "spr_switch_pal", false, "pal_grp"},
            {"editor_spr", "pal_grp", false, "pal_num"},
            {"editor_anim", "anim_sel", true, "anim_editcode"},
            {"editor_anim", "anim_sel", false, "anim_number"},
            {"editor_anim", "anim_number", false, "anim_name"},
            {"editor_anim", "anim_name", false, "anim_frame_sel"},
            {"editor_anim", "anim_frame_sel", false, "anim_frame_add"},
            {"editor_anim", "anim_frame_xaxis", false, "anim_frame_yaxis"},
            {"editor_anim", "anim_frame_time", false, "anim_frameall_time"},
            {"editor_anim", "anim_frame_flip", false, "anim_frameall_flip"},
            {"editor_anim", "anim_frame_loop", false, "anim_frame_xscale"},
            {"editor_anim", "thumb_grp_list", false, "thumb_action1"},
            {"editor_snd", "snd_sel", true, "snd_stop"},
            {"editor_snd", "snd_sel", false, "snd_prev_grp"},
            {"editor_snd", "snd_grp", false, "snd_next_grp"},
            {"editor_snd", "snd_curr_sample", false, "snd_save_changes"},
            {"editor_snd", "snd_sel_start", false, "snd_sel_end"},
            {"editor_snd", "snd_volume", false, "snd_tool_offset"},
            {"editor_emul", "emul_match_mode", false, "emul_enemy"},
            {"editor_emul", "emul_rounds", false, "emul_time"},
        };
        for (const Step& st : steps) {
            actions.action(st.editor)->trigger();
            QApplication::processEvents();
            const QString got = tab(st.from, st.back);
            QVERIFY2(got.startsWith(QLatin1String(st.to) + QLatin1Char('/')),
                     qPrintable(QStringLiteral("%1 %2 -> %3, Fighter Factory: %4")
                                    .arg(QLatin1String(st.from),
                                         st.back ? QStringLiteral("Shift+Tab") : QStringLiteral("Tab"), got,
                                         QLatin1String(st.to))));
        }
    }

    // Which widget gets the keys after a click, a Sounds tool button or an editor switch.
    void keyboardFocusParity()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        for (int n = 0; n < 4; ++n) {
            SpriteEntry entry;
            entry.header.number = std::uint16_t(n);
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        auto toBytes = [](const Formats::Bytes& bytes) {
            return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        };
        writeFile(dir.filePath("k.sff"), toBytes(doc.toSff().write().value()));
        Formats::SndDocument snd;
        const auto wav =
            Formats::encodeAudio(Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(500, 100), 1, 11025));
        snd.sounds.push_back(Formats::SndSound{0, 0, wav.value()});
        writeFile(dir.filePath("k.snd"), toBytes(snd.write()));
        writeFile(dir.filePath("k.cns"),
                  "[Data]\nlife = 1000\n[Statedef 0]\n[State 0, 1]\ntype = Null\ntrigger1 = 1\n");
        writeFile(dir.filePath("k.def"), "[Info]\nname = \"K\"\nmugenversion = 1.0\n[Files]\nsprite = k.sff\n"
                                         "sound = k.snd\ncns = k.cns\nst = k.cns\n");
        MainWindow window(*m_context);
        window.resize(1200, 800);
        window.show();
        window.activateWindow();
        QVERIFY(window.openProject(dir.filePath("k.def")));
        window.activateWindow(); // the test platform does not hand activation back after the loading window
        QVERIFY(QTest::qWaitForWindowActive(&window));
        ActionRegistry& actions = m_context->actions();
        ProjectView* view = window.currentProjectView();

        actions.action("editor_spr")->trigger();
        QVERIFY(!actions.action("snd_save")->isEnabled());
        auto* sprites = view->findChild<SpritePage*>();
        auto* selector = view->findChild<QScrollBar*>("spr_sel");
        QVERIFY(sprites && selector);
        QCOMPARE(selector->focusPolicy(), Qt::StrongFocus);
        auto* decompress = view->findChild<QCheckBox*>("spr_dec_load");
        QVERIFY(decompress);
        if (sprites->file()->document().version() == Formats::SffVersion::V1)
            QVERIFY(decompress->isEnabled());
        decompress->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(decompress->hasFocus());
        QTest::keyClick(decompress, Qt::Key_Down);
        QWidget* next = QApplication::focusWidget();
        QVERIFY(next && next != decompress);
        QTest::keyClick(next, Qt::Key_Up);
        QTRY_VERIFY(decompress->hasFocus());
        QTest::keyClick(decompress, Qt::Key_Right);
        QCOMPARE(QApplication::focusWidget(), next);
        selector->setFocus(Qt::MouseFocusReason);
        QTRY_VERIFY(selector->hasFocus());
        sprites->setCurrent(0);
        QTest::keyClick(selector, Qt::Key_Right);
        QCOMPARE(sprites->current(), 1);
        QTest::keyClick(selector, Qt::Key_End);
        QCOMPARE(sprites->current(), 3);
        QTest::keyClick(selector, Qt::Key_Left);
        QCOMPARE(sprites->current(), 2);
        QTest::keyClick(selector, Qt::Key_Home);
        QCOMPARE(sprites->current(), 0);
        QTest::keyClick(selector, Qt::Key_Up);
        QCOMPARE(sprites->current(), 1);
        QTest::keyClick(selector, Qt::Key_Down);
        QCOMPARE(sprites->current(), 0);
        QTest::keyClick(selector, Qt::Key_PageUp); // 10 forward, the last at most
        QCOMPARE(sprites->current(), 3);
        QTest::keyClick(selector, Qt::Key_PageDown);
        QCOMPARE(sprites->current(), 0);

        actions.action("editor_snd")->trigger();
        QVERIFY(actions.action("snd_save")->isEnabled());
        auto* sounds = view->findChild<SoundPage*>();
        QVERIFY(sounds);
        actions.action("snd_tool_select")->trigger();
        WaveformView* wave = sounds->view();
        QTRY_VERIFY(wave->hasFocus());
        QTest::keyClick(wave, Qt::Key_Right);
        QCOMPARE(wave->cursor(), 1);
        QCOMPARE(sounds->state(), SoundPage::State::Paused);
        QTest::keyClick(wave, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(wave->selection().end(), std::size_t(1));
        QTest::keyPress(wave, Qt::Key_Control);
        QCOMPARE(wave->tool(), WaveformView::Tool::MoveView);
        QTest::keyRelease(wave, Qt::Key_Control);
        QCOMPARE(wave->tool(), WaveformView::Tool::Select);

        actions.action("editor_st")->trigger();
        QTRY_VERIFY(qobject_cast<CodeEditor*>(QApplication::focusWidget()));
        actions.action("file_close")->trigger();
    }

    // A keyboard choice in the snippet combo inserts the snippet. A mouse pick only selects.
    void snippetCombo()
    {
        MainWindow window(*m_context);
        window.resize(1200, 800);
        window.show();
        window.activateWindow();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        window.activateWindow(); // the test platform does not hand activation back after the loading window
        QVERIFY(QTest::qWaitForWindowActive(&window));
        ActionRegistry& actions = m_context->actions();
        ProjectView* view = window.currentProjectView();
        actions.action("editor_cmd")->trigger();
        CodePage* commands = view->currentCodePage();
        actions.action("editor_st")->trigger();
        CodePage* states = view->currentCodePage();
        QVERIFY(commands && states && commands != states);
        auto* combo = states->findChild<QComboBox*>("codeSnippets");
        QVERIFY(combo);
        const int arcade = combo->findText("Arcade");
        const int remap = combo->findText("Button remapping");
        QVERIFY(arcade >= 0 && remap == arcade + 1);

        Q_EMIT combo->activated(arcade); // as a mouse click does
        combo->setCurrentIndex(arcade);
        QCOMPARE(commands->currentSnippet(), QStringLiteral("Arcade"));
        const QString before = states->editor()->toPlainText();

        combo->setFocus();
        QTRY_VERIFY(combo->hasFocus());
        QTest::keyClick(combo, Qt::Key_Down);
        QCOMPARE(states->currentSnippet(), QStringLiteral("Button remapping"));
        QCOMPARE(commands->currentSnippet(), QStringLiteral("Button remapping"));
        QVERIFY(states->editor()->toPlainText() != before);
        QVERIFY(states->editor()->toPlainText().contains("[Remap]"));
        QTRY_VERIFY(states->editor()->hasFocus());
        states->editor()->document()->undo();
        actions.action("file_close")->trigger();
    }

    void busyWindows()
    {
        QStringList seen;
        auto watch = [&seen] {
            QTimer::singleShot(0, qApp, [&seen] {
                for (QWidget* w : QApplication::topLevelWidgets()) {
                    if (w->objectName() == QLatin1String("busyWindow") && w->isVisible())
                        seen << w->windowTitle();
                }
            });
        };
        MainWindow window(*m_context);
        window.show();
        watch();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        QCOMPARE(seen, QStringList{"Loading project..."});
        ProjectView* view = window.currentProjectView();
        auto* cns = qobject_cast<CodeFile*>(view->project()->file(m_dir.filePath("fighter.cns")));
        QVERIFY(cns);
        const QString text = cns->document()->toPlainText();
        QTextCursor cursor(cns->document());
        cursor.insertText("; touched\n");
        seen.clear();
        watch();
        m_context->actions().action("file_save")->trigger();
        QCOMPARE(seen, QStringList{"Saving..."});
        cns->document()->setPlainText(text);
        m_context->actions().action("file_save")->trigger();
        m_context->actions().action("file_close")->trigger();
    }

    void welcomeTextReadable()
    {
        m_context->history().clear();
        m_context->history().add("Kung Fu Man", m_dir.filePath("fighter.def"));
        Config& config = m_context->config();
        const QStringList keys{"preset", "iconset", "stylesheet", "colorset"};
        QStringList before;
        for (const QString& key : keys)
            before << config.value(key);
        // main.cpp uses this style on Windows, and it colors command links on its own.
        const QString style = QApplication::style()->name();
        const bool vista = QStyleFactory::keys().contains(QStringLiteral("windowsvista"), Qt::CaseInsensitive);
        if (vista)
            QApplication::setStyle(QStringLiteral("windowsvista"));
        MainWindow window(*m_context);
        window.resize(1000, 700);
        window.show();
        // WCAG contrast ratio of two colors.
        auto ratioOf = [](QRgb a, QRgb b) {
            auto luminance = [](QRgb rgb) {
                auto channel = [](int v) {
                    const double c = v / 255.0;
                    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
                };
                return 0.2126 * channel(qRed(rgb)) + 0.7152 * channel(qGreen(rgb)) + 0.0722 * channel(qBlue(rgb));
            };
            const double la = luminance(a);
            const double lb = luminance(b);
            return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
        };
        // Contrast of the most common color (the background) against the farthest one (the text).
        auto contrast = [&ratioOf](const QImage& image) {
            QHash<QRgb, int> counts;
            for (int y = 2; y < image.height() - 2; ++y) {
                for (int x = 2; x < image.width() - 2; ++x)
                    ++counts[image.pixel(x, y) | 0xff000000];
            }
            QRgb back = 0;
            int most = 0;
            for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
                if (it.value() > most) {
                    most = it.value();
                    back = it.key();
                }
            }
            double best = 1.0;
            for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
                if (it.value() >= 3) // not a stray anti-aliasing pixel
                    best = std::max(best, ratioOf(back, it.key()));
            }
            return best;
        };
        for (const FirstRunDialog::Theme& theme : FirstRunDialog::themes()) {
            config.setValue("preset", theme.preset);
            config.setValue("iconset", theme.iconset);
            config.setValue("stylesheet", theme.stylesheet);
            config.setValue("colorset", theme.colorset);
            window.applyInterface();
            auto* button = window.findChild<QCommandLinkButton*>("recentProject1");
            QVERIFY2(button, qPrintable(theme.name));
            // Measure the title alone. The path below uses the palette's color anyway.
            const QString description = button->description();
            const QIcon icon = button->icon();
            button->setDescription(QString());
            button->setIcon(QIcon());
            double ratio = contrast(window.grab(QRect(button->mapTo(&window, QPoint(0, 0)), button->size())).toImage());
            // Classic and Ultimate paint nothing on the test platform, so compare the palette colors there.
            if (ratio == 1.0)
                ratio = ratioOf(button->palette().color(QPalette::ButtonText).rgb(),
                                button->palette().color(QPalette::Window).rgb());
            button->setDescription(description);
            button->setIcon(icon);
            QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("%1: contrast %2").arg(theme.name).arg(ratio)));
        }
        for (int i = 0; i < keys.size(); ++i)
            config.setValue(keys[i], before[i]);
        window.applyInterface();
        m_context->history().clear();
        if (vista)
            QApplication::setStyle(style);
    }

    // Without history the Welcome page offers "Open project...". Remove selected ends edit mode.
    void welcomePageStates()
    {
        m_context->history().clear();
        MainWindow window(*m_context);
        window.show();
        auto* open = window.findChild<QCommandLinkButton*>("welcomeOpenProject");
        QVERIFY(open);
        QCOMPARE(open->text(), QStringLiteral("Open project..."));
        QCOMPARE(open->description(), QStringLiteral("No recent projects. Open one now and start the fun!"));
        QStringList asked;
        FileDialogs::setOpenPromptOverride([&asked](const QString& caption, const QString&, const QString&) {
            asked << caption;
            return QString();
        });
        open->click();
        QCOMPARE(asked.size(), 1);
        FileDialogs::setOpenPromptOverride({});

        m_context->history().add("A", m_dir.filePath("fighter.def"));
        m_context->history().add("B", m_dir.filePath("stage.def"));
        QTRY_VERIFY(!window.findChild<QCommandLinkButton*>("welcomeOpenProject"));
        auto* edit = window.findChild<QToolButton*>("welcomeEdit");
        QVERIFY(edit && edit->isEnabled());
        edit->setChecked(true);
        auto* first = window.findChild<QCommandLinkButton*>("recentProject1");
        QVERIFY(first && first->isCheckable());
        first->setChecked(true);
        QToolButton* remove = nullptr;
        for (QToolButton* b : window.findChildren<QToolButton*>()) {
            if (b->text() == QLatin1String("Remove selected"))
                remove = b;
        }
        QVERIFY(remove);
        remove->click();
        QCOMPARE(m_context->history().entries().size(), 1);
        QVERIFY(!edit->isChecked());
        m_context->history().clear();
    }

    void undoLimitOption()
    {
        const int before = ProjectFile::undoLimit();
        m_context->config().setValue("undo_limit", 3);
        m_context->applySettings();
        QCOMPARE(ProjectFile::undoLimit(), 3);
        SpriteFile sprites(m_dir.filePath("none.sff"), "sprites");
        QCOMPARE(sprites.undoStack()->undoLimit(), 3);
        m_context->config().setValue("undo_limit", before);
        m_context->applySettings();
    }

    void saveAsOutsideProject()
    {
        QTemporaryDir dir;
        QTemporaryDir outside;
        writeFile(dir.filePath("x.def"), "[Info]\nname = \"X\"\nmugenversion = 1.0\n[Files]\nanim = x.air\n");
        writeFile(dir.filePath("x.air"), "[Begin Action 0]\n0,0, 0,0, 10\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("x.def")));
        m_context->actions().action("editor_anim")->trigger();
        ProjectFile* air = window.currentProjectView()->project()->file(dir.filePath("x.air"));
        QVERIFY(air);
        QStringList captions;
        FileDialogs::setSavePromptOverride([&](const QString& caption, const QString&, const QString&) {
            captions << caption;
            return outside.filePath("copy.air");
        });
        QStringList texts;
        answerBoxes({QMessageBox::No}, &texts);
        m_context->actions().action("anim_saveas")->trigger();
        QCOMPARE(captions, QStringList{"Save animations as..."});
        QCOMPARE(texts.size(), 1);
        QVERIFY(!QFile::exists(outside.filePath("copy.air")));
        answerBoxes({QMessageBox::Yes}, &texts);
        m_context->actions().action("anim_saveas")->trigger();
        QVERIFY(QFile::exists(outside.filePath("copy.air")));
        QCOMPARE(air->path(), dir.filePath("x.air"));
        FileDialogs::setSavePromptOverride({});
    }

    void editorActionsSwitchEditor()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        ProjectView* view = window.currentProjectView();
        view->setCurrentEditor("definitions");
        m_context->actions().action("spr_next")->trigger();
        QCOMPARE(view->currentEditor(), QStringLiteral("sprites"));
        view->setCurrentEditor("commands");
        m_context->actions().action("pal_next")->trigger(); // the Palettes panel belongs to the Sprites editor
        QCOMPARE(view->currentEditor(), QStringLiteral("sprites"));
        m_context->actions().action("anim_next_frame")->trigger();
        QCOMPARE(view->currentEditor(), QStringLiteral("animations"));
    }

    // The quick find bar and the bottom dock move between projects and must survive closing the last one.
    void reopenAfterClosingLast()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        m_context->actions().action("edit_find_replace")->trigger();
        QVERIFY(window.findChild<QuickFindBar*>());
        m_context->actions().action("file_close")->trigger();
        QVERIFY(!window.currentProjectView());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(window.findChild<QuickFindBar*>());
        QVERIFY(window.openProject(m_dir.filePath("stage.def")));
        QVERIFY(window.currentProjectView()->findChild<QuickFindBar*>());
        m_context->actions().action("edit_find_replace")->trigger();
        m_context->actions().action("file_close")->trigger();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        QVERIFY(window.currentProjectView());
    }

    void panelsFitWidth()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        for (int n = 0; n < 2; ++n) {
            SpriteEntry entry;
            entry.header.group = 0;
            entry.header.number = std::uint16_t(n);
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        auto toBytes = [](const Formats::Bytes& bytes) {
            return QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        };
        writeFile(dir.filePath("p.sff"), toBytes(doc.toSff().write().value()));
        Formats::SndDocument snd;
        const auto wav =
            Formats::encodeAudio(Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(100, 0), 1, 11025));
        snd.sounds.push_back(Formats::SndSound{0, 0, wav.value()});
        writeFile(dir.filePath("p.snd"), toBytes(snd.write()));
        writeFile(dir.filePath("p.air"), "[Begin Action 0]\n0,0, 0,0, 10\n0,1, 0,0, 10\n");
        writeFile(dir.filePath("p.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        writeFile(dir.filePath("p.cns"),
                  "[Data]\nlife = 1000\n[Statedef 0]\n[State 0, 1]\ntype = Null\ntrigger1 = 1\n");
        writeFile(dir.filePath("p.def"), "[Info]\nname = \"P\"\nmugenversion = 1.0\n[Files]\ncmd = p.cmd\ncns = p.cns\n"
                                         "st = p.cns\nsprite = p.sff\nanim = p.air\nsound = p.snd\n");
        writeFile(dir.filePath("st.def"), "[Info]\nname = \"St\"\n[Camera]\nstartx = 0\n"
                                          "[BGdef]\nspr = p.sff\n[BG 1]\ntype = normal\nspriteno = 0, 0\n");

        Config& config = m_context->config();
        const QString preset = config.value("preset");
        MainWindow window(*m_context);
        window.resize(1400, 900);
        window.show();
        QStringList problems;
        for (const QString& path : {dir.filePath("p.def"), dir.filePath("st.def")}) {
            QVERIFY(window.openProject(path));
            ProjectView* view = window.currentProjectView();
            for (const char* name : {"Classic", "Ultimate", "Clean", "Neo"}) {
                config.setValue("preset", QString::fromLatin1(name));
                window.applyInterface();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                for (const QString& id : view->editorIds()) {
                    view->setCurrentEditor(id);
                    auto* scroll = view->findChild<QScrollArea*>("panel_" + id);
                    if (!scroll || !scroll->widget())
                        continue;
                    QWidget* content = scroll->widget();
                    if (content->layout())
                        content->layout()->activate();
                    // Leave room for the vertical scroll bar shown when the panel is too short.
                    const int available = scroll->width() - scroll->verticalScrollBar()->sizeHint().width();
                    const int needed = content->minimumSizeHint().width();
                    QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
                    // A narrow spin box keeps room for its value beside the arrow buttons.
                    for (QAbstractSpinBox* spin : content->findChildren<QAbstractSpinBox*>()) {
                        if (auto* edit = spin->findChild<QLineEdit*>(); edit && spin->isVisibleTo(content))
                            QVERIFY2(edit->width() >= spin->width() - 30, qPrintable(spin->objectName()));
                    }
                    auto* source = content->findChild<QWidget*>("anim_frame_transsrc");
                    auto* dest = content->findChild<QWidget*>("anim_frame_transdst");
                    if (source && dest) {
#ifdef Q_OS_WIN
                        QCOMPARE(source->width(), dest->width());
#else
                        // Other platforms' fonts give the spin boxes other minimum widths.
                        QVERIFY(std::abs(source->width() - dest->width()) <= 4);
#endif
                    }
                    if (needed <= available)
                        continue;
                    content->resize(needed, content->height());
                    content->layout()->activate();
                    QStringList wide;
                    for (QWidget* child : content->findChildren<QWidget*>()) {
                        if (!child->isVisibleTo(content) || child->objectName().isEmpty())
                            continue;
                        const int right = child->mapTo(content, QPoint(child->width(), 0)).x();
                        if (right > available)
                            wide << QStringLiteral("%1(w%2 min%3)")
                                        .arg(child->objectName())
                                        .arg(child->width())
                                        .arg(child->minimumSizeHint().width());
                    }
                    problems << QStringLiteral("%1 %2: needs %3, has %4: %5")
                                    .arg(QString::fromLatin1(name), id)
                                    .arg(needed)
                                    .arg(available)
                                    .arg(wide.join(QStringLiteral(", ")));
                }
            }
            m_context->actions().action("file_close")->trigger();
        }
        config.setValue("preset", preset);
        window.applyInterface();
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('\n'))));
    }

    void presetSwitchKeepsPanels()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        for (int n = 0; n < 3; ++n) {
            SpriteEntry entry;
            entry.header.group = 9000;
            entry.header.number = std::uint16_t(n);
            entry.header.axisX = std::int16_t(10 + n);
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        const auto bytes = doc.toSff().write();
        writeFile(dir.filePath("p.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("p.def"), "[Info]\nname = \"P\"\nmugenversion = 1.0\n[Files]\nsprite = p.sff\n");
        Config& config = m_context->config();
        const QString preset = config.value("preset");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("p.def")));
        m_context->actions().action("editor_spr")->trigger();
        ProjectView* view = window.currentProjectView();
        view->findChild<SpritePage*>()->setCurrent(2);
        for (const char* name : {"Classic", "Ultimate", "Clean", "Neo"}) {
            config.setValue("preset", QString::fromLatin1(name));
            window.applyInterface();
            // The controls of the previous preset go away with the deferred deletions.
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            auto* number = view->findChild<QSpinBox*>("spr_num");
            auto* axis = view->findChild<QSpinBox*>("spr_xaxis");
            QVERIFY2(number && axis, name);
            QCOMPARE(number->value(), 2);
            QCOMPARE(axis->value(), 12);
            m_context->actions().action("spr_prev")->trigger();
            QCOMPARE(number->value(), 1);
            m_context->actions().action("spr_next")->trigger();
        }
        config.setValue("preset", preset);
        window.applyInterface();
    }

    void changeImageQuestions()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        const SpritePixelsPtr shared =
            SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
        for (int n = 0; n < 3; ++n) {
            SpriteEntry entry;
            entry.header.number = std::uint16_t(n);
            entry.header.axisX = 10;
            entry.header.axisY = 20;
            entry.pixels =
                n < 2 ? shared
                      : SpriteDocument::makePixels(Formats::Image::indexed(1, 1, std::vector<std::uint8_t>(1, 5)));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        const auto bytes = doc.toSff().write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("c.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("c.def"), "[Info]\nname = \"C\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = c.cns\nsprite = c.sff\n");
        writeFile(dir.filePath("c.cns"), "[Data]\nlife = 1000\n");
        // A 4x4 image with a transparent border of one pixel.
        std::vector<std::uint8_t> pixels(16, 0);
        for (int i : {5, 6, 9, 10})
            pixels[std::size_t(i)] = 7;
        Formats::Image image = Formats::Image::indexed(4, 4, pixels);
        image.setPalette(Formats::grayscalePalette(256));
        const auto png = Formats::encodePng(image);
        QVERIFY(png.ok());
        writeFile(dir.filePath("new.png"),
                  QByteArray(reinterpret_cast<const char*>(png.value().data()), qsizetype(png.value().size())));

        Config& config = m_context->config();
        config.setValue("showmsg_crop_spr", "0");
        config.setValue("showmsg_share_spr", "0");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("c.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        auto* page = window.currentProjectView()->findChild<SpritePage*>();
        QVERIFY(page);
        SpriteFile* file = page->file();
        page->setCurrent(0);
        const SpritePixelsPtr linked = file->document().sprites()[0].pixels;
        QCOMPARE(file->document().sprites()[1].pixels, linked);
        FileDialogs::setOpenPromptOverride(
            [&dir](const QString&, const QString&, const QString&) { return dir.filePath("new.png"); });

        // Answers the dialogs in turn, one button each. The Palette dialog is just confirmed.
        QStringList asked;
        auto answer = [&asked](QList<QMessageBox::StandardButton> buttons) {
            auto* timer = new QTimer(qApp);
            timer->setInterval(5);
            QObject::connect(timer, &QTimer::timeout, qApp, [timer, buttons, &asked]() mutable {
                QWidget* modal = QApplication::activeModalWidget();
                if (!modal || !modal->isVisible())
                    return;
                if (auto* box = qobject_cast<QMessageBox*>(modal)) {
                    asked << box->windowTitle() + "|" + box->text();
                    box->button(buttons.takeFirst())->click();
                } else if (modal->objectName() == QLatin1String("PalDlg")) {
                    asked << QStringLiteral("Palette");
                    buttons.takeFirst();
                    modal->findChild<QPushButton*>("okBut")->click();
                }
                if (buttons.isEmpty()) {
                    timer->stop();
                    timer->deleteLater();
                }
            });
            timer->start();
        };
        answer({QMessageBox::Yes, QMessageBox::Ok, QMessageBox::Yes});
        actions.action("spr_openimg")->trigger();
        QTRY_COMPARE(asked.size(), 3);
        QCOMPARE(asked[0], boxTitle("Crop image") + "|Do you want to crop the image?");
        QCOMPARE(asked[1], QStringLiteral("Palette"));
        QCOMPARE(asked[2],
                 boxTitle("Sprite changes") + "|Do you want to use this image in all other instances of this sprite?");
        const SpriteDocument& changed = file->document();
        QCOMPARE(changed.image(0).width(), 2);
        QCOMPARE(changed.sprites()[0].header.axisX, std::int16_t(9));
        QCOMPARE(changed.sprites()[0].header.axisY, std::int16_t(19));
        QCOMPARE(changed.sprites()[1].pixels, changed.sprites()[0].pixels);
        QCOMPARE(changed.sprites()[1].header.axisX, std::int16_t(9));
        QCOMPARE(changed.image(2).width(), 1);
        file->undoStack()->undo();
        QCOMPARE(file->document().sprites()[0].pixels, linked);

        asked.clear();
        answer({QMessageBox::No, QMessageBox::Ok, QMessageBox::No});
        actions.action("spr_openimg")->trigger();
        QTRY_COMPARE(asked.size(), 3);
        QCOMPARE(file->document().image(0).width(), 4);
        QCOMPARE(file->document().sprites()[0].header.axisX, std::int16_t(10));
        QCOMPARE(file->document().sprites()[1].pixels, linked);
        QVERIFY(file->document().sprites()[0].pixels != linked);

        file->undoStack()->undo();
        config.setValue("showmsg_crop_spr", "1"); // Always
        page->setCurrent(2);
        asked.clear();
        answer({QMessageBox::Ok});
        actions.action("spr_openimg")->trigger();
        QTRY_COMPARE(asked, QStringList{QStringLiteral("Palette")});
        QCOMPARE(file->document().image(2).width(), 2);
        FileDialogs::setOpenPromptOverride({});
        config.setValue("showmsg_crop_spr", "0");
        config.setValue("showmsg_share_spr", "0");
        while (file->undoStack()->canUndo())
            file->undoStack()->undo();
        QTRY_VERIFY(!QApplication::activeModalWidget());
    }

    // The Can't save options refuse empty lists and 8-bit sprites without a palette.
    void saveChecks()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        SpriteEntry entry;
        entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
        entry.palette = doc.palettes()[0];
        doc.sprites() << entry;
        const auto bytes = doc.toSff().write();
        QVERIFY(bytes.ok());
        const QByteArray sff(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size()));
        writeFile(dir.filePath("k.sff"), sff);
        Formats::SndDocument snd;
        snd.sounds.push_back(Formats::SndSound{
            0, 0,
            Formats::encodeAudio(Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(100, 5), 1, 11025))
                .value()});
        const auto sndBytes = snd.write();
        const QByteArray sndData(reinterpret_cast<const char*>(sndBytes.data()), qsizetype(sndBytes.size()));
        writeFile(dir.filePath("k.snd"), sndData);
        writeFile(dir.filePath("k.def"), "[Info]\nname = \"K\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = k.cns\nsprite = k.sff\nsound = k.snd\n");
        writeFile(dir.filePath("k.cns"), "[Data]\nlife = 1000\n");
        auto readFile = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };

        Config& config = m_context->config();
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("k.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        SpriteFile* sprites = window.currentProjectView()->findChild<SpritePage*>()->file();
        QStringList texts;

        SpriteDocument empty = sprites->document();
        empty.sprites().clear();
        sprites->apply("Delete", empty);
        config.setValue("showmsg_sprs_empty", "true");
        answerBoxes({QMessageBox::Ok}, &texts);
        actions.action("spr_save")->trigger();
        QTRY_COMPARE(texts, QStringList{"You can't save an empty SFF because M.U.G.E.N. will not open it."});
        QCOMPARE(readFile(dir.filePath("k.sff")), sff);
        QVERIFY(sprites->isModified());
        config.setValue("showmsg_sprs_empty", "false");
        actions.action("spr_save")->trigger();
        QTRY_VERIFY(!sprites->isModified());
        QVERIFY(readFile(dir.filePath("k.sff")) != sff);
        sprites->undoStack()->undo();

        SpriteDocument noPalette = sprites->document();
        PaletteEdits::clear(noPalette);
        sprites->apply("Clear", noPalette);
        config.setValue("showmsg_spr_no_pal", "true");
        texts.clear();
        answerBoxes({QMessageBox::Ok}, &texts);
        actions.action("spr_save")->trigger();
        QTRY_COMPARE(texts, QStringList{"You can't save this SFF without palettes."});
        QVERIFY(sprites->isModified());
        config.setValue("showmsg_spr_no_pal", "false");
        texts.clear();
        answerBoxes({QMessageBox::No}, &texts);
        actions.action("spr_save")->trigger();
        QTRY_COMPARE(texts.size(), 1);
        QVERIFY(
            texts[0].startsWith("Found 1 error(s). Do you want to let Open Factory Studio automatically fix them?"));
        QVERIFY(sprites->isModified());
        texts.clear();
        answerBoxes({QMessageBox::Yes}, &texts);
        actions.action("spr_save")->trigger();
        QTRY_VERIFY(!sprites->isModified());
        QCOMPARE(PaletteEdits::spritesWithoutPalette(sprites->document()).size(), 0);
        QVERIFY(sprites->document().sprites()[0].palette);
        config.setValue("showmsg_spr_no_pal", "false");

        actions.action("editor_snd")->trigger();
        SoundFile* sounds = window.currentProjectView()->findChild<SoundPage*>()->file();
        SoundDocument silent = sounds->document();
        silent.sounds()[0].data = std::make_shared<const Formats::Bytes>(
            Formats::encodeAudio(Formats::SampleBuffer::fromInt16({}, 1, 11025)).value());
        sounds->apply("Remove selected", silent);
        actions.action("snd_save")->trigger();
        QTRY_VERIFY(!sounds->isModified());
        SoundDocument noSounds = sounds->document();
        noSounds.sounds().clear();
        sounds->apply("Delete", noSounds);
        config.setValue("showmsg_snds_empty", "true");
        texts.clear();
        answerBoxes({QMessageBox::Ok}, &texts);
        actions.action("snd_save")->trigger();
        QTRY_COMPARE(texts, QStringList{"You can't save an empty SND because M.U.G.E.N. will not open it."});
        QVERIFY(sounds->isModified());
        config.setValue("showmsg_snds_empty", "false");
        actions.action("snd_save")->trigger();
        QTRY_VERIFY(!sounds->isModified());
        QTRY_VERIFY(!QApplication::activeModalWidget());
    }

    void invertedSpriteAxis()
    {
        QTemporaryDir dir;
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        SpriteEntry entry;
        entry.header.axisX = 18;
        entry.header.axisY = 105;
        entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 3)));
        entry.palette = doc.palettes()[0];
        doc.sprites() << entry;
        const auto bytes = doc.toSff().write();
        writeFile(dir.filePath("a.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("a.def"), "[Info]\nname = \"A\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = a.cns\nsprite = a.sff\n");
        writeFile(dir.filePath("a.cns"), "[Data]\nlife = 1000\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("a.def")));
        m_context->actions().action("editor_spr")->trigger();
        ProjectView* view = window.currentProjectView();
        auto* x = view->findChild<QSpinBox*>("spr_xaxis");
        auto* y = view->findChild<QSpinBox*>("spr_yaxis");
        QVERIFY(x && y);
        QCOMPARE(x->value(), 18);
        m_context->config().setValue("reverse_spr_axis", true);
        view->reconfigureEditors();
        QCOMPARE(x->value(), -18);
        QCOMPARE(y->value(), -105);
        x->setValue(-20);
        SpriteFile* file = view->findChild<SpritePage*>()->file();
        QCOMPARE(file->document().sprites()[0].header.axisX, std::int16_t(20));
        m_context->config().setValue("reverse_spr_axis", false);
        view->reconfigureEditors();
        QCOMPARE(x->value(), 20);
        file->undoStack()->undo();
        QCOMPARE(x->value(), 18);
    }

    void spritesSaveAs()
    {
        QTemporaryDir dir;
        QTemporaryDir outside;
        // A 1.1 file with one true-color sprite.
        SpriteDocument doc;
        SpriteEntry entry;
        entry.pixels = SpriteDocument::makePixels(Formats::Image::rgba(2, 1, {255, 0, 0, 255, 0, 0, 255, 255}));
        doc.sprites() << entry;
        const auto bytes = doc.toSff().write(); // a new document is version 2.01
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("s.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("s.def"), "[Info]\nname = \"S\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = s.cns\nsprite = s.sff\n");
        writeFile(dir.filePath("s.cns"), "[Data]\nlife = 1000\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("s.def")));
        m_context->actions().action("editor_spr")->trigger();
        auto* page = window.currentProjectView()->findChild<SpritePage*>();
        QVERIFY(page);
        SpriteFile* file = page->file();
        QCOMPARE(file->document().version(), Formats::SffVersion::V201);
        auto modal = [] {
            return QApplication::activeModalWidget();
        };

        QString answer = dir.filePath("out.sff");
        FileDialogs::setSavePromptOverride([&answer](const QString& caption, const QString&, const QString& filter) {
            return caption == QLatin1String("Save sprites as...") && filter.startsWith("Sprites (*.sff)") ? answer
                                                                                                          : QString();
        });
        QTimer::singleShot(0, this, [this, modal] {
            QWidget* format = modal();
            QVERIFY(format);
            QCOMPARE(format->objectName(), QStringLiteral("SaveSpr"));
            QVERIFY(format->findChild<QRadioButton*>("mugen11")->isChecked());
            format->findChild<QRadioButton*>("mugen10")->setChecked(true);
            QTimer::singleShot(0, this, [modal] {
                auto* box = qobject_cast<QMessageBox*>(modal());
                QVERIFY(box);
                QCOMPARE(box->windowTitle(), boxTitle("Convert sprites to 8-bit"));
                box->button(QMessageBox::Yes)->click();
            });
            qobject_cast<QDialog*>(format)->accept();
        });
        m_context->actions().action("spr_saveas")->trigger();
        QCOMPARE(file->path(), QDir::fromNativeSeparators(dir.filePath("out.sff")));
        QCOMPARE(file->document().version(), Formats::SffVersion::V2);
        QVERIFY(file->document().image(0).isIndexed());
        QVERIFY(!file->isModified());
        auto* tabs = window.currentProjectView()->findChild<QTabWidget*>("fileTabs_sprites");
        QCOMPARE(tabs->tabText(tabs->currentIndex()), QStringLiteral("out.sff"));

        answer = outside.filePath("copy.sff");
        QTimer::singleShot(0, this, [this, modal] {
            QWidget* format = modal();
            QVERIFY(format);
            format->findChild<QRadioButton*>("mugenBT")->setChecked(true);
            QTimer::singleShot(0, this, [modal] {
                auto* box = qobject_cast<QMessageBox*>(modal());
                QVERIFY(box);
                QCOMPARE(box->windowTitle(), boxTitle("External file!"));
                box->button(QMessageBox::Yes)->click();
            });
            qobject_cast<QDialog*>(format)->accept();
        });
        m_context->actions().action("spr_saveas")->trigger();
        FileDialogs::setSavePromptOverride({});
        QVERIFY(QFileInfo::exists(outside.filePath("copy.sff")));
        QCOMPARE(file->path(), QDir::fromNativeSeparators(dir.filePath("out.sff")));
        SpriteFile copy(outside.filePath("copy.sff"), "sprites");
        QString error;
        QVERIFY(copy.load(&error));
        QCOMPARE(copy.document().version(), Formats::SffVersion::V1);
    }

    void spritesDialogs()
    {
        QTemporaryDir dir;
        // Sprites 0,0, 0,1 and 10,0 are 8x6 with a one pixel transparent border. Action 200 shows 0,0.
        SpriteDocument doc;
        doc.palettes() << SpriteDocument::makePalette(1, 1, Formats::grayscalePalette(256));
        std::vector<std::uint8_t> bordered(48, 0);
        for (int y = 1; y <= 4; ++y)
            for (int x = 1; x <= 6; ++x)
                bordered[std::size_t(y * 8 + x)] = 5;
        const int ids[][2] = {{0, 0}, {0, 1}, {10, 0}};
        for (const auto& id : ids) {
            SpriteEntry entry;
            entry.header.group = std::uint16_t(id[0]);
            entry.header.number = std::uint16_t(id[1]);
            entry.header.axisX = 4;
            entry.header.axisY = 6;
            entry.pixels = SpriteDocument::makePixels(Formats::Image::indexed(8, 6, bordered));
            entry.palette = doc.palettes()[0];
            doc.sprites() << entry;
        }
        Formats::SffDocument sff = doc.toSff();
        sff.version = Formats::SffVersion::V2;
        const auto bytes = sff.write();
        QVERIFY(bytes.ok());
        writeFile(dir.filePath("d.sff"),
                  QByteArray(reinterpret_cast<const char*>(bytes.value().data()), qsizetype(bytes.value().size())));
        writeFile(dir.filePath("d.def"), "[Info]\nname = \"D\"\nmugenversion = 1.0\n"
                                         "[Files]\ncns = d.cns\nsprite = d.sff\nanim = d.air\n");
        writeFile(dir.filePath("d.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("d.air"), "[Begin Action 200]\nClsn1: 1\n Clsn1[0] = 1, 2, 3, 4\n0,0, 0,0, 5\n");

        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("d.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_spr")->trigger();
        auto* page = window.currentProjectView()->findChild<SpritePage*>();
        QVERIFY(page);
        SpriteFile* file = page->file();
        auto modal = [] {
            return QApplication::activeModalWidget();
        };

        QTimer::singleShot(0, this, [modal] {
            QWidget* range = modal();
            QVERIFY(range);
            QCOMPARE(range->objectName(), QStringLiteral("SaveItem"));
            QCOMPARE(range->windowTitle(), QStringLiteral("Range"));
            QVERIFY(range->findChild<QRadioButton*>("cur")->isChecked());
            range->findChild<QRadioButton*>("all")->setChecked(true);
            qobject_cast<QDialog*>(range)->accept();
        });
        actions.action("spr_crop")->trigger();
        QCOMPARE(file->document().sprites()[2].width(), 6);
        QCOMPARE(int(file->document().sprites()[2].header.axisX), 3);
        QCOMPARE(file->undoStack()->count(), 1);

        QTimer::singleShot(0, this, [this, modal] {
            QWidget* resize = modal();
            QVERIFY(resize);
            QCOMPARE(resize->objectName(), QStringLiteral("ResizeSpr"));
            QCOMPARE(resize->findChild<QDoubleSpinBox*>("xscale")->value(), 1.0);
            resize->findChild<QDoubleSpinBox*>("xscale")->setValue(2);
            resize->findChild<QDoubleSpinBox*>("yscale")->setValue(2);
            QTimer::singleShot(0, this, [modal] {
                auto* box = qobject_cast<QMessageBox*>(modal());
                QVERIFY(box);
                QCOMPARE(box->windowTitle(), boxTitle("Scale contact boxes"));
                box->button(QMessageBox::Yes)->click();
            });
            qobject_cast<QDialog*>(resize)->accept();
        });
        page->setCurrent(0);
        actions.action("spr_resize")->trigger();
        QCOMPARE(file->document().sprites()[0].width(), 12);
        QCOMPARE(file->document().sprites()[1].width(), 6); // only the current one
        auto* air = qobject_cast<CodeFile*>(window.currentProjectView()->project()->file(dir.filePath("d.air")));
        QVERIFY(air);
        QVERIFY2(air->document()->toPlainText().contains("  Clsn1[0] = 2, 4, 7, 9\n"),
                 qPrintable(air->document()->toPlainText()));

        QTimer::singleShot(0, this, [modal] {
            QWidget* dialog = modal();
            QVERIFY(dialog);
            QCOMPARE(dialog->objectName(), QStringLiteral("DelGrp"));
            QCOMPARE(dialog->findChild<QSpinBox*>("Grp")->value(), 0);
            dialog->findChild<QSpinBox*>("Grp")->setValue(10);
            qobject_cast<QDialog*>(dialog)->accept();
        });
        actions.action("spr_delete_grp")->trigger();
        QCOMPARE(file->document().spriteCount(), 2);

        const int steps = file->undoStack()->count();
        const int axisX = file->document().sprites()[0].header.axisX;
        QTimer::singleShot(0, this, [modal] {
            QWidget* dialog = modal();
            QVERIFY(dialog);
            QCOMPARE(dialog->windowTitle(), QStringLiteral("Alignment tool"));
            dialog->findChild<QSpinBox*>("xVal")->setValue(5);
            dialog->findChild<QPushButton*>("pushButton")->click();
            dialog->findChild<QPushButton*>("pushButton")->click();
            dialog->findChild<QPushButton*>("pushButton_2")->click();
        });
        actions.action("spr_align")->trigger();
        QCOMPARE(int(file->document().sprites()[0].header.axisX), axisX + 10);
        QCOMPARE(file->undoStack()->count(), steps + 2);

        actions.action("spr_split_channels")->trigger();
        QCOMPARE(file->document().spriteCount(), 4);
        QCOMPARE(file->document().sprites()[0].name, QStringLiteral(" R"));

        FileDialogs::setSavePromptOverride([&dir](const QString& caption, const QString&, const QString& filter) {
            return caption == QLatin1String("Save image...") && filter.startsWith("Portable Network Graphic (*.png)")
                       ? dir.filePath("exp.png")
                       : QString();
        });
        QTimer::singleShot(0, this, [modal] {
            QWidget* items = modal();
            QVERIFY(items);
            QCOMPARE(items->objectName(), QStringLiteral("ItemsDlg"));
            qobject_cast<QDialog*>(items)->accept();
        });
        actions.action("spr_saveimgas")->trigger();
        FileDialogs::setSavePromptOverride({});
        QVERIFY(QFileInfo::exists(dir.filePath("exp.png")));

        Formats::Palette colors = Formats::grayscalePalette(256);
        colors[1] = {9, 9, 9, 255};
        const auto png = Formats::encodePng(Formats::Image::indexed(2, 2, {0, 1, 1, 0}, colors));
        QVERIFY(png.ok());
        writeFile(dir.filePath("new.png"),
                  QByteArray(reinterpret_cast<const char*>(png.value().data()), qsizetype(png.value().size())));
        FileDialogs::setOpenPromptOverride([&dir](const QString& caption, const QString&, const QString& filter) {
            return caption == QLatin1String("Add") && filter.startsWith("All supported (*.pcx *.png *.gif *.bmp)")
                       ? dir.filePath("new.png")
                       : QString();
        });
        page->setCurrent(1);
        const int palettes = int(file->document().palettes().size());
        const auto& currentHeader = file->document().sprites()[1].header;
        const QPoint currentAxis(currentHeader.axisX, currentHeader.axisY);
        QTimer::singleShot(0, this, [modal, currentAxis] {
            QWidget* add = modal();
            QVERIFY(add);
            QCOMPARE(add->objectName(), QStringLiteral("AddSpr"));
            QCOMPARE(add->findChild<QSpinBox*>("AxisX")->value(), currentAxis.x());
            add->findChild<QSpinBox*>("Grp")->setValue(9100);
            qobject_cast<QDialog*>(add)->accept();
        });
        actions.action("spr_add")->trigger();
        FileDialogs::setOpenPromptOverride({});
        QCOMPARE(page->current(), 2);
        const SpriteEntry& added = file->document().sprites()[2];
        QCOMPARE(added.group(), 9100);
        QCOMPARE(added.number(), 0);
        QCOMPARE(QPoint(added.header.axisX, added.header.axisY), currentAxis);
        QCOMPARE(int(file->document().palettes().size()), palettes + 1);
        file->undoStack()->undo();
        QCOMPARE(int(file->document().palettes().size()), palettes);

        while (file->undoStack()->canUndo())
            file->undoStack()->undo();
        air->document()->setModified(false);
    }

    void stateControllerList()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_st")->trigger();
        ProjectView* view = window.currentProjectView();
        CodePage* page = view->currentCodePage();
        QVERIFY(page);
        auto* templates = qobject_cast<ControllerTemplatesWidget*>(page->sidePanel());
        QVERIFY(templates);
        QCOMPARE(templates->names().size(), 91);
        QCOMPARE(templates->names().first(), QStringLiteral("AfterImage"));
        QVERIFY(templates->names().contains("StateDef"));
        actions.action("editor_cmd")->trigger();
        QVERIFY(!view->currentCodePage()->sidePanel());
        actions.action("editor_st")->trigger();

        CodeEditor* editor = page->editor();
        editor->moveCursor(QTextCursor::End);
        templates->selectName("ChangeState");
        Q_EMIT templates->list()->itemDoubleClicked(templates->list()->currentItem());
        QVERIFY(editor->toPlainText().contains("[State 0, ChangeState]\ntype = ChangeState\n"));

        auto answerDialog = [](const QString& text) {
            QTimer::singleShot(0, [text] {
                auto* dialog = qobject_cast<StateControllerDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                QCOMPARE(dialog->objectName(), QStringLiteral("SCtrlEdit"));
                if (dialog->text().startsWith("[State ]"))
                    QCOMPARE(dialog->text(), QStringLiteral("[State ]\ntype = "));
                dialog->setText(text);
                dialog->accept();
            });
        };
        QString promptedDir;
        FileDialogs::setSavePromptOverride([&promptedDir](const QString& caption, const QString& dir, const QString&) {
            promptedDir = dir;
            return caption == QLatin1String("Save State controller") ? QDir(dir).filePath("Mine") : QString();
        });
        answerDialog("[State 0, Mine]\ntype = MyCustom\ntrigger1 = 1\n");
        actions.action("st_sctrl_new")->trigger();
        FileDialogs::setSavePromptOverride({});
        QVERIFY(promptedDir.startsWith(view->engine()->userDataDir()));
        QVERIFY(templates->names().contains("Mine"));
        QCOMPARE(templates->selectedName(), QStringLiteral("Mine"));
        QFile created(templates->templatePath("Mine"));
        QVERIFY(created.open(QIODevice::ReadOnly));
        QCOMPARE(created.readAll(), QByteArray("[State 0, Mine]\ntype = MyCustom\ntrigger1 = 1\n"));
        created.close();

        answerDialog("[State 0, Mine]\ntype = MyCustom\ntrigger1 = Time = 0\n");
        actions.action("st_sctrl_edit")->trigger();
        QCOMPARE(templates->templateText("Mine"),
                 QStringLiteral("[State 0, Mine]\ntype = MyCustom\ntrigger1 = Time = 0\n"));
        templates->selectName("Width");
        const QString shipped = templates->templatePath("Width");
        answerDialog("[State 0, Width]\ntype = Width\ntrigger1 = 1\n");
        actions.action("st_sctrl_edit")->trigger();
        QVERIFY(templates->templatePath("Width") != shipped);
        // The user copy of a shipped template keeps its CRLF line ends.
        QFile copy(templates->templatePath("Width"));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), QByteArray("[State 0, Width]\r\ntype = Width\r\ntrigger1 = 1\r\n"));
        copy.close();
        QVERIFY(QFile::remove(templates->templatePath("Width")));
        templates->reload();

        templates->selectName("Mine");
        m_context->config().setValue("confirm_delete", false);
        actions.action("st_sctrl_delete")->trigger();
        m_context->config().setValue("confirm_delete", true);
        QVERIFY(!templates->names().contains("Mine"));
        QVERIFY(templates->names().contains("Width"));

        editor->document()->setModified(false);
    }

    void newProject()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ActionRegistry& actions = m_context->actions();
        QVERIFY(actions.action("file_new")->isEnabled());
        const qsizetype history = m_context->history().entries().size();
        QTemporaryDir folder;
        m_context->config().setValue("project_path", folder.path());

        chooseTemplate(-1);
        actions.action("file_new")->trigger();
        QVERIFY(!window.currentProjectView());

        chooseTemplate(0);
        answerEmptyWizard("Character");
        actions.action("file_new")->trigger();
        ProjectView* view = window.currentProjectView();
        QVERIFY(view);
        Project* project = view->project();
        QVERIFY(project->isMemoryOnly());
        QCOMPARE(project->name(), QStringLiteral("Char name"));
        QCOMPARE(view->currentEditor(), QStringLiteral("definitions"));
        QCOMPARE(window.windowTitle(), QStringLiteral("Char name - Open Factory Studio"));
        QCOMPARE(m_context->history().entries().size(), history);
        QVERIFY(actions.action("file_save")->isEnabled());
        auto* tabs = view->findChild<QTabWidget*>("fileTabs_definitions");
        QVERIFY(tabs);
        QCOMPARE(tabs->tabText(0), QString());
        QVERIFY(tabs->tabToolTip(0).isEmpty());
        QCOMPARE(view->findChild<QTabWidget*>("fileTabs_states")->count(), 1);

        QStringList asked;
        FileDialogs::setSavePromptOverride([&](const QString& caption, const QString& path, const QString&) {
            asked << caption + '|' + path;
            return QString();
        });
        actions.action("file_save")->trigger();
        QVERIFY(asked.isEmpty());

        view->currentCodeEditor()->moveCursor(QTextCursor::End);
        view->currentCodeEditor()->insertPlainText("; mine\n");
        QCOMPARE(tabs->tabText(0), QStringLiteral("*"));
        CodeFile* commands = qobject_cast<CodeFile*>(project->file(folder.path() + "/char.cmd"));
        QVERIFY(commands);
        commands->document()->setPlainText(commands->document()->toPlainText() + "; more\n");
        QTemporaryDir target;
        FileDialogs::setSavePromptOverride([&](const QString& caption, const QString& path, const QString&) {
            asked << caption + '|' + path;
            return target.filePath(caption.contains("definitions") ? "mychar.def" : QFileInfo(path).fileName());
        });
        actions.action("file_save")->trigger();
        FileDialogs::setSavePromptOverride({});
        QCOMPARE(asked, (QStringList{"Save definitions as...|" + folder.path() + "/char.def",
                                     "Save commands as...|" + target.path() + "/char.cmd"}));
        QVERIFY(!project->isMemoryOnly());
        QCOMPARE(project->filePath(), target.path() + "/mychar.def");
        QCOMPARE(tabs->tabText(0), QStringLiteral("mychar.def"));
        QVERIFY(QFile::exists(target.filePath("char.cmd")));
        QCOMPARE(m_context->history().entries().size(), history);

        chooseTemplate(0);
        answerEmptyWizard("Font");
        actions.action("file_new")->trigger();
        QVERIFY(window.currentProjectView() != view);
        QVERIFY(window.currentProjectView()->project()->name().startsWith("Project "));
        QCOMPARE(window.currentProjectView()->editorIds(), (QStringList{"definitions", "sprites", "emulator"}));
    }

    void archiveProject()
    {
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath("src/fighter"));
        const QByteArray commandsText = "[Command]\nname = \"x\"\ncommand = x\n";
        writeFile(dir.filePath("src/fighter/fighter.def"), "[Info]\nname = \"Zip Fighter\"\nmugenversion = 1.0\n"
                                                           "[Files]\ncmd = fighter.cmd\ncns = fighter.cns\n");
        writeFile(dir.filePath("src/fighter/fighter.cmd"), commandsText);
        writeFile(dir.filePath("src/fighter/fighter.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("src/stage.def"), "[Info]\nname = \"Zip Stage\"\n[Camera]\nstartx = 0\n");
        const QString archive = dir.filePath("pack.zip");
        QVERIFY(Zip::create(archive, dir.filePath("src"),
                            {"fighter/fighter.def", "fighter/fighter.cmd", "fighter/fighter.cns", "stage.def"}));

        MainWindow window(*m_context);
        window.show();
        ActionRegistry& actions = m_context->actions();
        QVERIFY(actions.action("file_open_archive")->isEnabled());
        QStringList captions;
        FileDialogs::setOpenPromptOverride([&](const QString& caption, const QString&, const QString& filter) {
            captions << caption << filter;
            return archive;
        });
        actions.action("file_open_archive")->trigger();
        FileDialogs::setOpenPromptOverride({});
        QCOMPARE(captions, (QStringList{"Open archive",
                                        Archives::formatOf("x.rar")
                                            ? "All supported (*.rar *.zip);;Roshal ARchive (*.rar);;ZIP Archive (*.zip)"
                                            : "All supported (*.zip);;ZIP Archive (*.zip)"}));
        ProjectView* view = window.currentProjectView();
        QVERIFY(view);
        Project* project = view->project();
        QCOMPARE(project->name(), QStringLiteral("Zip Fighter"));
        QCOMPARE(project->archivePath(), archive);
        QCOMPARE(m_context->history().entries().first().file, archive);
        auto* tabs = view->findChild<QTabWidget*>("fileTabs_definitions");
        QCOMPARE(tabs->tabText(0), QStringLiteral("fighter.def"));
        QCOMPARE(tabs->tabToolTip(0), QDir::fromNativeSeparators(archive));
        auto* explorer = view->findChild<QTreeView*>("projectExplorer");
        QCOMPARE(explorer->model()->rowCount(), 3);
        const int tabCount = window.findChild<QTabBar*>()->count();
        QVERIFY(window.openProject(archive));
        QCOMPARE(window.findChild<QTabBar*>()->count(), tabCount);

        actions.action("editor_cmd")->trigger();
        view->currentCodeEditor()->insertPlainText("; mine\n");
        QStringList asked;
        FileDialogs::setSavePromptOverride([&](const QString& caption, const QString& path, const QString&) {
            asked << caption + '|' + path;
            return QString();
        });
        actions.action("file_save")->trigger();
        QCOMPARE(asked, QStringList{"Save commands as...|" + dir.path() + "/fighter.cmd"});
        QVERIFY(view->currentFile()->isModified());
        QCOMPARE(Zip::read(archive, "fighter/fighter.cmd"), commandsText);
        FileDialogs::setSavePromptOverride([&](const QString&, const QString& path, const QString&) { return path; });
        actions.action("file_save")->trigger();
        FileDialogs::setSavePromptOverride({});
        QVERIFY(!view->currentFile()->isModified());
        QVERIFY(readFile(dir.filePath("fighter.cmd")).startsWith("; mine"));
        QCOMPARE(Zip::read(archive, "fighter/fighter.cmd"), commandsText);

        const QString extractedDef = project->filePath();
        QVERIFY(QFile::exists(extractedDef));
        actions.action("file_close")->trigger();
        QTRY_VERIFY(!QFile::exists(extractedDef));

        QVERIFY(Zip::create(dir.filePath("empty.zip"), dir.filePath("src/fighter"), {"fighter.cmd"}));
        QTimer::singleShot(0, this, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            QVERIFY(box->text().startsWith("There is no project in"));
            box->accept();
        });
        QVERIFY(!window.openProject(dir.filePath("empty.zip")));
    }

    void singleFileProjects()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("one.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        writeFile(dir.filePath("two.air"), "[Begin Action 0]\n0,0, 0,0, 10\n");
        MainWindow window(*m_context);
        window.show();
        const qsizetype history = m_context->history().entries().size();
        QString filter;
        FileDialogs::setOpenPromptOverride([&](const QString& caption, const QString&, const QString& f) {
            filter = caption + '|' + f;
            return dir.filePath("one.cmd") + '\n' + dir.filePath("two.air");
        });
        m_context->actions().action("file_open_single")->trigger();
        FileDialogs::setOpenPromptOverride({});
        QCOMPARE(filter, QStringLiteral("Open file|MUGENext (*.def *.sff *.snd *.air *.cns *.st *.cmd *.*)"));
        ProjectView* animations = window.currentProjectView();
        QVERIFY(animations && animations->project()->isSingleFile());
        QCOMPARE(animations->editorIds(), (QStringList{"animations", "emulator"}));
        QCOMPARE(animations->currentEditor(), QStringLiteral("animations"));
        QVERIFY(animations->project()->name().startsWith("Project "));
        QCOMPARE(window.projectViews().size(), qsizetype(2));
        ProjectView* commands = window.projectViews().first();
        QCOMPARE(commands->editorIds(), (QStringList{"commands", "emulator"}));
        QCOMPARE(m_context->history().entries().size(), history);
        QCOMPARE(animations->findChild<QTreeView*>("projectExplorer")->model()->rowCount(), 0);
        QVERIFY(window.windowTitle().startsWith("Project "));

        m_context->actions().action("editor_cmd");
        window.findChild<QTabBar*>()->setCurrentIndex(window.findChild<QTabBar*>()->count() - 2);
        QCOMPARE(window.currentProjectView(), commands);
        commands->currentCodeEditor()->insertPlainText("; mine\n");
        m_context->actions().action("file_save")->trigger();
        QVERIFY(readFile(dir.filePath("one.cmd")).startsWith("; mine"));
    }

    void saveProjectAs()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("hero.def"), "[Info]\nname = \"Hero\"\nmugenversion = 1.0\n"
                                            "[Files]\ncmd = hero.cmd\ncns = hero.cns\n");
        writeFile(dir.filePath("hero.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        writeFile(dir.filePath("hero.cns"), "[Data]\nlife = 1000\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("hero.def")));
        const int index = window.findChild<QTabBar*>()->currentIndex();
        ActionRegistry& actions = m_context->actions();
        actions.action("editor_cmd")->trigger();
        window.currentProjectView()->currentCodeEditor()->insertPlainText("; changed\n");

        QTemporaryDir target;
        QString asked;
        FileDialogs::setSavePromptOverride([&](const QString& caption, const QString& path, const QString& f) {
            asked = caption + '|' + QFileInfo(path).fileName() + '|' + f;
            return target.filePath("copy/hero2.def");
        });
        actions.action("file_saveas")->trigger();
        FileDialogs::setSavePromptOverride({});
        QCOMPARE(asked, QStringLiteral("Save project as...|hero.def|MUGENext project (*.def)"));
        ProjectView* view = window.currentProjectView();
        QVERIFY(view);
        QCOMPARE(view->project()->filePath(), target.filePath("copy/hero2.def"));
        QCOMPARE(window.findChild<QTabBar*>()->currentIndex(), index);
        QCOMPARE(view->currentEditor(), QStringLiteral("commands"));
        QVERIFY(!view->project()->isModified());
        QVERIFY(readFile(target.filePath("copy/hero.cmd")).startsWith("; changed"));
        QVERIFY(QFile::exists(target.filePath("copy/hero.cns")));
        QCOMPARE(readFile(dir.filePath("hero.cmd")), QByteArray("[Command]\nname = \"x\"\ncommand = x\n"));
        QCOMPARE(m_context->history().entries().first().file, target.filePath("copy/hero2.def"));
        QCOMPARE(m_context->config().value("proj_save_path"), target.filePath("copy"));
    }

    void closePrompts()
    {
        QTemporaryDir dir;
        for (const char* name : {"a", "b"}) {
            const QString base = dir.filePath(name);
            writeFile(base + ".def", QByteArray("[Info]\nname = \"") + name +
                                         "\"\nmugenversion = 1.0\n[Files]\ncmd = " + name + ".cmd\ncns = " + name +
                                         ".cns\n");
            writeFile(base + ".cmd", "[Command]\nname = \"x\"\ncommand = x\n");
            writeFile(base + ".cns", "[Data]\nlife = 1000\n");
        }
        MainWindow window(*m_context);
        window.show();
        m_context->config().setValue("showmsg_discard", QString());
        ActionRegistry& actions = m_context->actions();
        QVERIFY(window.openProject(dir.filePath("a.def")));
        ProjectView* a = window.currentProjectView();
        for (const char* editor : {"editor_st", "editor_cmd", "editor_def"}) {
            actions.action(editor)->trigger();
            a->currentCodeEditor()->insertPlainText("; edited\n");
        }

        QStringList texts;
        answerBoxes({QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes}, &texts);
        actions.action("file_close")->trigger();
        QCOMPARE(texts, (QStringList{"Do you want to discard the changes made in commands?",
                                     "Do you want to discard the changes made in definitions?",
                                     "Do you want to discard the changes made in states?"}));
        QCOMPARE(window.currentProjectView(), a);
        QVERIFY(a->project()->isModified());

        QVERIFY(window.openProject(dir.filePath("b.def")));
        ProjectView* b = window.currentProjectView();
        actions.action("editor_st")->trigger();
        b->currentCodeEditor()->insertPlainText("; edited\n");
        texts.clear();
        answerBoxes({QMessageBox::No}, &texts);
        actions.action("file_close_all")->trigger();
        QCOMPARE(texts, QStringList{"Do you want to discard the changes made in states?"});
        QCOMPARE(window.projectViews().size(), qsizetype(2));

        texts.clear();
        answerBoxes({QMessageBox::Yes}, &texts);
        actions.action("file_close")->trigger();
        QCOMPARE(window.currentProjectView(), a);

        m_context->config().setValue("confirm_close", true);
        QTimer::singleShot(0, this, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            QCOMPARE(box->defaultButton(), box->button(QMessageBox::No));
            box->button(QMessageBox::No)->click();
        });
        window.close();
        QVERIFY(window.isVisible());
        m_context->config().setValue("confirm_close", false);
        for (ProjectFile* file : a->project()->files()) {
            if (auto* code = qobject_cast<CodeFile*>(file))
                code->document()->setModified(false);
        }
    }

    void backups()
    {
        QTemporaryDir dir;
        const QByteArray original = "[Command]\nname = \"x\"\ncommand = x\n";
        writeFile(dir.filePath("bk.def"), "[Info]\nname = \"Backed\"\nmugenversion = 1.0\n[Files]\ncmd = bk.cmd\n");
        writeFile(dir.filePath("bk.cmd"), original);
        // The file is changed on disk below, so turn the watcher off to skip its question.
        m_context->config().setValue("enable_file_watcher", false);
        const auto watcherBack = qScopeGuard([this] { m_context->config().setValue("enable_file_watcher", true); });
        MainWindow window(*m_context);
        window.show();
        ActionRegistry& actions = m_context->actions();

        m_context->config().setValue("backup_onload", true);
        QVERIFY(window.openProject(dir.filePath("bk.def")));
        m_context->config().setValue("backup_onload", false);
        QStringList zips = QDir(dir.filePath("backup")).entryList({"*.zip"});
        QCOMPARE(zips.size(), qsizetype(1));
        QVERIFY(zips.first().endsWith("_Auto.zip"));

        QVERIFY(actions.action("file_backup")->isEnabled());
        QStringList failed;
        answerBoxes({QMessageBox::Ok}, &failed);
        actions.action("file_backup")->trigger();
        QVERIFY2(failed.isEmpty(), qPrintable(failed.join(QLatin1Char('\n'))));
        dropPendingAnswers();
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(QDir(dir.filePath("backup")).entryList({"*.zip"}).size(), qsizetype(2));

        ProjectView* view = window.currentProjectView();
        actions.action("editor_cmd")->trigger();
        view->currentCodeEditor()->insertPlainText("; unsaved\n");
        writeFile(dir.filePath("bk.cmd"), "; changed on disk\n");
        QStringList rows;
        // Waits for the dialog: on a busy machine a zero timer can fire before it opens.
        whenModal<QDialog>([&rows](QDialog* dialog) {
            QCOMPARE(dialog->objectName(), QStringLiteral("BackupDlg"));
            QCOMPARE(dialog->windowTitle(), QStringLiteral("Restore backup"));
            auto* list = dialog->findChild<QListWidget*>("listView");
            for (int i = 0; i < list->count(); ++i)
                rows << list->item(i)->text();
            QVERIFY(list->currentItem() == nullptr || !list->currentItem()->isSelected());
            list->setCurrentRow(1);
            dialog->findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok)->click();
        });
        QStringList warnings;
        answerBoxes({QMessageBox::Ok}, &warnings);
        actions.action("file_load_backup")->trigger();
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
        dropPendingAnswers();
        QCOMPARE(rows.size(), qsizetype(2));
        QCOMPARE(rows.filter("(automatic)").size(), qsizetype(1));
        QCOMPARE(readFile(dir.filePath("bk.cmd")), original);
        ProjectView* reloaded = window.currentProjectView();
        QVERIFY(reloaded && reloaded != view);
        QVERIFY(!reloaded->project()->isModified());
        QCOMPARE(reloaded->currentEditor(), QStringLiteral("commands"));

        chooseTemplate(0);
        answerEmptyWizard("Stage");
        actions.action("file_new")->trigger();
        QVERIFY(window.currentProjectView()->project()->isMemoryOnly());
        QVERIFY(!actions.action("file_backup")->isEnabled());
        QVERIFY(!actions.action("file_load_backup")->isEnabled());
    }

    void autosave()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("au.def"), "[Info]\nname = \"Auto\"\nmugenversion = 1.0\n[Files]\ncmd = au.cmd\n");
        writeFile(dir.filePath("au.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        m_context->config().setValue("autosave_interval", 2);
        MainWindow window(*m_context);
        window.show();
        auto* timer = window.findChild<QTimer*>("autosaveTimer");
        QVERIFY(timer);
        QVERIFY(timer->isActive());
        QCOMPARE(timer->interval(), 2 * 60 * 1000);
        QVERIFY(window.openProject(dir.filePath("au.def")));
        m_context->actions().action("editor_cmd")->trigger();
        window.currentProjectView()->currentCodeEditor()->insertPlainText("; auto\n");
        chooseTemplate(0);
        answerEmptyWizard("Character");
        m_context->actions().action("file_new")->trigger();
        ProjectView* blank = window.currentProjectView();
        blank->currentCodeEditor()->insertPlainText("; blank\n");

        timer->start(1);
        QTRY_VERIFY(readFile(dir.filePath("au.cmd")).startsWith("; auto"));
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY(blank->project()->isModified());
        blank->currentCodeEditor()->document()->setModified(false);

        m_context->config().setValue("autosave_interval", 0);
        MainWindow quiet(*m_context);
        QVERIFY(!quiet.findChild<QTimer*>("autosaveTimer")->isActive());
    }

    void fileWatcher()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("fw.def"), "[Info]\nname = \"Watched\"\nmugenversion = 1.0\n[Files]\ncmd = fw.cmd\n");
        writeFile(dir.filePath("fw.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        Config& config = m_context->config();
        config.setValue("enable_file_watcher", true);
        config.setValue("showmsg_reload_file", "1"); // Always
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("fw.def")));
        m_context->actions().action("editor_cmd")->trigger();
        CodeEditor* editor = window.currentProjectView()->currentCodeEditor();
        QTest::qWait(300); // the OS starts watching a moment after a file is added

        writeFile(dir.filePath("fw.cmd"), "; first\n");
        QTRY_COMPARE(editor->document()->toPlainText(), QStringLiteral("; first\n"));
        QVERIFY(!editor->document()->isModified());
        QVERIFY(!editor->document()->isUndoAvailable());

        editor->insertPlainText("; mine\n");
        QString asked;
        whenModal<QMessageBox>([&asked](QMessageBox* box) {
            asked = box->windowTitle() + '|' + box->text();
            box->button(QMessageBox::No)->click();
        });
        writeFile(dir.filePath("fw.cmd"), "; second\n");
        QTRY_VERIFY(!asked.isEmpty());
        QCOMPARE(asked, boxTitle("File modified") + "|The file '" + dir.filePath("fw.cmd") +
                            "' has been modified. Do you want to reload all other instances of this file now?");
        QVERIFY(editor->document()->toPlainText().contains("; mine"));
        editor->document()->setModified(false);

        config.setValue("showmsg_reload_file", QString()); // Ask
        whenModal<QMessageBox>([](QMessageBox* box) {
            QVERIFY(box->checkBox());
            box->button(QMessageBox::Yes)->click();
        });
        writeFile(dir.filePath("fw.cmd"), "; third\n");
        QTRY_COMPARE(editor->document()->toPlainText(), QStringLiteral("; third\n"));

        editor->insertPlainText("; saved\n");
        m_context->actions().action("file_save")->trigger();
        QTest::qWait(500);
        QVERIFY(!QApplication::activeModalWidget());

        config.setValue("showmsg_reload_file", "2"); // Never
        writeFile(dir.filePath("fw.cmd"), "; fourth\n");
        QTest::qWait(500);
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY(editor->document()->toPlainText().contains("; saved"));
        QVERIFY(!editor->document()->toPlainText().contains("; fourth"));
        config.setValue("showmsg_reload_file", "1");
    }

    void organizerInOtherEditors()
    {
        QTemporaryDir dir;
        auto wav = [](std::size_t frames, std::int16_t value) {
            auto bytes = Formats::encodeAudio(
                Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(frames, value), 1, 11025));
            return bytes ? bytes.value() : Formats::Bytes();
        };
        Formats::SndDocument snd;
        snd.sounds.push_back(Formats::SndSound{5, 2, wav(100, 1)});
        snd.sounds.push_back(Formats::SndSound{0, 1, wav(100, 2)});
        snd.sounds.push_back(Formats::SndSound{0, 0, wav(100, 3)});
        const Formats::Bytes sndBytes = snd.write();
        writeFile(dir.filePath("o.snd"),
                  QByteArray(reinterpret_cast<const char*>(sndBytes.data()), qsizetype(sndBytes.size())));
        writeFile(dir.filePath("o.def"), "[Info]\nname = \"Org\"\nmugenversion = 1.0\n"
                                         "[Files]\ncmd = o.cmd\ncns = o.cns\nanim = o.air\nsound = o.snd\n");
        writeFile(dir.filePath("o.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("o.air"), "; Standing\n[Begin Action 0]\n0,0, 0,0, 10\n\n"
                                         "; Turning\n[Begin Action 5]\n5,0, 0,0, 7\n\n"
                                         "; Crouching\n[Begin Action 2]\n2,0, 0,0, 3\n");
        writeFile(dir.filePath("o.cmd"), "[Remap]\nx = x\n\n[Command]\nname = \"FF\"\ncommand = F, F\n\n"
                                         "[Command]\nname = \"BB\"\ncommand = B, B\n\n"
                                         "[Command]\nname = \"x\"\ncommand = x\n\n[Statedef -1]\n");
        MainWindow window(*m_context);
        window.show();
        ActionRegistry& actions = m_context->actions();
        QVERIFY(window.openProject(dir.filePath("o.def")));
        ProjectView* view = window.currentProjectView();
        actions.action("view_organizer")->setChecked(true);
        auto* list = view->findChild<QListView*>("org_list");
        QVERIFY(list);
        auto rows = [list] {
            QStringList captions;
            for (int r = 0; r < list->model()->rowCount(); ++r)
                captions << list->model()->index(r, 0).data().toString();
            return captions;
        };
        auto selectRow = [list](int row) {
            list->selectionModel()->clearSelection();
            list->selectionModel()->select(list->model()->index(row, 0), QItemSelectionModel::Select);
        };

        actions.action("editor_anim")->trigger();
        QCOMPARE(rows(), (QStringList{"0 - Standing", "5 - Turning", "2 - Crouching"}));
        selectRow(2);
        actions.action("org_top")->trigger();
        QCOMPARE(rows(), (QStringList{"2 - Crouching", "0 - Standing", "5 - Turning"}));
        QCOMPARE(list->selectionModel()->selectedRows().first().row(), 0);
        auto* anims = qobject_cast<CodeFile*>(view->project()->file(dir.filePath("o.air")));
        QCOMPARE(anims->document()->toPlainText(),
                 QStringLiteral("; Crouching\n[Begin Action 2]\n2,0, 0,0, 3\n\n; Standing\n[Begin Action 0]\n"
                                "0,0, 0,0, 10\n\n; Turning\n[Begin Action 5]\n5,0, 0,0, 7\n"));
        actions.action("org_auto")->trigger();
        QCOMPARE(rows(), (QStringList{"0 - Standing", "2 - Crouching", "5 - Turning"}));
        actions.action("edit_undo")->trigger();
        QCOMPARE(rows(), (QStringList{"2 - Crouching", "0 - Standing", "5 - Turning"}));
        Q_EMIT list->doubleClicked(list->model()->index(2, 0));
        QCOMPARE(view->animationsEditor()->page()->current(), 2);

        actions.action("editor_snd")->trigger();
        QCOMPARE(rows(), (QStringList{"5, 2", "0, 1", "0, 0"}));
        actions.action("org_auto")->trigger();
        QCOMPARE(rows(), (QStringList{"0, 0", "0, 1", "5, 2"}));
        auto* sounds = qobject_cast<SoundFile*>(view->project()->file(dir.filePath("o.snd")));
        QVERIFY(sounds->isModified());
        selectRow(0);
        actions.action("org_down")->trigger();
        QCOMPARE(rows(), (QStringList{"0, 1", "0, 0", "5, 2"}));

        actions.action("editor_cmd")->trigger();
        QCOMPARE(rows(), (QStringList{"FF", "BB", "x"}));
        selectRow(0);
        actions.action("org_down_10")->trigger();
        QCOMPARE(rows(), (QStringList{"BB", "x", "FF"}));
        selectRow(2);
        actions.action("org_top")->trigger();
        QCOMPARE(rows(), (QStringList{"FF", "BB", "x"}));
        auto* commands = qobject_cast<CodeFile*>(view->project()->file(dir.filePath("o.cmd")));
        const QString text = commands->document()->toPlainText();
        actions.action("org_auto")->trigger();
        QCOMPARE(commands->document()->toPlainText(), text);
        QVERIFY(list->viewport()->acceptDrops());
        QCOMPARE(list->dragDropMode(), QAbstractItemView::InternalMove);
        selectRow(0);
        view->commandsOrganizer()->dropSelection(3);
        QCOMPARE(rows(), (QStringList{"BB", "x", "FF"}));
        QCOMPARE(list->selectionModel()->selectedRows().first().row(), 2);
        actions.action("edit_undo")->trigger();
        QTRY_COMPARE(rows(), (QStringList{"FF", "BB", "x"})); // the list catches up with the text shortly after
        QVERIFY(text.startsWith("[Remap]\nx = x\n\n[Command]\nname = \"FF\""));
        QVERIFY(text.endsWith("\n\n[Statedef -1]\n"));

        actions.action("view_organizer")->setChecked(false);
        for (ProjectFile* file : view->project()->files()) {
            if (auto* code = qobject_cast<CodeFile*>(file))
                code->document()->setModified(false);
        }
        sounds->undoStack()->setClean();
    }

    void recentProjects()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("r.def"), "[Info]\nname = \"Recent\"\nmugenversion = 1.0\n[Files]\ncmd = r.cmd\n");
        writeFile(dir.filePath("r.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("r.def")));
        const QByteArray xml = readFile(qEnvironmentVariable("OFS_CONFIG_DIR") + "/history.xml");
        QVERIFY(xml.contains(dir.filePath("r.def").toUtf8()));

        m_context->history().add("Gone", dir.filePath("gone.def"));
        QString asked;
        QTimer::singleShot(0, this, [&asked] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            asked = box->windowTitle() + '|' + box->text();
            QCOMPARE(box->defaultButton(), box->button(QMessageBox::Yes));
            box->button(QMessageBox::Yes)->click();
        });
        QVERIFY(!window.openRecentProject(dir.filePath("gone.def")));
        QCOMPARE(asked, boxTitle("File not found!") + "|The file '" + dir.filePath("gone.def") +
                            "' doesn't exist. Do you want to remove it from the history?");
        for (const History::Entry& entry : m_context->history().entries())
            QVERIFY(entry.file != dir.filePath("gone.def"));
    }

    void importFromAnotherProject()
    {
        QTemporaryDir dir;
        auto wav = [](std::size_t frames, std::int16_t value) {
            auto bytes = Formats::encodeAudio(
                Formats::SampleBuffer::fromInt16(std::vector<std::int16_t>(frames, value), 1, 11025));
            return bytes ? bytes.value() : Formats::Bytes();
        };
        auto writeSnd = [&wav](const QString& path, const QList<QPair<int, int>>& ids) {
            Formats::SndDocument snd;
            for (const auto& id : ids)
                snd.sounds.push_back(Formats::SndSound{id.first, id.second, wav(50, std::int16_t(id.second))});
            const Formats::Bytes bytes = snd.write();
            writeFile(path, QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())));
        };
        for (const char* name : {"a", "b"}) {
            writeFile(dir.filePath(QStringLiteral("%1.def").arg(name)),
                      QStringLiteral("[Info]\nname = \"%1\"\nmugenversion = 1.0\n[Files]\ncns = %2.cns\n"
                                     "anim = %2.air\nsound = %2.snd\n")
                          .arg(QString::fromLatin1(name).toUpper(), QString::fromLatin1(name))
                          .toUtf8());
            writeFile(dir.filePath(QStringLiteral("%1.cns").arg(name)), "[Data]\nlife = 1000\n");
        }
        writeFile(dir.filePath("a.air"), "; Old\n[Begin Action 0]\n9,9, 0,0, 1\n\n[Begin Action 6]\n6,0, 0,0, 4\n");
        writeFile(dir.filePath("b.air"), "; Standing\n[Begin Action 0]\n0,0, 0,0, 10\n\n"
                                         "; Walking\n[Begin Action 20]\n20,0, 0,0, 5\n");
        writeSnd(dir.filePath("a.snd"), {{0, 0}});
        writeSnd(dir.filePath("b.snd"), {{0, 77}, {0, 1}});

        MainWindow window(*m_context);
        window.show();
        ActionRegistry& actions = m_context->actions();
        QVERIFY(window.openProject(dir.filePath("b.def")));
        QVERIFY(window.openProject(dir.filePath("a.def")));
        ProjectView* a = window.currentProjectView();
        QCOMPARE(a->project()->name(), QStringLiteral("A"));

        actions.action("editor_anim")->trigger();
        QStringList sourceRows;
        whenModal<QDialog>([&sourceRows](QDialog* dialog) {
            QCOMPARE(dialog->objectName(), QStringLiteral("ProjImportDlg"));
            QCOMPARE(dialog->findChild<QComboBox*>("projList")->currentText(), QStringLiteral("B"));
            auto* list = dialog->findChild<QListWidget*>("list");
            for (int i = 0; i < list->count(); ++i)
                sourceRows << list->item(i)->text();
            list->selectAll();
            dialog->findChild<QPushButton*>("addBut")->click();
            auto* destination = dialog->findChild<QListWidget*>("destList");
            QCOMPARE(destination->count(), 2);
            destination->item(1)->setText("7777");
            QVERIFY(dialog->findChild<QRadioButton*>("ask")->isChecked());
            dialog->findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok)->click();
        });
        QStringList boxes;
        answerBoxes({QMessageBox::No, QMessageBox::Ok}, &boxes);
        actions.action("anim_import_proj")->trigger();
        QCOMPARE(sourceRows, (QStringList{"0 - Standing", "20 - Walking"}));
        QCOMPARE(boxes, (QStringList{"Animation '0' already exists, do you want to replace it?",
                                     "1 animation(s) were imported!"}));
        auto* anims = qobject_cast<CodeFile*>(a->project()->file(dir.filePath("a.air")));
        QCOMPARE(anims->document()->toPlainText(),
                 QStringLiteral("; Old\n[Begin Action 0]\n9,9, 0,0, 1\n\n; Walking\n[Begin Action 7777]\n"
                                "20,0, 0,0, 5\n\n[Begin Action 6]\n6,0, 0,0, 4\n"));
        QCOMPARE(a->animationsEditor()->page()->current(), 1);

        actions.action("editor_snd")->trigger();
        whenModal<QDialog>([](QDialog* dialog) {
            auto* list = dialog->findChild<QListWidget*>("list");
            QCOMPARE(list->item(0)->text(), QStringLiteral("0, 77"));
            list->selectAll();
            dialog->findChild<QPushButton*>("addBut")->click();
            auto* destination = dialog->findChild<QListWidget*>("destList");
            QCOMPARE(destination->item(0)->text(), QStringLiteral("0,77"));
            destination->item(1)->setText("0,0");
            dialog->findChild<QRadioButton*>("replace")->setChecked(true);
            dialog->findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok)->click();
        });
        boxes.clear();
        answerBoxes({QMessageBox::Ok}, &boxes);
        actions.action("snd_import_proj")->trigger();
        QCOMPARE(boxes, QStringList{"2 sound(s) were imported!"});
        auto* sounds = qobject_cast<SoundFile*>(a->project()->file(dir.filePath("a.snd")));
        QCOMPARE(sounds->document().count(), 2);
        QCOMPARE(sounds->document().sounds()[1].number, 77);
        QCOMPARE(a->soundsEditor()->page()->current(), 1);

        actions.action("file_close_others")->trigger();
        boxes.clear();
        answerBoxes({QMessageBox::Ok}, &boxes);
        actions.action("snd_import_proj")->trigger();
        QCOMPARE(boxes, QStringList{"You can't import from the destination project!"});

        anims->document()->setModified(false);
        sounds->undoStack()->setClean();
    }

    void exportToHtml()
    {
        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        QAction* action = m_context->actions().action("tools_export_html");
        QVERIFY(action->isEnabled());
        QTemporaryDir out;
        QString asked;
        FileDialogs::setSavePromptOverride([&](const QString& caption, const QString& path, const QString& filter) {
            asked = caption + '|' + QFileInfo(path).fileName() + '|' + filter;
            return out.filePath("page.html");
        });
        whenModal<QDialog>([](QDialog* dialog) {
            QCOMPARE(dialog->objectName(), QStringLiteral("ExpHtmlDlg"));
            QCOMPARE(dialog->findChild<QComboBox*>("lay")->currentText(), QStringLiteral("Default"));
            dialog->findChild<QLineEdit*>("mail")->setText("me@example.com");
            dialog->findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok)->click();
        });
        action->trigger();
        FileDialogs::setSavePromptOverride({});
        QCOMPARE(asked, QStringLiteral("Save As|fighter.html|HyperText Markup Language (*.html)"));
        const QString page = QString::fromUtf8(readFile(out.filePath("page.html")));
        QVERIFY(page.contains("<title>Test Fighter</title>"));
        QVERIFY(page.contains("me@example.com"));
        QVERIFY(page.contains("<img src=\"images/x.png\" alt=\"x\"/>"));
    }

    void scriptsFromTheWindow()
    {
        MainWindow window(*m_context);
        window.show();
        QMenu* tools = menu(window, "menu_tools");
        Q_EMIT tools->aboutToShow();
        QAction* quick = nullptr;
        for (QAction* a : tools->actions()) {
            if (a->text() == QStringLiteral("Quick action script"))
                quick = a;
        }
        QVERIFY(quick);
        quick->trigger();

        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        whenModal<QDialog>([](QDialog* dialog) {
            QCOMPARE(dialog->objectName(), QStringLiteral("ScriptEd"));
            auto* editor = qobject_cast<ScriptEditorDialog*>(dialog);
            QVERIFY(editor);
            editor->editor()->setPlainText("debugOutput(FF.projectCount() .. FF.currentProject().name)\n"
                                           "FF.emptyProject('mugen', MUGEN.ProjectType.Font)\n");
            editor->run();
            QCOMPARE(editor->output()->toPlainText(), QStringLiteral("1Test Fighter"));
            editor->reject();
        });
        m_context->actions().action("tools_script_editor")->trigger();
        QCOMPARE(window.projectViews().size(), qsizetype(2));
        QCOMPARE(window.currentProjectView()->project()->typeId(), QStringLiteral("font"));
    }

    void breakpoints()
    {
        MainWindow window(*m_context);
        window.show();
        ActionRegistry& actions = m_context->actions();
        QVERIFY(actions.action("breakpoint_add")->isEnabled());
        QVERIFY(!actions.action("debug_start_engine")->isEnabled());
        QVERIFY(!actions.action("debug_breakpoint")->isEnabled());

        QVERIFY(window.openProject(m_dir.filePath("fighter.def")));
        QVERIFY(actions.action("debug_start_emul")->isEnabled());
        QVERIFY(!actions.action("debug_continue")->isEnabled());
        window.switchEditor("states");
        ProjectView* view = window.currentProjectView();
        CodeEditor* editor = view->currentCodeEditor();
        QVERIFY(editor);
        QVERIFY(editor->options().breakpoints);
        const QString file = view->currentCodePage()->property("filePath").toString();

        editor->goToLine(2);
        actions.action("debug_breakpoint")->trigger();
        auto* panels = window.findChild<DebuggerPanels*>();
        QVERIFY(panels);
        QCOMPARE(panels->breakpointRows(),
                 QStringList{QStringLiteral("1|---|%1|2|0|---|0").arg(QDir::toNativeSeparators(file))});
        QVERIFY(editor->breakpointMarks().contains(1));
        QVERIFY(!editor->document()->isModified());
        Q_EMIT editor->breakpointToggled(0);
        QCOMPARE(panels->breakpointRows().size(), 2);

        whenModal<QDialog>([](QDialog* dialog) {
            QCOMPARE(dialog->objectName(), QStringLiteral("BreakpointDlg"));
            dialog->findChild<QComboBox*>("brkType")->setCurrentIndex(1);
            dialog->findChild<QLineEdit*>("brkFunction")->setText("200");
            dialog->findChild<QDialogButtonBox*>("buttonBox")->button(QDialogButtonBox::Ok)->click();
        });
        actions.action("breakpoint_add")->trigger();
        QCOMPARE(panels->breakpointRows().value(2), QStringLiteral("3|200|---|0|0|---|0"));

        QTreeView* list = window.findChild<QTreeView*>("breakpoints");
        list->setCurrentIndex(list->model()->index(0, 0));
        QVERIFY(actions.action("breakpoint_disable")->isEnabled());
        actions.action("breakpoint_disable")->trigger();
        QCOMPARE(editor->breakpointMarks().value(1), CodeEditor::BreakpointMark::Disabled);
        QVERIFY(actions.action("breakpoint_enable")->isEnabled());
        actions.action("breakpoint_remove_all")->trigger();
        QVERIFY(panels->breakpointRows().isEmpty());
        QVERIFY(editor->breakpointMarks().isEmpty());
        actions.action("debug_breakpoint")->trigger();
        QVERIFY(panels->breakpointRows().value(0).startsWith("1|"));
        actions.action("breakpoint_remove_all")->trigger();
    }

    void referenceDocumentation()
    {
        UrlRecorder recorder;
        QDesktopServices::setUrlHandler("file", &recorder, "open");
        MainWindow window(*m_context);
        m_context->actions().action("ref_docs")->trigger();
        QDesktopServices::unsetUrlHandler("file");
        QCOMPARE(recorder.urls.size(), 1);
        const QString path = recorder.urls.first().toLocalFile();
        QVERIFY2(path.endsWith("/docs/en-us/index.html"), qPrintable(path));
        QVERIFY(QFileInfo::exists(path));
        const QString text = readFile(path);
        static const QRegularExpression link(QStringLiteral("href=\"([^\"#]+\\.html)\""));
        int pages = 0;
        for (auto m = link.globalMatch(text); m.hasNext(); ++pages) {
            const QString target = QFileInfo(path).dir().filePath(m.next().captured(1));
            QVERIFY2(QFileInfo::exists(target), qPrintable(target));
        }
        QVERIFY(pages >= 10);
        // The MUGEN reference index must list every controller and trigger page (tools/gen_docs_index.py).
        const QDir reference(QFileInfo(path).dir().filePath("../../engines/mugen/docs/en-us"));
        const QString index = readFile(reference.filePath("index.html"));
        const QStringList common = QDir(reference.filePath("common")).entryList({"*.html"}, QDir::Files);
        QVERIFY(common.size() > 200);
        for (const QString& page : common)
            QVERIFY2(index.contains("\"common/" + page + "\""), qPrintable(page));
    }

    void graphicQuickFind()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("q.def"), "[Info]\nname = \"Q\"\nmugenversion = 1.0\n[Files]\nsprite = q.sff\n"
                                         "anim = q.air\nsound = q.snd\ncmd = q.cmd\ncns = q.cns\n");
        writeFile(dir.filePath("q.cmd"), "[Command]\nname = \"x\"\ncommand = x\n");
        writeFile(dir.filePath("q.cns"), "[Data]\nlife = 1000\n");
        writeFile(dir.filePath("q.air"), "; Standing Animation\n[Begin Action 0]\n0,0, 0,0, 10\n\n"
                                         "; Stand Light Punch\n[Begin Action 200]\n200,1, 0,0, 10\n");
        SpriteDocument sprites;
        Formats::Palette colors(256);
        sprites.palettes() << SpriteDocument::makePalette(1, 1, colors);
        for (const auto& [group, number] : {std::pair(0, 0), std::pair(200, 1)}) {
            SpriteEntry sprite;
            sprite.header.group = std::uint16_t(group);
            sprite.header.number = std::uint16_t(number);
            sprite.pixels =
                SpriteDocument::makePixels(Formats::Image::indexed(2, 2, std::vector<std::uint8_t>(4, 1), colors));
            sprite.palette = sprites.palettes().first();
            sprites.sprites() << sprite;
        }
        QVERIFY(sprites.toSff().save(dir.filePath("q.sff").toStdWString()).ok());
        Formats::SndDocument snd;
        for (const auto& [group, number] : {std::pair(1, 0), std::pair(5, 0)}) {
            Formats::SndSound sound;
            sound.group = group;
            sound.number = number;
            sound.data = Formats::WavFile::fromSamples(std::vector<double>(50, 0.1), 1, 22050, 16, false)->write();
            snd.sounds.push_back(sound);
        }
        QVERIFY(snd.save(dir.filePath("q.snd").toStdWString()).ok());

        MainWindow window(*m_context);
        window.show();
        QVERIFY(window.openProject(dir.filePath("q.def")));
        ActionRegistry& actions = m_context->actions();
        ProjectView* view = window.currentProjectView();
        auto find = [&](const QString& text) {
            actions.action("edit_find_replace")->trigger();
            auto* bar = window.findChild<QuickFindBar*>();
            bar->setFindText(text);
            Q_EMIT bar->findRequested();
        };
        auto nothingFound = [&](const QString& text) {
            bool asked = false;
            whenModal<QMessageBox>([&asked](QMessageBox* box) {
                asked = box->text() == QStringLiteral("Nothing found!");
                box->accept();
            });
            find(text);
            return asked;
        };
        window.switchEditor("sprites");
        find("200,1");
        QCOMPARE(view->spritesEditor()->page()->current(), 1);
        find("0,0");
        QCOMPARE(view->spritesEditor()->page()->current(), 0);
        QVERIFY(nothingFound("200"));
        QVERIFY(nothingFound("0, 0"));
        window.switchEditor("sounds");
        find("5,0");
        QCOMPARE(view->soundsEditor()->page()->current(), 1);
        QVERIFY(nothingFound("5"));
        window.switchEditor("animations");
        find("200");
        QCOMPARE(view->animationsEditor()->page()->current(), 1);
        find("standing animation");
        QCOMPARE(view->animationsEditor()->page()->current(), 0);
        QVERIFY(nothingFound("Stand"));
        window.findChild<QuickFindBar*>()->closeRequested();
        window.closeAllProjects();
    }

    void toolbarPlaces()
    {
        Config& config = m_context->config();
        const bool confirm = config.boolValue("confirm_close", true);
        config.setValue("confirm_close", false);
        config.setValue("main_toolbar", int(Qt::LeftToolBarArea));
        config.setValue("extra_toolbar", int(Qt::TopToolBarArea));
        {
            MainWindow window(*m_context);
            auto* main = window.findChild<QToolBar*>("mainToolBar");
            auto* extra = window.findChild<QToolBar*>("extraToolBar");
            QCOMPARE(window.toolBarArea(main), Qt::LeftToolBarArea);
            QCOMPARE(window.toolBarArea(extra), Qt::TopToolBarArea);
            window.addToolBar(Qt::BottomToolBarArea, extra);
            window.close();
        }
        QCOMPARE(config.intValue("extra_toolbar", 0), int(Qt::BottomToolBarArea));
        QCOMPARE(config.intValue("main_toolbar", 0), int(Qt::LeftToolBarArea));
        config.setValue("main_toolbar", int(Qt::TopToolBarArea));
        config.setValue("extra_toolbar", int(Qt::TopToolBarArea));
        config.setValue("toolbar_break", true);
        config.setValue("toolbar_first", true);
        config.setValue("confirm_close", confirm);
    }

    void emulatorDebugging()
    {
        // A character in an engine folder. Its -1 state counts up var(0) and line 4 is the trigger.
        QTemporaryDir engine;
        QVERIFY(engine.isValid());
        auto write = [&engine](const QString& name, const QByteArray& text) {
            QDir().mkpath(QFileInfo(engine.filePath(name)).absolutePath());
            writeFile(engine.filePath(name), text);
        };
        write("data/common1.cns", "[Statedef 5900]\ntype = S\n[State 5900]\ntype = ChangeState\ntrigger1 = 1\n"
                                  "value = 0\n[Statedef 0]\ntype = S\nphysics = S\nanim = 0\nctrl = 1\n"
                                  "[State 0]\ntype = Null\ntrigger1 = 1\n");
        write("data/fight.def", "[Round]\nmatch.wins = 1\nstart.waittime = 3\nctrl.time = 3\n");
        write("data/mugen.cfg", "[Options]\ntime = 5\n");
        write("stages/stage0.def", "[StageInfo]\nzoffset = 200\n[Camera]\nboundleft = -100\nboundright = 100\n"
                                   "[PlayerInfo]\np1startx = -50\np2startx = 50\n[BGdef]\nspr = stage0.sff\n");
        SpriteDocument sprites;
        Formats::Palette colors(256);
        colors[1] = Formats::Rgba{200, 100, 50, 255};
        sprites.palettes() << SpriteDocument::makePalette(1, 1, colors);
        SpriteEntry sprite;
        sprite.header.group = 0;
        sprite.header.number = 0;
        sprite.header.axisX = 4;
        sprite.header.axisY = 8;
        sprite.pixels =
            SpriteDocument::makePixels(Formats::Image::indexed(8, 8, std::vector<std::uint8_t>(64, 1), colors));
        sprite.palette = sprites.palettes().first();
        sprites.sprites() << sprite;
        QDir().mkpath(engine.filePath("chars/dbg"));
        QVERIFY(sprites.toSff().save(engine.filePath("chars/dbg/dbg.sff").toStdWString()).ok());
        QVERIFY(sprites.toSff().save(engine.filePath("stages/stage0.sff").toStdWString()).ok());
        write("chars/dbg/dbg.air", "[Begin Action 0]\n0,0, 0,0, -1\n");
        write("chars/dbg/dbg.cns", "[Data]\nlife = 1000\n");
        write("chars/dbg/dbg.cmd", "[Statedef -1]\n[State -1, count]\ntype = VarAdd\ntrigger1 = 1\nv = 0\nvalue = 1\n");
        write("chars/dbg/dbg.def", "[Info]\nname = \"Debugged\"\n[Files]\nsprite = dbg.sff\nanim = dbg.air\n"
                                   "cns = dbg.cns\nst = dbg.cns\ncmd = dbg.cmd\nstcommon = common1.cns\n");
        const QString cmd = QDir::cleanPath(engine.filePath("chars/dbg/dbg.cmd"));

        MainWindow window(*m_context);
        window.show();
        ActionRegistry& actions = m_context->actions();
        QVERIFY(window.openProject(engine.filePath("chars/dbg/dbg.def")));
        ProjectView* view = window.currentProjectView();
        EngineWorkspace* debugger = view->debugWorkspace();
        QVERIFY(debugger);
        QVERIFY(actions.action("debug_start_emul")->isEnabled());
        QVERIFY(!actions.action("debug_interrupt")->isEnabled());
        auto* breakpoints = window.findChild<Debug::BreakpointList*>();
        QVERIFY(breakpoints);
        breakpoints->toggle(cmd, 4);

        QStringList failures;
        auto check = [&failures](bool ok, const char* what) {
            if (!ok)
                failures << QString::fromLatin1(what);
        };
        int phase = 0;
        QTimer driver;
        driver.setInterval(5);
        connect(&driver, &QTimer::timeout, this, [&] {
            if (phase != 0 || debugger->debugState() != Debug::SessionState::Interrupted)
                return;
            phase = 1;
            CodeEditor* editor = view->currentCodeEditor();
            check(editor && editor->currentDebugLine() == 3, "current line marked");
            check(view->currentEditor() == QLatin1String("commands"), "the file's editor shown");
            check(actions.action("debug_continue")->isEnabled(), "continue enabled");
            check(actions.action("debug_step_into")->isEnabled(), "step enabled");
            check(!actions.action("debug_interrupt")->isEnabled(), "interrupt disabled");
            auto* variables = view->debugPanel()->findChild<QTreeView*>("debug_variables");
            check(variables && variables->model() && variables->model()->rowCount() >= 3, "variables listed");
            check(variables && variables->isVisible(), "debug panel shown");
            QTreeView* stack = window.findChild<QTreeView*>("callStack");
            check(stack && stack->model() && stack->model()->rowCount() == 2, "call stack");
            check(editor && editor->breakpointMarks().value(3) == CodeEditor::BreakpointMark::Active, "bound");
            if (variables && variables->model()) {
                const QModelIndexList found =
                    variables->model()->match(variables->model()->index(0, 0), Qt::DisplayRole, "var(0)", 1,
                                              Qt::MatchExactly | Qt::MatchRecursive);
                check(!found.isEmpty(), "var(0) found");
                if (!found.isEmpty())
                    variables->setCurrentIndex(found.first());
                actions.action("debug_data_watch1")->trigger();
                QTreeView* watch = window.findChild<QTreeView*>("watch1");
                check(watch && watch->model() && watch->model()->rowCount() == 1, "watched");
            }
            breakpoints->removeAll();
            actions.action("debug_continue")->trigger();
            phase = 2;
        });
        driver.start();
        actions.action("debug_start_emul")->trigger();
        QCOMPARE(view->currentEditor(), view->debugEditor());
        QTRY_COMPARE_WITH_TIMEOUT(phase, 2, 10000);
        driver.stop();
        QVERIFY2(failures.isEmpty(), qPrintable(failures.join(", ")));
        QTRY_COMPARE(debugger->debugState(), Debug::SessionState::Running);
        QVERIFY(actions.action("debug_interrupt")->isEnabled());
        QCOMPARE(view->currentCodeEditor() ? view->currentCodeEditor()->currentDebugLine() : -1, -1);

        actions.action("debug_stop")->trigger();
        QCOMPARE(debugger->debugState(), Debug::SessionState::None);
        QVERIFY(actions.action("debug_start_emul")->isEnabled());
        QVERIFY(!actions.action("debug_stop")->isEnabled());
        QVERIFY(!view->isDebugging());
        QTreeView* watch = window.findChild<QTreeView*>("watch1");
        QCOMPARE(watch->model()->index(0, 1).data().toString(), tr("N/A"));
        actions.action("watch_remove_all")->trigger();
        QCOMPARE(watch->model()->rowCount(), 0);
        window.closeAllProjects();
    }

    void startOnEngine()
    {
        // The fake engine stands in for WinMUGEN. It keeps running, its imports look like WinMUGEN's
        // and its memory follows the shipped address map.
        QTemporaryDir engineDir;
#ifdef Q_OS_WIN
        const QString suffix = QStringLiteral(".exe");
#else
        const QString suffix;
#endif
        const QString exe = engineDir.filePath("mugen" + suffix);
        QVERIFY(QFile::copy(QCoreApplication::applicationDirPath() + "/fake_mugen" + suffix, exe));
        QDir().mkpath(engineDir.filePath("chars/kfm"));
        writeFile(engineDir.filePath("chars/kfm/kfm.def"), "[Files]\ncns = kfm.cns\n");
        qputenv("OFS_FAKE_ENGINE_WAIT_MS", "60000");
        const QList<Mugen::DebugAddressMap> maps =
            Mugen::DebugAddressMap::load(Paths::dataDir() + "/engines/mugen/debug.xml");
        QCOMPARE(maps.size(), 3);
        QCOMPARE(maps.front().version(), QStringLiteral("winbeta"));
        constexpr std::uint32_t P1 = 0x03000000;
        constexpr std::uint32_t P2 = 0x03100000;
        auto memory = std::make_shared<Test::FakeEngineMemory>(maps.front());
        memory->addPlayer(0, P1, 32, "Debugged");
        memory->addPlayer(1, P2, 33, "Kung Fu Man");
        Debug::setImportReader([](const QString&) { return QStringList{"KERNEL32.DLL", "alleg40.dll"}; });
        Debug::ProcessMemory::setOpener([memory](qint64, QString*) -> std::unique_ptr<Debug::ProcessMemory> {
            return std::make_unique<Test::SharedImageMemory>(memory->sharedImage());
        });

        QTemporaryDir projectDir;
        writeFile(projectDir.filePath("dbg.def"), "[Info]\nname = \"Debugged\"\n[Files]\ncns = dbg.cns\n"
                                                  "st = dbg.cns\nsprite = dbg.sff\nanim = dbg.air\n");
        writeFile(projectDir.filePath("dbg.air"), "[Begin Action 0]\n0,0, 0,0, -1\n");
        writeFile(projectDir.filePath("dbg.cns"), "[Data]\nlife = 1000\n\n[Statedef 0]\ntype = S\n"
                                                  "[State 0, 1]\ntype = Null\ntrigger1 = 1\n\n"
                                                  "[Statedef 200]\ntype = S\n[State 200, 1]\ntype = Null\n"
                                                  "trigger1 = 1\n");
        const QString states = QDir::cleanPath(projectDir.filePath("dbg.cns"));

        MainWindow window(*m_context);
        window.show();
        ActionRegistry& actions = m_context->actions();
        QVERIFY(window.openProject(projectDir.filePath("dbg.def")));
        Config& engineConfig = m_context->engineConfig("mugen");
        RunConfiguration::save(engineConfig, {{"WinMUGEN", QDir::toNativeSeparators(exe), "", "%0 kfm"}});
        ProjectView* view = window.currentProjectView();
        EngineDebugSession* session = view->engineDebugSession();
        QVERIFY(session);
        QVERIFY(actions.action("debug_start_engine")->isEnabled());
        auto* breakpoints = window.findChild<Debug::BreakpointList*>();
        QVERIFY(breakpoints);
        breakpoints->toggle(states, 12); // [State 200, 1]

        actions.action("debug_start_engine")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::Running);
        QVERIFY(QFileInfo::exists(engineDir.filePath("chars/ofs_0/ofs_0.def")));
        QVERIFY(view->isDebugging());
        QVERIFY(!actions.action("debug_start_engine")->isEnabled());
        QVERIFY(!actions.action("debug_start_emul")->isEnabled());
        QVERIFY(actions.action("debug_interrupt")->isEnabled());
        QVERIFY(actions.action("debug_stop")->isEnabled());
        QVERIFY(!actions.action("debug_continue")->isEnabled());
        auto* variables = view->debugPanel()->findChild<QTreeView*>("debug_variables");
        QVERIFY(variables);
        QTRY_VERIFY(variables->model() && variables->model()->rowCount() == 3);
        QCOMPARE(variables->model()->index(0, 0).data().toString(), QStringLiteral("Game"));
        QCOMPARE(variables->model()->index(1, 0).data().toString(), QStringLiteral("P1: Debugged (32)"));
        QCOMPARE(variables->model()->index(2, 0).data().toString(), QStringLiteral("P2: Kung Fu Man (33)"));

        actions.action("debug_interrupt")->trigger();
        QCOMPARE(memory->global("pause"), 1);
        QCOMPARE(session->debugState(), Debug::SessionState::Interrupted);
        QVERIFY(actions.action("debug_continue")->isEnabled());
        QVERIFY(actions.action("debug_step_frame")->isEnabled());
        // The engine does not report the line it runs, so there is no stepping by line.
        QVERIFY(!actions.action("debug_step_over")->isEnabled());
        QVERIFY(!actions.action("debug_step_into")->isEnabled());
        QVERIFY(!actions.action("debug_step_out")->isEnabled());
        CodeEditor* editor = view->currentCodeEditor();
        QVERIFY(editor);
        QCOMPARE(editor->currentDebugLine(), 3); // [Statedef 0]
        QTreeView* stack = window.findChild<QTreeView*>("callStack");
        QVERIFY(stack && stack->model());
        QCOMPARE(stack->model()->rowCount(), 1);
        QCOMPARE(stack->model()->index(0, 1).data().toString(), QStringLiteral("P1: Debugged (32): [Statedef 0]"));

        memory->playLoop({P1, P2});
        const int time = memory->global("game_time");
        actions.action("debug_step_frame")->trigger();
        QCOMPARE(memory->global("game_time"), time + 1);
        QCOMPARE(memory->global("pause"), 1);
        QCOMPARE(session->debugState(), Debug::SessionState::Interrupted);
        memory->image().onRead = nullptr;

        actions.action("debug_continue")->trigger();
        QCOMPARE(memory->global("pause"), 0);
        QCOMPARE(session->debugState(), Debug::SessionState::Running);
        QCOMPARE(view->currentCodeEditor()->currentDebugLine(), -1);
        memory->changeState(P1, 200);
        QTRY_COMPARE(session->debugState(), Debug::SessionState::Interrupted);
        QCOMPARE(memory->global("pause"), 1);
        editor = view->currentCodeEditor();
        QCOMPARE(editor->currentDebugLine(), 9); // [Statedef 200]
        QCOMPARE(editor->breakpointMarks().value(11), CodeEditor::BreakpointMark::Active);

        auto* output = window.findChild<QTextEdit*>("engineOutput");
        QVERIFY(output);
        output->clear();
        actions.action("debug_stop")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::None);
        QVERIFY(!view->isDebugging());
        QVERIFY(!QFileInfo::exists(engineDir.filePath("chars/ofs_0")));
        QVERIFY(actions.action("debug_start_engine")->isEnabled());
        QCOMPARE(editor->currentDebugLine(), -1);
        // The log comes when the process ends, which can be late on a busy machine.
        QTRY_VERIFY2(output->toPlainText().contains("Arguments: ofs_0 kfm"), qPrintable(output->toPlainText()));

        // A new engine starts unpaused.
        breakpoints->removeAll();
        memory->setGlobal("pause", 0);
        actions.action("debug_start_engine")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::Running);
        actions.action("debug_restart")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::Running);
        QVERIFY(QFileInfo::exists(engineDir.filePath("chars/ofs_0/ofs_0.def")));
        actions.action("debug_stop")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::None);
        QVERIFY(!QFileInfo::exists(engineDir.filePath("chars/ofs_0")));

        Debug::setImportReader([](const QString&) { return QStringList{"sdl.dll"}; });
        QString message;
        QTimer::singleShot(0, this, [&message] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            message = box->windowTitle() + "|" + box->text();
            box->accept();
        });
        actions.action("debug_start_engine")->trigger();
        QCOMPARE(message, boxTitle("Start on Engine") + "|The debugger does not support this engine.");
        QCOMPARE(session->debugState(), Debug::SessionState::None);
        QVERIFY(!QFileInfo::exists(engineDir.filePath("chars/ofs_0")));

        Debug::setImportReader({});
        Debug::ProcessMemory::setOpener({});
        qunsetenv("OFS_FAKE_ENGINE_WAIT_MS");
        RunConfiguration::save(engineConfig, {});
        window.closeAllProjects();
    }

    void startOnIkemen()
    {
        // Named Ikemen_GO, the fake engine does what OFS's Lua mod does in Ikemen GO.
        QTemporaryDir engineDir;
#ifdef Q_OS_WIN
        const QString suffix = QStringLiteral(".exe");
#else
        const QString suffix;
#endif
        const QString exe = engineDir.filePath("Ikemen_GO" + suffix);
        QVERIFY(QFile::copy(QCoreApplication::applicationDirPath() + "/fake_mugen" + suffix, exe));
        QDir().mkpath(engineDir.filePath("chars/kfm"));
        writeFile(engineDir.filePath("chars/kfm/kfm.def"), "[Files]\ncns = kfm.cns\n");
        qputenv("OFS_FAKE_ENGINE_WAIT_MS", "60000");
        QTemporaryDir projectDir;
        writeFile(projectDir.filePath("dbg.def"), "[Info]\nname = \"Debugged\"\n[Files]\ncns = dbg.cns\n"
                                                  "st = dbg.cns\nsprite = dbg.sff\nanim = dbg.air\n");
        writeFile(projectDir.filePath("dbg.air"), "[Begin Action 0]\n0,0, 0,0, -1\n");
        writeFile(projectDir.filePath("dbg.cns"), "[Data]\nlife = 1000\n\n[Statedef 0]\ntype = S\n"
                                                  "[State 0, 1]\ntype = Null\ntrigger1 = 1\n\n"
                                                  "[Statedef 200]\ntype = S\n[State 200, 1]\ntype = Null\n"
                                                  "trigger1 = 1\n");
        const QString states = QDir::cleanPath(projectDir.filePath("dbg.cns"));

        MainWindow window(*m_context);
        window.show();
        ActionRegistry& actions = m_context->actions();
        QVERIFY(window.openProject(projectDir.filePath("dbg.def")));
        Config& engineConfig = m_context->engineConfig("mugen");
        RunConfiguration::save(engineConfig, {{"Ikemen GO", QDir::toNativeSeparators(exe), "", "-p1 %0 -p2 kfm"}});
        ProjectView* view = window.currentProjectView();
        EngineDebugSession* session = view->engineDebugSession();
        QVERIFY(session);
        auto value = [session](const char* path) {
            const std::optional<Debug::Variable> v = session->debugVariable(QLatin1String(path));
            return v ? v->value : QString();
        };
        auto* breakpoints = window.findChild<Debug::BreakpointList*>();
        QVERIFY(breakpoints);
        breakpoints->toggle(states, 12); // [State 200, 1]

        actions.action("debug_start_engine")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::Running);
        const QString mod = engineDir.filePath("external/mods/ofs_debug.lua");
        QVERIFY(QFileInfo::exists(mod));
        QVERIFY(QFileInfo::exists(engineDir.filePath("chars/ofs_0/ofs_0.def")));
        // The session and the mod talk through files in the folder after -ofsdebug.
        // The quick match waits for the mods with -loadmotif.
        const QStringList arguments = session->launch().arguments;
        QCOMPARE(arguments.mid(0, 4), (QStringList{"-p1", "ofs_0", "-p2", "kfm"}));
        QCOMPARE(arguments.value(4), QStringLiteral("-loadmotif"));
        QCOMPARE(arguments.value(5), QStringLiteral("-ofsdebug"));
        const QString exchange = arguments.value(6);
        QVERIFY(QFileInfo::exists(exchange + "/commands.txt"));

        // P1 comes into [Statedef 200] on frame 10.
        QTRY_COMPARE(session->debugState(), Debug::SessionState::Interrupted);
        CodeEditor* editor = view->currentCodeEditor();
        QVERIFY(editor);
        QCOMPARE(editor->currentDebugLine(), 9); // [Statedef 200]
        QCOMPARE(value("56.stateno"), QStringLiteral("200"));
        QCOMPARE(value("game.pause"), QStringLiteral("1"));
        auto* variables = view->debugPanel()->findChild<QTreeView*>("debug_variables");
        QVERIFY(variables);
        QTRY_VERIFY(variables->model() && variables->model()->rowCount() == 3);
        QCOMPARE(variables->model()->index(1, 0).data().toString(), QStringLiteral("P1: Debugged (56)"));
        QCOMPARE(variables->model()->index(2, 0).data().toString(), QStringLiteral("P2: Kung Fu Man (57)"));
        QVERIFY(actions.action("debug_step_frame")->isEnabled());
        QVERIFY(!actions.action("debug_step_over")->isEnabled());

        const int time = value("game.time").toInt();
        actions.action("debug_step_frame")->trigger();
        QTRY_COMPARE(value("game.time").toInt(), time + 1);
        QCOMPARE(session->debugState(), Debug::SessionState::Interrupted);

        breakpoints->removeAll();
        actions.action("debug_continue")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::Running);
        QCOMPARE(view->currentCodeEditor()->currentDebugLine(), -1);
        QTRY_VERIFY(value("game.time").toInt() > time + 3);
        actions.action("debug_interrupt")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::Interrupted);
        QTRY_COMPARE(value("game.pause"), QStringLiteral("1"));
        const QString pausedAt = value("game.time");
        QTest::qWait(300);
        QCOMPARE(value("game.time"), pausedAt);

        actions.action("debug_stop")->trigger();
        QCOMPARE(session->debugState(), Debug::SessionState::None);
        QVERIFY(!QFileInfo::exists(mod));
        QVERIFY(!QFileInfo::exists(exchange));
        QVERIFY(!QFileInfo::exists(engineDir.filePath("chars/ofs_0")));
        qunsetenv("OFS_FAKE_ENGINE_WAIT_MS");
        RunConfiguration::save(engineConfig, {});
        window.closeAllProjects();
    }

private:
    AppContext* m_context = nullptr;
    QTemporaryDir m_dir;
};

QTEST_MAIN(MainWindowTest)
#include "MainWindowTest.moc"
