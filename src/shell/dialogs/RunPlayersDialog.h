#pragma once

#include "core/engine/Engine.h"

#include <QDialog>
#include <QList>

class QComboBox;
class QLabel;
class QPushButton;

namespace OFS {

// Another engine folder of the run configurations, which a missing character or stage can be copied from.
struct RunSource
{
    QString name;
    QString folder;
};

struct RunAsk
{
    QStringList previous; // the last pick of each player number, for the list to start at
    QString previousStage;
    const Engine* engine = nullptr; // without it nothing can be added to the engine folder
    QList<RunSource> sources;
};

class RunPlayersDialog : public QDialog
{
    Q_OBJECT

public:
    RunPlayersDialog(const RunPlan& plan, const QString& engineDir, const RunAsk& ask, QWidget* parent = nullptr);

    QStringList arguments() const;
    // The pick of each player number, from 1, empty for a player that wasn't asked for.
    QStringList picks() const;
    // Empty when the stage wasn't asked for.
    QString stage() const;

private:
    struct Row
    {
        RunItem item = RunItem::Character;
        int argument = -1;
        int number = 0; // the player's number
        QString name;   // as the command line has it
        QComboBox* box = nullptr;
    };

    QWidget* addButton(int row);
    void add(int row, const QString& source);
    void addFromFile(int row);
    void updateRun();

    RunPlan m_plan;
    QString m_engineDir;
    RunAsk m_ask;
    QList<Row> m_rows;
    QLabel* m_note = nullptr;
    QPushButton* m_run = nullptr;
};

} // namespace OFS
