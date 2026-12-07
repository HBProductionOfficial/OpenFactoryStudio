#include "engines/mugen/debugger/MugenDebugSession.h"

#include "core/engine/RunConfiguration.h"
#include "engines/mugen/debugger/IkemenDebugSession.h"

namespace OFS::Mugen {

MugenDebugSession::MugenDebugSession(EngineDebugSession* memory, EngineDebugSession* ikemen, QObject* parent)
    : EngineDebugSession(parent)
    , m_memory(memory)
    , m_ikemen(ikemen)
{
    adopt(memory);
    adopt(ikemen);
}

void MugenDebugSession::adopt(EngineDebugSession* session)
{
    if (!session)
        return;
    session->setParent(this);
    connect(session, &EngineDebugSession::debugStateChanged, this, [this, session] {
        if (session == m_active)
            Q_EMIT debugStateChanged();
    });
    connect(session, &EngineDebugSession::debugLineChanged, this, [this, session](const QString& file, int line) {
        if (session == m_active)
            Q_EMIT debugLineChanged(file, line);
    });
    connect(session, &EngineDebugSession::debugVariablesChanged, this, [this, session] {
        if (session == m_active)
            Q_EMIT debugVariablesChanged();
    });
    connect(session, &EngineDebugSession::finished, this, [this, session] {
        if (session == m_active)
            Q_EMIT finished();
    });
    connect(session, &EngineDebugSession::failed, this, [this, session](const QString& message) {
        if (session == m_active)
            Q_EMIT failed(message);
    });
}

EngineDebugSession* MugenDebugSession::sessionFor(const RunConfiguration& run) const
{
    return IkemenDebugSession::isIkemen(run.executable) ? m_ikemen.data() : m_memory.data();
}

bool MugenDebugSession::canDebug(const RunConfiguration& run) const
{
    const EngineDebugSession* session = sessionFor(run);
    return session && session->canDebug(run);
}

bool MugenDebugSession::start(const RunConfiguration& run, Prepare prepare, QString* error)
{
    if (debugState() != Debug::SessionState::None)
        return false;
    EngineDebugSession* session = sessionFor(run);
    if (!session)
        return false;
    m_active = session;
    return session->start(run, std::move(prepare), error);
}

EngineLaunch MugenDebugSession::launch() const
{
    return m_active ? m_active->launch() : EngineLaunch();
}

QDateTime MugenDebugSession::startTime() const
{
    return m_active ? m_active->startTime() : QDateTime();
}

QString MugenDebugSession::output() const
{
    return m_active ? m_active->output() : QString();
}

Debug::SessionState MugenDebugSession::debugState() const
{
    return m_active ? m_active->debugState() : Debug::SessionState::None;
}

void MugenDebugSession::setBreakpoints(Debug::BreakpointList* breakpoints)
{
    if (m_memory)
        m_memory->setBreakpoints(breakpoints);
    if (m_ikemen)
        m_ikemen->setBreakpoints(breakpoints);
}

QList<Debug::Variable> MugenDebugSession::debugVariables() const
{
    return m_active ? m_active->debugVariables() : QList<Debug::Variable>();
}

std::optional<Debug::Variable> MugenDebugSession::debugVariable(const QString& path) const
{
    return m_active ? m_active->debugVariable(path) : std::nullopt;
}

QList<Debug::StackFrame> MugenDebugSession::debugStack() const
{
    return m_active ? m_active->debugStack() : QList<Debug::StackFrame>();
}

bool MugenDebugSession::perform(const QString& actionId)
{
    return m_active && m_active->perform(actionId);
}

bool MugenDebugSession::stepsByLine() const
{
    return m_active ? m_active->stepsByLine() : false;
}

} // namespace OFS::Mugen
