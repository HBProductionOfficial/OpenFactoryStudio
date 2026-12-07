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

Script::Environment MainWindow::scriptEnvironment()
{
    Script::Environment environment;
    environment.engines = &m_context.engines();
    environment.parent = this;
    QString folder = m_context.config().value(QStringLiteral("project_path"));
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QDir::homePath();
    environment.projectFolder = QDir::fromNativeSeparators(folder);
    environment.openProject = [this](Project* project) {
        addProjectView(project, project->isMemoryOnly() ? EditorId::Definitions : QString());
        if (!project->isMemoryOnly())
            m_context.history().add(project->name(), project->filePath());
    };
    environment.projects = [this] {
        QList<Project*> projects;
        for (ProjectView* view : projectViews())
            projects << view->project();
        return projects;
    };
    environment.currentProject = [this]() -> Project* {
        ProjectView* view = currentProjectView();
        return view ? view->project() : nullptr;
    };
    return environment;
}

void MainWindow::refreshDebugViews()
{
    ProjectView* view = currentProjectView();
    Debug::Target* debugger = view ? view->debugTarget() : nullptr;
    const Debug::SessionState session = debugger ? debugger->debugState() : Debug::SessionState::None;
    const bool on = session != Debug::SessionState::None;
    QWidget* panel = view ? view->debugPanel() : nullptr;
    QTreeView* variables = panel ? panel->findChild<QTreeView*>(QStringLiteral("debug_variables")) : nullptr;
    DebugView::showVariables(variables, on ? debugger->debugVariables() : QList<Debug::Variable>());
    DebugView::showStack(m_dock->callStackView(), session == Debug::SessionState::Interrupted
                                                      ? debugger->debugStack()
                                                      : QList<Debug::StackFrame>());
    for (int list = 0; list < 2; ++list) {
        QList<Debug::Variable> rows;
        for (const QString& path : std::as_const(m_watches[list])) {
            const std::optional<Debug::Variable> v = on ? debugger->debugVariable(path) : std::nullopt;
            rows << Debug::Variable{path, path, v ? v->value : tr("N/A"), v ? v->type : QString(), {}};
        }
        DebugView::showWatch(m_dock->watchView(list), rows);
    }
}

void MainWindow::addDataBreakpoint()
{
    ProjectView* view = currentProjectView();
    QWidget* panel = view ? view->debugPanel() : nullptr;
    const QString path =
        DebugView::currentPath(panel ? panel->findChild<QTreeView*>(QStringLiteral("debug_variables")) : nullptr);
    if (path.isEmpty())
        return;
    Debug::Breakpoint breakpoint;
    breakpoint.type = Debug::BreakpointType::Memory;
    breakpoint.address = path;
    BreakpointDialog dialog(this);
    dialog.setBreakpoint(breakpoint, false);
    if (dialog.exec() == QDialog::Accepted)
        m_breakpoints->add(dialog.breakpoint());
}

void MainWindow::addWatch(int list)
{
    ProjectView* view = currentProjectView();
    QWidget* panel = view ? view->debugPanel() : nullptr;
    const QString path =
        DebugView::currentPath(panel ? panel->findChild<QTreeView*>(QStringLiteral("debug_variables")) : nullptr);
    if (path.isEmpty() || list < 0 || list > 1)
        return;
    if (!m_watches[list].contains(path))
        m_watches[list] << path;
    refreshDebugViews();
}

void MainWindow::removeWatch(bool all)
{
    const int list = m_debugPanels->watchList();
    if (all) {
        m_watches[list].clear();
    } else if (QTreeView* view = m_dock->watchView(list); view && view->currentIndex().isValid()) {
        m_watches[list].removeAt(view->currentIndex().row());
    }
    refreshDebugViews();
}

void MainWindow::editBreakpoint(int number)
{
    BreakpointDialog dialog(this);
    const Debug::Breakpoint* existing = number ? m_breakpoints->find(number) : nullptr;
    if (existing)
        dialog.setBreakpoint(*existing, true);
    if (dialog.exec() != QDialog::Accepted)
        return;
    if (existing)
        m_breakpoints->update(dialog.breakpoint());
    else
        m_breakpoints->add(dialog.breakpoint());
}

void MainWindow::showScriptEditor()
{
    ScriptEditorDialog editor(m_context, scriptEnvironment(), Paths::dataDir(), this);
    editor.exec();
}

void MainWindow::runToolScript(const QString& path)
{
    const Script::RunResult result = Script::runScriptFile(path, scriptEnvironment());
    if (!result.ok && !result.stopped)
        QMessageBox::critical(this, tr("Script error!"), result.error);
}

