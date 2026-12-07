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

void MainWindow::saveFile(ProjectFile* file, bool asUtf8)
{
    if (!file)
        return;
    if (file->isUntitled()) {
        if (saveFileAs(file) && asUtf8)
            saveFile(file, true);
        return;
    }
    if (auto* code = qobject_cast<CodeFile*>(file); code && asUtf8) {
        QString error;
        if (!code->saveAsUtf8(&error))
            QMessageBox::warning(this, tr("Save"), error);
        return;
    }
    saveNow(file);
}

bool MainWindow::saveNow(ProjectFile* file)
{
    if (!confirmSave(file, m_context.config(), this))
        return false;
    if (file->canSaveAsync()) {
        QPointer<MainWindow> self(this);
        file->saveAsync([self](bool ok, const QString& error) {
            if (!ok && self)
                QMessageBox::warning(self, tr("Save"), error);
        });
        return true;
    }
    QString error;
    if (!file->save(&error)) {
        QMessageBox::warning(this, tr("Save"), error);
        return false;
    }
    return true;
}

void MainWindow::waitForTasks()
{
    while (!m_context.tasks().isEmpty())
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
}

void MainWindow::saveEditorFile(const QString& editorId, bool asUtf8)
{
    ProjectView* view = currentProjectView();
    if (!view)
        return;
    if (view->currentEditor() == editorId) {
        saveFile(view->currentFile(), asUtf8);
        return;
    }
    const QList<ProjectFile*> files = view->editorFiles(editorId);
    if (!files.isEmpty())
        saveFile(files.first(), asUtf8);
}

void MainWindow::newEditorFile(const QString& editorId)
{
    if (ProjectView* view = currentProjectView())
        view->newFile(editorId);
}

void MainWindow::openEditorFile(const QString& editorId)
{
    ProjectView* view = currentProjectView();
    if (!view)
        return;
    const EditorInfo info = view->engine()->editor(editorId);
    if (info.id.isEmpty() || (info.workspace != WorkspaceType::Code && editorId != EditorId::Sprites &&
                              editorId != EditorId::Animations && editorId != EditorId::Sounds))
        return;
    const QString key = editorId + QStringLiteral("_path");
    const QString start = m_context.config().value(key, view->project()->directory());
    const QString path = FileDialogs::getOpenFileName(this, tr("Open"), start, info.fileFilter);
    if (path.isEmpty())
        return;
    m_context.config().setValue(key, QFileInfo(path).absolutePath());
    QString error;
    if (!view->openFile(editorId, path, &error))
        QMessageBox::warning(this, tr("Open"), error);
}

void MainWindow::saveEditorFileAs(const QString& editorId)
{
    ProjectView* view = currentProjectView();
    if (!view)
        return;
    saveFileAs(view->currentEditor() == editorId ? view->currentFile() : view->editorFiles(editorId).value(0));
}

