#include "shell/dialogs/OptimizeProjectDialog.h"

#include "core/app/AppContext.h"
#include "core/editors/EditorInfo.h"
#include "core/project/Project.h"
#include "core/project/ProjectSnapshot.h"
#include "core/settings/KeptItems.h"
#include "core/widgets/RenderSurface.h"
#include "shell/CodeNavigator.h"
#include "shell/MainWindow.h"
#include "shell/ProjectView.h"
#include "shell/SpritePage.h"
#include "shell/SpritesEditor.h"
#include "shell/dialogs/OptimizeApply.h"
#include "shell/dialogs/OptimizeComparePane.h"
#include "shell/dialogs/OptimizeRows.h"
#include "shell/dialogs/OptimizeSearchWindow.h"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QEvent>
#include <QEventLoop>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <memory>

namespace OFS {

namespace {

using Kind = OptimizeItem::Kind;
using namespace OptimizeRows;

constexpr int ItemRole = Qt::UserRole + 1;    // the item's place in the report, or -1 for an area or a check
constexpr int CautionRole = Qt::UserRole + 2; // true for an item that may still be used: ticked only on its own
constexpr int KeptRole = Qt::UserRole + 3;    // a row under Kept by you: its place among the kept items
constexpr int ExpandLimit = 100;
constexpr int ColumnLimit = 320;
constexpr int NarrowestColumn = 60;
constexpr int ReasonShare = 3; // the Reason column gets at least a third of the list
constexpr int NarrowestReason = 160;

enum Column
{
    ItemColumn,
    FileColumn,
    SavesColumn,
    ChangeColumn,
    ReasonColumn,
};

bool inSpriteFile(Kind kind)
{
    return kind == Kind::Sprite || kind == Kind::Palette || kind == Kind::SharedPicture || kind == Kind::Border ||
           kind == Kind::SameColors;
}

void makeCheckable(QTreeWidgetItem* row, bool any)
{
    if (any) {
        row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
        row->setCheckState(ItemColumn, Qt::Unchecked);
    } else {
        row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
    }
}

Qt::CheckState stateBelow(const QTreeWidgetItem* row);

// Items that may still be used keep their state, so a check over them shows what it holds afterwards.
void setBelow(QTreeWidgetItem* row, Qt::CheckState state)
{
    for (int i = 0; i < row->childCount(); ++i) {
        QTreeWidgetItem* child = row->child(i);
        if (!(child->flags() & Qt::ItemIsUserCheckable) || child->data(ItemColumn, CautionRole).toBool())
            continue;
        child->setCheckState(ItemColumn, state);
        setBelow(child, state);
        if (child->childCount() > 0)
            child->setCheckState(ItemColumn, stateBelow(child));
    }
}

// Rows only listed don't count.
Qt::CheckState stateBelow(const QTreeWidgetItem* row)
{
    bool checked = false;
    bool unchecked = false;
    for (int i = 0; i < row->childCount(); ++i) {
        const QTreeWidgetItem* child = row->child(i);
        if (!(child->flags() & Qt::ItemIsUserCheckable))
            continue;
        const Qt::CheckState state = child->checkState(ItemColumn);
        checked = checked || state != Qt::Unchecked;
        unchecked = unchecked || state != Qt::Checked;
    }
    if (checked && unchecked)
        return Qt::PartiallyChecked;
    return checked ? Qt::Checked : Qt::Unchecked;
}

} // namespace

OptimizeProjectDialog::OptimizeProjectDialog(ProjectView* view, AppContext& context, QWidget* parent)
    : QDialog(parent)
    , m_context(&context)
    , m_view(view)
{
    setWindowTitle(tr("Optimize project"));
    setWindowFlag(Qt::WindowMaximizeButtonHint);
    // The pane shows sprites and animations on the editors' canvas.
    Rendering::prepareWindow(this);
    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("optimizeSummary"));
    m_summary->setWordWrap(true);
    m_keptButton = new QToolButton(this);
    m_keptButton->setObjectName(QStringLiteral("optimizeKeptButton"));
    m_keptButton->setText(tr("Always kept"));
    m_keptButton->setCheckable(true);
    m_keptButton->setAutoRaise(true);
    m_keptButton->setArrowType(Qt::RightArrow);
    m_keptButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_kept = new QLabel(this);
    m_kept->setObjectName(QStringLiteral("optimizeKept"));
    m_kept->setWordWrap(true);
    m_kept->hide();
    connect(m_keptButton, &QToolButton::toggled, this, [this](bool open) {
        m_keptButton->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        m_kept->setVisible(open);
    });
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("optimizeItems"));
    m_tree->setHeaderLabels({tr("Item"), tr("File"), tr("Saves"), tr("Change"), tr("Reason")});
    m_tree->setRootIsDecorated(true);
    m_tree->header()->setStretchLastSection(true);
    m_tree->viewport()->installEventFilter(this);
    connect(m_tree->header(), &QHeaderView::sectionResized, this, [this](int column) {
        if (!m_fitting && column != ReasonColumn)
            m_widthsByHand = true;
    });
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_keep = new QAction(tr("Always keep"), this);
    m_keep->setObjectName(QStringLiteral("optimizeKeep"));
    m_stopKeeping = new QAction(tr("Stop keeping"), this);
    m_stopKeeping->setObjectName(QStringLiteral("optimizeStopKeeping"));
    m_tree->addAction(m_keep);
    m_tree->addAction(m_stopKeeping);
    m_tree->setContextMenuPolicy(Qt::ActionsContextMenu);
    connect(m_keep, &QAction::triggered, this, &OptimizeProjectDialog::keepSelected);
    connect(m_stopKeeping, &QAction::triggered, this, &OptimizeProjectDialog::stopKeepingSelected);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &OptimizeProjectDialog::updateKeepActions);
    m_pane = new OptimizeComparePane(&context, this);
    m_pane->setObjectName(QStringLiteral("optimizeCompare"));
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) { showItem(item); });
    connect(m_tree, &QTreeWidget::itemChanged, this, &OptimizeProjectDialog::rowChanged);
    connect(m_pane, &OptimizeComparePane::staysChanged, this, &OptimizeProjectDialog::staysChanged);
    connect(m_pane, &OptimizeComparePane::withSpritesChanged, this, &OptimizeProjectDialog::withSpritesChanged);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* current) {
        const int i = current ? current->data(ItemColumn, ItemRole).toInt() : -1;
        const bool valid = m_view && i >= 0 && i < m_report.items.size();
        m_pane->showItem(valid ? m_view->project() : nullptr, valid ? &m_report.items.at(i) : nullptr);
    });
    // The list and the pane point into the project.
    if (view)
        connect(view, &QObject::destroyed, this, &QDialog::close);

    m_count = new QLabel(this);
    m_count->setObjectName(QStringLiteral("optimizeCount"));
    m_count->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_apply = buttons->addButton(tr("Apply checked"), QDialogButtonBox::ActionRole);
    m_apply->setObjectName(QStringLiteral("applyChecked"));
    QPushButton* again = buttons->addButton(tr("Find again"), QDialogButtonBox::ActionRole);
    again->setObjectName(QStringLiteral("optimizeAgain"));
    connect(m_apply, &QPushButton::clicked, this, [this] { applyChecked(); });
    connect(again, &QPushButton::clicked, this, [this] { refresh(true); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* splitter = new QSplitter(this);
    splitter->addWidget(m_tree);
    splitter->addWidget(m_pane);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({700, 540});
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_summary);
    layout->addWidget(m_keptButton, 0, Qt::AlignLeft);
    layout->addWidget(m_kept);
    layout->addWidget(splitter, 1);
    layout->addWidget(m_count);
    layout->addWidget(buttons);
    resize(1240, 720);
    m_summary->setText(tr("Searching the project..."));
    updateCount();
    updateKeepActions();
}

