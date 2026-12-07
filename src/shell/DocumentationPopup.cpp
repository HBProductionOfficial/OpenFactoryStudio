#include "shell/DocumentationPopup.h"

#include "core/docs/DocumentationUpdates.h"

#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QScreen>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace OFS {

namespace {

QString fileTypeName(const QString& fileType)
{
    static const QList<std::pair<const char*, const char*>> names{
        {"char", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "character")},
        {"state", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "states")},
        {"command", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "commands")},
        {"stage", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "stage")},
        {"motif", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "screen pack")},
        {"fight", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "fight screen")},
        {"select", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "select file")},
        {"storyboard", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "storyboard")},
        {"font", QT_TRANSLATE_NOOP("OFS::DocumentationPopup", "font")},
    };
    for (const auto& [type, name] : names) {
        if (fileType == QLatin1String(type))
            return DocumentationPopup::tr(name);
    }
    return {};
}

} // namespace

DocumentationPopup::DocumentationPopup(QWidget* parent)
    : QFrame(parent, Qt::Tool | Qt::FramelessWindowHint) // above the program's own window only
    , m_search(new QLineEdit(this))
    , m_stack(new QStackedWidget(this))
    , m_browser(new QTextBrowser(m_stack))
    , m_results(new QTreeWidget(m_stack))
    , m_source(new QLabel(this))
{
    setObjectName(QStringLiteral("docPopup"));
    setAttribute(Qt::WA_DeleteOnClose);
    // Also close when another program comes to the front, because the popup may never get the keyboard if the program
    // was not in front when it opened.
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            close();
    });
    setFrameShape(QFrame::StyledPanel);
    m_browser->setObjectName(QStringLiteral("docBrowser"));
    m_browser->setOpenLinks(false);
    m_browser->setFrameShape(QFrame::NoFrame);
    connect(m_browser, &QTextBrowser::anchorClicked, this, &DocumentationPopup::openLink);
    connect(&DocumentationUpdates::instance(), &DocumentationUpdates::changed, this, [this] {
        if (m_current.pending && m_resolve && m_topic.isValid())
            showDoc(m_resolve(m_topic), m_topic);
    });
    m_browser->document()->setDefaultStyleSheet(
        QStringLiteral("dt { font-weight: bold; margin-top: 4px; } h2 { margin-top: 0px; }"));
    m_source->setObjectName(QStringLiteral("docSource"));
    m_source->setTextFormat(Qt::PlainText);
    m_source->setContentsMargins(6, 2, 6, 3);
    m_source->setForegroundRole(QPalette::PlaceholderText);
    // A long folder name is shortened in the middle, so it doesn't widen the window.
    m_source->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_source->hide();

    m_search->setObjectName(QStringLiteral("docSearch"));
    m_search->setPlaceholderText(tr("Search help"));
    m_search->setClearButtonEnabled(true);
    m_search->installEventFilter(this);
    m_search->hide();
    connect(m_search, &QLineEdit::textChanged, this, &DocumentationPopup::search);
    m_results->setObjectName(QStringLiteral("docResults"));
    m_results->setColumnCount(2);
    m_results->setHeaderHidden(true);
    m_results->setRootIsDecorated(false);
    m_results->setFrameShape(QFrame::NoFrame);
    m_results->header()->setStretchLastSection(false);
    m_results->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_results->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_results->installEventFilter(this);
    connect(m_results, &QTreeWidget::itemActivated, this, &DocumentationPopup::openResult);
    m_stack->addWidget(m_browser);
    m_stack->addWidget(m_results);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    layout->addWidget(m_search);
    layout->addWidget(m_stack);
    layout->addWidget(m_source);
    resize(640, 480);
}

bool DocumentationPopup::event(QEvent* event)
{
    if (event->type() == QEvent::WindowDeactivate)
        close();
    return QFrame::event(event);
}

void DocumentationPopup::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        close();
        return;
    }
    if ((event->key() == Qt::Key_Left && (event->modifiers() & Qt::AltModifier)) || event->key() == Qt::Key_Backspace) {
        goBack();
        return;
    }
    QFrame::keyPressEvent(event);
}

bool DocumentationPopup::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() != QEvent::KeyPress)
        return QFrame::eventFilter(watched, event);
    const auto* key = static_cast<QKeyEvent*>(event);
    const bool listed = m_stack->currentWidget() == m_results && m_results->topLevelItemCount() > 0;
    const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
    if (watched == m_search && listed && (key->key() == Qt::Key_Down || enter)) {
        QTreeWidgetItem* item = m_results->currentItem() ? m_results->currentItem() : m_results->topLevelItem(0);
        if (enter) {
            openResult(item);
        } else {
            m_results->setCurrentItem(item);
            m_results->setFocus();
        }
        return true;
    }
    if (watched == m_results && key->key() == Qt::Key_Up && m_results->currentItem() == m_results->topLevelItem(0)) {
        m_search->setFocus();
        return true;
    }
    return QFrame::eventFilter(watched, event);
}