bool MainWindow::saveFileAs(ProjectFile* file)
{
    if (auto* sprites = qobject_cast<SpriteFile*>(file)) {
        ProjectView* view = currentProjectView();
        return view && view->spritesEditor() && view->spritesEditor()->saveAs(sprites, this);
    }
    auto* project = file ? qobject_cast<Project*>(file->parent()) : nullptr;
    if (!project)
        return false;
    if (qobject_cast<SoundFile*>(file)) {
        if (!confirmSave(file, m_context.config(), this))
            return false;
        const QString target = FileDialogs::getSaveFileName(this, tr("Save sounds as..."), project->suggestedPath(file),
                                                            tr("Sounds (*.snd);;All files (*.*)"));
        if (target.isEmpty())
            return false;
        const QString folder = QDir(project->directory()).absolutePath() + QLatin1Char('/');
        QString error;
        bool written = false;
        if (!project->archivePath().isEmpty() ||
            QFileInfo(target).absoluteFilePath().startsWith(folder, Qt::CaseInsensitive)) {
            written = file->saveAs(target, &error);
        } else {
            if (QMessageBox::question(this, tr("External file!"),
                                      tr("This file isn't a child of the project directory, so will be ignored on "
                                         "'Run in engine', 'Backup' and 'Save as' functions. Do you want to save it as "
                                         "copy?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return false;
            written = file->writeCopy(target, &error);
        }
        if (!written)
            QMessageBox::warning(this, tr("Save sounds as..."), error);
        return written;
    }
    const EditorInfo info = project->engine()->editor(file->editorId());
    const QString title = tr("Save %1 as...").arg(info.title.toLower());
    const QString target = FileDialogs::getSaveFileName(this, title, project->suggestedPath(file), info.fileFilter);
    if (target.isEmpty())
        return false;
    QString error;
    const QString folder = QDir(project->directory()).absolutePath() + QLatin1Char('/');
    if (!file->isUntitled() && !project->isMemoryOnly() && project->archivePath().isEmpty() &&
        !QFileInfo(target).absoluteFilePath().startsWith(folder, Qt::CaseInsensitive)) {
        if (QMessageBox::question(this, tr("External file!"),
                                  tr("This file isn't a child of the project directory, so will be ignored on "
                                     "'Run in engine', 'Backup' and 'Save as' functions. Do you want to save it as "
                                     "copy?"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return false;
        if (!file->writeCopy(target, &error)) {
            QMessageBox::warning(this, title, error);
            return false;
        }
        return true;
    }
    if (!file->saveAs(target, &error)) {
        QMessageBox::warning(this, title, error);
        return false;
    }
    m_context.config().setValue(file->editorId() + QStringLiteral("_path"), QFileInfo(target).absolutePath());
    return true;
}

void MainWindow::openProjectDialog()
{
    Config& config = m_context.config();
    QStringList filters;
    for (Engine* engine : m_context.engines().engines())
        filters << engine->projectFileFilter();
    const QString file = FileDialogs::getOpenFileName(
        this, tr("Open project"), config.value(QStringLiteral("proj_open_path")), filters.join(QStringLiteral(";;")));
    if (file.isEmpty())
        return;
    config.setValue(QStringLiteral("proj_open_path"), QFileInfo(file).absolutePath());
    openProject(file);
}

bool MainWindow::openProject(const QString& filePath)
{
    const QString path = QDir::fromNativeSeparators(QFileInfo(filePath).absoluteFilePath());
    if (Archives::formatOf(path))
        return openArchive(path);
    for (int i = 0; i < m_projectTabs->count(); ++i) {
        auto* view = qobject_cast<ProjectView*>(m_projectTabs->tabData(i).value<QObject*>());
        if (view && view->project()->filePath().compare(path, Qt::CaseInsensitive) == 0) {
            m_projectTabs->setCurrentIndex(i);
            return true;
        }
    }

    Engine* engine = nullptr;
    for (Engine* e : m_context.engines().engines()) {
        if (e->canOpen(path)) {
            engine = e;
            break;
        }
    }
    if (!engine) {
        QMessageBox::warning(this, tr("Open project"),
                             tr("'%1' is not a project of any supported engine.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    QString error;
    auto busy = std::make_unique<BusyWindow>(tr("Loading project..."), this, BusyWindow::Focus::Take);
    Project* project = engine->openProject(path, &error);
    if (!project) {
        busy.reset();
        QMessageBox::warning(this, tr("Open project"), error);
        m_context.history().remove(path);
        return false;
    }
    addProjectView(project, QString(), busy.get());
    m_context.history().add(project->name(), path);
    m_context.config().setValue(QStringLiteral("project_path"), project->directory());
    backupOnLoad(project);
    return true;
}

bool MainWindow::openRecentProject(const QString& filePath)
{
    if (!QFileInfo::exists(filePath)) {
        if (QMessageBox::question(this, tr("File not found!"),
                                  tr("The file '%1' doesn't exist. Do you want to remove it from the history?")
                                      .arg(QDir::fromNativeSeparators(filePath)),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) == QMessageBox::Yes)
            m_context.history().remove(filePath);
        return false;
    }
    return openProject(filePath);
}

void MainWindow::openArchiveDialog()
{
    Config& config = m_context.config();
    const QString file = FileDialogs::getOpenFileName(
        this, tr("Open archive"), config.value(QStringLiteral("proj_open_path")), Archives::openFilter());
    if (file.isEmpty())
        return;
    config.setValue(QStringLiteral("proj_open_path"), QFileInfo(file).absolutePath());
    openArchive(file);
}

bool MainWindow::openArchive(const QString& archivePath)
{
    const QString archive = QDir::fromNativeSeparators(QFileInfo(archivePath).absoluteFilePath());
    for (ProjectView* view : projectViews()) {
        if (view->project()->archivePath().compare(archive, Qt::CaseInsensitive) == 0) {
            for (int i = 0; i < m_projectTabs->count(); ++i) {
                if (m_projectTabs->tabData(i).value<QObject*>() == view)
                    m_projectTabs->setCurrentIndex(i);
            }
            return true;
        }
    }
    // The project is the first definitions file in the archive's order.
    QString error;
    const QList<Zip::Entry> entries = Archives::entries(archive, &error);
    QString main;
    for (const Zip::Entry& entry : entries) {
        if (entry.directory)
            continue;
        for (Engine* engine : m_context.engines().engines()) {
            if (engine->projectExtensions().contains(QFileInfo(entry.name).suffix(), Qt::CaseInsensitive)) {
                main = entry.name;
                break;
            }
        }
        if (!main.isEmpty())
            break;
    }
    if (main.isEmpty()) {
        QMessageBox::warning(this, tr("Open archive"),
                             error.isEmpty() ? tr("There is no project in '%1'.").arg(QDir::toNativeSeparators(archive))
                                             : error);
        m_context.history().remove(archive);
        return false;
    }
    QTemporaryDir extracted(QDir::tempPath() + QStringLiteral("/ofs-archive-XXXXXX"));
    if (!extracted.isValid() || !Archives::extract(archive, extracted.path(), &error)) {
        QMessageBox::warning(this, tr("Open archive"), error.isEmpty() ? extracted.errorString() : error);
        return false;
    }
    const QString mainPath = QDir(extracted.path()).filePath(main);
    Engine* engine = nullptr;
    for (Engine* e : m_context.engines().engines()) {
        if (e->canOpen(mainPath)) {
            engine = e;
            break;
        }
    }
    auto busy = std::make_unique<BusyWindow>(tr("Loading project..."), this, BusyWindow::Focus::Take);
    Project* project = engine ? engine->openProject(mainPath, &error) : nullptr;
    if (!project) {
        busy.reset();
        QMessageBox::warning(this, tr("Open archive"),
                             error.isEmpty() ? tr("'%1' is not a project of any supported engine.").arg(main) : error);
        return false;
    }
    extracted.setAutoRemove(false);
    project->setArchive(archive, extracted.path());
    addProjectView(project, QString(), busy.get());
    const int index = m_projectTabs->currentIndex();
    m_projectTabs->setTabToolTip(index, QDir::fromNativeSeparators(archive));
    m_context.history().add(project->name(), archive);
    backupOnLoad(project);
    return true;
}

void MainWindow::openSingleFileDialog()
{
    Config& config = m_context.config();
    QStringList filters;
    for (Engine* engine : m_context.engines().engines()) {
        if (!engine->singleFileFilter().isEmpty())
            filters << engine->singleFileFilter();
    }
    const QStringList files = FileDialogs::getOpenFileNames(
        this, tr("Open file"), config.value(QStringLiteral("proj_open_path")), filters.join(QStringLiteral(";;")));
    if (files.isEmpty())
        return;
    config.setValue(QStringLiteral("proj_open_path"), QFileInfo(files.first()).absolutePath());
    for (const QString& file : files) {
        QString error;
        Project* project = nullptr;
        for (Engine* engine : m_context.engines().engines()) {
            project = engine->openSingleFile(file, &error);
            if (project)
                break;
        }
        if (!project) {
            QMessageBox::warning(this, tr("Open file"), error);
            continue;
        }
        addProjectView(project, project->editorIds().value(0));
        m_projectTabs->setTabToolTip(m_projectTabs->currentIndex(), project->filePath());
    }
}

void MainWindow::saveProjectAs()
{
    ProjectView* view = currentProjectView();
    if (!view)
        return;
    Project* project = view->project();
    if (project->isSingleFile()) {
        if (ProjectFile* file = project->file(project->filePath()))
            saveFileAs(file);
        else if (!view->editorFiles(view->editorIds().value(0)).isEmpty())
            saveFileAs(view->editorFiles(view->editorIds().value(0)).first());
        return;
    }
    Config& config = m_context.config();
    QString folder = config.value(QStringLiteral("proj_save_path"));
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = project->isMemoryOnly() || !project->archivePath().isEmpty() ? QDir::homePath() : project->directory();
    const QString suggestion = QDir(folder).filePath(QFileInfo(project->filePath()).fileName());
    QStringList patterns;
    for (const QString& extension : project->engine()->projectExtensions())
        patterns << QStringLiteral("*.") + extension;
    const QString target = FileDialogs::getSaveFileName(
        this, tr("Save project as..."), suggestion,
        tr("%1 project (%2)").arg(project->engine()->displayName(), patterns.join(QLatin1Char(' '))));
    if (target.isEmpty())
        return;
    config.setValue(QStringLiteral("proj_save_path"), QFileInfo(target).absolutePath());
    QString error;
    if (!project->writeCopyTo(target, &error)) {
        QMessageBox::warning(this, tr("Save project as..."), error);
        return;
    }
    replaceProject(view, target);
}

bool MainWindow::replaceProject(ProjectView* view, const QString& filePath)
{
    int index = -1;
    for (int i = 0; i < m_projectTabs->count(); ++i) {
        if (m_projectTabs->tabData(i).value<QObject*>() == view)
            index = i;
    }
    const QString editor = view->currentEditor();
    closeProject(index, false);
    if (!openProject(filePath))
        return false;
    const int opened = m_projectTabs->currentIndex();
    if (index >= 0 && opened != index) {
        m_projectTabs->moveTab(opened, index);
        m_projectTabs->setCurrentIndex(index);
    }
    if (ProjectView* reopened = currentProjectView(); reopened && reopened->editorIds().contains(editor))
        reopened->setCurrentEditor(editor);
    return true;
}

void MainWindow::restartAutosave()
{
    if (!m_autosave) {
        m_autosave = new QTimer(this);
        m_autosave->setObjectName(QStringLiteral("autosaveTimer"));
        connect(m_autosave, &QTimer::timeout, this, &MainWindow::autosave);
    }
    const int minutes = qBound(0, m_context.config().intValue(QStringLiteral("autosave_interval"), 0), 99);
    m_autosave->stop();
    if (minutes > 0)
        m_autosave->start(minutes * 60 * 1000);
}

void MainWindow::autosave()
{
    const bool asyncOnly = m_context.config().boolValue(QStringLiteral("autosave_async"), true);
    for (ProjectView* view : projectViews()) {
        for (ProjectFile* file : view->project()->files()) {
            if (!file->isModified() || file->isUntitled())
                continue;
            if (file->canSaveAsync()) {
                const QString path = file->path();
                file->saveAsync([path](bool ok, const QString& error) {
                    if (!ok)
                        qWarning("auto save of %s failed: %s", qPrintable(path), qPrintable(error));
                });
                continue;
            }
            if (asyncOnly)
                continue;
            QString error;
            if (!file->save(&error))
                qWarning("auto save of %s failed: %s", qPrintable(file->path()), qPrintable(error));
        }
    }
}

void MainWindow::fileChangedOnDisk(ProjectFile* changed)
{
    QPointer<ProjectFile> file(changed);
    if (!file || m_reloadQuestions.contains(file))
        return;
    Config& config = m_context.config();
    const QString key = QStringLiteral("showmsg_reload_file");
    const StoredAnswer setting = storedAnswer(config, key);
    if (setting == StoredAnswer::Never)
        return;
    bool reload = setting == StoredAnswer::Always;
    if (!reload || file->isModified()) {
        const QString text = tr("The file '%1' has been modified. Do you want to reload all other instances of "
                                "this file now?")
                                 .arg(file->path());
        m_reloadQuestions.insert(file);
        if (reload) {
            reload = QMessageBox::question(this, tr("File modified"), text, QMessageBox::Yes | QMessageBox::No,
                                           QMessageBox::Yes) == QMessageBox::Yes;
        } else {
            reload = askQuestion(this, config, key, tr("File modified"), text);
        }
        m_reloadQuestions.remove(changed);
        if (!file)
            return;
    }
    if (!reload)
        return;
    QString error;
    if (!file->load(&error))
        QMessageBox::warning(this, tr("File modified"), error);
}

void MainWindow::createBackup()
{
    ProjectView* view = currentProjectView();
    if (!view || view->project()->isMemoryOnly())
        return;
    QString error;
    if (Backup::create(*view->project(), QDateTime::currentDateTime(), false, &error).isEmpty())
        QMessageBox::warning(this, tr("Create backup"), error);
}

void MainWindow::loadBackup()
{
    ProjectView* view = currentProjectView();
    if (!view)
        return;
    Project* project = view->project();
    BackupDialog dialog(Backup::list(*project), this);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedBackup().isEmpty())
        return;
    QString error;
    if (!Backup::restore(*project, dialog.selectedBackup(), &error)) {
        QMessageBox::warning(this, tr("Restore backup"), error);
        return;
    }
    replaceProject(view, project->filePath());
}

void MainWindow::backupOnLoad(Project* project)
{
    if (!project || project->isMemoryOnly() || project->isSingleFile() ||
        !m_context.config().boolValue(QStringLiteral("backup_onload"), false))
        return;
    QString error;
    if (Backup::create(*project, QDateTime::currentDateTime(), true, &error).isEmpty())
        qWarning("backup on load failed: %s", qPrintable(error));
}

} // namespace OFS