bool OptimizeProjectDialog::refresh(bool fresh)
{
    m_keptItems = m_context->keptItems().of(projectPath());
    OptimizeReport report = runSearch(fresh);
    if (report.canceled) {
        closeLater();
        return false;
    }
    showReport(std::move(report));
    return true;
}

// The search runs on another thread. The open files are copied first, so it never touches the editors.
OptimizeReport OptimizeProjectDialog::runSearch(bool fresh)
{
    if (!m_view)
        return {};
    Project* project = m_view->project();
    const Engine* engine = m_view->engine();
    const std::shared_ptr<const ProjectSnapshot> snapshot = ProjectSnapshot::take(*project);
    auto progress = std::make_shared<OptimizeProgress>();
    const OptimizeOptions options{m_keptItems, fresh, progress.get()};
    const QFuture<OptimizeReport> future = QtConcurrent::run([engine, project, snapshot, options, progress] {
        const ProjectSnapshot::Scope scope(snapshot.get());
        return engine->optimizeReport(*project, options);
    });
    OptimizeSearchWindow window(*progress, this);
    QEventLoop loop;
    QFutureWatcher<OptimizeReport> watcher;
    connect(&watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
    watcher.setFuture(future);
    window.show();
    if (!future.isFinished())
        loop.exec();
    window.hide();
    return future.result();
}

void OptimizeProjectDialog::closeLater()
{
    QTimer::singleShot(0, this, &QDialog::close);
}

void OptimizeProjectDialog::showReport(OptimizeReport report)
{
    {
        const QSignalBlocker blocker(m_tree);
        m_tree->clear();
    }
    m_pane->showItem(nullptr, nullptr);
    m_report = std::move(report);
    m_keptButton->setVisible(!m_report.kept.isEmpty());
    m_kept->setVisible(!m_report.kept.isEmpty() && m_keptButton->isChecked());
    if (!m_report.supported) {
        m_summary->setText(tr("Optimize project works on characters and stages."));
        updateCount();
        updateKeepActions();
        return;
    }
    m_summary->setText(tr("What the project doesn't use and what could take less space. Look at an item before you "
                          "change it. Right-click an item to always keep it."));
    QStringList kept{QStringLiteral("\u2022 ") + tr("A number the code makes while the game runs, like anim = "
                                                    "var(1) with nothing put in var(1), can't be followed")};
    for (const QString& line : std::as_const(m_report.kept))
        kept << QStringLiteral("\u2022 ") + line;
    m_kept->setText(kept.join(QLatin1Char('\n')));

    const QSignalBlocker blocker(m_tree);
    const QStringList areas = areaTitles();
    const QList<QStringList> checks = checkTitles();
    for (int a = 0; a < areas.size(); ++a) {
        auto* area = new QTreeWidgetItem(m_tree);
        area->setData(ItemColumn, ItemRole, -1);
        int areaCount = 0;
        bool areaApplies = false;
        Total areaTotal;
        for (int c = 0; c < checks.at(a).size(); ++c) {
            QTreeWidgetItem* check = nullptr;
            int count = 0;
            bool applies = false;
            Total total;
            for (int i = 0; i < m_report.items.size(); ++i) {
                const OptimizeItem& item = m_report.items.at(i);
                const Place place = placeOf(item);
                if (place.area != a || place.check != c)
                    continue;
                if (!check) {
                    check = new QTreeWidgetItem(area);
                    check->setData(ItemColumn, ItemRole, -1);
                }
                auto* row = new QTreeWidgetItem(check);
                row->setText(ItemColumn, itemText(item));
                row->setToolTip(ItemColumn, itemText(item));
                row->setText(FileColumn, item.kind == Kind::File ? QString() : QFileInfo(item.filePath).fileName());
                row->setToolTip(FileColumn, item.filePath);
                row->setText(SavesColumn, savesText(item));
                row->setText(ChangeColumn, changeText(item));
                row->setToolTip(ChangeColumn, changeText(item));
                row->setText(ReasonColumn, item.note);
                row->setToolTip(ReasonColumn, item.note);
                row->setData(ItemColumn, ItemRole, i);
                row->setData(ItemColumn, CautionRole, !item.caution.isEmpty());
                if (item.canApply()) {
                    row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
                    row->setCheckState(ItemColumn, Qt::Unchecked);
                    total.add(item);
                    applies = true;
                } else {
                    row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
                }
                ++count;
            }
            if (!check)
                continue;
            check->setText(ItemColumn, QStringLiteral("%1 (%2)").arg(checks.at(a).at(c)).arg(count));
            check->setToolTip(ItemColumn, checks.at(a).at(c));
            check->setText(SavesColumn, total.text());
            makeCheckable(check, applies);
            check->setExpanded(count <= ExpandLimit);
            areaCount += count;
            areaApplies = areaApplies || applies;
            areaTotal.bytes += total.bytes;
            areaTotal.lines += total.lines;
        }
        areaCount += addKeptRows(area, a);
        area->setText(ItemColumn, QStringLiteral("%1 (%2)").arg(areas.at(a)).arg(areaCount));
        area->setText(SavesColumn, areaTotal.text());
        makeCheckable(area, areaApplies);
        area->setExpanded(areaCount > 0);
    }
    m_wanted.clear();
    const QAbstractItemView* view = m_tree; // QTreeView hides sizeHintForColumn
    for (int column : {ItemColumn, FileColumn, SavesColumn, ChangeColumn})
        m_wanted << std::min(std::max(view->sizeHintForColumn(column), m_tree->header()->sectionSizeHint(column)),
                             ColumnLimit);
    fitColumns();
    updateCount();
    updateKeepActions();
}

void OptimizeProjectDialog::fitColumns()
{
    if (m_widthsByHand || m_wanted.size() != ReasonColumn)
        return;
    const int width = m_tree->viewport()->width();
    int left = width - std::max(NarrowestReason, width / ReasonShare);
    QList<int> order{ItemColumn, FileColumn, SavesColumn, ChangeColumn};
    std::sort(order.begin(), order.end(), [this](int a, int b) { return m_wanted.at(a) < m_wanted.at(b); });
    QList<int> widths(ReasonColumn, 0);
    for (int i = 0; i < order.size(); ++i) {
        const int share = left / static_cast<int>(order.size() - i);
        const int column = order.at(i);
        widths[column] = std::max(NarrowestColumn, std::min(m_wanted.at(column), share));
        left -= widths.at(column);
    }
    m_fitting = true;
    for (int column = 0; column < widths.size(); ++column)
        m_tree->setColumnWidth(column, widths.at(column));
    m_fitting = false;
}

bool OptimizeProjectDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_tree->viewport() && event->type() == QEvent::Resize)
        fitColumns();
    return QDialog::eventFilter(watched, event);
}