QString DocumentationPopup::topicLabel(const DocTopic& topic, QString* kind)
{
    QString label = topic.name;
    QString what;
    if (topic.kind == QLatin1String("sctrl")) {
        what = tr("State controller");
    } else if (topic.kind == QLatin1String("trigger")) {
        what = tr("Trigger");
    } else if (topic.kind == QLatin1String("statedef")) {
        what = tr("[Statedef] parameter");
    } else if (topic.kind == QLatin1String("key")) {
        const QString section = topic.name.section(QLatin1Char('>'), 0, 0);
        const QString type = topic.name.section(QLatin1Char('>'), 1);
        if (topic.param.isEmpty()) {
            label = type.isEmpty() ? QStringLiteral("[%1]").arg(section) : QStringLiteral("[%1] %2").arg(section, type);
            what = tr("Section");
        } else {
            label = topic.param;
            what = type.isEmpty() ? tr("[%1] parameter").arg(section) : tr("[%1] type %2 parameter").arg(section, type);
        }
        if (const QString file = fileTypeName(topic.fileType); !file.isEmpty())
            what = tr("%1, %2").arg(what, file);
    } else if (topic.kind == QLatin1String("air")) {
        label = topic.param.isEmpty() ? tr("[Begin Action]") : topic.param;
        what = tr("Animation file");
    } else if (topic.kind == QLatin1String("zss")) {
        label = topic.param;
        what = tr("ZSS keyword");
    } else if (topic.kind == QLatin1String("redirect")) {
        what = tr("Redirection");
    }
    if (kind)
        *kind = what;
    return label;
}

void DocumentationPopup::setIndex(QList<DocTopic> index)
{
    m_index = std::move(index);
    m_search->setVisible(!m_index.isEmpty());
}

void DocumentationPopup::search(const QString& text)
{
    const QString wanted = text.trimmed();
    if (wanted.isEmpty() && (m_current.isValid() || m_index.isEmpty())) {
        m_stack->setCurrentWidget(m_browser);
        return;
    }
    struct Found
    {
        int rank;
        QString label;
        QString kind;
        int topic;
    };
    QList<Found> found;
    for (int i = 0; i < m_index.size(); ++i) {
        QString kind;
        const QString label = topicLabel(m_index.at(i), &kind);
        const qsizetype at = label.indexOf(wanted, 0, Qt::CaseInsensitive);
        if (at < 0)
            continue;
        const int rank = label.compare(wanted, Qt::CaseInsensitive) == 0 ? 0 : (at == 0 ? 1 : 2);
        found << Found{rank, label, kind, i};
    }
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
        if (a.rank != b.rank)
            return a.rank < b.rank;
        return QString::compare(a.label, b.label, Qt::CaseInsensitive) < 0;
    });
    m_results->clear();
    for (const Found& f : std::as_const(found)) {
        auto* item = new QTreeWidgetItem(m_results, {f.label, f.kind});
        item->setData(0, Qt::UserRole, f.topic);
        item->setForeground(1, palette().brush(QPalette::PlaceholderText));
    }
    if (m_results->topLevelItemCount() > 0)
        m_results->setCurrentItem(m_results->topLevelItem(0));
    m_stack->setCurrentWidget(m_results);
}

void DocumentationPopup::openResult(QTreeWidgetItem* item)
{
    if (!item || !m_resolve)
        return;
    const DocTopic topic = m_index.value(item->data(0, Qt::UserRole).toInt());
    DocPage page = m_resolve(topic);
    if (!page.isValid()) {
        page.title = topicLabel(topic);
        page.html = QStringLiteral("<p>%1</p>").arg(tr("There is no description of this name.").toHtmlEscaped());
    }
    const std::pair previous{m_topic, m_current};
    if (!showDoc(page, topic))
        return;
    if (previous.second.isValid())
        m_history.append(previous);
    const QSignalBlocker blocker(m_search);
    m_search->clear();
    m_stack->setCurrentWidget(m_browser);
    m_browser->setFocus();
}

bool DocumentationPopup::loadPage(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    m_browser->document()->setBaseUrl(QUrl::fromLocalFile(QFileInfo(filePath).absolutePath() + QLatin1Char('/')));
    m_browser->setHtml(QString::fromUtf8(file.readAll()));
    return true;
}

