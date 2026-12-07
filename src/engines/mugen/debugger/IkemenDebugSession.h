#pragma once

#include "core/engine/EngineDebugSession.h"
#include "engines/mugen/debugger/IkemenDebugger.h"
#include "engines/mugen/debugger/ProjectStates.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>

#include <memory>

class QProcess;
class QTemporaryDir;

namespace OFS {
class Project;
}

namespace OFS::Mugen {

// Talks to a Lua mod in the engine's external/mods folder through two files in the -ofsdebug folder.
class IkemenDebugSession : public EngineDebugSession
{
    Q_OBJECT

public:
    IkemenDebugSession(Project& project, QString modSource, QObject* parent = nullptr);
    ~IkemenDebugSession() override;

    // Ikemen GO's executables are named Ikemen_GO, Ikemen_GO_MacOS and so on.
    static bool isIkemen(const QString& executable);
    static QString modPath(const QString& engineDir);

    bool canDebug(const RunConfiguration& run) const override;
    bool start(const RunConfiguration& run, Prepare prepare, QString* error) override;
    EngineLaunch launch() const override { return m_launch; }
    QDateTime startTime() const override { return m_started; }
    QString output() const override { return m_output; }

    Debug::SessionState debugState() const override { return m_state; }
    void setBreakpoints(Debug::BreakpointList* breakpoints) override;
    QList<Debug::Variable> debugVariables() const override;
    std::optional<Debug::Variable> debugVariable(const QString& path) const override;
    QList<Debug::StackFrame> debugStack() const override;
    bool perform(const QString& actionId) override;
    bool stepsByLine() const override { return false; }

    void poll();
    const IkemenDebugger& debugger() const { return m_debugger; }
    // Empty while no engine runs.
    QString exchangeDir() const;

private:
    bool launchEngine(QString* error);
    void stopEngine();
    void engineEnded();
    void cleanUp();
    void setState(Debug::SessionState state);
    void interrupted(const std::optional<IkemenDebugger::Location>& where);
    void running();
    void sendCommands();

    QString m_modSource;
    ProjectStates m_states;
    Prepare m_prepare;
    EngineLaunch m_launch;
    QDateTime m_started;
    QString m_output;
    QPointer<QProcess> m_process;
    std::unique_ptr<QTemporaryDir> m_exchange;
    QString m_mod;
    IkemenDebugger m_debugger;
    QPointer<Debug::BreakpointList> m_breakpoints;
    Debug::SessionState m_state = Debug::SessionState::None;
    QTimer m_timer;
    QElapsedTimer m_refreshed;
    QElapsedTimer m_running;
    IkemenDebugger::Commands m_commands;
    QByteArray m_sent; // the commands last written, without their write number
    QByteArray m_report;
    bool m_heard = false;
    bool m_errorShown = false;
    bool m_restarting = false;
};

} // namespace OFS::Mugen
