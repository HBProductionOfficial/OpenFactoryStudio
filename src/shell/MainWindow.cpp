#include "shell/MainWindow.h"
#include "core/editors/EditorInfo.h"
#include "shell/DebugView.h"
#include "shell/DebuggerPanels.h"
#include "shell/dialogs/BreakpointDialog.h"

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

namespace {

// The menu titles show themselves as the tooltip, same as Fighter Factory.
class MenuTitleTips : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        auto* bar = qobject_cast<QMenuBar*>(watched);
        if (!bar || event->type() != QEvent::ToolTip)
            return false;
        const auto* help = static_cast<QHelpEvent*>(event);
        QAction* action = bar->actionAt(help->pos());
        if (action)
            QToolTip::showText(help->globalPos(), action->toolTip(), bar, bar->actionGeometry(action));
        else
            QToolTip::hideText();
        return true;
    }
};

} // namespace

MainWindow::MainWindow(AppContext& context, QWidget* parent)
    : QMainWindow(parent)
    , m_context(context)
    , m_menus(std::make_unique<MenuBuilder>(context.actions()))
{
    setObjectName(QStringLiteral("MainWindow"));
    // Projects opened later draw their graphic workspaces through OpenGL.
    Rendering::prepareWindow(this);

    // Add every action to the window so its shortcut works even outside menus and toolbars.
    for (const QString& id : m_context.actions().ids())
        addAction(m_context.actions().action(id));

    buildMenus();
    buildToolBars();
    buildCentralArea();
    m_status = new StatusBar(this);
    setStatusBar(m_status);
    connect(&m_context.tasks(), &TaskList::changed, this, [this] {
        QStringList names;
        int progress = -1;
        for (const TaskList::Task& task : m_context.tasks().tasks()) {
            names << task.name;
            progress = task.progress;
        }
        m_status->setTasks(names, progress);
    });
    connect(m_status->sectionLabel(2), &EClickableLabel::clicked, this, [this] {
        ProjectView* view = currentProjectView();
        QMenu* encodings = m_menus->submenu(QStringLiteral("menu_encoding"));
        if (view && encodings && view->currentEditorInfo().workspace == WorkspaceType::Code)
            encodings->popup(QCursor::pos());
    });
    connectActions();

    applyInterface();
    restoreWindowGeometry();
    restartAutosave();
    refreshForCurrent();
    if (m_context.config().boolValue(QStringLiteral("show_find_multi")))
        QTimer::singleShot(0, this, &MainWindow::showMultiLineFind);
    RunCopy::removeLeftovers(Paths::userDir());
}

void MainWindow::showOptionsAt(int tab)
{
    OptionsDialog::showOptions(
        this,
        [this] {
            m_context.applySettings();
            restartAutosave();
            const bool watching = m_context.config().boolValue(QStringLiteral("enable_file_watcher"), true);
            for (ProjectView* view : projectViews()) {
                if (auto* watcher = view->findChild<ProjectWatcher*>())
                    watcher->setEnabled(watching);
            }
            applyInterface();
            for (ProjectView* view : projectViews())
                view->reconfigureEditors();
        },
        tab);
}

MainWindow::~MainWindow()
{
    // Stop a running engine so its copy of the project can be removed.
    if (m_engineProcess) {
        disconnect(m_engineProcess, nullptr, this, nullptr);
        m_engineProcess->kill();
        m_engineProcess->waitForFinished(3000);
        m_runCopy.remove();
    }
    // The dialog must not report being closed while the window goes away.
    if (m_multiFind) {
        disconnect(m_multiFind, nullptr, this, nullptr);
        delete m_multiFind;
    }
}

// ---------------------------------------------------------------------------------------------
// Construction

