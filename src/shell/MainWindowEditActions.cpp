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

void MainWindow::connectEditActions()
{
    ActionRegistry& actions = m_context.actions();
    auto on = [&actions, this](const QString& id, auto slot) {
        if (QAction* a = actions.action(id))
            connect(a, &QAction::triggered, this, slot);
    };
    auto textTarget = [this]() -> QWidget* {
        QWidget* focus = QApplication::focusWidget();
        if (qobject_cast<QPlainTextEdit*>(focus) || qobject_cast<QLineEdit*>(focus))
            return focus;
        ProjectView* view = currentProjectView();
        return view ? view->currentCodeEditor() : nullptr;
    };
    auto forText = [textTarget](auto plain, auto line) {
        return [textTarget, plain, line] {
            QWidget* w = textTarget();
            if (auto* p = qobject_cast<QPlainTextEdit*>(w))
                (p->*plain)();
            else if (auto* l = qobject_cast<QLineEdit*>(w))
                (l->*line)();
        };
    };
    auto spriteUndo = [this]() -> QUndoStack* {
        ProjectView* view = currentProjectView();
        QTabWidget* tabs = view ? view->fileTabs(view->currentEditor()) : nullptr;
        if (auto* sounds = tabs ? qobject_cast<SoundPage*>(tabs->currentWidget()) : nullptr)
            return sounds->file() ? sounds->file()->undoStack() : nullptr;
        auto* page = tabs ? qobject_cast<SpritePage*>(tabs->currentWidget()) : nullptr;
        if (page && page->imageMode())
            return page->imageEditor()->undoStack();
        return page && page->file() ? page->file()->undoStack() : nullptr;
    };
    // The Animations editor's graphic mode edits the text, so it uses the text's history.
    auto animationPage = [this]() -> AnimationPage* {
        ProjectView* view = currentProjectView();
        QTabWidget* tabs = view ? view->fileTabs(view->currentEditor()) : nullptr;
        return tabs ? qobject_cast<AnimationPage*>(tabs->currentWidget()) : nullptr;
    };
    auto backgroundsPage = [this]() -> BackgroundsPage* {
        ProjectView* view = currentProjectView();
        QTabWidget* tabs = view ? view->fileTabs(view->currentEditor()) : nullptr;
        return tabs ? qobject_cast<BackgroundsPage*>(tabs->currentWidget()) : nullptr;
    };
    auto undoRedo = [textTarget, spriteUndo, animationPage, backgroundsPage](bool redo) {
        return [textTarget, spriteUndo, animationPage, backgroundsPage, redo] {
            QWidget* w = textTarget();
            if (auto* p = qobject_cast<QPlainTextEdit*>(w))
                redo ? p->redo() : p->undo();
            else if (auto* l = qobject_cast<QLineEdit*>(w))
                redo ? l->redo() : l->undo();
            else if (QUndoStack* stack = spriteUndo())
                redo ? stack->redo() : stack->undo();
            else if (AnimationPage* page = animationPage(); page && page->file())
                redo ? page->file()->document()->redo() : page->file()->document()->undo();
            else if (BackgroundsPage* bg = backgroundsPage(); bg && bg->file())
                redo ? bg->file()->document()->redo() : bg->file()->document()->undo();
        };
    };
    on("edit_undo", undoRedo(false));
    on("edit_redo", undoRedo(true));
    auto spritesEditing = [this]() -> SpritesEditor* {
        ProjectView* view = currentProjectView();
        SpritesEditor* sprites = view ? view->spritesEditor() : nullptr;
        if (!sprites || view->currentEditor() != EditorId::Sprites || !sprites->page())
            return nullptr;
        return sprites;
    };
    enum class Clip
    {
        Cut,
        Copy,
        Paste,
    };
    auto animationsEditing = [this]() -> AnimationsEditor* {
        ProjectView* view = currentProjectView();
        AnimationsEditor* animations = view ? view->animationsEditor() : nullptr;
        if (!animations || view->currentEditor() != EditorId::Animations || !animations->page() ||
            animations->page()->textMode())
            return nullptr;
        return animations;
    };
    auto soundEditing = [this]() -> SoundPage* {
        ProjectView* view = currentProjectView();
        SoundsEditor* sounds = view ? view->soundsEditor() : nullptr;
        if (!sounds || view->currentEditor() != EditorId::Sounds)
            return nullptr;
        return sounds->page();
    };
    auto clipboard = [textTarget, spritesEditing, animationsEditing, soundEditing, forText](Clip clip) {
        std::function<void()> text;
        if (clip == Clip::Cut)
            text = forText(&QPlainTextEdit::cut, &QLineEdit::cut);
        else if (clip == Clip::Copy)
            text = forText(&QPlainTextEdit::copy, &QLineEdit::copy);
        else
            text = forText(&QPlainTextEdit::paste, &QLineEdit::paste);
        return [textTarget, spritesEditing, animationsEditing, soundEditing, text, clip] {
            if (textTarget()) {
                text();
            } else if (SoundPage* sound = soundEditing()) {
                if (clip == Clip::Cut)
                    sound->cutSelection();
                else if (clip == Clip::Copy)
                    sound->copySelection();
                else
                    sound->paste();
            } else if (AnimationsEditor* animations = animationsEditing()) {
                if (clip == Clip::Cut)
                    animations->cutBox();
                else if (clip == Clip::Copy)
                    animations->copyBox();
                else
                    animations->pasteBox();
            } else if (SpritesEditor* sprites = spritesEditing()) {
                if (sprites->imageMode()) {
                    if (clip == Clip::Copy)
                        sprites->copyImage();
                    else if (clip == Clip::Paste)
                        sprites->pasteImage();
                } else if (clip == Clip::Cut) {
                    sprites->cutSprite();
                } else if (clip == Clip::Copy) {
                    sprites->copySprite();
                } else {
                    sprites->pasteSprite();
                }
            }
        };
    };
    on("edit_cut", clipboard(Clip::Cut));
    on("edit_copy", clipboard(Clip::Copy));
    on("edit_paste", clipboard(Clip::Paste));

    auto withCode = [this](auto fn) {
        return [this, fn] {
            if (ProjectView* view = currentProjectView()) {
                if (CodeEditor* editor = view->currentCodeEditor())
                    fn(editor);
            }
        };
    };
    on("code_comment", withCode([](CodeEditor* e) { e->toggleComment(); }));
    on("code_autoindent", withCode([](CodeEditor* e) { e->autoIndentSelection(); }));
    on("code_autoformat", withCode([](CodeEditor* e) { e->autoFormatSelection(); }));
    on("code_fold_all", withCode([](CodeEditor* e) { e->foldAll(); }));
    on("code_unfold_all", withCode([](CodeEditor* e) { e->unfoldAll(); }));
    on("code_goto", withCode([this](CodeEditor* e) { goToLineDialog(e); }));
    on("code_goto_definition", withCode([](CodeEditor* e) { e->goToDefinition(); }));
    on("code_find_references", withCode([](CodeEditor* e) { e->findReferences(); }));
    on("code_rename", withCode([this](CodeEditor* e) { currentProjectView()->navigator()->renameState(e); }));
    on("code_bookmark_toggle", withCode([](CodeEditor* e) { e->toggleBookmark(); }));
    on("code_bookmark_next", withCode([](CodeEditor* e) { e->nextBookmark(); }));
    on("code_bookmark_prev", withCode([](CodeEditor* e) { e->previousBookmark(); }));
    on("view_command_palette", [this] {
        QuickPicker::open(this, tr("Type the name of a command"),
                          QuickPicker::commandEntries(m_context.actions(), {QStringLiteral("view_command_palette")}));
    });
    on("view_quick_open", [this] {
        if (ProjectView* view = currentProjectView())
            view->navigator()->quickOpen(this);
    });
    on("nav_back", [this] {
        if (ProjectView* view = currentProjectView())
            view->navigator()->back();
    });
    on("nav_forward", [this] {
        if (ProjectView* view = currentProjectView())
            view->navigator()->forward();
    });
    on("help_search", [this] {
        if (ProjectView* view = currentProjectView()) {
            CodeEditor* editor = view->currentCodeEditor();
            if (editor && editor->isVisible())
                editor->searchHelp();
            else
                view->searchHelp({});
        }
    });
    on("edit_find_replace", [this] {
        if (!currentProjectView())
            return;
        if (QPlainTextEdit* target = searchTarget()) {
            const QString selected = target->textCursor().selectedText();
            if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator))
                m_quickFind->setFindText(selected);
        }
        setQuickFindOpen(true);
    });
    on("edit_find_replace_multi", [this] { showMultiLineFind(); });
    auto currentTemplates = [this]() -> ControllerTemplatesWidget* {
        ProjectView* view = currentProjectView();
        CodePage* page = view ? view->currentCodePage() : nullptr;
        return page ? qobject_cast<ControllerTemplatesWidget*>(page->sidePanel()) : nullptr;
    };
    auto editTemplate = [this, currentTemplates](bool create) {
        ControllerTemplatesWidget* templates = currentTemplates();
        if (!templates || (!create && templates->selectedName().isEmpty()))
            return;
        StateControllerDialog dialog(currentProjectView()->engine()->syntax(), this);
        if (!create)
            dialog.setText(templates->templateText(templates->selectedName()));
        if (dialog.exec() != QDialog::Accepted)
            return;
        QString error;
        bool ok = false;
        if (create) {
            QDir().mkpath(templates->userDir());
            QString path = FileDialogs::getSaveFileName(this, tr("Save State controller"), templates->userDir(),
                                                        tr("State controller (*.sctrl)"));
            if (path.isEmpty())
                return;
            if (QFileInfo(path).suffix().isEmpty())
                path += QStringLiteral(".sctrl");
            ok = templates->saveTemplateAs(path, dialog.text(), &error);
        } else {
            ok = templates->saveTemplate(templates->selectedName(), dialog.text(), &error);
        }
        if (!ok && !error.isEmpty())
            QMessageBox::warning(this, QApplication::applicationDisplayName(), error);
    };
    for (Engine* engine : m_context.engines().engines()) {
        for (const QString& id : engine->toolActions()) {
            if (QAction* a = actions.action(id))
                connect(a, &QAction::triggered, this, [this, engine, id] { runEngineTool(engine, id); });
        }
    }
    for (const QString& action : SpritesEditor::actionIds()) {
        on(action, [this, action] {
            ProjectView* view = currentProjectView();
            if (view && action == QLatin1String("thumb_save") && view->currentEditor() == EditorId::Animations &&
                view->animationsEditor()) {
                view->animationsEditor()->perform(action);
                return;
            }
            if (view && action.startsWith(QLatin1String("org_")) && view->performOrganizer(action))
                return;
            ensureEditor(view, EditorId::Sprites);
            const bool done = view && view->spritesEditor() && view->spritesEditor()->perform(action);
            if (!done && action == QLatin1String("spr_edit_img"))
                refreshActionStates(); // nothing to edit: the action unchecks again
        });
    }
    for (const QString& action : PalettesPanel::actionIds()) {
        on(action, [this, action] {
            ProjectView* view = currentProjectView();
            ensureEditor(view, EditorId::Sprites);
            if (view && view->spritesEditor())
                view->spritesEditor()->palettes()->perform(action);
        });
    }
    for (const QString& action : BackgroundsEditor::actionIds()) {
        on(action, [this, action] {
            ProjectView* view = currentProjectView();
            ensureEditor(view, EditorId::Backgrounds);
            if (view && view->backgroundsEditor())
                view->backgroundsEditor()->perform(action);
            refreshActionStates();
        });
    }
    for (const QString& action : SoundsEditor::actionIds()) {
        on(action, [this, action] {
            ProjectView* view = currentProjectView();
            ensureEditor(view, EditorId::Sounds);
            if (view && view->soundsEditor())
                view->soundsEditor()->perform(action);
            refreshActionStates();
        });
    }
    auto exclusive = [this, &actions](std::initializer_list<const char*> ids) {
        auto* group = new QActionGroup(this);
        group->setExclusive(true);
        for (const char* id : ids) {
            if (QAction* a = actions.action(QString::fromLatin1(id)))
                group->addAction(a);
        }
    };
    exclusive({"snd_tool_offset", "snd_tool_zoom", "snd_tool_select", "snd_tool_move", "snd_tool_hresize",
               "snd_tool_vresize"});
    exclusive({"snd_play", "snd_play_loop", "snd_pause", "snd_stop"});
    exclusive({"bgs_play", "bgs_pause", "bgs_stop"});
    if (QAction* stop = actions.action(QStringLiteral("bgs_stop")))
        stop->setChecked(true);
    if (QAction* select = actions.action(QStringLiteral("snd_tool_select")))
        select->setChecked(true);
    for (const QString& action : AnimationsEditor::actionIds()) {
        on(action, [this, action] {
            ProjectView* view = currentProjectView();
            ensureEditor(view, EditorId::Animations);
            if (view && view->animationsEditor())
                view->animationsEditor()->perform(action);
            refreshActionStates();
        });
    }
    on("anim_import_proj", [this] {
        ProjectView* view = currentProjectView();
        if (!view || !view->animationsEditor())
            return;
        QList<AnimationsEditor::ImportSource> sources;
        for (ProjectView* other : projectViews()) {
            AnimationsEditor* animations = other->animationsEditor();
            if (other == view || !animations || !animations->page())
                continue;
            AnimationsEditor::ImportSource source;
            source.name = other->project()->name();
            source.lines = AirEdits::lines(animations->page()->file()->document());
            if (SpritesEditor* sprites = other->spritesEditor(); sprites && sprites->page())
                source.sprites = &sprites->page()->file()->document();
            sources << source;
        }
        view->animationsEditor()->importFromProject(sources);
    });
    on("snd_import_proj", [this] {
        ProjectView* view = currentProjectView();
        if (!view || !view->soundsEditor())
            return;
        QList<QPair<QString, const SoundDocument*>> sources;
        for (ProjectView* other : projectViews()) {
            SoundsEditor* sounds = other->soundsEditor();
            if (other != view && sounds && sounds->page())
                sources << qMakePair(other->project()->name(), &sounds->page()->file()->document());
        }
        view->soundsEditor()->importFromProject(sources);
    });
    on("spr_import_proj", [this] {
        ProjectView* view = currentProjectView();
        if (!view || !view->spritesEditor())
            return;
        QList<QPair<QString, const SpriteDocument*>> sources;
        for (ProjectView* other : projectViews()) {
            SpritesEditor* sprites = other->spritesEditor();
            if (other != view && sprites && sprites->page())
                sources << qMakePair(other->project()->name(), &sprites->page()->file()->document());
        }
        view->spritesEditor()->importFromProject(sources);
    });
    auto* tools = new QActionGroup(this);
    tools->setExclusive(true);
    for (const char* id :
         {"spr_tool_canvasmove", "spr_tool_selmove", "spr_tool_rectsel", "spr_tool_freesel", "spr_tool_magicwand",
          "spr_tool_picker", "spr_tool_pen", "spr_tool_eraser", "spr_tool_remap_pen", "spr_tool_paintbucket"}) {
        if (QAction* a = actions.action(QString::fromLatin1(id)))
            tools->addAction(a);
    }
    on("st_var_list", [this] {
        for (ProjectView* view : projectViews())
            view->refreshOutlines();
    });
    on("st_var_log", [this] {
        ProjectView* view = currentProjectView();
        CodePage* page = view ? view->currentCodePage() : nullptr;
        if (!page || page->editor()->isReadOnly())
            return;
        const VariableUsage usage = view->engine()->variableUsage(
            *view->project(), page->property("editorId").toString(), page->editor()->toPlainText());
        if (usage.isEmpty())
            return;
        VariableLogDialog dialog(this);
        if (dialog.exec() == QDialog::Accepted)
            page->insertText(variableLog(usage, dialog.options()));
    });
    on("st_sctrl_new", [editTemplate] { editTemplate(true); });
    on("st_sctrl_edit", [editTemplate] { editTemplate(false); });
    on("st_sctrl_delete", [this, currentTemplates] {
        ControllerTemplatesWidget* templates = currentTemplates();
        const QString name = templates ? templates->selectedName() : QString();
        if (name.isEmpty())
            return;
        if (m_context.config().boolValue(QStringLiteral("confirm_delete"), true) &&
            QMessageBox::question(this, QApplication::applicationDisplayName(),
                                  tr("Delete the state controller '%1'?").arg(name)) != QMessageBox::Yes)
            return;
        QString error;
        if (!templates->deleteTemplate(name, &error))
            QMessageBox::warning(this, QApplication::applicationDisplayName(), error);
    });
    auto editSnippet = [this](bool create) {
        ProjectView* view = currentProjectView();
        CodePage* page = view ? view->currentCodePage() : nullptr;
        if (!page)
            return;
        Engine* engine = view->engine();
        Snippet snippet;
        if (!create) {
            const Snippet* current = engine->snippets().find(page->currentSnippet());
            if (!current)
                return;
            snippet = *current;
        }
        SnippetEditorDialog dialog(snippet, engine->userSnippetDir(), engine->syntax(), this);
        connect(&dialog, &SnippetEditorDialog::saved, this, [this, engine](const QString& path) {
            engine->reloadSnippets();
            for (ProjectView* v : projectViews()) {
                if (v->engine() == engine)
                    v->refreshSnippets();
            }
            if (ProjectView* current = currentProjectView()) {
                if (CodePage* p = current->currentCodePage())
                    p->setCurrentSnippet(QFileInfo(path).completeBaseName());
            }
        });
        dialog.exec();
    };
    on("code_snippet_new", [editSnippet] { editSnippet(true); });
    on("code_snippet_edit", [editSnippet] { editSnippet(false); });
    on("code_snippet_insert", [this] {
        ProjectView* view = currentProjectView();
        CodePage* page = view ? view->currentCodePage() : nullptr;
        if (!page || page->editor()->isReadOnly())
            return;
        const Snippet* snippet = view->engine()->snippets().find(page->currentSnippet());
        if (!snippet)
            return;
        QHash<QString, QString> values;
        if (!snippet->fields.isEmpty() && !SnippetFieldsDialog::ask(this, *snippet, &values))
            return;
        page->insertSnippet(*snippet, values);
    });
    auto withPage = [this](bool forward, bool deprecations) {
        return [this, forward, deprecations] {
            if (ProjectView* view = currentProjectView()) {
                if (CodePage* page = view->currentCodePage())
                    page->goToIssue(forward, deprecations);
            }
        };
    };
    on("code_next_error", withPage(true, false));
    on("code_prev_error", withPage(false, false));
    on("code_next_deprecation", withPage(true, true));
    on("code_prev_deprecation", withPage(false, true));
    if (QAction* codeBar = actions.action(QStringLiteral("view_code_bar"))) {
        connect(codeBar, &QAction::toggled, this, [this](bool visible) {
            for (ProjectView* view : projectViews())
                view->setCodeToolBarsVisible(visible);
        });
    }
    m_dock->issuesView()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_dock->issuesView(), &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex first = m_dock->issuesView()->indexAt(pos).siblingAtColumn(0);
        auto* view = qobject_cast<ProjectView*>(first.data(Qt::UserRole + 1).value<QObject*>());
        const QString fix = first.data(Qt::UserRole + 3).toString();
        auto* file =
            view ? qobject_cast<CodeFile*>(view->project()->file(first.data(Qt::UserRole).toString())) : nullptr;
        if (!file || fix.isEmpty())
            return;
        const int line = first.data(Qt::UserRole + 2).toInt();
        const int column = first.data(Qt::UserRole + 4).toInt();
        const int length = first.data(Qt::UserRole + 5).toInt();
        const QString was = file->document()->findBlockByNumber(line).text().mid(column, length);
        QMenu menu;
        menu.addAction(tr("Change to %1").arg(fix), this, [file, line, column, length, was, fix] {
            applyFix(*file->document(), line, column, length, was, fix);
        });
        menu.exec(m_dock->issuesView()->viewport()->mapToGlobal(pos));
    });
    connect(m_dock->issuesView(), &QTableView::doubleClicked, this, [this](const QModelIndex& index) {
        const QModelIndex first = index.siblingAtColumn(0);
        auto* view = qobject_cast<ProjectView*>(first.data(Qt::UserRole + 1).value<QObject*>());
        if (!view)
            return;
        for (int i = 0; i < m_projectTabs->count(); ++i) {
            if (m_projectTabs->tabData(i).value<QObject*>() == view)
                m_projectTabs->setCurrentIndex(i);
        }
        view->showFileLine(first.data(Qt::UserRole).toString(), first.data(Qt::UserRole + 2).toInt() + 1);
    });
    auto spritePage = [this]() -> SpritePage* {
        ProjectView* view = currentProjectView();
        QTabWidget* tabs = view ? view->fileTabs(view->currentEditor()) : nullptr;
        return tabs ? qobject_cast<SpritePage*>(tabs->currentWidget()) : nullptr;
    };
    auto zoom = [this, spritePage, animationPage, backgroundsPage,
                 soundEditing](void (GraphicsView::*graphic)(), void (ImageCanvas::*image)(),
                               std::function<void(CodeEditor*)> code, void (WaveformView::*wave)() = nullptr,
                               std::optional<EngineWorkspace::Zoom> engineStep = std::nullopt) {
        return
            [this, spritePage, animationPage, backgroundsPage, soundEditing, graphic, image, code, wave, engineStep] {
                ProjectView* view = currentProjectView();
                if (SoundPage* sound = soundEditing()) {
                    if (wave)
                        (sound->view()->*wave)();
                } else if (EngineWorkspace* engine = view ? view->currentWorkspace() : nullptr) {
                    if (engineStep)
                        engine->zoom(*engineStep);
                } else if (AnimationPage* animation = animationPage(); animation && !animation->textMode()) {
                    (animation->view()->*graphic)();
                } else if (BackgroundsPage* backgrounds = backgroundsPage()) {
                    (backgrounds->view()->*graphic)();
                } else if (SpritePage* page = spritePage()) {
                    if (!page->imageMode())
                        (page->view()->*graphic)();
                    else if (image)
                        (page->imageEditor()->canvas()->*image)();
                } else if (code && view && view->currentCodeEditor()) {
                    code(view->currentCodeEditor());
                }
            };
    };
    using EngineZoom = EngineWorkspace::Zoom;
    on("view_zoomin", zoom(
                          &GraphicsView::zoomIn, &ImageCanvas::zoomIn, [](CodeEditor* e) { e->zoomIn(); },
                          &WaveformView::zoomIn, EngineZoom::In));
    on("view_zoomout", zoom(
                           &GraphicsView::zoomOut, &ImageCanvas::zoomOut, [](CodeEditor* e) { e->zoomOut(); },
                           &WaveformView::zoomOut, EngineZoom::Out));
    on("view_zoomreset", zoom(
                             &GraphicsView::zoomReset, &ImageCanvas::zoomReset, [](CodeEditor* e) { e->resetZoom(); },
                             &WaveformView::zoomReset, EngineZoom::Actual));
    on("view_zoomfit",
       zoom(&GraphicsView::zoomFit, &ImageCanvas::zoomFit, {}, &WaveformView::zoomFit, EngineZoom::Fit));
    on("view_center_origin", zoom(&GraphicsView::centerOrigin, nullptr, {}));

    on("file_save", [this] {
        ProjectView* view = currentProjectView();
        if (!view)
            return;
        const QList<ProjectFile*> files = view->project()->files();
        const bool modified = std::any_of(files.cbegin(), files.cend(), [](ProjectFile* f) { return f->isModified(); });
        std::unique_ptr<BusyWindow> busy;
        if (modified)
            busy = std::make_unique<BusyWindow>(tr("Saving..."), this);
        for (ProjectFile* file : view->project()->files()) {
            if (file->isUntitled() && file->isModified() && !saveFileAs(file))
                return;
        }
        for (ProjectFile* file : view->project()->files()) {
            if (file->isModified() && !file->isUntitled() && !saveNow(file))
                return;
        }
    });
    on("editor_save", [this] {
        if (ProjectView* view = currentProjectView())
            saveFile(view->currentFile(), false);
    });
    auto forCurrentEditor = [this](void (MainWindow::*fn)(const QString&)) {
        return [this, fn] {
            if (ProjectView* view = currentProjectView())
                (this->*fn)(view->currentEditor());
        };
    };
    on("editor_new", forCurrentEditor(&MainWindow::newEditorFile));
    on("editor_open", forCurrentEditor(&MainWindow::openEditorFile));
    on("editor_saveas", forCurrentEditor(&MainWindow::saveEditorFileAs));
    for (Engine* engine : m_context.engines().engines()) {
        for (const EditorInfo& info : engine->editors()) {
            if (info.actionPrefix.isEmpty())
                continue;
            const QString editor = info.id;
            auto action = [&actions, &info](const char* suffix) {
                return actions.action(info.actionPrefix + QLatin1Char('_') + QLatin1String(suffix));
            };
            if (QAction* a = action("new"))
                connect(a, &QAction::triggered, this, [this, editor] { newEditorFile(editor); });
            if (QAction* a = action("open"))
                connect(a, &QAction::triggered, this, [this, editor] { openEditorFile(editor); });
            if (QAction* a = action("save"))
                connect(a, &QAction::triggered, this, [this, editor] { saveEditorFile(editor, false); });
            if (QAction* a = action("saveas"))
                connect(a, &QAction::triggered, this, [this, editor] { saveEditorFileAs(editor); });
            if (QAction* a = action("saveas_utf8"))
                connect(a, &QAction::triggered, this, [this, editor] { saveEditorFile(editor, true); });
        }
    }
}

} // namespace OFS
