#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QCompleter;
class QLineEdit;
class QTabWidget;
class QWidget;

namespace OFS {

class OptionsSearch : public QObject
{
    Q_OBJECT

public:
    OptionsSearch(QLineEdit* box, QTabWidget* tabs);

    // "Line numbers (Code > Display)" for each option, in tab order.
    QStringList entries();
    void show(const QString& entry);

private:
    struct Option
    {
        QString text;
        int tab = -1;
        QPointer<QWidget> widget;
    };
    void build();

    QLineEdit* m_box;
    QTabWidget* m_tabs;
    QCompleter* m_completer;
    QList<Option> m_options;
    bool m_built = false;
};

} // namespace OFS