void MainWindow::buildMenus()
{
    m_menus->setDynamic(QStringLiteral("recent_projects"),
                        [this](QMenu* menu, QAction* before, QList<QAction*>& created) {
                            populateRecentProjects(menu, before, created);
                        });
    m_menus->setDynamic(QStringLiteral("bg_groups"), [this](QMenu* menu, QAction* before, QList<QAction*>& created) {
        ProjectView* view = currentProjectView();
        BackgroundsEditor* backgrounds = view ? view->backgroundsEditor() : nullptr;
        if (!backgrounds || view->currentEditor() != EditorId::Backgrounds)
            return;
        const QStringList names = backgrounds->groupNames();
        if (names.isEmpty())
            return;
        auto* separator = new QAction(menu);
        separator->setSeparator(true);
        menu->insertAction(before, separator);
        created << separator;
        auto* group = new QActionGroup(menu);
        for (int i = 0; i < names.size(); ++i) {
            auto* item = new QAction(names.at(i), menu);
            item->setCheckable(true);
            item->setChecked(i == backgrounds->group());
            item->setActionGroup(group);
            connect(item, &QAction::triggered, this, [backgrounds, i] { backgrounds->setGroup(i); });
            menu->insertAction(before, item);
            created << item;
        }
    });
    m_menus->setDynamic(QStringLiteral("encodings"), [this](QMenu* menu, QAction* before, QList<QAction*>& created) {
        populateEncodings(menu, before, created);
    });
    m_menus->setDynamic(QStringLiteral("tool_scripts"), [this](QMenu* menu, QAction* before, QList<QAction*>& created) {
        QStringList engines;
        for (const Engine* engine : m_context.engines().engines())
            engines << engine->name();
        for (const Script::ToolScript& tool : Script::toolScripts(Paths::dataDir(), engines)) {
            auto* item = new QAction(tool.caption, menu);
            const QString path = tool.path;
            connect(item, &QAction::triggered, this, [this, path] { runToolScript(path); });
            menu->insertAction(before, item);
            created << item;
        }
    });
    m_menus->setDynamic(QStringLiteral("engine_tools"), [this](QMenu* menu, QAction* before, QList<QAction*>& created) {
        ProjectView* view = currentProjectView();
        if (!view)
            return;
        for (const MenuItemSpec& item : view->engine()->toolsMenuItems()) {
            if (QAction* a = m_context.actions().action(item.id)) {
                menu->insertAction(before, a);
                created << a;
            }
        }
    });

    for (const MenuSpec& spec : applicationMenusBeforeEngine())
        menuBar()->addMenu(m_menus->build(spec, this));
    for (Engine* engine : m_context.engines().engines()) {
        for (const MenuSpec& spec : engine->menus()) {
            QMenu* menu = m_menus->build(spec, this);
            menu->setProperty("engine", engine->name());
            menu->setProperty("hiddenMenu", spec.hidden);
            menuBar()->addMenu(menu);
            menu->menuAction()->setVisible(false);
            m_engineMenus << menu;
        }
    }
    for (const MenuSpec& spec : applicationMenusAfterEngine())
        menuBar()->addMenu(m_menus->build(spec, this));
    menuBar()->installEventFilter(new MenuTitleTips(menuBar()));
}

void MainWindow::buildToolBars()
{
    m_mainBar = new QToolBar(tr("Main"), this);
    m_mainBar->setObjectName(QStringLiteral("mainToolBar"));
    m_mainBar->setIconSize(QSize(32, 32));
    m_extraBar = new QToolBar(tr("Extra"), this);
    m_extraBar->setObjectName(QStringLiteral("extraToolBar"));
    m_extraBar->setIconSize(QSize(22, 22));
    const Config& config = m_context.config();
    auto area = [&config](const char* key) {
        const int value = config.intValue(QLatin1String(key), Qt::TopToolBarArea);
        return value == Qt::LeftToolBarArea || value == Qt::RightToolBarArea || value == Qt::BottomToolBarArea
                   ? Qt::ToolBarArea(value)
                   : Qt::TopToolBarArea;
    };
    const Qt::ToolBarArea mainArea = area("main_toolbar");
    const Qt::ToolBarArea extraArea = area("extra_toolbar");
    const bool mainFirst = config.boolValue(QStringLiteral("toolbar_first"), true);
    QToolBar* first = mainFirst ? m_mainBar : m_extraBar;
    QToolBar* second = mainFirst ? m_extraBar : m_mainBar;
    addToolBar(mainFirst ? mainArea : extraArea, first);
    if (mainArea == extraArea && config.boolValue(QStringLiteral("toolbar_break"), true))
        addToolBarBreak(mainArea);
    addToolBar(mainFirst ? extraArea : mainArea, second);

    m_editorGroup = new QActionGroup(this);
    m_editorGroup->setExclusive(true);
}

