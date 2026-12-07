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

void MainWindow::refreshForCurrent()
{
    updateTaskbarTabs();
    ProjectView* view = currentProjectView();
    m_projectTabs->setVisible(m_projectTabs->count() > 0);
    if (view) {
        m_stack->setCurrentWidget(view);
        view->adoptBottomDock(m_dock);
        view->adoptQuickFind(m_quickFind);
        m_quickFind->setVisible(m_context.config().boolValue(QStringLiteral("show_quicksearch")));
        m_context.actions().setActiveEditorScope(view->currentEditorInfo().scope());
        if (QAction* a = m_context.actions().action(view->currentEditorInfo().switchAction))
            a->setChecked(true);
    } else {
        m_stack->setCurrentWidget(m_welcome);
        m_context.actions().setActiveEditorScope(QString());
    }
    for (QMenu* menu : std::as_const(m_engineMenus)) {
        const bool visible = view && !menu->property("hiddenMenu").toBool() &&
                             menu->property("engine").toString() == view->engine()->name();
        menu->menuAction()->setVisible(visible);
    }
    refreshToolBars();
    refreshActionStates();
    refreshTitle();
    refreshStatusBar();
    refreshActionList();
}

void MainWindow::refreshToolBars()
{
    if (!m_mainBar)
        return;
    ProjectView* view = currentProjectView();
    PresetBuilder builder(m_context.controls(), m_context.actions());

    builder.buildToolBar(m_preset.toolBars.value(view ? QStringLiteral("main") : QStringLiteral("start")), m_mainBar);
    if (m_mainBar->iconSize().width() <= 0)
        m_mainBar->setIconSize(QSize(32, 32));

    for (Engine* engine : m_context.engines().engines()) {
        for (const EditorInfo& info : engine->editors()) {
            if (QAction* a = m_context.actions().action(info.switchAction))
                a->setVisible(view && view->engine() == engine && view->editorIds().contains(info.id));
        }
    }

    if (!view) {
        m_extraBar->hide();
        return;
    }
    const EditorInfo info = view->currentEditorInfo();
    Preset::ToolBar extra = m_preset.toolBars.value(QStringLiteral("extra"));
    extra.name = QStringLiteral("extra");
    for (const QString& name : {workspaceToolBarName(info.workspace), info.id}) {
        const auto it = m_preset.toolBars.constFind(name);
        if (it != m_preset.toolBars.cend())
            extra.actions += it->actions;
    }
    builder.buildToolBar(extra, m_extraBar);
    m_extraBar->setIconSize(QSize(22, 22));
    m_extraBar->setVisible(!extra.actions.isEmpty());
}

