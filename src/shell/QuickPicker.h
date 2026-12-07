#pragma once

#include <QFrame>
#include <QList>
#include <QString>

#include <functional>

class QLineEdit;
class QTreeWidget;

namespace OFS {

class ActionRegistry;

class QuickPicker : public QFrame
{
    Q_OBJECT

public:
    struct Entry
    {
        QString text;
        QString detail;
        QString hint;
        std::function<void()> run;
    };

    QuickPicker(const QString& placeholder, QList<Entry> entries, QWidget* parent = nullptr);

    void filter(const QString& text);
    QLineEdit* filterBox() const { return m_filter; }
    QTreeWidget* list() const { return m_list; }

    static QList<Entry> commandEntries(const ActionRegistry& actions, const QStringList& skip = {});

    // Deletes itself when closed.
    static QuickPicker* open(QWidget* window, const QString& placeholder, QList<Entry> entries,
                             const QString& text = {});

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void runCurrent();

    QLineEdit* m_filter;
    QTreeWidget* m_list;
    QList<Entry> m_entries;
};

} // namespace OFS
