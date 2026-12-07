#include "shell/MainWindow.h"

#include "core/GameTime.h"
#include "core/Version.h"
#include "core/actions/ActionRegistry.h"
#include "core/actions/MenuSpec.h"
#include "core/anims/AirEdits.h"
#include "core/app/AppContext.h"
#include "core/app/Messages.h"
#include "core/app/Paths.h"
#include "core/app/TaskList.h"
#include "core/code/CodeEditor.h"
#include "core/code/Snippet.h"
#include "core/code/Suggestions.h"
#include "core/code/TextSearch.h"
#include "core/debug/Breakpoints.h"
#include "core/editors/EditorInfo.h"
#include "core/engine/Engine.h"
#include "core/engine/EngineDebugSession.h"
#include "core/engine/EngineManager.h"
#include "core/engine/EngineWorkspace.h"
#include "core/engine/RunConfiguration.h"
#include "core/preset/PresetBuilder.h"
#include "core/preset/PresetEngine.h"
#include "core/project/Archives.h"
#include "core/project/Project.h"
#include "core/project/ProjectBackup.h"
#include "core/project/ProjectFile.h"
#include "core/project/ProjectWatcher.h"
#include "core/project/ZipArchive.h"
#include "core/script/ScriptFolders.h"
#include "core/script/ScriptHost.h"
#include "core/settings/Config.h"
#include "core/settings/History.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/SpriteFile.h"
#include "core/text/Encodings.h"
#include "core/theme/ThemeManager.h"
#include "core/widgets/GraphicsView.h"
#include "core/widgets/ImageCanvas.h"
#include "core/widgets/RenderSurface.h"
#include "core/widgets/WaveformView.h"
#include "shell/AdvancedPaletteEditor.h"
#include "shell/AdvancedSearchPanel.h"
#include "shell/AnimationPage.h"
#include "shell/AnimationsEditor.h"
#include "shell/BackgroundsEditor.h"
#include "shell/BackgroundsPage.h"
#include "shell/BottomDock.h"
#include "shell/BusyWindow.h"
#include "shell/CodeNavigator.h"
#include "shell/CodePage.h"
#include "shell/ControllerTemplatesWidget.h"
#include "shell/DebugView.h"
#include "shell/DebuggerPanels.h"
#include "shell/FileDialogs.h"
#include "shell/ImageEditor.h"
#include "shell/MainWindowParts.h"
#include "shell/MenuBuilder.h"
#include "shell/PalettesPanel.h"
#include "shell/ProjectView.h"
#include "shell/QuickFindBar.h"
#include "shell/QuickPicker.h"
#include "shell/SaveChecks.h"
#include "shell/SoundPage.h"
#include "shell/SoundsEditor.h"
#include "shell/SpritePage.h"
#include "shell/SpritesEditor.h"
#include "shell/StatusBar.h"
#include "shell/TaskbarTabs.h"
#include "shell/UpdateChecker.h"
#include "shell/UpdatePrompt.h"
#include "shell/WelcomePage.h"
#include "shell/dialogs/AboutDialog.h"
#include "shell/dialogs/BreakpointDialog.h"
#include "shell/dialogs/CalculatorDialog.h"
#include "shell/dialogs/ClipboardContainer.h"
#include "shell/dialogs/OptimizeProjectDialog.h"
#include "shell/dialogs/OptionsDialog.h"
#include "shell/dialogs/ProjectDialogs.h"
#include "shell/dialogs/RunChooserDialog.h"
#include "shell/dialogs/RunPlayersDialog.h"
#include "shell/dialogs/ScriptEditorDialog.h"
#include "shell/dialogs/SnippetEditorDialog.h"
#include "shell/dialogs/SnippetFieldsDialog.h"
#include "shell/dialogs/StateControllerDialog.h"
#include "shell/dialogs/VariableLogDialog.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHelpEvent>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QScreen>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QToolTip>
#include <QTreeView>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>
#include <optional>