void MainWindow::refreshActionStates()
{
    ActionRegistry& actions = m_context.actions();
    ProjectView* view = currentProjectView();
    const bool project = view != nullptr;
    const bool code = project && view->currentEditorInfo().workspace == WorkspaceType::Code;
    auto enable = [&actions](const QString& id, bool on) {
        if (QAction* a = actions.action(id))
            a->setEnabled(on);
    };
    auto enableAll = [&](std::initializer_list<const char*> ids, bool on) {
        for (const char* id : ids)
            enable(QString::fromLatin1(id), on);
    };

    enableAll({"file_save",          "file_saveas",       "file_close",       "file_close_all",
               "file_close_others",  "file_backup",       "file_load_backup", "file_run",
               "edit_undo",          "edit_redo",         "edit_cut",         "edit_copy",
               "edit_paste",         "edit_find_replace", "view_issues",      "view_advanced_search",
               "view_engine_output", "view_debugger",     "view_watch",       "debug_start_emul",
               "debug_breakpoint",   "editor_new",        "editor_open",      "editor_save",
               "editor_saveas",      "tools_export_html"},
              project);
    Debug::Target* debugger = view ? view->debugTarget() : nullptr;
    const Debug::SessionState session = debugger ? debugger->debugState() : Debug::SessionState::None;
    const bool interrupted = session == Debug::SessionState::Interrupted;
    enable(QStringLiteral("debug_start_emul"), view && view->debugWorkspace() && session == Debug::SessionState::None);
    enable(QStringLiteral("debug_start_engine"),
           view && view->engineDebugSession() && session == Debug::SessionState::None);
    enable(QStringLiteral("debug_interrupt"), session == Debug::SessionState::Running);
    enableAll({"debug_continue", "debug_start", "debug_step_frame"}, interrupted);
    enableAll({"debug_step_over", "debug_step_into", "debug_step_out"}, interrupted && debugger->stepsByLine());
    enableAll({"debug_stop", "debug_restart", "debug_data_breakpoint", "debug_data_watch1", "debug_data_watch2"},
              session != Debug::SessionState::None);
    const Project* current = view ? view->project() : nullptr;
    enable(QStringLiteral("file_backup"), current && !current->isMemoryOnly());
    enable(QStringLiteral("tools_optimize"), view != nullptr);
    enable(QStringLiteral("file_load_backup"),
           current && !current->isMemoryOnly() && !current->isSingleFile() && current->archivePath().isEmpty());
    enableAll({"code_goto", "code_prev_error", "code_next_error", "code_prev_deprecation", "code_next_deprecation",
               "code_comment", "code_fold_all", "code_unfold_all", "code_autoindent", "code_autoformat",
               "view_code_bar", "code_goto_definition", "code_find_references", "code_rename", "code_bookmark_toggle",
               "code_bookmark_next", "code_bookmark_prev"},
              code);
    enableAll({"view_quick_open", "nav_back", "nav_forward", "help_search"}, view != nullptr);
    if (QMenu* m = m_menus->submenu(QStringLiteral("menu_code")))
        m->menuAction()->setEnabled(code);
    if (QMenu* m = m_menus->submenu(QStringLiteral("menu_encoding")))
        m->menuAction()->setEnabled(code);

    for (Engine* engine : m_context.engines().engines()) {
        for (const EditorInfo& info : engine->editors()) {
            const bool available = view && view->engine() == engine && view->editorIds().contains(info.id);
            for (QAction* a : actions.actionsInScope(info.scope()))
                a->setEnabled(available);
        }
    }
    SpritesEditor* sprites = view ? view->spritesEditor() : nullptr;
    const bool image = sprites && sprites->imageMode();
    enableAll({"spr_saveimg",        "spr_layer_add",        "spr_layer_delete",    "spr_layer_duplicate",
               "spr_layer_mergevis", "spr_layer_mergeall",   "spr_layer_save",      "spr_layer_play",
               "spr_view_original",  "spr_image_properties", "spr_select_all",      "spr_select_none",
               "spr_select_invert",  "spr_image_rotate",     "spr_image_fliph",     "spr_image_flipv",
               "spr_explorer",       "spr_tool_canvasmove",  "spr_tool_selmove",    "spr_tool_rectsel",
               "spr_tool_freesel",   "spr_tool_magicwand",   "spr_tool_picker",     "spr_tool_pen",
               "spr_tool_eraser",    "spr_tool_remap_pen",   "spr_tool_paintbucket"},
              image);
    if (image)
        enable(QStringLiteral("spr_align"), false);
    if (sprites && sprites->page() && sprites->page()->file()->document().spriteCount() == 0 && !image) {
        enableAll({"spr_link_identical"}, false);
        enableAll({"spr_delete",   "spr_duplicate", "spr_openimg",    "spr_saveimgas",  "spr_saveimg_aligned",
                   "spr_resize",   "spr_crop",      "spr_delete_grp", "spr_rename_grp", "spr_split_channels",
                   "spr_export",   "spr_explorer",  "spr_prev",       "spr_next",       "spr_prev_grp",
                   "spr_next_grp", "spr_pos_left",  "spr_pos_up",     "spr_pos_right",  "spr_pos_down"},
                  false);
    }
    if (sprites && sprites->palettes()->current() < 0)
        enable(QStringLiteral("pal_switch_count"), false);
    const bool spritesShown = view && view->currentEditor() == EditorId::Sprites;
    enableAll({"view_secondary_cross", "view_extra_cross"}, !spritesShown);
    if (QAction* a = actions.action(QStringLiteral("spr_edit_img")))
        a->setChecked(image);
    if (QAction* a = actions.action(QStringLiteral("spr_explorer")))
        a->setChecked(sprites && sprites->explorerShown());

    if (BackgroundsEditor* backgrounds = view ? view->backgroundsEditor() : nullptr) {
        BackgroundsPage* page = backgrounds->page();
        const auto mode = page ? page->mode() : BackgroundsPage::Mode::Stopped;
        const char* checked = mode == BackgroundsPage::Mode::Playing  ? "bgs_play"
                              : mode == BackgroundsPage::Mode::Paused ? "bgs_pause"
                                                                      : "bgs_stop";
        if (QAction* a = actions.action(QString::fromLatin1(checked)); a && !a->isChecked())
            a->setChecked(true);
        const bool playing = mode == BackgroundsPage::Mode::Playing;
        const bool hasElement = page && page->element();
        const bool hasDefinition = page && page->definition();
        enable(QStringLiteral("bgs_delete"), !playing && hasElement);
        enable(QStringLiteral("bgs_duplicate"), !playing && hasElement);
        enable(QStringLiteral("bgctrls_def_add"), !playing && page && page->currentGroup());
        enable(QStringLiteral("bgctrls_def_delete"), !playing && hasDefinition);
        enable(QStringLiteral("bgctrls_add"), !playing && hasDefinition);
        enable(QStringLiteral("bgctrls_delete"), !playing && page && page->controller());
    }
    if (SoundsEditor* sounds = view ? view->soundsEditor() : nullptr; sounds && sounds->page()) {
        const SoundPage::State state = sounds->page()->state();
        const char* checked = state == SoundPage::State::Playing
                                  ? (sounds->page()->looping() ? "snd_play_loop" : "snd_play")
                              : state == SoundPage::State::Paused ? "snd_pause"
                                                                  : "snd_stop";
        if (QAction* a = actions.action(QString::fromLatin1(checked)); a && !a->isChecked())
            a->setChecked(true);
        const WaveformView::Tool tool = sounds->page()->view()->tool();
        const char* toolId = tool == WaveformView::Tool::MoveView           ? "snd_tool_offset"
                             : tool == WaveformView::Tool::Zoom             ? "snd_tool_zoom"
                             : tool == WaveformView::Tool::MoveSelection    ? "snd_tool_move"
                             : tool == WaveformView::Tool::HorizontalResize ? "snd_tool_hresize"
                             : tool == WaveformView::Tool::VerticalResize   ? "snd_tool_vresize"
                                                                            : "snd_tool_select";
        if (QAction* a = actions.action(QString::fromLatin1(toolId)); a && !a->isChecked())
            a->setChecked(true);
        if (sounds->page()->file()->document().count() == 0) {
            enableAll({"snd_play",         "snd_play_loop",       "snd_pause",       "snd_stop",
                       "snd_export",       "snd_open_sample",     "snd_save_sample", "snd_remove_selected",
                       "snd_save_changes", "snd_discard_changes", "snd_delete",      "snd_duplicate",
                       "snd_resample",     "snd_delete_grp",      "snd_rename_grp",  "snd_fill_silence",
                       "snd_fade_in",      "snd_fade_out",        "snd_prev",        "snd_next",
                       "snd_prev_grp",     "snd_next_grp"},
                      false);
        }
    }
    enable(QStringLiteral("snd_save"), view && view->currentEditor() == EditorId::Sounds);
    AnimationsEditor* animations = view ? view->animationsEditor() : nullptr;
    AnimationPage* animationPage = animations ? animations->page() : nullptr;
    const bool textMode = animationPage && animationPage->textMode();
    const bool playing = animationPage && animationPage->isPlaying();
    const int drawing = animationPage ? animationPage->drawingBoxes() : 0;
    auto check = [&actions](const char* id, bool on) {
        if (QAction* a = actions.action(QString::fromLatin1(id)))
            a->setChecked(on);
    };
    check("anim_play", playing);
    check("anim_stop", !playing);
    check("anim_editcode", textMode);
    check("anim_box_add_attack", drawing == 1);
    check("anim_box_add_collision", drawing == 2);
    if (textMode)
        enableAll(
            {"anim_box_add_attack", "anim_box_add_collision", "anim_box_del", "anim_box_type", "anim_box_default"},
            false);
    if (playing)
        enableAll({"anim_frame_delete", "anim_pos_left", "anim_pos_up", "anim_pos_right", "anim_pos_down",
                   "anim_frameall_offset", "anim_frameall_time", "anim_frameall_flip", "anim_frameall_trans",
                   "anim_frameall_scale", "anim_frame_align", "anim_box_delall", "anim_box_delall_anim",
                   "anim_box_prev"},
                  false);
}

