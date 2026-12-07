#pragma once

#include "core/docs/Documentation.h"

#include <QFrame>

#include <functional>

class QLabel;
class QLineEdit;
class QStackedWidget;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;
class QUrl;

namespace OFS {

// A frameless window that closes when another window is activated or on Esc.
class DocumentationPopup : public QFrame
{
    Q_OBJECT

public:
    using Resolver = std::function<DocPage(const DocTopic&)>;

    explicit DocumentationPopup(QWidget* parent = nullptr);

    bool loadPage(const QString& filePath);
    bool showDoc(const DocPage& page, const DocTopic& topic = {});
    void setResolver(Resolver resolve) { m_resolve = std::move(resolve); }
    QTextBrowser* browser() const { return m_browser; }

    void setIndex(QList<DocTopic> index);
    void search(const QString& text);
    QLineEdit* searchBox() const { return m_search; }
    QTreeWidget* results() const { return m_results; }
    static QString topicLabel(const DocTopic& topic, QString* kind = nullptr);

    // The popup deletes itself when closed. Returns nullptr when the page cannot be read.
    static DocumentationPopup* showPage(const QString& filePath, const QPoint& globalPos, QWidget* parent);
    static DocumentationPopup* showDoc(const DocPage& page, const QPoint& globalPos, QWidget* parent,
                                       Resolver resolve = {}, const DocTopic& topic = {});
    static DocumentationPopup* showSearch(const QString& text, const QPoint& globalPos, QWidget* parent,
                                          Resolver resolve, QList<DocTopic> index);

protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    static DocumentationPopup* place(DocumentationPopup* popup, const QPoint& globalPos);
    void updateSource();
    void openLink(const QUrl& url);
    void goBack();
    void openResult(QTreeWidgetItem* item);

    QLineEdit* m_search;
    QStackedWidget* m_stack;
    QTextBrowser* m_browser;
    QTreeWidget* m_results;
    QList<DocTopic> m_index;
    QLabel* m_source;
    Resolver m_resolve;
    DocPage m_current;
    DocTopic m_topic;
    QList<std::pair<DocTopic, DocPage>> m_history;
};

} // namespace OFS
