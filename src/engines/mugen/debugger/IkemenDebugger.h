#pragma once

#include "core/debug/Breakpoints.h"
#include "core/debug/DebugTypes.h"
#include "engines/mugen/debugger/ExternalDebugger.h"

#include <QByteArray>
#include <QHash>
#include <QPointer>
#include <QSet>

#include <optional>
#include <utility>

namespace OFS::Mugen {

// The mod stops the game when a project character enters a state with a breakpoint; the condition is checked here.
class IkemenDebugger
{
public:
    struct Player
    {
        int number = 0; // 1 to 12, a helper's owner's
        bool helper = false;
        int id = 0;
        std::optional<int> parent;
        QString name;
        QList<std::pair<QString, QString>> fields;
        QHash<QString, QStringList> arrays;

        QString field(const QString& key) const;
    };

    struct Snapshot
    {
        int ack = -1;
        int time = -1;
        bool paused = false;
        int roundState = 0;
        int roundNo = 0;
        // How many times the mod has stopped the game, and who came into which state the last time.
        int hits = 0;
        QList<std::pair<int, int>> entries;
        QString error;
        QList<Player> players;
    };

    struct Commands
    {
        int write = 0; // counts the writes, so the mod skips a file read while it is written
        int seq = 0;   // changes when the pause or the steps should be applied again
        bool pause = false;
        int steps = 0;
        int hits = 0; // the mod's stops seen here
        QList<int> watch;
        QList<int> players; // from 1
    };

    using Location = ExternalDebugger::Location;

    struct Look
    {
        bool hit = false;
        // The breakpoint was found here, so the game still runs and has to be paused.
        bool pause = false;
        // The mod stopped for a breakpoint whose condition does not hold.
        bool resume = false;
        bool newFrame = false;
    };

    // Empty when the text is cut short or mixes two writes.
    static std::optional<Snapshot> parse(const QByteArray& text);
    static QByteArray text(const Commands& commands);
    // From 0. A side's characters are its players in -p order: -p1, -p3 and -p5 become P1, P3 and P5.
    static QSet<int> playerSlots(const QStringList& arguments, const QString& name);

    void setBreakpoints(Debug::BreakpointList* breakpoints) { m_breakpoints = breakpoints; }
    // From 0, as playerSlotsOf gives them.
    void setProjectSlots(const QSet<int>& slots) { m_projectSlots = slots; }
    void setResolvers(ExternalDebugger::LineResolver lines, ExternalDebugger::StateResolver states);
    void reset();

    QList<int> watchedStates() const;
    Look look(Snapshot snapshot, bool checkBreakpoints);

    const Snapshot& snapshot() const { return m_snapshot; }
    int handledHits() const { return m_handledHits; }
    const std::optional<Location>& location() const { return m_location; }
    void clearLocation() { m_location.reset(); }
    // For an Interrupt: the first project character in a state the project defines, else the first one.
    std::optional<Location> currentLocation() const;

    QList<Debug::Variable> variables() const;
    std::optional<Debug::Variable> variable(const QString& path) const;
    QList<Debug::StackFrame> stack() const;

    const Player* playerById(int id) const;
    const Player* rootOf(const Player& player) const;
    QString label(const Player& player) const;
    // A character running the project's states: the project's own, or another in one of its custom states.
    bool isProject(const Player& player) const;

private:
    QList<const Player*> projectPlayers() const;
    bool hit(const Debug::Breakpoint& breakpoint, const Player* player);
    bool conditionHolds(const QString& condition, const Player* player) const;
    Debug::Variable playerVariables(const Player& player) const;
    QString dataValue(const QString& path) const;

    QPointer<Debug::BreakpointList> m_breakpoints;
    QSet<int> m_projectSlots;
    ExternalDebugger::LineResolver m_lines;
    ExternalDebugger::StateResolver m_states;
    Snapshot m_snapshot;
    bool m_hasSnapshot = false;
    int m_handledHits = 0;
    std::optional<Location> m_location;
    QHash<int, int> m_hits;
    QHash<QString, QString> m_dataValues;
};

} // namespace OFS::Mugen
