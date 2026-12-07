#pragma once

#include "core/engine/EngineDebugSession.h"

#include <QPointer>

namespace OFS::Mugen {

// M.U.G.E.N is watched through its memory and Ikemen GO through a Lua mod, so each run goes to its engine's session.
class MugenDebugSession : public EngineDebugSession
{
    Q_OBJECT

public:
    // memory is null where reading another program's memory is not possible.
    MugenDebugSession(EngineDebugSession* memory, EngineDebugSession* ikemen, QObject* parent = nullptr);

    bool canDebug(const RunConfiguration& run) const override;
    bool start(const RunConfiguration& run, Prepare prepare, QString* error) override;
    EngineLaunch launch() const override;
    QDateTime startTime() const override;
    QString output() const override;

    Debug::SessionState debugState() const override;
    void setBreakpoints(Debug::BreakpointList* breakpoints) override;
    QList<Debug::Variable> debugVariables() const override;
    std::optional<Debug::Variable> debugVariable(const QString& path) const override;
    QList<Debug::StackFrame> debugStack() const override;
    bool perform(const QString& actionId) override;
    bool stepsByLine() const override;

    EngineDebugSession* active() const { return m_active; }

private:
    EngineDebugSession* sessionFor(const RunConfiguration& run) const;
    void adopt(EngineDebugSession* session);

    QPointer<EngineDebugSession> m_memory;
    QPointer<EngineDebugSession> m_ikemen;
    QPointer<EngineDebugSession> m_active;
};

} // namespace OFS::Mugen