void MainWindow::refreshTitle()
{
    ProjectView* view = currentProjectView();
    const QString app = QStringLiteral(OFS_DISPLAY_NAME);
    setWindowTitle(view ? QStringLiteral("%1 - %2").arg(view->project()->name(), app) : app);
}

void MainWindow::refreshStatusBar()
{
    ProjectView* view = currentProjectView();
    if (!view) {
        m_status->clearSections();
        return;
    }
    const EditorInfo info = view->currentEditorInfo();
    QTabWidget* fileTabs = view->fileTabs(view->currentEditor());
    auto* animation = fileTabs ? qobject_cast<AnimationPage*>(fileTabs->currentWidget()) : nullptr;
    const WorkspaceType workspace = animation && animation->textMode() ? WorkspaceType::Code : info.workspace;
    switch (workspace) {
    case WorkspaceType::Code: {
        int line = 1, column = 1, lines = 0;
        if (CodeEditor* editor = view->currentCodeEditor()) {
            line = editor->cursorLine();
            column = editor->cursorColumn();
            lines = editor->blockCount();
        }
        QString encoding = QStringLiteral("UTF-8");
        if (auto* file = qobject_cast<CodeFile*>(view->currentFile()))
            encoding = file->encoding();
        m_status->setSection(0, tr("Line: %1, Column: %2, Line count: %3").arg(line).arg(column).arg(lines));
        int errors = 0;
        if (CodePage* page = view->currentCodePage()) {
            for (const Issue& issue : page->issues()) {
                if (issue.isError())
                    ++errors;
            }
        }
        m_status->setSection(1, tr("Syntax error count: %1").arg(errors));
        m_status->setSection(2, tr("Encoding: %1").arg(encoding));
        break;
    }
    case WorkspaceType::Graphics:
    case WorkspaceType::Emulator: {
        QTabWidget* tabs = fileTabs;
        if (EngineWorkspace* engineWorkspace = view->currentWorkspace()) {
            const QStringList sections = engineWorkspace->statusSections();
            for (int i = 0; i < sections.size(); ++i)
                m_status->setSection(i, sections[i]);
            break;
        }
        if (animation) {
            const QPoint guides = animation->view()->guides();
            m_status->setSection(
                0, tr("Position: %1, %2").arg(animation->cursorPosition().x()).arg(animation->cursorPosition().y()));
            m_status->setSection(1, tr("Horizontal guide: %1, Vertical guide: %2").arg(guides.y()).arg(guides.x()));
            m_status->setSection(2, tr("Renderer: %1").arg(Rendering::backendName()));
            break;
        }
        if (auto* page = tabs ? qobject_cast<BackgroundsPage*>(tabs->currentWidget()) : nullptr) {
            const QPoint guides = page->view()->guides();
            m_status->setSection(
                0, page->mode() == BackgroundsPage::Mode::Playing
                       ? tr("%1 FPS").arg(TicksPerSecond)
                       : tr("Position: %1, %2").arg(page->cursorPosition().x()).arg(page->cursorPosition().y()));
            m_status->setSection(1, tr("Horizontal guide: %1, Vertical guide: %2").arg(guides.y()).arg(guides.x()));
            m_status->setSection(2, tr("Renderer: %1").arg(Rendering::backendName()));
            break;
        }
        if (auto* page = tabs ? qobject_cast<SpritePage*>(tabs->currentWidget()) : nullptr) {
            const QPoint guides = page->view()->guides();
            static const char* const versions[] = {"1.0.1.0", "2.0.0.0", "2.0.1.0"};
            const auto version = page->file()->document().version();
            m_status->setSection(
                0, tr("Position: %1, %2").arg(page->cursorPosition().x()).arg(page->cursorPosition().y()));
            m_status->setSection(1, tr("Horizontal guide: %1, Vertical guide: %2").arg(guides.y()).arg(guides.x()));
            m_status->setSection(2, tr("Version: %1")
                                        .arg(QLatin1String(versions[version == Formats::SffVersion::V1   ? 0
                                                                    : version == Formats::SffVersion::V2 ? 1
                                                                                                         : 2])));
            break;
        }
        m_status->setSection(0, tr("Position: %1, %2").arg(0).arg(0));
        m_status->setSection(2, tr("Renderer: %1").arg(Rendering::backendName()));
        break;
    }
    case WorkspaceType::Sound: {
        qint64 cursor = 0, count = 0, start = 0, end = 0;
        double rate = 1;
        QString state = tr("Stopped");
        if (auto* page = fileTabs ? qobject_cast<SoundPage*>(fileTabs->currentWidget()) : nullptr) {
            cursor = page->view()->cursor();
            count = qint64(page->samples().frameCount());
            start = qint64(page->view()->selection().start);
            end = qint64(page->view()->selection().end());
            rate = std::max<double>(1, page->samples().sampleRate());
            state = page->state() == SoundPage::State::Playing  ? tr("Playing")
                    : page->state() == SoundPage::State::Paused ? tr("Paused")
                                                                : tr("Stopped");
        }
        m_status->setSection(0, tr("Sample: %1/%2, Selection: %3/%4").arg(cursor).arg(count).arg(start).arg(end));
        m_status->setSection(1, tr("Time: %1/%2s, Selection: %3/%4s")
                                    .arg(cursor / rate, 0, 'f', 3)
                                    .arg(count / rate, 0, 'f', 3)
                                    .arg(start / rate, 0, 'f', 3)
                                    .arg(end / rate, 0, 'f', 3));
        m_status->setSection(2, tr("Status: %1").arg(state));
        break;
    }
    }
    m_status->setSection(3, tr("Project: %1, %2").arg(view->project()->typeName(), view->project()->versionName()));
}

