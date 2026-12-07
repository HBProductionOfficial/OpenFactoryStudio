#include "shell/QuickPicker.h"

#include "core/actions/ActionRegistry.h"

#include <QAction>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace OFS {

namespace {

constexpr int kMaxShown = 300;

} // namespace

QuickPicker::QuickPicker(const QString& placeholder, QList<Entry> entries, QWidget* parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint)
    , m_filter(new QLineEdit(this))
    , m_list(new QTreeWidget(this))
    , m_entries(std::move(entries))
{
    setObjectName(QStringLiteral("quickPicker"));
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);
    m_filter->setObjectName(QStringLiteral("quickFilter"));
    m_filter->setPlaceholderText(placeholder);
    m_filter->setClearButtonEnabled(true);
    m_filter->installEventFilter(this);
    connect(m_filter, &QLineEdit::textChanged, this, &QuickPicker::filter);
    m_list->setObjectName(QStringLiteral("quickList"));
    m_list->setColumnCount(3);
    m_list->setHeaderHidden(true);
    m_list->setRootIsDecorated(false);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    connect(m_list, &QTreeWidget::itemActivated, this, &QuickPicker::runCurrent);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    layout->addWidget(m_filter);
    layout->addWidget(m_list);
    resize(620, 380);
    filter({});
}

void QuickPicker::filter(const QString& text)
{
    const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    struct Found
    {
        int rank;
        int entry;
    };
    QList<Found> found;
    for (int i = 0; i < m_entries.size(); ++i) {
        const Entry& e = m_entries.at(i);
        const QString all = e.text + QLatin1Char(' ') + e.detail;
        const bool matches = std::all_of(words.cbegin(), words.cend(), [&all](const QString& word) {
            return all.contains(word, Qt::CaseInsensitive);
        });
        if (!matches)
            continue;
        int rank = 0;
        if (!words.isEmpty() && !e.text.startsWith(words.first(), Qt::CaseInsensitive))
            rank = e.text.contains(words.first(), Qt::CaseInsensitive) ? 1 : 2;
        found << Found{rank, i};
    }
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.rank < b.rank; });
    m_list->clear();
    for (int i = 0; i < found.size() && i < kMaxShown; ++i) {
        const Entry& e = m_entries.at(found.at(i).entry);
        auto* item = new QTreeWidgetItem(m_list, {e.text, e.detail, e.hint});
        item->setData(0, Qt::UserRole, found.at(i).entry);
        item->setForeground(1, palette().brush(QPalette::PlaceholderText));
        item->setForeground(2, palette().brush(QPalette::PlaceholderText));
    }
    if (m_list->topLevelItemCount() > 0)
        m_list->setCurrentItem(m_list->topLevelItem(0));
}

bool QuickPicker::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_filter && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        switch (key->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            runCurrent();
            return true;
        case Qt::Key_Down:
        case Qt::Key_Up:
        case Qt::Key_PageDown:
        case Qt::Key_PageUp:
            QCoreApplication::sendEvent(m_list, event);
            return true;
        case Qt::Key_Escape:
            close();
            return true;
        default:
            break;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void QuickPicker::runCurrent()
{
    const QTreeWidgetItem* item = m_list->currentItem();
    if (!item)
        return;
    const std::function<void()> run = m_entries.value(item->data(0, Qt::UserRole).toInt()).run;
    close();
    // After the popup is gone, so whatever runs gets the keyboard.
    if (run)
        QTimer::singleShot(0, run);
}

QList<QuickPicker::Entry> QuickPicker::commandEntries(const ActionRegistry& actions, const QStringList& skip)
{
    QList<Entry> entries;
    for (const QString& id : actions.ids()) {
        QAction* action = actions.action(id);
        if (!action || !action->isEnabled() || action->menu() || skip.contains(id))
            continue;
        QString text = actions.caption(id);
        text.remove(QLatin1Char('&'));
        if (text.trimmed().isEmpty())
            continue;
        QString detail = actions.description(id);
        QString bare = text;
        if (bare.endsWith(QLatin1String("...")))
            bare.chop(3);
        if (detail.compare(text, Qt::CaseInsensitive) == 0 || detail.compare(bare, Qt::CaseInsensitive) == 0)
            detail.clear();
        const QPointer<QAction> target(action);
        entries << Entry{text, detail, actions.keys(id).toString(QKeySequence::NativeText), [target] {
                             if (target && target->isEnabled())
                                 target->trigger();
                         }};
    }
    std::sort(entries.begin(), entries.end(),
              [](const Entry& a, const Entry& b) { return QString::compare(a.text, b.text, Qt::CaseInsensitive) < 0; });
    return entries;
}

QuickPicker* QuickPicker::open(QWidget* window, const QString& placeholder, QList<Entry> entries, const QString& text)
{
    auto* picker = new QuickPicker(placeholder, std::move(entries), window);
    const QRect area = window->geometry();
    picker->resize(qMin(picker->width(), qMax(320, area.width() - 40)), picker->height());
    picker->move(area.left() + (area.width() - picker->width()) / 2, area.top() + 40);
    picker->m_filter->setText(text);
    picker->m_filter->selectAll();
    picker->show();
    picker->m_filter->setFocus();
    return picker;
}

} // namespace OFS
