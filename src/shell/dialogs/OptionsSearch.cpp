#include "shell/dialogs/OptionsSearch.h"

#include <QCheckBox>
#include <QCompleter>
#include <QFrame>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QRadioButton>
#include <QScrollArea>
#include <QStringListModel>
#include <QTabWidget>
#include <QTimer>

namespace OFS {

namespace {

constexpr int kOutlineMs = 1500;

QString plain(QString text)
{
    text.remove(QLatin1Char('&'));
    text = text.trimmed();
    if (text.endsWith(QLatin1Char(':')))
        text.chop(1);
    return text;
}

} // namespace

OptionsSearch::OptionsSearch(QLineEdit* box, QTabWidget* tabs)
    : QObject(box)
    , m_box(box)
    , m_tabs(tabs)
    , m_completer(new QCompleter(new QStringListModel(box), box))
{
    m_box->setPlaceholderText(tr("Search options"));
    m_box->setClearButtonEnabled(true);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setFilterMode(Qt::MatchContains);
    m_completer->setMaxVisibleItems(12);
    m_box->setCompleter(m_completer);
    // The list is made the first time it is needed, when every page is there.
    connect(m_box, &QLineEdit::textEdited, this, [this] {
        if (!m_built)
            static_cast<QStringListModel*>(m_completer->model())->setStringList(entries());
    });
    connect(m_completer, qOverload<const QString&>(&QCompleter::activated), this, [this](const QString& entry) {
        show(entry);
        QTimer::singleShot(0, m_box, &QLineEdit::clear);
    });
}

void OptionsSearch::build()
{
    m_built = true;
    m_options.clear();
    for (int tab = 0; tab < m_tabs->count(); ++tab) {
        QWidget* page = m_tabs->widget(tab);
        const QString tabName = plain(m_tabs->tabText(tab));
        for (QWidget* widget : page->findChildren<QWidget*>()) {
            QString text;
            if (auto* check = qobject_cast<QCheckBox*>(widget))
                text = check->text();
            else if (auto* radio = qobject_cast<QRadioButton*>(widget))
                text = radio->text();
            else if (auto* label = qobject_cast<QLabel*>(widget); label && label->textFormat() != Qt::RichText)
                text = label->text();
            text = plain(text);
            // Long labels are explanations, not option names.
            if (text.isEmpty() || text.size() > 60 || text.contains(QLatin1Char('\n')))
                continue;
            QString where = tabName;
            for (QWidget* parent = widget->parentWidget(); parent && parent != page; parent = parent->parentWidget()) {
                if (auto* group = qobject_cast<QGroupBox*>(parent); group && !plain(group->title()).isEmpty()) {
                    where += QStringLiteral(" > ") + plain(group->title());
                    break;
                }
            }
            m_options << Option{QStringLiteral("%1 (%2)").arg(text, where), tab, widget};
        }
    }
}

QStringList OptionsSearch::entries()
{
    if (!m_built)
        build();
    QStringList texts;
    for (const Option& option : std::as_const(m_options)) {
        if (!texts.contains(option.text))
            texts << option.text;
    }
    return texts;
}

void OptionsSearch::show(const QString& entry)
{
    for (const Option& option : std::as_const(m_options)) {
        if (option.text != entry || !option.widget)
            continue;
        m_tabs->setCurrentIndex(option.tab);
        QWidget* target = option.widget;
        if (auto* label = qobject_cast<QLabel*>(target); label && label->buddy())
            target = label->buddy();
        for (QWidget* parent = target->parentWidget(); parent; parent = parent->parentWidget()) {
            if (auto* scroll = qobject_cast<QScrollArea*>(parent)) {
                scroll->ensureWidgetVisible(target);
                break;
            }
        }
        target->setFocus(Qt::OtherFocusReason);
        auto* outline = new QFrame(m_tabs->window());
        outline->setObjectName(QStringLiteral("optionOutline"));
        outline->setFrameShape(QFrame::Box);
        outline->setLineWidth(2);
        outline->setAttribute(Qt::WA_TransparentForMouseEvents);
        QPalette palette = outline->palette();
        palette.setColor(QPalette::WindowText, palette.color(QPalette::Highlight));
        outline->setPalette(palette);
        const QRect area(target->mapTo(m_tabs->window(), QPoint(0, 0)), target->size());
        outline->setGeometry(area.adjusted(-3, -3, 3, 3));
        outline->show();
        outline->raise();
        QTimer::singleShot(kOutlineMs, outline, &QObject::deleteLater);
        return;
    }
}

} // namespace OFS
