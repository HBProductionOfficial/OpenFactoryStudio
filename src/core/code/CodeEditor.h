#pragma once

#include "core/CoreExport.h"
#include "core/code/CodeHighlighter.h"
#include "core/code/CodeReference.h"
#include "core/docs/Documentation.h"
#include "core/theme/ColorSet.h"

#include <QHash>
#include <QIcon>
#include <QList>
#include <QPlainTextEdit>
#include <QPointer>

#include <functional>
#include <memory>
#include <utility>

class QCompleter;
class QLabel;
class QMenu;
class QTextBlock;
class QStringListModel;

namespace OFS {

class Config;

class CompletionProvider;
class SyntaxDatabase;

class OFS_CORE_EXPORT CodeEditor : public QPlainTextEdit
{
    Q_OBJECT

public:
    explicit CodeEditor(QWidget* parent = nullptr);
    ~CodeEditor() override;

    struct Options
    {
        bool lineNumbers = true;
        bool foldingMarkers = true;
        bool highlightLine = true;
        bool parenMatching = true;
        bool highlightBlocks = false;
        bool breakpoints = false;
    };
    void setOptions(const Options& options);
    const Options& options() const { return m_options; }

    void setCodeDocument(QTextDocument* document);

    void setSyntax(const SyntaxDatabase* syntax, const QString& fileType);
    QString fileType() const { return m_fileType; }
    CodeHighlighter* highlighter() const { return m_highlighter.data(); }
    void setColorSet(const ColorSet& colors);

    struct Marker
    {
        int line = 0;
        int column = 0;
        int length = 0;
        bool error = true;
        QString message; // the tooltip over the underlined text
        QString fix;     // what most likely belongs there, offered in the right-click menu
    };
    void setMarkers(const QList<Marker>& markers);
    // The message of the marker under a viewport point, and the area where it applies.
    QString markerMessageAt(const QPoint& pos, QRect* area = nullptr) const;

    enum class BreakpointMark
    {
        Pending, // not bound to a running session
        Active,
        Disabled,
        Ignored, // its ignore count is not used up
    };
    void setBreakpointMarks(const QHash<int, BreakpointMark>& marks);
    const QHash<int, BreakpointMark>& breakpointMarks() const { return m_breakpointMarks; }
    void setCurrentDebugLine(int line);
    int currentDebugLine() const { return m_debugLine; }
    void setBreakpointIcons(const QHash<BreakpointMark, QIcon>& icons, const QIcon& currentLine);
    int breakpointStripWidth() const;

    // Both 1-based.
    int cursorLine() const;
    int cursorColumn() const;
    void goToLine(int line); // 1-based
    void goToLineAtTop(int line);

    void setCompletionProvider(std::unique_ptr<CompletionProvider> provider);
    QCompleter* completer() const { return m_completer; }
    bool isCompleting() const;
    // The box with the first sentence about the current word, or nullptr.
    QLabel* completionDetail() const { return m_completionDetail; }

    DocTopic documentationTopic(int position) const;
    // Ctrl+click target as ("sctrl", "trigger" or "statedef", name). Empty kind when it is none of them.
    std::pair<QString, QString> documentationTarget(int position) const;
    void setDocumentationLookup(std::function<DocPage(const DocTopic&)> lookup) { m_docLookup = std::move(lookup); }
    void setDocumentationTooltips(bool show) { m_docTooltips = show; }

    void setReferenceLookup(std::function<CodeReference(int position)> lookup)
    {
        m_referenceLookup = std::move(lookup);
    }
    CodeReference referenceAt(int position) const;
    void setReferenceTips(std::function<QString(const CodeReference&)> tips) { m_referenceTips = std::move(tips); }
    // At the text cursor. On a definition, goToDefinition() lists what refers to it.
    void goToDefinition();
    void findReferences();
    void searchHelp();
    void setShortcutLookup(std::function<QKeySequence(const QString& actionId)> lookup)
    {
        m_shortcutLookup = std::move(lookup);
    }