void MainWindow::buildCentralArea()
{
    auto* central = new QWidget(this);
    central->setObjectName(QStringLiteral("centralArea"));
    m_projectTabs = new QTabBar(central);
    m_projectTabs->setObjectName(QStringLiteral("projectTabs"));
    m_projectTabs->setTabsClosable(true);
    m_projectTabs->setSelectionBehaviorOnRemove(QTabBar::SelectLeftTab);
    m_projectTabs->setMovable(true);
    m_projectTabs->setExpanding(false);
    m_projectTabs->setDocumentMode(true);
    m_stack = new QStackedWidget(central);
    m_welcome = new WelcomePage(m_context.history(), m_stack);
    m_stack->addWidget(m_welcome);

    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_projectTabs);
    layout->addWidget(m_stack, 1);
    setCentralWidget(central);

    m_dock = new BottomDock(this);
    m_dock->hide();
    m_breakpoints = new Debug::BreakpointList(this);
    m_debugPanels = new DebuggerPanels(*m_dock, *m_breakpoints, m_context.actions(), m_context.theme().iconSet(), this);
    connect(m_debugPanels, &DebuggerPanels::editRequested, this, &MainWindow::editBreakpoint);
    AdvancedSearchPanel::Context search;
    search.projects = [this] {
        QList<Project*> projects;
        for (ProjectView* view : projectViews())
            projects << view->project();
        return projects;
    };
    search.currentProject = [this]() -> Project* {
        ProjectView* view = currentProjectView();
        return view ? view->project() : nullptr;
    };
    search.currentFile = [this]() -> QString {
        ProjectView* view = currentProjectView();
        auto* file = view ? qobject_cast<CodeFile*>(view->currentFile()) : nullptr;
        return file ? file->path() : QString();
    };
    search.syntaxFor = [this](const QString& path) -> std::pair<const SyntaxDatabase*, QString> {
        for (ProjectView* view : projectViews()) {
            for (const QString& id : view->editorIds()) {
                if (view->project()->editorFiles(id).contains(path, Qt::CaseInsensitive))
                    return {view->engine()->syntax(), view->engine()->syntaxFileType(*view->project(), id)};
            }
            if (view->project()->filePath().compare(path, Qt::CaseInsensitive) == 0)
                return {view->engine()->syntax(),
                        view->engine()->syntaxFileType(*view->project(), EditorId::Definitions)};
        }
        return {nullptr, QString()};
    };
    search.openLocation = [this](const QString& path, int line, int column) {
        for (ProjectView* view : projectViews()) {
            for (int i = 0; i < m_projectTabs->count(); ++i) {
                if (m_projectTabs->tabData(i).value<QObject*>() != view)
                    continue;
                if (!view->showFileLine(path, line))
                    break;
                m_projectTabs->setCurrentIndex(i);
                if (CodeEditor* editor = view->currentCodeEditor()) {
                    QTextCursor cursor = editor->textCursor();
                    cursor.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, column);
                    editor->setTextCursor(cursor);
                }
                return;
            }
        }
    };
    m_dock->advancedSearch()->setContext(search);
    m_quickFind = new QuickFindBar(m_context.config(), this);
    m_quickFind->hide();
    connect(m_quickFind, &QuickFindBar::findRequested, this, [this] { quickFind(0); });
    connect(m_quickFind, &QuickFindBar::replaceRequested, this, [this] { quickFind(1); });
    connect(m_quickFind, &QuickFindBar::replaceAllRequested, this, [this] { quickFind(2); });
    connect(m_quickFind, &QuickFindBar::closeRequested, this, [this] { setQuickFindOpen(false); });

    m_actionList = new QListWidget;
    m_actionList->setObjectName(QStringLiteral("actionList"));
    m_actionListDock = new QDockWidget(tr("Action list"), this);
    m_actionListDock->setObjectName(QStringLiteral("actionListDock"));
    m_actionListDock->setWidget(m_actionList);
    {
        const int stored = m_context.config().intValue(QStringLiteral("action_list_area"), Qt::RightDockWidgetArea);
        const auto area = Qt::DockWidgetArea(stored);
        const bool valid = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea ||
                           area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea;
        addDockWidget(valid ? area : Qt::RightDockWidgetArea, m_actionListDock);
    }
    m_actionListDock->hide();
    connect(m_actionListDock, &QDockWidget::dockLocationChanged, this, [this](Qt::DockWidgetArea area) {
        if (area != Qt::NoDockWidgetArea)
            m_context.config().setValue(QStringLiteral("action_list_area"), int(area));
    });
    connect(m_actionListDock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (!visible || m_actionListDock->property("widthRestored").toBool())
            return;
        m_actionListDock->setProperty("widthRestored", true);
        const int width = m_context.config().intValue(QStringLiteral("action_list_width"), 162);
        if (width > 0 && !m_actionListDock->isFloating())
            resizeDocks({m_actionListDock}, {width}, Qt::Horizontal);
    });
    connect(m_actionList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (QAction* a = m_context.actions().action(item->data(Qt::UserRole).toString()))
            a->trigger();
    });

    connect(m_projectTabs, &QTabBar::currentChanged, this, &MainWindow::onCurrentTabChanged);
    connect(m_projectTabs, &QTabBar::tabCloseRequested, this, [this](int index) { closeProject(index); });
    connect(m_projectTabs, &QTabBar::tabMoved, this, [this] { refreshForCurrent(); });
    m_taskbarTabs = new TaskbarTabs(this);
    connect(m_taskbarTabs, &TaskbarTabs::activated, this, [this](QObject* view) {
        for (int i = 0; i < m_projectTabs->count(); ++i) {
            if (m_projectTabs->tabData(i).value<QObject*>() == view)
                m_projectTabs->setCurrentIndex(i);
        }
        if (isMinimized())
            showNormal();
        raise();
        activateWindow();
    });
    connect(m_taskbarTabs, &TaskbarTabs::closeRequested, this, [this](QObject* view) {
        for (int i = 0; i < m_projectTabs->count(); ++i) {
            if (m_projectTabs->tabData(i).value<QObject*>() == view) {
                closeProject(i);
                return;
            }
        }
    });
    connect(m_welcome, &WelcomePage::openProjectRequested, this, &MainWindow::openRecentProject);
    connect(m_welcome, &WelcomePage::openDialogRequested, this, &MainWindow::openProjectDialog);
    connect(m_welcome, &WelcomePage::contributeRequested, this,
            [] { QDesktopServices::openUrl(QUrl(QStringLiteral(OFS_HOMEPAGE))); });
}

