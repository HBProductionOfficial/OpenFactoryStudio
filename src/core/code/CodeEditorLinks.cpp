#include "core/code/CodeEditor.h"

#include "core/app/Messages.h"
#include "core/code/CodeBlockData.h"
#include "core/code/DocumentationTopic.h"
#include "core/code/Suggestions.h"
#include "core/docs/ReferencePages.h"

#include <QColorDialog>
#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QTextBlock>
#include <QToolTip>

namespace OFS {

namespace {

constexpr int kSwatchGap = 8;

bool isWordChar(QChar c)
{
    return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('.');
}

QString withShortcut(const QString& text, const QKeySequence& keys)
{
    return keys.isEmpty() ? text : text + QLatin1Char('\t') + keys.toString(QKeySequence::NativeText);
}

} // namespace

DocTopic CodeEditor::documentationTopic(int position) const
{
    if (!m_syntax)
        return {};
    return documentationTopicAt(*document(), position, *m_syntax, m_fileType);
}

std::pair<QString, QString> CodeEditor::documentationTarget(int position) const
{
    const DocTopic topic = documentationTopic(position);
    return {topic.kind, topic.name};
}

CodeReference CodeEditor::referenceAt(int position) const
{
    return m_referenceLookup ? m_referenceLookup(position) : CodeReference();
}

QRect CodeEditor::spanRect(int start, int end) const
{
    if (start < 0 || end <= start)
        return {};
    QTextCursor cursor(document());
    cursor.setPosition(start);
    const QRect first = cursorRect(cursor);
    cursor.setPosition(end);
    const QRect last = cursorRect(cursor);
    if (first.top() != last.top())
        return {};
    return QRect(first.left(), first.top(), last.left() - first.left(), first.height());
}

CodeEditor::Link CodeEditor::linkAt(const QPoint& viewportPos) const
{
    if (!viewport()->rect().contains(viewportPos))
        return {};
    const int position = cursorForPosition(viewportPos).position();
    Link link;
    const DocTopic topic = documentationTopic(position);
    const CodeReference ref = referenceAt(position);
    if (topic.isValid() && !topic.weak)
        link = {topic.start, topic.end};
    else if (ref.isValid() && !ref.common)
        link = {ref.start, ref.end};
    else if (topic.isValid())
        link = {topic.start, topic.end};
    return spanRect(link.start, link.end).contains(viewportPos) ? link : Link();
}

void CodeEditor::updateLink(const QPoint& viewportPos, bool ctrl)
{
    const Link link = ctrl ? linkAt(viewportPos) : Link();
    if (link.start == m_link.start && link.end == m_link.end)
        return;
    m_link = link;
    updateExtraSelections();
    Qt::CursorShape shape = textInteractionFlags() & Qt::TextSelectableByMouse ? Qt::IBeamCursor : Qt::ArrowCursor;
    if (m_link.isValid())
        shape = Qt::PointingHandCursor;
    if (viewport()->cursor().shape() != shape && viewport()->cursor().shape() != Qt::BlankCursor)
        viewport()->setCursor(shape);
}

QString CodeEditor::hoverText(const QPoint& viewportPos, QRect* area) const
{
    if (!m_docTooltips)
        return {};
    const int position = cursorForPosition(viewportPos).position();
    DocTopic topic = documentationTopic(position);
    const CodeReference ref = referenceAt(position);
    // A topic found from the line around the word gives way to a reference there, and says nothing over numbers.
    if (topic.weak && ((ref.isValid() && !ref.common) || document()->characterAt(topic.start).isDigit()))
        topic = DocTopic();
    if (topic.isValid()) {
        const QRect rect = spanRect(topic.start, topic.end);
        if (!m_docLookup || !rect.contains(viewportPos))
            return {};
        topic.forTooltip = true;
        const DocPage page = m_docLookup(topic);
        if (page.summary.isEmpty())
            return {};
        *area = rect;
        const QString param = ReferencePages::paramOf(topic);
        const QString title = param.isEmpty() || param.compare(page.title, Qt::CaseInsensitive) == 0
                                  ? page.title
                                  : QStringLiteral("%1 (%2)").arg(param, page.title);
        return QStringLiteral("<b>%1</b><br>%2").arg(title.toHtmlEscaped(), page.summary.toHtmlEscaped());
    }
    const QRect rect = spanRect(ref.start, ref.end);
    if (!ref.isValid() || !m_referenceTips || !rect.contains(viewportPos))
        return {};
    *area = rect;
    return m_referenceTips(ref);
}

bool CodeEditor::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::ToolTip) {
        const auto* help = static_cast<QHelpEvent*>(event);
        QRect area;
        const QString message = markerMessageAt(help->pos(), &area);
        if (!message.isEmpty()) {
            QToolTip::showText(help->globalPos(), asPlainText(message), viewport(), area);
        } else if (const QString text = hoverText(help->pos(), &area); !text.isEmpty()) {
            QToolTip::showText(help->globalPos(), text, viewport(), area);
        } else if (int line = -1; swatchAt(help->pos(), &line)) {
            QToolTip::showText(help->globalPos(), tr("Click to pick another color"), viewport(), swatchRect(line));
        } else {
            QToolTip::hideText();
        }
        return true;
    }
    if (event->type() == QEvent::Leave)
        updateLink({}, false);
    return QPlainTextEdit::viewportEvent(event);
}