int OptimizeProjectDialog::addKeptRows(QTreeWidgetItem* area, int areaNumber)
{
    QTreeWidgetItem* check = nullptr;
    int count = 0;
    for (int i = 0; i < m_keptItems.size(); ++i) {
        const OptimizeKept& kept = m_keptItems.at(i);
        if (areaOf(kept) != areaNumber)
            continue;
        if (!check) {
            check = new QTreeWidgetItem(area);
            check->setData(ItemColumn, ItemRole, -1);
            check->setData(ItemColumn, KeptRole, -1);
            check->setFlags(check->flags() & ~Qt::ItemIsUserCheckable);
        }
        auto* row = new QTreeWidgetItem(check);
        row->setText(ItemColumn, keptText(kept));
        row->setText(ChangeColumn, tr("Stays"));
        row->setText(ReasonColumn, tr("You chose to always keep it."));
        row->setData(ItemColumn, ItemRole, -1);
        row->setData(ItemColumn, KeptRole, i);
        row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
        ++count;
    }
    if (check)
        check->setText(ItemColumn, tr("Kept by you (%1)").arg(count));
    return count;
}

QList<OptimizeKept> OptimizeProjectDialog::selectedToKeep() const
{
    QList<OptimizeKept> out;
    for (const QTreeWidgetItem* row : m_tree->selectedItems()) {
        const int i = row->data(ItemColumn, ItemRole).toInt();
        if (i >= 0 && i < m_report.items.size() && canKeep(m_report.items.at(i)))
            out << keptOf(m_report.items.at(i));
    }
    return out;
}

