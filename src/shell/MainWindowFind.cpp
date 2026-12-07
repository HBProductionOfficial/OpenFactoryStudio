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

QPlainTextEdit* MainWindow::searchTarget() const
{
    if (ProjectView* view = currentProjectView()) {
        if (CodeEditor* editor = view->currentCodeEditor())
            return editor;
    }
    return nullptr;
}

void MainWindow::setQuickFindOpen(bool open)
{
    m_context.config().setValue(QStringLiteral("show_quicksearch"), open);
    if (open) {
        m_quickFind->activate();
        return;
    }
    m_quickFind->hide();
    if (QPlainTextEdit* target = searchTarget())
        target->setFocus();
}

// 0 find, 1 replace, 2 replace all
void MainWindow::quickFind(int operation)
{
    QPlainTextEdit* target = searchTarget();
    const TextSearch search(m_quickFind->findText(), m_quickFind->options());
    if (!target && !m_quickFind->findText().isEmpty()) {
        bool found = false;
        if (operation == 0 && findItem(m_quickFind->findText(), &found)) {
            m_quickFind->setNotFound(!found);
            if (!found)
                QMessageBox::information(this, tr("Find"), tr("Nothing found!"));
        }
        return;
    }
    if (!target || search.isEmpty())
        return;
    if (!search.isValid()) {
        m_quickFind->setNotFound(true);
        m_quickFind->setToolTip(search.errorString());
        return;
    }
    m_quickFind->setToolTip(QString());
    bool found = false;
    switch (operation) {
    case 0:
        found = TextSearchOps::find(target, search, m_quickFind->isBackward(), m_quickFind->isCircular());
        break;
    case 1:
        found = TextSearchOps::replace(target, search, m_quickFind->replaceText(), m_quickFind->isBackward(),
                                       m_quickFind->isCircular());
        break;
    default:
        found = TextSearchOps::replaceAll(target, search, m_quickFind->replaceText()) > 0;
        break;
    }
    m_quickFind->setNotFound(!found);
    if (!found)
        QMessageBox::information(this, tr("Find"), tr("Nothing found!"));
}

bool MainWindow::findItem(const QString& text, bool* found)
{
    *found = false;
    ProjectView* view = currentProjectView();
    if (!view)
        return false;
    const QString editor = view->currentEditor();
    static const QRegularExpression pair(QStringLiteral("^(\\d+),(\\d+)$"));
    const QRegularExpressionMatch ids = pair.match(text);
    if (editor == EditorId::Sprites) {
        SpritePage* page = view->spritesEditor() ? view->spritesEditor()->page() : nullptr;
        if (!page || !page->file())
            return true;
        const int index =
            ids.hasMatch() ? page->file()->document().findSprite(ids.captured(1).toInt(), ids.captured(2).toInt()) : -1;
        if (index >= 0) {
            page->setCurrent(index);
            *found = true;
        }
        return true;
    }
    if (editor == EditorId::Sounds) {
        SoundPage* page = view->soundsEditor() ? view->soundsEditor()->page() : nullptr;
        if (!page || !page->file())
            return true;
        const int index =
            ids.hasMatch() ? page->file()->document().find(ids.captured(1).toInt(), ids.captured(2).toInt()) : -1;
        if (index >= 0)
            *found = page->setCurrent(index) || page->current() == index;
        return true;
    }
    if (editor == EditorId::Animations) {
        AnimationPage* page = view->animationsEditor() ? view->animationsEditor()->page() : nullptr;
        if (!page)
            return true;
        const QList<AirAnimation>& animations = page->document().animations();
        bool isNumber = false;
        const int number = text.toInt(&isNumber);
        const int count = int(animations.size());
        for (int step = 0; step < count; ++step) {
            const int i = (std::max(0, page->current()) + step) % count;
            const AirAnimation& a = animations[i];
            if ((isNumber && !text.contains(QLatin1Char(' ')) && a.number == number) ||
                (!a.name.isEmpty() && a.name.trimmed().compare(text.trimmed(), Qt::CaseInsensitive) == 0)) {
                page->setCurrent(i);
                *found = true;
                break;
            }
        }
        return true;
    }
    return false;
}

void MainWindow::showMultiLineFind()
{
    if (!m_multiFind) {
        m_multiFind = new MultiLineFindDialog(this);
        m_multiFind->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_multiFind, &MultiLineFindDialog::findRequested, this,
                [this](bool backward) { multiLineFind(0, backward); });
        connect(m_multiFind, &MultiLineFindDialog::replaceRequested, this,
                [this](bool backward) { multiLineFind(1, backward); });
        connect(m_multiFind, &MultiLineFindDialog::replaceAllRequested, this, [this] { multiLineFind(2, false); });
        connect(m_multiFind, &QDialog::finished, this,
                [this] { m_context.config().setValue(QStringLiteral("show_find_multi"), false); });
    }
    if (QPlainTextEdit* target = searchTarget()) {
        const QString selected = target->textCursor().selectedText();
        if (!selected.isEmpty())
            m_multiFind->setFindText(QString(selected).replace(QChar::ParagraphSeparator, QLatin1Char('\n')));
    }
    m_context.config().setValue(QStringLiteral("show_find_multi"), true);
    m_multiFind->show();
    m_multiFind->raise();
    m_multiFind->activateWindow();
}