QString CodeEditor::wordAt(int position) const
{
    const QTextBlock block = document()->findBlock(position);
    const QString text = block.text();
    int start = position - block.position();
    int end = start;
    while (start > 0 && isWordChar(text.at(start - 1)))
        --start;
    while (end < text.size() && isWordChar(text.at(end)))
        ++end;
    return text.mid(start, end - start);
}

void CodeEditor::goToDefinition()
{
    const CodeReference ref = referenceAt(textCursor().position());
    if (!ref.isValid() || ref.common)
        return;
    if (ref.definition)
        Q_EMIT referencesRequested(ref);
    else
        Q_EMIT referenceRequested(ref);
}

void CodeEditor::findReferences()
{
    const CodeReference ref = referenceAt(textCursor().position());
    if (ref.isValid() && !ref.common)
        Q_EMIT referencesRequested(ref);
}

void CodeEditor::searchHelp()
{
    Q_EMIT searchHelpRequested(wordAt(textCursor().position()));
}

QMenu* CodeEditor::createContextMenu(const QPoint& position)
{
    QMenu* menu = createStandardContextMenu(position);
    for (QAction* action : menu->actions())
        action->setText(action->text().section(QLatin1Char('\t'), 0, 0));
    addNavigationActions(menu, position);
    if (m_codeMenu) {
        menu->addSeparator();
        menu->addMenu(m_codeMenu); // shared with Edit > Code: added without taking ownership
    }
    return menu;
}

void CodeEditor::addNavigationActions(QMenu* menu, const QPoint& position)
{
    QList<QAction*> added;
    const int clicked = cursorForPosition(position).position();
    for (const Marker& m : std::as_const(m_markers)) {
        const QTextBlock block = document()->findBlockByNumber(m.line);
        if (m.fix.isEmpty() || !block.isValid())
            continue;
        const int start = block.position() + m.column;
        if (clicked < start || clicked > start + m.length)
            continue;
        const QString was = block.text().mid(m.column, m.length);
        auto* fix = new QAction(tr("Change to %1").arg(m.fix), menu);
        connect(fix, &QAction::triggered, this, [this, m, was] {
            if (!isReadOnly())
                applyFix(*document(), m.line, m.column, m.length, was, m.fix);
        });
        added << fix;
        break;
    }
    auto keys = [this](const char* id) {
        return m_shortcutLookup ? m_shortcutLookup(QString::fromLatin1(id)) : QKeySequence();
    };
    const CodeReference ref = referenceAt(cursorForPosition(position).position());
    if (ref.isValid() && !ref.common) {
        if (!ref.definition) {
            auto* go = new QAction(withShortcut(tr("Go to %1").arg(ref.caption()), keys("code_goto_definition")), menu);
            connect(go, &QAction::triggered, this, [this, ref] { Q_EMIT referenceRequested(ref); });
            added << go;
        }
        auto* find = new QAction(
            withShortcut(tr("Find references to %1").arg(ref.caption()), keys("code_find_references")), menu);
        connect(find, &QAction::triggered, this, [this, ref] { Q_EMIT referencesRequested(ref); });
        added << find;
        if (ref.kind == CodeReference::Kind::State) {
            auto* rename = new QAction(withShortcut(tr("Rename %1...").arg(ref.caption()), keys("code_rename")), menu);
            connect(rename, &QAction::triggered, this, [this, ref] { Q_EMIT renameRequested(ref); });
            added << rename;
        }
    }
    if (m_docLookup) {
        auto* help = new QAction(withShortcut(tr("Search help..."), keys("help_search")), menu);
        const QString word = wordAt(cursorForPosition(position).position());
        connect(help, &QAction::triggered, this, [this, word] { Q_EMIT searchHelpRequested(word); });
        added << help;
    }
    if (added.isEmpty())
        return;
    QAction* first = menu->actions().value(0);
    menu->insertActions(first, added);
    if (first)
        menu->insertSeparator(first);
}