QList<OptimizeKept> OptimizeProjectDialog::selectedKept() const
{
    QList<OptimizeKept> out;
    for (const QTreeWidgetItem* row : m_tree->selectedItems()) {
        const QVariant place = row->data(ItemColumn, KeptRole);
        const int i = place.isValid() ? place.toInt() : -1;
        if (i >= 0 && i < m_keptItems.size())
            out << m_keptItems.at(i);
    }
    return out;
}

void OptimizeProjectDialog::updateKeepActions()
{
    const bool can = !projectPath().isEmpty();
    m_keep->setEnabled(can && !selectedToKeep().isEmpty());
    m_stopKeeping->setEnabled(can && !selectedKept().isEmpty());
}

void OptimizeProjectDialog::keepSelected()
{
    const QList<OptimizeKept> items = selectedToKeep();
    if (projectPath().isEmpty() || items.isEmpty())
        return;
    m_context->keptItems().add(projectPath(), items);
    refreshInPlace();
}

void OptimizeProjectDialog::stopKeepingSelected()
{
    const QList<OptimizeKept> items = selectedKept();
    if (projectPath().isEmpty() || items.isEmpty())
        return;
    m_context->keptItems().remove(projectPath(), items);
    refreshInPlace();
}

void OptimizeProjectDialog::refreshInPlace()
{
    const int scroll = m_tree->verticalScrollBar()->value();
    const QList<OptimizeItem> checked = checkedItems();
    const QList<OptimizeItem> before = m_report.items;
    QSet<int> openKept;
    for (int a = 0; a < m_tree->topLevelItemCount(); ++a) {
        const QTreeWidgetItem* area = m_tree->topLevelItem(a);
        for (int c = 0; c < area->childCount(); ++c) {
            if (area->child(c)->data(ItemColumn, KeptRole).isValid() && area->child(c)->isExpanded())
                openKept.insert(a);
        }
    }
    m_keptItems = m_context->keptItems().of(projectPath());
    OptimizeReport report = runSearch(false);
    if (report.canceled) {
        closeLater();
        return;
    }
    for (OptimizeItem& item : report.items) {
        const auto old = std::find_if(before.cbegin(), before.cend(),
                                      [&item](const OptimizeItem& other) { return sameItem(item, other); });
        if (old == before.cend())
            continue;
        item.stays = old->stays;
        item.takeAxis = old->takeAxis;
        item.takePalette = old->takePalette;
        item.withSprites = old->withSprites;
        if (item.isGroup())
            item.saves = item.groupSaves();
    }
    showReport(std::move(report));
    for (int a : std::as_const(openKept)) {
        QTreeWidgetItem* area = m_tree->topLevelItem(a);
        for (int c = 0; area && c < area->childCount(); ++c) {
            if (area->child(c)->data(ItemColumn, KeptRole).isValid())
                area->child(c)->setExpanded(true);
        }
    }
    tickAgain(checked);
    m_tree->verticalScrollBar()->setValue(scroll);
}