    void setColorLookup(std::function<QList<CodeColor>(const QTextBlock&)> lookup);
    void setColorSwatches(bool show);
    QList<CodeColor> colorsAt(int blockNumber) const;
    // In viewport coordinates. Empty when the line has no swatch or isn't shown.
    QRect swatchRect(int blockNumber) const;
    // Writes the numbers of `color` in place of the swatch's numbers, as one undo step.
    void setSwatchColor(int blockNumber, const CodeColor& swatch, const QColor& color);

Q_SIGNALS:
    void documentationRequested(const OFS::DocTopic& topic, const QPoint& globalPos);
    void referenceRequested(const OFS::CodeReference& reference);
    // Also sent by Ctrl+click on a definition such as [Statedef 200].
    void referencesRequested(const OFS::CodeReference& reference);
    void searchHelpRequested(const QString& word);
    void renameRequested(const OFS::CodeReference& reference);
    void breakpointToggled(int line);

public:
    void revealPosition(int position);

    static QFont configuredFont(const Config* config);
    static QString defaultFontFamily() { return QStringLiteral("Courier New"); }
    static constexpr int DefaultFontSize = 10;

    void setCodeMenu(QMenu* menu);
    // The caller owns the menu and must call releaseContextMenu() before deleting it, because the
    // Code submenu is shared.
    QMenu* createContextMenu(const QPoint& position);
    void releaseContextMenu(QMenu* menu);
    void toggleComment();
    void setCommentPrefix(const QString& prefix) { m_commentPrefix = prefix; }
    void autoIndentSelection();
    void autoFormatSelection();
    void foldAll();
    void unfoldAll();
    // Bookmarks stay with their line while the text changes. Next and previous go around at the ends.
    void toggleBookmark();
    void nextBookmark();
    void previousBookmark();
    QList<int> bookmarks() const; // 0-based lines
    void toggleFold(int blockNumber);
    bool isFolded(int blockNumber) const;

    void zoomIn(int steps = 1);
    void zoomOut(int steps = 1);
    void resetZoom();

    int gutterWidth() const;

    // The gutter shows a red bar beside changed lines. Undoing the change removes it.
    bool isLineChanged(int line) const;

protected:
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    bool viewportEvent(QEvent* event) override;

private:
    friend class CodeGutter;
    void paintGutter(QPaintEvent* event);
    void gutterClicked(const QPoint& pos);
    void updateGutterWidth();
    void updateGutter(const QRect& rect, int dy);
    void updateExtraSelections();
    struct Link
    {
        int start = -1;
        int end = -1;
        bool isValid() const { return start >= 0 && end > start; }
    };
    Link linkAt(const QPoint& viewportPos) const;
    void updateLink(const QPoint& viewportPos, bool ctrl);
    QRect spanRect(int start, int end) const;
    QString hoverText(const QPoint& viewportPos, QRect* area) const;
    void addNavigationActions(QMenu* menu, const QPoint& position);
    QString wordAt(int position) const;
    QRect swatchRect(const QTextBlock& block) const;
    void jumpToBookmark(int step);
    bool swatchAt(const QPoint& viewportPos, int* blockNumber = nullptr, CodeColor* color = nullptr) const;
    void watchDocument();
    void markTextUnchanged();
    void setFolded(QTextBlock header, bool folded);
    void formatSelection(bool format);
    void updateCompletion(bool typed);
    void insertCompletion(const QString& word);
    void showCompletionDetail(const QString& word);

    QWidget* m_gutter;
    QMetaObject::Connection m_documentChanges;
    QString m_commentPrefix = QStringLiteral(";");
    QPointer<CodeHighlighter> m_highlighter;
    const SyntaxDatabase* m_syntax = nullptr;
    QString m_fileType;
    QPointer<QMenu> m_codeMenu;
    Options m_options;
    ColorSet m_colors;
    QHash<int, BreakpointMark> m_breakpointMarks;
    QHash<BreakpointMark, QIcon> m_breakpointIcons;
    QIcon m_currentLineIcon;
    int m_debugLine = -1;
    QList<Marker> m_markers;
    int m_baseFontSize = 10;
    int m_zoom = 0;
    std::unique_ptr<CompletionProvider> m_completion;
    QCompleter* m_completer = nullptr;
    QStringListModel* m_completionList = nullptr;
    int m_completionStart = -1;
    QLabel* m_completionDetail = nullptr;
    QString m_completionDocKind;
    QString m_completionDocName;
    Link m_link;
    std::function<DocPage(const DocTopic&)> m_docLookup;
    bool m_docTooltips = true;
    std::function<CodeReference(int)> m_referenceLookup;
    std::function<QString(const CodeReference&)> m_referenceTips;
    std::function<QKeySequence(const QString&)> m_shortcutLookup;
    std::function<QList<CodeColor>(const QTextBlock&)> m_colorLookup;
    bool m_colorSwatches = true;
};

} // namespace OFS