void MainWindow::refreshActionList()
{
    m_actionList->clear();
    ProjectView* view = currentProjectView();
    if (!view)
        return;
    for (QAction* a : m_context.actions().actionsInScope(view->currentEditorInfo().scope())) {
        auto* item = new QListWidgetItem(a->icon(), m_context.actions().caption(a->objectName()), m_actionList);
        item->setData(Qt::UserRole, a->objectName());
        item->setToolTip(m_context.actions().description(a->objectName()));
    }
}

void MainWindow::populateEncodings(QMenu* menu, QAction* before, QList<QAction*>& created)
{
    ProjectView* view = currentProjectView();
    auto* file = view ? qobject_cast<CodeFile*>(view->currentFile()) : nullptr;
    const int current = file ? TextEncoding::indexOf(file->encoding()) : -1;
    const QList<TextEncoding>& encodings = TextEncoding::all();
    for (int i = 0; i < int(encodings.size()); ++i) {
        const TextEncoding& encoding = encodings[i];
        // Caption in the text column, the codec names in the shortcut column.
        auto* action = new QAction(encoding.groupName() + QLatin1Char('\t') + encoding.names, menu);
        action->setCheckable(true);
        action->setChecked(i == current);
        action->setEnabled(file && TextEncoding::isAvailable(encoding.codecName()));
        const QString name = encoding.codecName();
        connect(action, &QAction::triggered, this, [this, name] { changeEncoding(name); });
        menu->insertAction(before, action);
        created << action;
    }
}