void OptimizeProjectDialog::tickAgain(const QList<OptimizeItem>& checked)
{
    if (checked.isEmpty())
        return;
    const auto keyOf = [](const OptimizeItem& item) {
        return QStringLiteral("%1|%2|%3|%4").arg(int(item.kind)).arg(item.number).arg(item.position).arg(item.filePath);
    };
    QHash<QString, QList<int>> byKey;
    for (int i = 0; i < checked.size(); ++i)
        byKey[keyOf(checked.at(i))] << i;
    m_syncing = true;
    for (int a = 0; a < m_tree->topLevelItemCount(); ++a) {
        QTreeWidgetItem* area = m_tree->topLevelItem(a);
        for (int c = 0; c < area->childCount(); ++c) {
            QTreeWidgetItem* check = area->child(c);
            for (int r = 0; r < check->childCount(); ++r) {
                QTreeWidgetItem* row = check->child(r);
                const int i = row->data(ItemColumn, ItemRole).toInt();
                if (!(row->flags() & Qt::ItemIsUserCheckable) || i < 0 || i >= m_report.items.size())
                    continue;
                const OptimizeItem& item = m_report.items.at(i);
                const QList<int> same = byKey.value(keyOf(item));
                if (std::any_of(same.cbegin(), same.cend(), [&](int k) { return sameItem(item, checked.at(k)); }))
                    row->setCheckState(ItemColumn, Qt::Checked);
            }
            if (check->flags() & Qt::ItemIsUserCheckable)
                check->setCheckState(ItemColumn, stateBelow(check));
        }
        if (area->flags() & Qt::ItemIsUserCheckable)
            area->setCheckState(ItemColumn, stateBelow(area));
    }
    m_syncing = false;
    updateCount();
}

