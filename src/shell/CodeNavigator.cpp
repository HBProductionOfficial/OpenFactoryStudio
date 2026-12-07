#include "shell/CodeNavigator.h"

#include "core/anims/AirDocument.h"
#include "core/code/CodeEditor.h"
#include "core/editors/EditorInfo.h"
#include "core/engine/Engine.h"
#include "core/project/ContentPaths.h"
#include "core/project/Project.h"
#include "core/project/ProjectFile.h"
#include "core/project/ProjectSearch.h"
#include "core/sounds/SoundDocument.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/QtImages.h"
#include "core/sprites/SpriteFile.h"
#include "shell/AdvancedSearchPanel.h"
#include "shell/AnimationPage.h"
#include "shell/BottomDock.h"
#include "shell/CodePage.h"
#include "shell/ProjectView.h"
#include "shell/QuickPicker.h"
#include "shell/SoundPage.h"
#include "shell/SpritePage.h"
#include "shell/dialogs/ModelPreviewDialog.h"

#include <QBuffer>
#include <QCursor>
#include <QFileInfo>
#include <QImage>
#include <QInputDialog>
#include <QMessageBox>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextDocument>
#include <QToolTip>

namespace OFS {

namespace {

constexpr int kPreviewSize = 160;

QString capitalized(QString text)
{
    if (!text.isEmpty())
        text[0] = text.at(0).toUpper();
    return text;
}

QString imageHtml(const QImage& image)
{
    if (image.isNull())
        return {};
    QImage shown = image;
    if (shown.width() > kPreviewSize || shown.height() > kPreviewSize)
        shown = shown.scaled(kPreviewSize, kPreviewSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    else if (shown.width() * 2 <= kPreviewSize && shown.height() * 2 <= kPreviewSize)
        shown = shown.scaled(shown.size() * 2); // small sprites stay sharp
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    shown.save(&buffer, "PNG");
    return QStringLiteral("<br><img src=\"data:image/png;base64,%1\">").arg(QString::fromLatin1(png.toBase64()));
}

} // namespace

CodeNavigator::CodeNavigator(ProjectView* view)
    : QObject(view)
    , m_view(view)
{}

void CodeNavigator::attach(CodeEditor* editor, const QString& fileType)
{
    Engine* engine = m_view->engine();
    editor->setReferenceLookup([editor, engine, fileType](int position) {
        return engine->codeReference(*editor->document(), position, fileType);
    });
    editor->setReferenceTips([this](const CodeReference& reference) { return tooltip(reference); });
    editor->setColorLookup([engine, fileType](const QTextBlock& block) { return engine->codeColors(block, fileType); });
    connect(editor, &CodeEditor::referenceRequested, this, &CodeNavigator::follow, Qt::UniqueConnection);
    connect(editor, &CodeEditor::referencesRequested, this, &CodeNavigator::findReferences, Qt::UniqueConnection);
    connect(editor, &CodeEditor::renameRequested, this, qOverload<const CodeReference&>(&CodeNavigator::renameState),
            Qt::UniqueConnection);
}

CodeNavigator::Place CodeNavigator::here() const
{
    Place place;
    place.editorId = m_view->currentEditor();
    const QTabWidget* tabs = m_view->fileTabs(place.editorId);
    QWidget* page = tabs ? tabs->currentWidget() : nullptr;
    if (!page)
        return place;
    place.filePath = page->property("filePath").toString();
    if (const auto* animation = qobject_cast<AnimationPage*>(page))
        place.position = animation->current();
    else if (const auto* sound = qobject_cast<SoundPage*>(page))
        place.position = sound->current();
    else if (const auto* sprite = qobject_cast<SpritePage*>(page))
        place.position = sprite->current();
    else if (const CodePage* code = ProjectView::codePageOf(page))
        place.position = code->editor()->textCursor().position();
    return place;
}

bool CodeNavigator::show(const Place& place)
{
    QTabWidget* tabs = m_view->fileTabs(place.editorId);
    if (!tabs)
        return false;
    for (int i = 0; i < tabs->count(); ++i) {
        QWidget* page = tabs->widget(i);
        if (page->property("filePath").toString().compare(place.filePath, Qt::CaseInsensitive) != 0)
            continue;
        m_view->setCurrentEditor(place.editorId);
        tabs->setCurrentIndex(i);
        if (auto* animation = qobject_cast<AnimationPage*>(page)) {
            animation->setCurrent(place.position);
        } else if (auto* sound = qobject_cast<SoundPage*>(page)) {
            sound->setCurrent(place.position);
        } else if (auto* sprite = qobject_cast<SpritePage*>(page)) {
            sprite->setCurrent(place.position);
        } else if (CodePage* code = ProjectView::codePageOf(page)) {
            CodeEditor* editor = code->editor();
            QTextCursor cursor = editor->textCursor();
            cursor.setPosition(qBound(0, place.position, editor->document()->characterCount() - 1));
            editor->setTextCursor(cursor);
            editor->centerCursor();
            editor->setFocus();
        }
        return true;
    }
    return false;
}

void CodeNavigator::leave(const Place& from)
{
    if (!from.editorId.isEmpty())
        m_back << from;
    m_forward.clear();
}

void CodeNavigator::back()
{
    if (m_back.isEmpty())
        return;
    const Place from = here();
    const Place to = m_back.takeLast();
    if (show(to))
        m_forward << from;
}

void CodeNavigator::forward()
{
    if (m_forward.isEmpty())
        return;
    const Place from = here();
    const Place to = m_forward.takeLast();
    if (show(to))
        m_back << from;
}

void CodeNavigator::tell(const QString& message) const
{
    QToolTip::showText(QCursor::pos(), message, m_view);
}

AnimationPage* CodeNavigator::animationPage(int number, int* index) const
{
    if (const QTabWidget* tabs = m_view->fileTabs(EditorId::Animations)) {
        for (int i = 0; i < tabs->count(); ++i) {
            auto* page = qobject_cast<AnimationPage*>(tabs->widget(i));
            if (page && (*index = page->document().indexOf(number)) >= 0)
                return page;
        }
    }
    return nullptr;
}

SoundPage* CodeNavigator::soundPage(int group, int number, int* index) const
{
    if (const QTabWidget* tabs = m_view->fileTabs(EditorId::Sounds)) {
        for (int i = 0; i < tabs->count(); ++i) {
            auto* page = qobject_cast<SoundPage*>(tabs->widget(i));
            if (page && page->file() && (*index = page->file()->document().find(group, number)) >= 0)
                return page;
        }
    }
    return nullptr;
}

SpritePage* CodeNavigator::spritePage(int group, int number, int* index) const
{
    if (const QTabWidget* tabs = m_view->fileTabs(EditorId::Sprites)) {
        for (int i = 0; i < tabs->count(); ++i) {
            auto* page = qobject_cast<SpritePage*>(tabs->widget(i));
            if (page && page->file() && (*index = page->file()->document().findSprite(group, number)) >= 0)
                return page;
        }
    }
    return nullptr;
}

QImage CodeNavigator::spriteImage(int group, int number) const
{
    int index = -1;
    const SpritePage* page = spritePage(group, number, &index);
    if (!page)
        return {};
    return toQImage(page->file()->document().imageRgba(index));
}

bool CodeNavigator::follow(const CodeReference& reference)
{
    if (!reference.isValid() || reference.common)
        return false;
    const Place from = here();
    int index = -1;
    switch (reference.kind) {
    case CodeReference::Kind::State:
    case CodeReference::Kind::Command:
    case CodeReference::Kind::Function: {
        const CodeDefinition definition = m_view->engine()->codeDefinition(*m_view->project(), reference);
        if (!definition.isValid()) {
            tell(tr("%1 isn't defined in this project.").arg(capitalized(reference.caption())));
            return false;
        }
        // The common states aren't open until they are needed.
        if (!m_view->showFileLine(definition.filePath, definition.line + 1) &&
            !(m_view->openFile(EditorId::States, definition.filePath) &&
              m_view->showFileLine(definition.filePath, definition.line + 1)))
            return false;
        break;
    }
    case CodeReference::Kind::Animation: {
        AnimationPage* page = animationPage(reference.number, &index);
        if (!page) {
            tell(tr("%1 isn't in the project's animations.").arg(capitalized(reference.caption())));
            return false;
        }
        show({EditorId::Animations, page->property("filePath").toString(), index});
        break;
    }
    case CodeReference::Kind::Sound: {
        SoundPage* page = soundPage(reference.number, reference.index, &index);
        if (!page) {
            tell(tr("%1 isn't in the project's sounds.").arg(capitalized(reference.caption())));
            return false;
        }
        show({EditorId::Sounds, page->property("filePath").toString(), index});
        break;
    }
    case CodeReference::Kind::Sprite: {
        SpritePage* page = spritePage(reference.number, reference.index, &index);
        if (!page) {
            tell(tr("%1 isn't in the project's sprites.").arg(capitalized(reference.caption())));
            return false;
        }
        show({EditorId::Sprites, page->property("filePath").toString(), index});
        break;
    }
    case CodeReference::Kind::Model: {
        // A window of its own, so there is no place to come back to.
        const QString file = modelFile(reference);
        if (file.isEmpty()) {
            tell(tr("%1 isn't next to the stage.").arg(capitalized(reference.caption())));
            return false;
        }
        const CodePage* page = m_view->currentCodePage();
        ModelPreviewDialog dialog(
            file, GltfModel::Placement::fromStage(page ? page->editor()->document()->toPlainText() : QString()),
            m_view->window());
        dialog.exec();
        return true;
    }
    case CodeReference::Kind::None:
        return false;
    }
    leave(from);
    return true;
}

bool CodeNavigator::showItem(const QString& editorId, const QString& filePath, int position)
{
    const Place from = here();
    if (!show({editorId, filePath, position}))
        return false;
    leave(from);
    return true;
}

QString CodeNavigator::modelFile(const CodeReference& reference) const
{
    // Ikemen GO looks next to the stage first.
    const QString stage = here().filePath;
    QStringList folders;
    if (!stage.isEmpty())
        folders << QFileInfo(stage).absolutePath();
    folders << QFileInfo(m_view->project()->filePath()).absolutePath();
    // findInFolders refuses names that lead to another computer: just looking at one signs in to it.
    return findInFolders(reference.name, folders);
}

bool CodeNavigator::goTo(const QString& filePath, int line)
{
    const Place from = here();
    if (!m_view->showFileLine(filePath, line + 1))
        return false;
    leave(from);
    return true;
}

void CodeNavigator::quickOpen(QWidget* window)
{
    QList<QuickPicker::Entry> entries;
    auto reference = [this](CodeReference::Kind kind, int number, int index) {
        CodeReference ref;
        ref.kind = kind;
        ref.number = number;
        ref.index = index;
        return [this, ref] {
            follow(ref);
        };
    };
    for (auto it = m_view->outlines().cbegin(); it != m_view->outlines().cend(); ++it) {
        const QString path = it.key();
        if (path.endsWith(QLatin1String(".air"), Qt::CaseInsensitive))
            continue;
        const QString file = QFileInfo(path).fileName();
        std::function<void(const OutlineNode&)> add = [&](const OutlineNode& node) {
            if (node.line >= 0)
                entries << QuickPicker::Entry{node.text, file, {}, [this, path, line = node.line] {
                                                  goTo(path, line);
                                              }};
            else
                for (const OutlineNode& child : node.children)
                    add(child);
        };
        for (const OutlineNode& node : it.value())
            add(node);
    }
    if (const QTabWidget* tabs = m_view->fileTabs(EditorId::Animations)) {
        for (int i = 0; i < tabs->count(); ++i) {
            const auto* page = qobject_cast<AnimationPage*>(tabs->widget(i));
            if (!page)
                continue;
            const QString file = QFileInfo(page->property("filePath").toString()).fileName();
            for (const AirAnimation& animation : page->document().animations()) {
                QString text = tr("Animation %1").arg(animation.number);
                if (!animation.name.isEmpty())
                    text += QStringLiteral(" - ") + animation.name;
                entries << QuickPicker::Entry{
                    text, file, {}, reference(CodeReference::Kind::Animation, animation.number, 0)};
            }
        }
    }
    if (const QTabWidget* tabs = m_view->fileTabs(EditorId::Sounds)) {
        for (int i = 0; i < tabs->count(); ++i) {
            const auto* page = qobject_cast<SoundPage*>(tabs->widget(i));
            if (!page || !page->file())
                continue;
            const QString file = page->file()->fileName();
            for (const SoundEntry& sound : page->file()->document().sounds())
                entries << QuickPicker::Entry{tr("Sound %1,%2").arg(sound.group).arg(sound.number),
                                              file,
                                              {},
                                              reference(CodeReference::Kind::Sound, sound.group, sound.number)};
        }
    }
    if (const QTabWidget* tabs = m_view->fileTabs(EditorId::Sprites)) {
        for (int i = 0; i < tabs->count(); ++i) {
            const auto* page = qobject_cast<SpritePage*>(tabs->widget(i));
            if (!page || !page->file())
                continue;
            const QString file = page->file()->fileName();
            for (const SpriteEntry& sprite : page->file()->document().sprites())
                entries << QuickPicker::Entry{tr("Sprite %1,%2").arg(sprite.group()).arg(sprite.number()),
                                              file,
                                              {},
                                              reference(CodeReference::Kind::Sprite, sprite.group(), sprite.number())};
        }
    }
    const Project* project = m_view->project();
    QStringList files;
    for (const QString& editorId : project->editorIds()) {
        for (const QString& path : project->editorFiles(editorId)) {
            if (files.contains(path, Qt::CaseInsensitive))
                continue;
            files << path;
            entries << QuickPicker::Entry{QFileInfo(path).fileName(), tr("File"), {}, [this, path] {
                                              goTo(path, -1);
                                          }};
        }
    }
    QuickPicker::open(window, tr("Go to a state, animation, sound, sprite or file"), entries);
}

void CodeNavigator::findReferences(const CodeReference& reference)
{
    BottomDock* dock = m_view->bottomDock();
    if (!reference.isValid() || reference.common || !dock)
        return;
    const QList<SearchHit> hits = m_view->engine()->codeReferences(*m_view->project(), reference);
    dock->advancedSearch()->showHits(tr("References"), reference.caption(), hits);
    dock->setExpanded(true);
    dock->showPage(BottomDock::AdvancedSearch);
}

void CodeNavigator::renameState(CodeEditor* editor)
{
    const CodeReference reference = editor->referenceAt(editor->textCursor().position());
    if (reference.kind != CodeReference::Kind::State) {
        tell(tr("Put the text cursor on a state number to rename that state."));
        return;
    }
    renameState(reference);
}

void CodeNavigator::renameState(const CodeReference& reference)
{
    if (reference.kind != CodeReference::Kind::State)
        return;
    bool ok = false;
    const int number =
        QInputDialog::getInt(m_view, tr("Rename state"), tr("New number for state %1:").arg(reference.number),
                             reference.number, -3, 2147483647, 1, &ok);
    if (!ok || number == reference.number)
        return;
    Engine* engine = m_view->engine();
    Project* project = m_view->project();
    CodeReference renamed = reference;
    renamed.number = number;
    if (engine->codeDefinition(*project, renamed).isValid()) {
        QMessageBox::warning(m_view, tr("Rename state"), tr("State %1 already exists.").arg(number));
        return;
    }
    QList<SearchHit> hits;
    QStringList outside;
    for (const SearchHit& hit : engine->codeReferences(*project, reference, true)) {
        if (qobject_cast<CodeFile*>(project->file(hit.filePath)) && hit.matched == QString::number(reference.number))
            hits << hit;
        else if (!outside.contains(hit.filePath))
            outside << hit.filePath;
    }
    if (hits.isEmpty()) {
        tell(tr("No place in the project names state %1.").arg(reference.number));
        return;
    }
    constexpr int shown = 12;
    QStringList lines;
    QStringList files;
    for (const SearchHit& hit : std::as_const(hits)) {
        if (lines.size() < shown) {
            QString code = hit.lineText.trimmed();
            if (code.size() > 70)
                code = code.left(69) + QChar(0x2026);
            lines << QStringLiteral("%1, line %2: %3")
                         .arg(QFileInfo(hit.filePath).fileName())
                         .arg(hit.line + 1)
                         .arg(code);
        }
        if (!files.contains(hit.filePath))
            files << hit.filePath;
    }
    if (hits.size() > shown)
        lines << tr("and %n more", "", int(hits.size()) - shown);
    QString text = tr("State %1 becomes %2 in %n places:", "", int(hits.size())).arg(reference.number).arg(number) +
                   QStringLiteral("\n\n") + lines.join(QLatin1Char('\n'));
    if (!outside.isEmpty())
        text += QStringLiteral("\n\n") + tr("Not changed, because they aren't the project's files:") +
                QLatin1Char('\n') + outside.join(QLatin1Char('\n'));
    QMessageBox box(QMessageBox::Question, tr("Rename state"), text, QMessageBox::Ok | QMessageBox::Cancel, m_view);
    box.setTextFormat(Qt::PlainText); // game files can hold text that looks like HTML
    if (box.exec() != QMessageBox::Ok)
        return;
    for (const QString& path : std::as_const(files)) {
        QTextDocument* document = qobject_cast<CodeFile*>(project->file(path))->document();
        QList<SearchHit> inFile;
        for (const SearchHit& hit : std::as_const(hits)) {
            if (hit.filePath == path)
                inFile << hit;
        }
        // From the end, so the earlier positions stay right.
        std::sort(inFile.begin(), inFile.end(),
                  [](const SearchHit& a, const SearchHit& b) { return a.offset > b.offset; });
        QTextCursor cursor(document);
        cursor.beginEditBlock();
        for (const SearchHit& hit : std::as_const(inFile)) {
            cursor.setPosition(hit.offset);
            cursor.setPosition(hit.offset + hit.length, QTextCursor::KeepAnchor);
            if (cursor.selectedText() == hit.matched)
                cursor.insertText(QString::number(number));
        }
        cursor.endEditBlock();
    }
}

QString CodeNavigator::tooltip(const CodeReference& reference) const
{
    QString html = QStringLiteral("<b>%1</b>").arg(capitalized(reference.caption()).toHtmlEscaped());
    auto line = [&html](const QString& text) {
        html += QStringLiteral("<br>") + text.toHtmlEscaped();
    };
    if (reference.common) {
        line(tr("From the fight data every character shares, not from this project."));
        return html;
    }
    int index = -1;
    switch (reference.kind) {
    case CodeReference::Kind::State:
    case CodeReference::Kind::Command:
    case CodeReference::Kind::Function: {
        const CodeDefinition definition = m_view->engine()->codeDefinition(*m_view->project(), reference);
        if (!definition.isValid()) {
            line(tr("Not defined in this project."));
            break;
        }
        if (!definition.name.isEmpty())
            html += QStringLiteral(": ") + definition.name.toHtmlEscaped();
        if (!definition.detail.isEmpty())
            line(definition.detail);
        line(tr("%1, line %2").arg(QFileInfo(definition.filePath).fileName()).arg(definition.line + 1));
        break;
    }
    case CodeReference::Kind::Animation: {
        const AnimationPage* page = animationPage(reference.number, &index);
        if (!page) {
            line(tr("Not in the project's animations."));
            break;
        }
        const AirAnimation& animation = page->document().animations().at(index);
        if (!animation.name.isEmpty())
            html += QStringLiteral(": ") + animation.name.toHtmlEscaped();
        for (const AirFrame& frame : animation.frames) {
            if (frame.group >= 0) {
                html += imageHtml(spriteImage(frame.group, frame.number));
                break;
            }
        }
        const int ticks = animation.frames.isEmpty() ? 0 : animation.endTick(int(animation.frames.size()) - 1);
        line(ticks < 0 ? tr("%n frames, the last one stays", "", int(animation.frames.size()))
                       : tr("%n frames, %1 ticks", "", int(animation.frames.size())).arg(ticks));
        break;
    }
    case CodeReference::Kind::Sound: {
        const SoundPage* page = soundPage(reference.number, reference.index, &index);
        if (!page) {
            line(tr("Not in the project's sounds."));
            break;
        }
        const auto decoded = SoundEdits::decode(page->file()->document().sounds().at(index));
        if (decoded && decoded.value().buffer.sampleRate() > 0) {
            const double seconds = double(decoded.value().buffer.frameCount()) / decoded.value().buffer.sampleRate();
            line(tr("%1 seconds").arg(seconds, 0, 'f', 2));
        }
        break;
    }
    case CodeReference::Kind::Sprite: {
        const QImage image = spriteImage(reference.number, reference.index);
        if (image.isNull()) {
            line(tr("Not in the project's sprites."));
            break;
        }
        html += imageHtml(image);
        line(tr("%1 x %2 pixels").arg(image.width()).arg(image.height()));
        break;
    }
    case CodeReference::Kind::Model: {
        const QString file = modelFile(reference);
        if (file.isEmpty()) {
            line(tr("Not next to the stage."));
            break;
        }
        line(tr("%1 MB. Go to (F12) shows it.").arg(double(QFileInfo(file).size()) / (1024 * 1024), 0, 'f', 1));
        break;
    }
    case CodeReference::Kind::None:
        return {};
    }
    return html;
}

} // namespace OFS