void MainWindow::newProject()
{
    ProjectTemplateDialog dialog(m_context.engines(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const ProjectTemplate chosen = dialog.selectedTemplate();
    if (chosen.script.isEmpty())
        return;
    Config& config = m_context.config();
    QString folder = config.value(QStringLiteral("project_path"));
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = config.value(QStringLiteral("proj_open_path"));
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QDir::homePath();
    Script::Environment environment;
    environment.engines = &m_context.engines();
    environment.parent = this;
    environment.projectFolder = QDir::fromNativeSeparators(folder);
    QString error;
    Project* project = Script::runProjectTemplate(chosen.script, environment, &error);
    if (!project) {
        if (!error.isEmpty())
            QMessageBox::warning(this, tr("Project template"), error);
        return;
    }
    addProjectView(project, EditorId::Definitions);
}

void MainWindow::addProjectView(Project* project, const QString& editorId, BusyWindow* loading)
{
    std::function<void(int, int)> progress;
    if (loading) {
        progress = [loading](int done, int total) {
            if (done == 0)
                loading->setSteps(total);
            else
                loading->step();
        };
    }
    auto* view = new ProjectView(project, m_context, m_stack, progress);
    view->setBreakpoints(m_breakpoints);
    view->applyPreset(m_preset);
    view->setLeftPanelVisible(m_context.config().boolValue(QStringLiteral("show_left_panel"), true));
    view->setRightPanelVisible(m_context.config().boolValue(QStringLiteral("show_right_panel"), true));
    view->setOrganizerVisible(m_context.config().boolValue(QStringLiteral("show_organizer"), false));
    const QString firstEditor = editorId.isEmpty() ? m_context.config().value(QStringLiteral("lastEditor")) : editorId;
    if (view->editorIds().contains(firstEditor))
        view->setCurrentEditor(firstEditor);
    connect(view, &ProjectView::currentFileChanged, this, [this, view] {
        if (view == currentProjectView())
            refreshStatusBar();
    });
    connect(view, &ProjectView::modifiedChanged, this, [this, view] { updateProjectTab(view); });
    connect(view, &ProjectView::editorsChanged, this, [this] { refreshForCurrent(); });
    connect(view, &ProjectView::saveAsRequested, this, [this](ProjectFile* file) { saveFileAs(file); });
    connect(view, &ProjectView::debugStateChanged, this, [this, view] {
        if (view != currentProjectView())
            return;
        m_debugPanels->setSessionActive(view->isDebugging());
        refreshActionStates();
        refreshDebugViews();
    });
    connect(view, &ProjectView::debugVariablesChanged, this, [this, view] {
        if (view == currentProjectView())
            refreshDebugViews();
    });
    if (EngineDebugSession* session = view->engineDebugSession()) {
        connect(session, &EngineDebugSession::finished, this, [this, view, session] {
            showEngineOutput(view->engine()->runLogFile(session->launch().workingDir), session->output(),
                             session->startTime());
        });
        connect(session, &EngineDebugSession::failed, this, [this](const QString& message) {
            if (!message.isEmpty())
                QMessageBox::warning(this, tr("Start on Engine"), message);
        });
    }
    view->setCodeMenu(m_menus->submenu(QStringLiteral("menu_code")));
    connect(view, &ProjectView::issuesChanged, this, [this] {
        refreshIssues();
        refreshStatusBar();
    });
    connect(view, &ProjectView::currentEditorChanged, this, [this, view](const QString& id) {
        m_context.config().setValue(QStringLiteral("lastEditor"), id);
        if (view == currentProjectView())
            refreshForCurrent();
    });
    if (SpritesEditor* sprites = view->spritesEditor()) {
        connect(sprites, &SpritesEditor::imageModeChanged, this, [this, view] {
            if (view == currentProjectView())
                refreshActionStates();
        });
        connect(sprites, &SpritesEditor::emptyChanged, this, [this, view] {
            if (view == currentProjectView())
                refreshActionStates();
        });
    }
    if (BackgroundsEditor* backgrounds = view->backgroundsEditor()) {
        connect(backgrounds, &BackgroundsEditor::stateChanged, this, [this, view] {
            if (view == currentProjectView()) {
                refreshActionStates();
                refreshStatusBar();
            }
        });
    }
    if (SpritesEditor* sprites = view->spritesEditor()) {
        connect(sprites->palettes(), &PalettesPanel::stateChanged, this, [this, view] {
            if (view == currentProjectView())
                refreshActionStates();
        });
    }
    if (SoundsEditor* sounds = view->soundsEditor()) {
        connect(sounds, &SoundsEditor::stateChanged, this, [this, view] {
            if (view == currentProjectView()) {
                refreshActionStates();
                refreshStatusBar();
            }
        });
    }
    if (AnimationsEditor* animations = view->animationsEditor()) {
        connect(animations, &AnimationsEditor::stateChanged, this, [this, view] {
            if (view == currentProjectView()) {
                refreshActionStates();
                refreshStatusBar();
            }
        });
    }
    auto* watcher = new ProjectWatcher(project, view);
    watcher->setEnabled(m_context.config().boolValue(QStringLiteral("enable_file_watcher"), true));
    connect(watcher, &ProjectWatcher::fileChanged, this, &MainWindow::fileChangedOnDisk);
    connect(project, &Project::filePathChanged, this, [this, view] {
        for (int i = 0; i < m_projectTabs->count(); ++i) {
            if (m_projectTabs->tabData(i).value<QObject*>() == view)
                m_projectTabs->setTabToolTip(i, view->project()->filePath());
        }
        m_context.config().setValue(QStringLiteral("project_path"), view->project()->directory());
        refreshActionStates();
    });
    m_stack->addWidget(view);

    const int index = m_projectTabs->addTab(project->name());
    m_projectTabs->setTabData(index, QVariant::fromValue<QObject*>(view));
    if (!project->isMemoryOnly())
        m_projectTabs->setTabToolTip(index, project->filePath());
    m_projectTabs->setCurrentIndex(index);
    refreshForCurrent();
}

bool MainWindow::closeProject(int tabIndex, bool ask)
{
    if (tabIndex < 0 || tabIndex >= m_projectTabs->count())
        return false;
    const QVariant tab = m_projectTabs->tabData(tabIndex);
    auto* view = qobject_cast<ProjectView*>(tab.value<QObject*>());
    if (view && ask && !confirmClose(view))
        return false;
    // The dock and quick find bar move between views, so take them out before this view is deleted.
    if (view && m_dock->parentWidget() && view->isAncestorOf(m_dock)) {
        m_dock->hide();
        m_dock->setParent(this);
    }
    if (view && view->isAncestorOf(m_quickFind)) {
        m_quickFind->hide();
        m_quickFind->setParent(this);
    }
    if (tab.toString() == kWelcomeTab)
        m_welcomeTab = false;
    m_projectTabs->removeTab(tabIndex);
    if (view) {
        m_stack->removeWidget(view);
        view->deleteLater();
    }
    refreshForCurrent();
    QTimer::singleShot(0, this, &MainWindow::refreshIssues);
    return true;
}

void MainWindow::closeCurrentProject()
{
    if (currentProjectView())
        closeProject(m_projectTabs->currentIndex());
}

void MainWindow::closeAllProjects()
{
    for (int i = m_projectTabs->count() - 1; i >= 0; --i) {
        if (m_projectTabs->tabData(i).toString() != kWelcomeTab && !closeProject(i))
            return;
    }
}

void MainWindow::closeOtherProjects()
{
    ProjectView* keep = currentProjectView();
    for (int i = m_projectTabs->count() - 1; i >= 0; --i) {
        auto* view = qobject_cast<ProjectView*>(m_projectTabs->tabData(i).value<QObject*>());
        if (view && view != keep && !closeProject(i))
            return;
    }
}

void MainWindow::showWelcomeTab()
{
    if (projectViews().isEmpty()) {
        refreshForCurrent();
        return;
    }
    if (!m_welcomeTab) {
        m_projectTabs->insertTab(0, tr("Welcome"));
        m_projectTabs->setTabData(0, kWelcomeTab);
        m_welcomeTab = true;
    }
    m_projectTabs->setCurrentIndex(0);
    refreshForCurrent();
}

void MainWindow::switchEditor(const QString& editorId)
{
    ProjectView* view = currentProjectView();
    if (!view)
        return;
    view->setCurrentEditor(editorId);
    // The editor did not change (unsaved image changes were kept), so its switch stays checked.
    if (view->currentEditor() != editorId) {
        if (QAction* a = m_context.actions().action(view->currentEditorInfo().switchAction))
            a->setChecked(true);
    }
}

void MainWindow::onCurrentTabChanged(int)
{
    refreshForCurrent();
}

void MainWindow::ensureEditor(ProjectView* view, const QString& editorId)
{
    if (view && view->currentEditor() != editorId && view->editorIds().contains(editorId))
        view->setCurrentEditor(editorId);
}

void MainWindow::updateTaskbarTabs()
{
    QList<TaskbarTabs::Tab> tabs;
    for (int i = 0; i < m_projectTabs->count(); ++i) {
        auto* view = qobject_cast<ProjectView*>(m_projectTabs->tabData(i).value<QObject*>());
        if (!view)
            continue;
        QPointer<ProjectView> guarded(view);
        tabs.append({view, m_projectTabs->tabText(i), [guarded] {
                         return guarded && guarded->project()->engine()
                                    ? guarded->project()->engine()->portrait(*guarded->project())
                                    : QImage();
                     }});
    }
    m_taskbarTabs->setTabs(tabs, currentProjectView());
}

} // namespace OFS