// 0 find, 1 replace, 2 replace all
void MainWindow::multiLineFind(int operation, bool backward)
{
    QPlainTextEdit* target = searchTarget();
    if (!target || !m_multiFind)
        return;
    SearchOptions options;
    options.caseSensitive = m_multiFind->isCaseSensitive();
    const TextSearch search(m_multiFind->findText(), options);
    bool found = false;
    switch (operation) {
    case 0:
        found = TextSearchOps::find(target, search, backward, true);
        break;
    case 1:
        found = TextSearchOps::replace(target, search, m_multiFind->replaceText(), backward, true);
        break;
    default:
        found = TextSearchOps::replaceAll(target, search, m_multiFind->replaceText()) > 0;
        break;
    }
    if (!found)
        QApplication::beep();
}

void MainWindow::goToLineDialog(CodeEditor* editor)
{
    QInputDialog dialog(this);
    dialog.setObjectName(QStringLiteral("GoToDlg"));
    dialog.setWindowTitle(tr("Number"));
    dialog.setInputMode(QInputDialog::IntInput);
    dialog.setIntRange(1, 99999999);
    dialog.setIntValue(editor->cursorLine());
    if (dialog.exec() == QDialog::Accepted)
        editor->goToLine(dialog.intValue());
}

void MainWindow::runEngineTool(Engine* engine, const QString& actionId)
{
    ProjectView* view = currentProjectView();
    if (!view || view->engine() != engine)
        return;
    ToolContext context;
    context.parent = this;
    context.project = view->project();
    for (ProjectView* v : projectViews())
        context.projects << v->project();
    context.icon = [this](const QString& name) {
        return m_context.theme().iconSet().icon(name);
    };
    if (CodePage* page = view->currentCodePage(); page && !page->editor()->isReadOnly()) {
        QPointer<CodePage> target = page;
        context.insertText = [target](const QString& text) {
            if (target)
                target->insertText(text);
        };
    }
    QPointer<ProjectView> target = view;
    context.insertInEditor = [target](const QString& editorId, const QString& text) {
        if (!target)
            return;
        target->setCurrentEditor(editorId);
        if (CodePage* page = target->currentCodePage(); page && !page->editor()->isReadOnly())
            page->insertText(text);
    };
    if (SpritesEditor* sprites = view->spritesEditor(); sprites && sprites->page())
        context.spriteIndex = sprites->page()->current();
    context.saveFileName = [this](const QString& caption, const QString& path, const QString& filter) {
        return FileDialogs::getSaveFileName(this, caption, path, filter);
    };
    engine->runTool(actionId, context);
}

void MainWindow::refreshIssues()
{
    auto* model = qobject_cast<QStandardItemModel*>(m_dock->issuesView()->model());
    if (!model)
        return;
    model->removeRows(0, model->rowCount());
    const IconSet& icons = m_context.theme().iconSet();
    int errors = 0;
    int warnings = 0;
    for (ProjectView* view : projectViews()) {
        const auto& all = view->issues();
        for (auto it = all.cbegin(); it != all.cend(); ++it) {
            for (const Issue& issue : it.value()) {
                if (issue.severity == Issue::Severity::Error)
                    ++errors;
                else
                    ++warnings;
                QString icon = QStringLiteral("error");
                if (issue.severity == Issue::Severity::Warning || issue.severity == Issue::Severity::Deprecation)
                    icon = QStringLiteral("warning");
                else if (issue.severity == Issue::Severity::Information)
                    icon = QStringLiteral("information");
                const QString text = issue.fix.isEmpty()
                                         ? issue.message
                                         : issue.message + QStringLiteral(" ") + tr("Did you mean %1?").arg(issue.fix);
                auto* message = new QStandardItem(icons.icon(icon), text);
                message->setData(it.key(), Qt::UserRole);
                message->setData(QVariant::fromValue<QObject*>(view), Qt::UserRole + 1);
                message->setData(issue.line, Qt::UserRole + 2);
                message->setData(issue.fix, Qt::UserRole + 3);
                message->setData(issue.column, Qt::UserRole + 4);
                message->setData(issue.length, Qt::UserRole + 5);
                auto* file = new QStandardItem(QFileInfo(it.key()).fileName());
                file->setToolTip(asPlainText(QDir::toNativeSeparators(it.key())));
                auto* line = new QStandardItem(QString::number(issue.line + 1));
                model->appendRow({message, file, line});
            }
        }
    }
    m_dock->setIssueCounts(errors, warnings);
}

} // namespace OFS