void MainWindow::updateProjectTab(ProjectView* view)
{
    for (int i = 0; i < m_projectTabs->count(); ++i) {
        if (m_projectTabs->tabData(i).value<QObject*>() == view) {
            if (m_projectTabs->tabText(i) != view->project()->name()) {
                m_projectTabs->setTabText(i, view->project()->name());
                updateTaskbarTabs();
            }
            break;
        }
    }
}

bool MainWindow::confirmClose(ProjectView* view)
{
    waitForTasks();
    Project* project = view->project();
    if (!project->isModified())
        return true;
    // One question per kind of changed document. Any "No" keeps the project open.
    QStringList kinds;
    for (const EditorInfo& editor : project->engine()->editors()) {
        for (const ProjectFile* file : project->files()) {
            if (file->editorId() == editor.id && file->isModified() && !kinds.contains(editor.title.toLower()))
                kinds << editor.title.toLower();
        }
    }
    kinds.sort();
    bool discard = true;
    for (const QString& kind : std::as_const(kinds)) {
        if (!askQuestion(this, m_context.config(), QStringLiteral("showmsg_discard"), tr("Discard changes?"),
                         tr("Do you want to discard the changes made in %1?").arg(kind)))
            discard = false;
    }
    return discard;
}

// ---------------------------------------------------------------------------------------------
// Interface (presets and themes)