// Empty for a project with no lasting place, opened from an archive or not saved yet: nothing is kept for it.
QString OptimizeProjectDialog::projectPath() const
{
    if (!m_view)
        return {};
    const Project* project = m_view->project();
    return project->isMemoryOnly() || !project->archivePath().isEmpty() ? QString() : project->filePath();
}

void OptimizeProjectDialog::checkAll(bool checked)
{
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* area = m_tree->topLevelItem(i);
        if (area->flags() & Qt::ItemIsUserCheckable)
            area->setCheckState(ItemColumn, checked ? Qt::Checked : Qt::Unchecked);
    }
}

void OptimizeProjectDialog::rowChanged(QTreeWidgetItem* row, int column)
{
    // The rows changed here don't come back, so ticking an area with thousands of items counts them once.
    if (m_syncing || column != ItemColumn || !(row->flags() & Qt::ItemIsUserCheckable))
        return;
    m_syncing = true;
    const Qt::CheckState state = row->checkState(ItemColumn);
    if (state != Qt::PartiallyChecked)
        setBelow(row, state);
    if (row->childCount() > 0)
        row->setCheckState(ItemColumn, stateBelow(row));
    for (QTreeWidgetItem* parent = row->parent(); parent; parent = parent->parent()) {
        if (parent->flags() & Qt::ItemIsUserCheckable)
            parent->setCheckState(ItemColumn, stateBelow(parent));
    }
    m_syncing = false;
    updateCount();
}

QList<OptimizeItem> OptimizeProjectDialog::checkedItems() const
{
    QList<OptimizeItem> checked;
    for (int a = 0; a < m_tree->topLevelItemCount(); ++a) {
        const QTreeWidgetItem* area = m_tree->topLevelItem(a);
        for (int c = 0; c < area->childCount(); ++c) {
            const QTreeWidgetItem* check = area->child(c);
            for (int r = 0; r < check->childCount(); ++r) {
                const QTreeWidgetItem* row = check->child(r);
                const int i = row->data(ItemColumn, ItemRole).toInt();
                if ((row->flags() & Qt::ItemIsUserCheckable) && row->checkState(ItemColumn) == Qt::Checked && i >= 0 &&
                    i < m_report.items.size() && m_report.items.at(i).canApply())
                    checked << m_report.items.at(i);
            }
        }
    }
    return checked;
}

void OptimizeProjectDialog::updateCount()
{
    const QList<OptimizeItem> checked = checkedItems();
    Total total;
    for (const OptimizeItem& item : checked)
        total.add(item);
    if (checked.isEmpty()) {
        m_count->setText(tr("Check what to change. Each file gets one undo step."));
    } else {
        QStringList parts{tr("Checked: %1.").arg(checked.size())};
        if (const QString changes = changesText(checked); !changes.isEmpty())
            parts << changes;
        if (!total.text().isEmpty())
            parts << tr("It saves %1.").arg(total.text());
        m_count->setText(parts.join(QLatin1Char(' ')));
    }
    m_apply->setEnabled(!checked.isEmpty());
}

void OptimizeProjectDialog::withSpritesChanged(bool on)
{
    QTreeWidgetItem* row = m_tree->currentItem();
    const int i = row ? row->data(ItemColumn, ItemRole).toInt() : -1;
    if (i < 0 || i >= m_report.items.size())
        return;
    m_report.items[i].withSprites = on;
    const QSignalBlocker blocker(m_tree);
    row->setText(SavesColumn, savesText(m_report.items.at(i)));
    row->setText(ChangeColumn, changeText(m_report.items.at(i)));
    updateCount();
}