void CodeEditor::releaseContextMenu(QMenu* menu)
{
    if (m_codeMenu)
        menu->removeAction(m_codeMenu->menuAction());
    delete menu;
}

void CodeEditor::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu* menu = createContextMenu(event->pos());
    menu->exec(event->globalPos());
    releaseContextMenu(menu);
}

void CodeEditor::mouseMoveEvent(QMouseEvent* event)
{
    // Moving also brings back the pointer hidden while typing.
    if (event->buttons() == Qt::NoButton) {
        const QPoint pos = event->position().toPoint();
        updateLink(pos, event->modifiers() & Qt::ControlModifier);
        Qt::CursorShape shape = textInteractionFlags() & Qt::TextSelectableByMouse ? Qt::IBeamCursor : Qt::ArrowCursor;
        if (m_link.isValid() || swatchAt(pos))
            shape = Qt::PointingHandCursor;
        if (viewport()->cursor().shape() != shape)
            viewport()->setCursor(shape);
    }
    QPlainTextEdit::mouseMoveEvent(event);
}

void CodeEditor::mousePressEvent(QMouseEvent* event)
{
    int line = -1;
    CodeColor swatch;
    if (event->button() == Qt::LeftButton && swatchAt(event->position().toPoint(), &line, &swatch)) {
        event->accept();
        const QColor picked = QColorDialog::getColor(swatch.color(), this, tr("Pick a color"));
        if (picked.isValid())
            setSwatchColor(line, swatch, picked);
        return;
    }
    QPlainTextEdit::mousePressEvent(event);
}

void CodeEditor::mouseReleaseEvent(QMouseEvent* event)
{
    // Only on the word Ctrl underlines, not in the space beside it.
    if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ControlModifier) &&
        linkAt(event->position().toPoint()).isValid()) {
        const int position = cursorForPosition(event->position().toPoint()).position();
        const DocTopic topic = documentationTopic(position);
        if (topic.isValid() && !topic.weak) {
            Q_EMIT documentationRequested(topic, event->globalPosition().toPoint());
            event->accept();
            return;
        }
        if (const CodeReference ref = referenceAt(position); ref.isValid() && !ref.common) {
            if (ref.definition)
                Q_EMIT referencesRequested(ref);
            else
                Q_EMIT referenceRequested(ref);
            event->accept();
            return;
        }
        if (topic.isValid()) {
            Q_EMIT documentationRequested(topic, event->globalPosition().toPoint());
            event->accept();
            return;
        }
    }
    QPlainTextEdit::mouseReleaseEvent(event);
}

void CodeEditor::keyReleaseEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Control)
        updateLink({}, false);
    QPlainTextEdit::keyReleaseEvent(event);
}

void CodeEditor::focusOutEvent(QFocusEvent* event)
{
    updateLink({}, false);
    QPlainTextEdit::focusOutEvent(event);
}

void CodeEditor::toggleBookmark()
{
    CodeBlockData* blockData = CodeBlockData::ensure(textCursor().block());
    blockData->bookmark = !blockData->bookmark;
    m_gutter->update();
}

QList<int> CodeEditor::bookmarks() const
{
    QList<int> lines;
    for (QTextBlock block = document()->begin(); block.isValid(); block = block.next()) {
        if (const auto* blockData = CodeBlockData::get(block); blockData && blockData->bookmark)
            lines << block.blockNumber();
    }
    return lines;
}

