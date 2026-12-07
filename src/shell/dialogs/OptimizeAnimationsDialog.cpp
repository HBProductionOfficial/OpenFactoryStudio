#include "shell/dialogs/OptimizeAnimationsDialog.h"

#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QTextBlock>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace OFS {

namespace {

using Change = AirEdits::OptimizeChange;

constexpr int ChangeRole = Qt::UserRole + 1;
constexpr int Context = 3; // lines shown around a change
constexpr int MarkAlpha = 90;

enum Column
{
    ChangeColumn,
    LinesColumn,
    RemovedColumn,
};

void mark(QPlainTextEdit* edit, const QList<std::pair<int, QColor>>& lines)
{
    QList<QTextEdit::ExtraSelection> selections;
    for (const auto& [line, color] : lines) {
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(edit->document()->findBlockByNumber(line));
        selection.format.setBackground(color);
        selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        selections << selection;
    }
    edit->setExtraSelections(selections);
}

QPlainTextEdit* codeView(const QString& name, QWidget* parent)
{
    auto* edit = new QPlainTextEdit(parent);
    edit->setObjectName(name);
    edit->setReadOnly(true);
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    return edit;
}

} // namespace

OptimizeAnimationsDialog::OptimizeAnimationsDialog(const QStringList& lines, const QList<Change>& changes,
                                                   QWidget* parent)
    : QDialog(parent)
    , m_lines(lines)
    , m_changes(changes)
{
    setWindowTitle(tr("Optimize"));
    auto* summary = new QLabel(tr("Optimize removes animations that are commented out, and turns the boxes that frames "
                                  "in a row share into one default block where no later frame changes them. Pick a "
                                  "change to see the code now and after it. Only the checked changes are made, in "
                                  "one undo step."),
                               this);
    summary->setWordWrap(true);

    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("optimizeChanges"));
    m_tree->setHeaderLabels({tr("Change"), tr("Lines"), tr("Removed")});
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(ChangeColumn, QHeaderView::Stretch);
    const struct
    {
        Change::Kind kind;
        QString title;
    } kinds[] = {{Change::Kind::CommentedAnimation, tr("Commented-out animations")},
                 {Change::Kind::DefaultBoxes, tr("Boxes that frames in a row share")}};
    for (const auto& [kind, title] : kinds) {
        auto* top = new QTreeWidgetItem(m_tree);
        top->setData(ChangeColumn, ChangeRole, -1);
        int count = 0;
        for (int i = 0; i < m_changes.size(); ++i) {
            const Change& change = m_changes.at(i);
            if (change.kind != kind)
                continue;
            auto* row = new QTreeWidgetItem(top);
            row->setData(ChangeColumn, ChangeRole, i);
            row->setText(ChangeColumn, kind == Change::Kind::CommentedAnimation
                                           ? tr("Action %1").arg(change.animation)
                                           : tr("Action %1: Clsn%2 of frames %3 to %4")
                                                 .arg(change.animation)
                                                 .arg(change.boxType)
                                                 .arg(change.firstFrame + 1)
                                                 .arg(change.lastFrame + 1));
            row->setText(LinesColumn, tr("%1 to %2").arg(change.firstLine() + 1).arg(change.lastLine() + 1));
            row->setText(RemovedColumn, QString::number(change.removed.size()));
            row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
            row->setCheckState(ChangeColumn, Qt::Checked);
            ++count;
        }
        top->setText(ChangeColumn, QStringLiteral("%1 (%2)").arg(title).arg(count));
        if (count > 0) {
            top->setFlags(top->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
            top->setCheckState(ChangeColumn, Qt::Checked);
        } else {
            top->setFlags(top->flags() & ~Qt::ItemIsUserCheckable);
        }
        top->setExpanded(true);
    }
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &OptimizeAnimationsDialog::showChange);
    connect(m_tree, &QTreeWidget::itemChanged, this, &OptimizeAnimationsDialog::updateCount);

    m_before = codeView(QStringLiteral("optimizeBefore"), this);
    m_after = codeView(QStringLiteral("optimizeAfter"), this);
    auto* code = new QWidget(this);
    auto* grid = new QGridLayout(code);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->addWidget(new QLabel(tr("Now: the marked lines go or change"), code), 0, 0);
    grid->addWidget(new QLabel(tr("After"), code), 0, 1);
    grid->addWidget(m_before, 1, 0);
    grid->addWidget(m_after, 1, 1);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(m_tree);
    splitter->addWidget(code);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);

    m_count = new QLabel(this);
    m_count->setObjectName(QStringLiteral("optimizeCount"));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton* apply = buttons->button(QDialogButtonBox::Ok);
    apply->setText(tr("Apply checked"));
    apply->setObjectName(QStringLiteral("applyOptimize"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(summary);
    layout->addWidget(splitter, 1);
    layout->addWidget(m_count);
    layout->addWidget(buttons);
    resize(900, 640);
    updateCount();
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        if (m_tree->topLevelItem(i)->childCount() > 0) {
            m_tree->setCurrentItem(m_tree->topLevelItem(i)->child(0));
            break;
        }
    }
}