void OptimizeProjectDialog::staysChanged(int stays, bool takeAxis, bool takePalette)
{
    QTreeWidgetItem* row = m_tree->currentItem();
    const int i = row ? row->data(ItemColumn, ItemRole).toInt() : -1;
    if (i < 0 || i >= m_report.items.size())
        return;
    OptimizeItem& item = m_report.items[i];
    item.stays = stays;
    item.takeAxis = takeAxis;
    item.takePalette = takePalette;
    item.saves = item.groupSaves();
    const QSignalBlocker blocker(m_tree);
    row->setText(SavesColumn, savesText(item));
    row->setText(ChangeColumn, changeText(item));
    const bool can = item.canApply();
    if (can != bool(row->flags() & Qt::ItemIsUserCheckable)) {
        if (can) {
            row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
            row->setCheckState(ItemColumn, Qt::Unchecked);
        } else {
            row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable);
            row->setData(ItemColumn, Qt::CheckStateRole, QVariant());
        }
        for (QTreeWidgetItem* parent = row->parent(); parent; parent = parent->parent()) {
            if (parent->flags() & Qt::ItemIsUserCheckable)
                parent->setCheckState(ItemColumn, stateBelow(parent));
        }
    }
    updateCount();
}

void OptimizeProjectDialog::showItem(QTreeWidgetItem* row)
{
    const int i = row ? row->data(ItemColumn, ItemRole).toInt() : -1;
    if (!m_view || i < 0 || i >= m_report.items.size())
        return;
    const OptimizeItem& item = m_report.items.at(i);
    // The list may be of a project whose tab isn't the current one.
    if (auto* window = qobject_cast<MainWindow*>(parentWidget()))
        window->showProjectView(m_view);
    switch (item.kind) {
    case Kind::State:
    case Kind::Controller:
    case Kind::Command:
    case Kind::CommentedCode:
        m_view->navigator()->goTo(item.filePath, item.index);
        break;
    case Kind::CommentedAnimation:
    case Kind::RepeatedBoxes:
        m_view->navigator()->goTo(item.filePath, item.position);
        break;
    case Kind::File:
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(item.filePath).absolutePath()));
        break;
    case Kind::Palette:
    case Kind::SameColors:
        break; // the pane shows their colors
    default:
        m_view->navigator()->showItem(OptimizeApply::editorOf(*m_view->project(), item), item.filePath, item.position);
        break;
    }
}

int OptimizeProjectDialog::applyChecked(bool ask)
{
    if (!m_view)
        return 0;
    const QList<OptimizeItem> checked = checkedItems();
    const int total = int(checked.size());
    if (total == 0)
        return 0;
    // What is kept may have changed in another window since the search.
    if (m_context->keptItems().of(projectPath()) != m_keptItems) {
        if (!refresh())
            return 0;
        QMessageBox::information(this, tr("Optimize project"),
                                 tr("What you always keep changed after the search, so nothing was changed. The list "
                                    "is up to date again."));
        return 0;
    }
    if (ask && QMessageBox::question(this, tr("Optimize project"),
                                     tr("Checked: %1. %2\n\nMake these changes? Edit > Undo in each editor takes them "
                                        "back.")
                                         .arg(total)
                                         .arg(changesText(checked))) != QMessageBox::Yes)
        return 0;
    // Changing sprites moves the one open in the image editor.
    const bool sprites =
        std::any_of(checked.cbegin(), checked.cend(), [](const OptimizeItem& item) { return inSpriteFile(item.kind); });
    if (sprites && m_view->spritesEditor() && !m_view->spritesEditor()->confirmLeave())
        return 0;
    Project* project = m_view->project();
    // Files still read from disk are opened first, so the search below reads what is about to change.
    OptimizeApply::openFiles(*project, checked);
    // A file may have changed since the last search, so this search reads everything again.
    const OptimizeReport now = runSearch(true);
    if (now.canceled) {
        closeLater();
        return 0;
    }
    for (const OptimizeItem& item : checked) {
        const bool listed = std::any_of(now.items.cbegin(), now.items.cend(),
                                        [&item](const OptimizeItem& other) { return sameItem(item, other); });
        if (!listed) {
            if (!refresh())
                return 0;
            QMessageBox::information(this, tr("Optimize project"),
                                     tr("The files changed after the search, so nothing was changed. The list is up to "
                                        "date again."));
            return 0;
        }
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    OptimizeApply::apply(*project, checked);
    QApplication::restoreOverrideCursor();
    refresh();
    return total;
}

} // namespace OFS