void MainWindow::changeEncoding(const QString& encoding)
{
    ProjectView* view = currentProjectView();
    auto* file = view ? qobject_cast<CodeFile*>(view->currentFile()) : nullptr;
    if (!file || TextEncoding::indexOf(file->encoding()) == TextEncoding::indexOf(encoding))
        return;
    const bool reload = askQuestion(this, m_context.config(), QStringLiteral("showmsg_enc_reload"),
                                    tr("Reload the document with the new encoding?\n"
                                       "Unsaved changes will be lost; otherwise the text is converted when saved."));
    QString error;
    const bool ok = reload ? file->reloadWithEncoding(encoding, &error) : file->setEncoding(encoding, &error);
    if (!ok)
        QMessageBox::warning(this, QApplication::applicationDisplayName(), error);
    updateProjectTab(view);
    refreshStatusBar();
}

void MainWindow::populateRecentProjects(QMenu* menu, QAction* before, QList<QAction*>& created)
{
    const auto& entries = m_context.history().entries();
    for (const History::Entry& e : entries) {
        auto* a = new QAction(e.name + QLatin1Char('\t') + QDir::toNativeSeparators(e.file), menu);
        const QString file = e.file;
        connect(a, &QAction::triggered, this, [this, file] { openRecentProject(file); });
        menu->insertAction(before, a);
        created << a;
    }
    auto* sep = new QAction(menu);
    sep->setSeparator(true);
    menu->insertAction(before, sep);
    created << sep;

    auto* openAll = new QAction(tr("Open all"), menu);
    connect(openAll, &QAction::triggered, this, [this] {
        const auto list = m_context.history().entries();
        for (auto it = list.crbegin(); it != list.crend(); ++it)
            openRecentProject(it->file);
    });
    menu->insertAction(before, openAll);
    created << openAll;

    auto* clear = new QAction(tr("Clear"), menu);
    connect(clear, &QAction::triggered, this, [this] { m_context.history().clear(); });
    menu->insertAction(before, clear);
    created << clear;
}