void CodeEditor::jumpToBookmark(int step)
{
    const QList<int> lines = bookmarks();
    if (lines.isEmpty())
        return;
    const int current = textCursor().blockNumber();
    int target = step > 0 ? lines.first() : lines.last();
    for (int i = 0; i < lines.size(); ++i) {
        const int line = step > 0 ? lines.at(i) : lines.at(lines.size() - 1 - i);
        if ((step > 0 && line > current) || (step < 0 && line < current)) {
            target = line;
            break;
        }
    }
    goToLine(target + 1);
}

void CodeEditor::nextBookmark()
{
    jumpToBookmark(1);
}

void CodeEditor::previousBookmark()
{
    jumpToBookmark(-1);
}

void CodeEditor::setColorLookup(std::function<QList<CodeColor>(const QTextBlock&)> lookup)
{
    m_colorLookup = std::move(lookup);
    viewport()->update();
}

void CodeEditor::setColorSwatches(bool show)
{
    m_colorSwatches = show;
    viewport()->update();
}

QList<CodeColor> CodeEditor::colorsAt(int blockNumber) const
{
    const QTextBlock block = document()->findBlockByNumber(blockNumber);
    return m_colorLookup && block.isValid() ? m_colorLookup(block) : QList<CodeColor>();
}

QRect CodeEditor::swatchRect(const QTextBlock& block) const
{
    QTextCursor end(block);
    end.movePosition(QTextCursor::EndOfBlock);
    const QRect caret = cursorRect(end);
    const int size = qMax(6, caret.height() - 4);
    return QRect(caret.right() + kSwatchGap, caret.top() + (caret.height() - size) / 2, size, size);
}

QRect CodeEditor::swatchRect(int blockNumber) const
{
    const QTextBlock block = document()->findBlockByNumber(blockNumber);
    if (!m_colorSwatches || !block.isValid() || !block.isVisible() || colorsAt(blockNumber).isEmpty())
        return {};
    return swatchRect(block);
}

bool CodeEditor::swatchAt(const QPoint& viewportPos, int* blockNumber, CodeColor* color) const
{
    if (!m_colorSwatches || !m_colorLookup)
        return false;
    const QTextBlock block = cursorForPosition(viewportPos).block();
    if (!block.isValid() || !block.isVisible() || !swatchRect(block).contains(viewportPos))
        return false;
    const QList<CodeColor> colors = m_colorLookup(block);
    if (colors.isEmpty())
        return false;
    if (blockNumber)
        *blockNumber = block.blockNumber();
    if (color)
        *color = colors.first();
    return true;
}

void CodeEditor::setSwatchColor(int blockNumber, const CodeColor& swatch, const QColor& color)
{
    const QTextBlock block = document()->findBlockByNumber(blockNumber);
    if (isReadOnly() || !block.isValid() || swatch.start < 0 || swatch.end > block.length() - 1)
        return;
    QTextCursor cursor(block);
    cursor.setPosition(block.position() + swatch.start);
    cursor.setPosition(block.position() + swatch.end, QTextCursor::KeepAnchor);
    cursor.insertText(CodeColor::text(color, swatch.kind));
}

void CodeEditor::paintEvent(QPaintEvent* event)
{
    QPlainTextEdit::paintEvent(event);
    if (!m_colorSwatches || !m_colorLookup)
        return;
    QPainter painter(viewport());
    const QColor border = palette().color(QPalette::Text);
    for (QTextBlock block = firstVisibleBlock(); block.isValid(); block = block.next()) {
        const QRectF bounds = blockBoundingGeometry(block).translated(contentOffset());
        if (bounds.top() > event->rect().bottom())
            break;
        if (!block.isVisible() || bounds.bottom() < event->rect().top())
            continue;
        const QList<CodeColor> colors = m_colorLookup(block);
        if (colors.isEmpty())
            continue;
        const QRect rect = swatchRect(block);
        painter.fillRect(rect, colors.first().color());
        painter.setPen(border);
        painter.drawRect(rect.adjusted(0, 0, -1, -1));
    }
}

} // namespace OFS