QList<Change> OptimizeAnimationsDialog::checkedChanges() const
{
    QList<Change> out;
    for (int t = 0; t < m_tree->topLevelItemCount(); ++t) {
        const QTreeWidgetItem* top = m_tree->topLevelItem(t);
        for (int c = 0; c < top->childCount(); ++c) {
            const int i = top->child(c)->data(ChangeColumn, ChangeRole).toInt();
            if (top->child(c)->checkState(ChangeColumn) == Qt::Checked && i >= 0 && i < m_changes.size())
                out << m_changes.at(i);
        }
    }
    return out;
}

void OptimizeAnimationsDialog::updateCount()
{
    const QList<Change> checked = checkedChanges();
    QSet<int> removed;
    for (const Change& change : checked) {
        for (int line : change.removed)
            removed.insert(line);
    }
    m_count->setText(tr("Checked changes: %1. Lines removed: %2.").arg(checked.size()).arg(removed.size()));
    if (auto* apply = findChild<QPushButton*>(QStringLiteral("applyOptimize")))
        apply->setEnabled(!checked.isEmpty());
}

void OptimizeAnimationsDialog::showChange()
{
    const QTreeWidgetItem* item = m_tree->currentItem();
    const int i = item ? item->data(ChangeColumn, ChangeRole).toInt() : -1;
    if (i < 0 || i >= m_changes.size()) {
        m_before->clear();
        m_after->clear();
        return;
    }
    const Change& change = m_changes.at(i);
    const int start = std::max(0, change.firstLine() - Context);
    const int end = std::min(int(m_lines.size()) - 1, change.lastLine() + Context);
    const QSet<int> removed(change.removed.cbegin(), change.removed.cend());
    QColor goes(220, 60, 60, MarkAlpha);
    QColor changes = palette().color(QPalette::Highlight);
    changes.setAlpha(MarkAlpha);

    QList<std::pair<int, QColor>> before;
    for (int line = start; line <= end; ++line) {
        if (removed.contains(line))
            before.append({line - start, goes});
    }
    for (const auto& [line, text] : change.replaced)
        before.append({line - start, changes});
    m_before->setPlainText(m_lines.mid(start, end - start + 1).join(QLatin1Char('\n')));
    mark(m_before, before);

    QStringList result = m_lines;
    AirEdits::applyOptimize(result, {change});
    int gone = 0;
    for (int line = start; line <= end; ++line)
        gone += removed.contains(line) ? 1 : 0;
    QList<std::pair<int, QColor>> after;
    for (const auto& [line, text] : change.replaced) {
        int shift = 0;
        for (int r : std::as_const(change.removed))
            shift += r < line ? 1 : 0;
        after.append({line - shift - start, changes});
    }
    m_after->setPlainText(result.mid(start, end - start + 1 - gone).join(QLatin1Char('\n')));
    mark(m_after, after);
}

} // namespace OFS