void MainWindow::restoreWindowGeometry()
{
    Config& config = m_context.config();
    const int w = config.intValue(QStringLiteral("window_width"), 0);
    const int h = config.intValue(QStringLiteral("window_height"), 0);
    if (w > 0 && h > 0) {
        QRect rect(config.intValue(QStringLiteral("window_left"), 0), config.intValue(QStringLiteral("window_top"), 0),
                   w, h);
        const QScreen* screen = QGuiApplication::screenAt(rect.center());
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        const QRect avail = screen->availableGeometry();
        rect.setSize(rect.size().boundedTo(avail.size()));
        if (!avail.contains(rect.topLeft()))
            rect.moveTopLeft(avail.topLeft());
        setGeometry(rect);
    } else {
        resize(1280, 800);
    }
    const int state = config.intValue(QStringLiteral("window_state"), Qt::WindowMaximized);
    if (state & Qt::WindowMaximized)
        setWindowState(windowState() | Qt::WindowMaximized);
}

void MainWindow::saveWindowGeometry()
{
    Config& config = m_context.config();
    const QRect normal = normalGeometry();
    config.setValue(QStringLiteral("window_left"), normal.x());
    config.setValue(QStringLiteral("window_top"), normal.y());
    config.setValue(QStringLiteral("window_width"), normal.width());
    config.setValue(QStringLiteral("window_height"), normal.height());
    config.setValue(QStringLiteral("window_state"), int(windowState() & Qt::WindowMaximized) | int(Qt::WindowActive));
    if (m_actionListDock->property("widthRestored").toBool() && !m_actionListDock->isFloating())
        config.setValue(QStringLiteral("action_list_width"), m_actionListDock->width());
    config.setValue(QStringLiteral("main_toolbar"), int(toolBarArea(m_mainBar)));
    config.setValue(QStringLiteral("extra_toolbar"), int(toolBarArea(m_extraBar)));
    config.setValue(QStringLiteral("toolbar_break"), toolBarBreak(m_extraBar) || toolBarBreak(m_mainBar));
    const bool vertical =
        toolBarArea(m_mainBar) == Qt::LeftToolBarArea || toolBarArea(m_mainBar) == Qt::RightToolBarArea;
    config.setValue(QStringLiteral("toolbar_first"),
                    vertical ? m_mainBar->x() <= m_extraBar->x() || m_mainBar->y() <= m_extraBar->y()
                             : m_mainBar->y() < m_extraBar->y() ||
                                   (m_mainBar->y() == m_extraBar->y() && m_mainBar->x() <= m_extraBar->x()));
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (m_context.config().boolValue(QStringLiteral("confirm_close"), true)) {
        QMessageBox box(QMessageBox::Question, tr("Close"),
                        tr("Do you really want to close %1?").arg(QStringLiteral(OFS_DISPLAY_NAME)),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setDefaultButton(QMessageBox::No);
        auto* dontAsk = new QCheckBox(tr("Don't show this again"), &box);
        box.setCheckBox(dontAsk);
        const bool yes = box.exec() == QMessageBox::Yes;
        if (dontAsk->isChecked())
            m_context.config().setValue(QStringLiteral("confirm_close"), false);
        if (!yes) {
            event->ignore();
            return;
        }
    }
    waitForTasks();
    for (ProjectView* view : projectViews()) {
        if (!confirmClose(view)) {
            event->ignore();
            return;
        }
    }
    saveWindowGeometry();
    QString error;
    if (!m_context.saveSettings(&error))
        qWarning("could not save the settings: %s", qPrintable(error));
    event->accept();
}

} // namespace OFS