void MainWindow::applyInterface()
{
    Config& config = m_context.config();
    ThemeManager& theme = m_context.theme();

    QStringList engineDirs;
    for (Engine* engine : m_context.engines().engines())
        engineDirs << engine->dataDir();
    theme.setEngineDataDirs(engineDirs);

    const QString presetName = config.value(QStringLiteral("preset"), ThemeManager::DefaultPreset);
    Preset::Model model;
    const QString globalPreset = theme.presetPath(presetName);
    if (!globalPreset.isEmpty())
        Preset::PresetEngine::runFile(globalPreset, model);
    for (Engine* engine : m_context.engines().engines()) {
        const QString path = ThemeManager::findPreset({engine->userDataDir(), engine->dataDir()}, presetName);
        if (!path.isEmpty())
            Preset::PresetEngine::runFile(path, model);
    }
    for (const QString& error : std::as_const(model.errors))
        qWarning("preset: %s", qPrintable(error));

    auto choose = [&config](const char* key, const QString& fromPreset, QLatin1StringView fallback) {
        QString v = config.value(QString::fromLatin1(key));
        if (v.isEmpty())
            v = fromPreset;
        return v.isEmpty() ? QString(fallback) : v;
    };
    theme.setIconSet(choose("iconset", model.iconset, ThemeManager::DefaultIconSet));
    // DPI Scaling already scales the whole interface (main.cpp), so keep the style sizes as written.
    theme.setScale(1.0);
    if (theme.setStyle(choose("stylesheet", model.stylesheet, ThemeManager::DefaultStyle))) {
        QApplication::setPalette(theme.palette());
    }
    const int fontSize =
        std::clamp(config.intValue(QStringLiteral("interface_font_size"), ThemeManager::DefaultInterfaceFontSize),
                   ThemeManager::MinInterfaceFontSize, ThemeManager::MaxInterfaceFontSize);
    const QString styleSheet = ThemeManager::fontStyleSheet(fontSize) + theme.styleSheet();
    if (qApp->styleSheet() != styleSheet)
        qApp->setStyleSheet(styleSheet);
    theme.setColorSet(choose("colorset", model.colorset, ThemeManager::DefaultColorSet));
    m_context.actions().applyIcons(theme.iconSet());
    m_dock->setArrowIcons(theme.iconSet().icon(QStringLiteral("bottom_up")),
                          theme.iconSet().icon(QStringLiteral("bottom_down")));
    m_quickFind->setIcons(theme.iconSet());

    m_preset = model;
    // Rebuild the panels only for another preset or language, so Options > Apply keeps their state.
    const QString panelsKey = presetName + QLatin1Char('|') + config.value(QStringLiteral("language"));
    if (panelsKey != m_panelsKey) {
        m_panelsKey = panelsKey;
        for (ProjectView* view : projectViews())
            view->applyPreset(m_preset);
    }
    refreshToolBars();
}

// ---------------------------------------------------------------------------------------------
// Projects

void MainWindow::showProjectView(ProjectView* view)
{
    for (int i = 0; i < m_projectTabs->count(); ++i) {
        if (m_projectTabs->tabData(i).value<QObject*>() == view) {
            m_projectTabs->setCurrentIndex(i);
            return;
        }
    }
}

ProjectView* MainWindow::currentProjectView() const
{
    if (m_projectTabs->count() == 0)
        return nullptr;
    const QVariant tab = m_projectTabs->tabData(m_projectTabs->currentIndex());
    if (tab.toString() == kWelcomeTab)
        return nullptr;
    return qobject_cast<ProjectView*>(tab.value<QObject*>());
}

QList<ProjectView*> MainWindow::projectViews() const
{
    QList<ProjectView*> views;
    for (int i = 0; i < m_projectTabs->count(); ++i) {
        if (auto* view = qobject_cast<ProjectView*>(m_projectTabs->tabData(i).value<QObject*>()))
            views << view;
    }
    return views;
}

bool MainWindow::isWelcomeCurrent() const
{
    return currentProjectView() == nullptr;
}

} // namespace OFS