namespace OFS {

using namespace MainWindowParts;

void MainWindow::connectActions()
{
    ActionRegistry& actions = m_context.actions();
    Config& config = m_context.config();
    auto on = [&actions, this](const char* id, auto slot) {
        if (QAction* a = actions.action(QString::fromLatin1(id)))
            connect(a, &QAction::triggered, this, slot);
    };

    on("file_new", [this] { newProject(); });
    on("file_open", [this] { openProjectDialog(); });
    on("file_open_archive", [this] { openArchiveDialog(); });
    on("file_open_single", [this] { openSingleFileDialog(); });
    on("file_saveas", [this] { saveProjectAs(); });
    on("file_backup", [this] { createBackup(); });
    on("file_load_backup", [this] { loadBackup(); });
    on("file_close", [this] { closeCurrentProject(); });
    on("file_close_all", [this] { closeAllProjects(); });
    on("file_close_others", [this] { closeOtherProjects(); });
    on("file_welcome", [this] { showWelcomeTab(); });
    on("file_exit", [this] { close(); });

    struct Toggle
    {
        const char* action;
        const char* key;
        bool fallback;
    };
    const Toggle toggles[] = {
        {"view_left_panel", "show_left_panel", true},       {"view_right_panel", "show_right_panel", true},
        {"view_organizer", "show_organizer", false},        {"view_actions", "show_action_list", false},
        {"view_code_bar", "show_code_bar", true},           {"view_rulers", "show_rulers", true},
        {"view_guide_lines", "show_guides", false},         {"view_attack_box", "show_attack_box", true},
        {"view_collision_box", "show_collision_box", true}, {"view_main_cross", "show_cross1", true},
        {"view_secondary_cross", "show_cross2", true},      {"view_extra_cross", "show_cross3", false},
        {"spr_frame_spr", "switch_frame_spr", true},
    };
    for (const Toggle& t : toggles) {
        QAction* a = actions.action(QString::fromLatin1(t.action));
        if (!a)
            continue;
        a->setChecked(config.boolValue(QString::fromLatin1(t.key), t.fallback));
        const QString key = QString::fromLatin1(t.key);
        connect(a, &QAction::toggled, this, [this, key](bool checked) {
            m_context.config().setValue(key, checked);
            for (ProjectView* view : projectViews()) {
                view->setLeftPanelVisible(m_context.config().boolValue(QStringLiteral("show_left_panel"), true));
                view->setRightPanelVisible(m_context.config().boolValue(QStringLiteral("show_right_panel"), true));
                view->setOrganizerVisible(m_context.config().boolValue(QStringLiteral("show_organizer"), false));
            }
            m_actionListDock->setVisible(m_context.config().boolValue(QStringLiteral("show_action_list"), false));
            for (ProjectView* view : projectViews())
                view->reconfigureEditors();
        });
    }

    if (QAction* a = actions.action(QStringLiteral("spr_frame_spr"))) {
        connect(a, &QAction::toggled, this, [this](bool on) {
            ProjectView* view = currentProjectView();
            if (on && view && view->currentEditor() == EditorId::Sprites)
                view->showFrameSprite();
        });
    }

    const struct
    {
        const char* action;
        int page;
    } panels[] = {{"view_issues", BottomDock::Issues},
                  {"view_advanced_search", BottomDock::AdvancedSearch},
                  {"view_engine_output", BottomDock::EngineOutput},
                  {"view_debugger", BottomDock::Debugger},
                  {"view_watch", BottomDock::Watch}};
    for (const auto& p : panels) {
        const int page = p.page;
        on(p.action, [this, page] { m_dock->showPage(page); });
    }

    for (Engine* engine : m_context.engines().engines()) {
        for (const EditorInfo& info : engine->editors()) {
            QAction* a = actions.action(info.switchAction);
            if (!a)
                continue;
            m_editorGroup->addAction(a);
            const QString id = info.id;
            connect(a, &QAction::triggered, this, [this, id] { switchEditor(id); });
        }
    }

    on("tools_options", [this] { showOptionsAt(OptionsDialog::GeneralTab); });
    on("tools_pal_editor", [this] {
        ProjectView* view = currentProjectView();
        SpritesEditor* sprites = view ? view->spritesEditor() : nullptr;
        SpritePage* page = sprites ? sprites->page() : nullptr;
        AdvancedPaletteEditor editor(m_context, page ? page->file() : nullptr, page ? page->current() : -1,
                                     page ? page->currentPalette() : -1, this);
        editor.exec();
    });
    on("tools_script_editor", [this] { showScriptEditor(); });
    on("tools_optimize", [this] {
        ProjectView* view = currentProjectView();
        if (!view)
            return;
        // Beside the editors, so a double click can show an item while the list stays open.
        auto* dialog = new OptimizeProjectDialog(view, m_context, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
        dialog->refresh();
    });
    on("debug_breakpoint", [this] {
        ProjectView* view = currentProjectView();
        CodeEditor* editor = view ? view->currentCodeEditor() : nullptr;
        CodePage* page = view ? view->currentCodePage() : nullptr;
        if (editor && page)
            m_breakpoints->toggle(page->property("filePath").toString(), editor->cursorLine());
    });
    on("breakpoint_add", [this] { editBreakpoint(0); });
    on("debug_start_emul", [this] {
        ProjectView* view = currentProjectView();
        if (!view || view->debugEditor().isEmpty())
            return;
        view->setCurrentEditor(view->debugEditor());
        if (EngineWorkspace* debugger = view->debugWorkspace())
            debugger->perform(QStringLiteral("debug_start_emul"));
    });
    on("debug_start_engine", [this] { startOnEngine(); });
    for (const char* id : {"debug_interrupt", "debug_continue", "debug_start", "debug_stop", "debug_restart",
                           "debug_step_over", "debug_step_into", "debug_step_out", "debug_step_frame"}) {
        const QString action = QString::fromLatin1(id);
        on(id, [this, action] {
            ProjectView* view = currentProjectView();
            if (Debug::Target* debugger = view ? view->debugTarget() : nullptr)
                debugger->perform(action);
        });
    }
    on("debug_data_breakpoint", [this] { addDataBreakpoint(); });
    on("debug_data_watch1", [this] { addWatch(0); });
    on("debug_data_watch2", [this] { addWatch(1); });
    on("watch_remove", [this] { removeWatch(false); });
    on("watch_remove_all", [this] { removeWatch(true); });
    on("breakpoint_edit", [this] {
        if (const int number = m_debugPanels->selectedBreakpoint())
            editBreakpoint(number);
    });
    on("breakpoint_enable", [this] { m_breakpoints->setEnabled(m_debugPanels->selectedBreakpoint(), true); });
    on("breakpoint_disable", [this] { m_breakpoints->setEnabled(m_debugPanels->selectedBreakpoint(), false); });
    on("breakpoint_remove", [this] { m_breakpoints->remove(m_debugPanels->selectedBreakpoint()); });
    on("breakpoint_remove_all", [this] { m_breakpoints->removeAll(); });
    on("help_about", [this] { AboutDialog::showAbout(this); });
    on("file_run", [this] { runInEngine(); });
    on("view_calculator", [this] { CalculatorDialog::showCalculator(this); });
    on("view_clipboard", [this] { ClipboardContainer::showClipboard(this); });
    on("ref_docs", [this] {
        const QString docs = Paths::dataDir() + QStringLiteral("/docs/");
        QString index =
            docs + m_context.config().value(QStringLiteral("language")).toLower() + QStringLiteral("/index.html");
        if (!QFileInfo::exists(index))
            index = docs + QStringLiteral("en-us/index.html");
        QDesktopServices::openUrl(QUrl::fromLocalFile(index));
    });
    m_updates = new UpdateChecker(this);
    on("check_updates", [this] { m_updates->check(true); });
    connect(m_updates, &UpdateChecker::updateAvailable, this,
            [this](const QString& version, const QString& url, const QString&) {
                offerUpdate(this, m_updates->assets(), version, url, [this] { return close(); });
            });
    if (Updater::installKind() == Updater::Kind::Portable)
        Updater::removeLeftovers(QCoreApplication::applicationDirPath());
    connect(m_updates, &UpdateChecker::upToDate, this,
            [this] { QMessageBox::information(this, tr("Check updates"), tr("You are using the latest version.")); });
    connect(m_updates, &UpdateChecker::failed, this, [this](const QString& message) {
        QMessageBox::warning(this, tr("Check updates"), tr("Could not check for updates: %1").arg(message));
    });
    if (config.boolValue(QStringLiteral("auto_update"), true))
        m_updates->check(false);
    connect(m_welcome, &WelcomePage::getStartedRequested, actions.action(QStringLiteral("ref_docs")),
            &QAction::trigger);
    connectEditActions();
}

} // namespace OFS