bool DocumentationPopup::showDoc(const DocPage& page, const DocTopic& topic)
{
    if (!page.filePath.isEmpty()) {
        if (!loadPage(page.filePath))
            return false;
    } else if (!page.html.isEmpty()) {
        // The page's own HTML is already limited to text tags and links it can resolve.
        m_browser->document()->setBaseUrl(QUrl());
        m_browser->setHtml(QStringLiteral("<h2>%1</h2>%2").arg(page.title.toHtmlEscaped(), page.html));
    } else {
        return false;
    }
    if (!page.anchor.isEmpty())
        m_browser->scrollToAnchor(page.anchor);
    m_current = page;
    m_topic = topic;
    m_source->setToolTip(page.source);
    m_source->setVisible(!page.source.isEmpty());
    updateSource();
    return true;
}

void DocumentationPopup::updateSource()
{
    // From the window's width, which is set before the label gets its own.
    const QMargins margins = m_source->contentsMargins() + layout()->contentsMargins();
    const int width = qMax(0, this->width() - margins.left() - margins.right());
    m_source->setText(m_source->fontMetrics().elidedText(m_current.source, Qt::ElideMiddle, width));
}

void DocumentationPopup::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);
    updateSource();
}

void DocumentationPopup::openLink(const QUrl& url)
{
    if (url.scheme() == QLatin1String("ofsdoc")) {
        if (!m_resolve)
            return;
        DocTopic topic;
        topic.kind = QStringLiteral("link");
        topic.name = url.toString();
        const DocPage page = m_resolve(topic);
        if (page.isValid()) {
            const std::pair previous{m_topic, m_current};
            if (showDoc(page, topic))
                m_history.append(previous);
        }
        return;
    }
    if (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http")) {
        QDesktopServices::openUrl(url);
        return;
    }
    if (url.isRelative() && url.path().isEmpty() && url.hasFragment()) {
        m_browser->scrollToAnchor(url.fragment());
        return;
    }
    const QUrl resolved = m_browser->document()->baseUrl().resolved(url);
    if (resolved.isLocalFile() && resolved.path().endsWith(QLatin1String(".html")) &&
        QFileInfo(resolved.toLocalFile()).isFile()) {
        DocPage page;
        page.filePath = resolved.toLocalFile();
        page.anchor = resolved.fragment();
        page.source = m_current.source;
        const std::pair previous{m_topic, m_current};
        if (showDoc(page))
            m_history.append(previous);
    }
}

void DocumentationPopup::goBack()
{
    if (m_history.isEmpty())
        return;
    const auto [topic, page] = m_history.takeLast();
    showDoc(page, topic);
}

DocumentationPopup* DocumentationPopup::place(DocumentationPopup* popup, const QPoint& globalPos)
{
    QPoint pos = globalPos;
    if (const QScreen* screen = QGuiApplication::screenAt(globalPos)) {
        const QRect area = screen->availableGeometry();
        pos.setX(qBound(area.left(), pos.x(), qMax(area.left(), area.right() + 1 - popup->width())));
        pos.setY(qBound(area.top(), pos.y(), qMax(area.top(), area.bottom() + 1 - popup->height())));
    }
    popup->move(pos);
    popup->show();
    popup->raise();
    popup->activateWindow();
    return popup;
}

DocumentationPopup* DocumentationPopup::showPage(const QString& filePath, const QPoint& globalPos, QWidget* parent)
{
    auto* popup = new DocumentationPopup(parent);
    if (!popup->loadPage(filePath)) {
        delete popup;
        return nullptr;
    }
    return place(popup, globalPos);
}

DocumentationPopup* DocumentationPopup::showSearch(const QString& text, const QPoint& globalPos, QWidget* parent,
                                                   Resolver resolve, QList<DocTopic> index)
{
    auto* popup = new DocumentationPopup(parent);
    popup->setResolver(std::move(resolve));
    popup->setIndex(std::move(index));
    {
        const QSignalBlocker blocker(popup->m_search);
        popup->m_search->setText(text);
    }
    popup->search(text);
    place(popup, globalPos);
    popup->m_search->setFocus();
    popup->m_search->selectAll();
    return popup;
}

DocumentationPopup* DocumentationPopup::showDoc(const DocPage& page, const QPoint& globalPos, QWidget* parent,
                                                Resolver resolve, const DocTopic& topic)
{
    auto* popup = new DocumentationPopup(parent);
    popup->setResolver(std::move(resolve));
    if (!popup->showDoc(page, topic)) {
        delete popup;
        return nullptr;
    }
    return place(popup, globalPos);
}

} // namespace OFS
