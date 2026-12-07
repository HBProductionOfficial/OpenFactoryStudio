#include "engines/mugen/debugger/IkemenDebugSession.h"

#include "core/GameTime.h"
#include "core/engine/RunConfiguration.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>

#include <algorithm>

namespace OFS::Mugen {

namespace {

constexpr int LookIntervalMs = TickIntervalMs / 2;
constexpr int RefreshIntervalMs = 100;
// Ikemen GO loads everything before the match, which takes a while.
constexpr int SilenceMs = 30000;

const QString& flag()
{
    static const QString f = QStringLiteral("-ofsdebug");
    return f;
}

} // namespace

IkemenDebugSession::IkemenDebugSession(Project& project, QString modSource, QObject* parent)
    : EngineDebugSession(parent)
    , m_modSource(std::move(modSource))
    , m_states(project)
{
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(LookIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &IkemenDebugSession::poll);
}

IkemenDebugSession::~IkemenDebugSession()
{
    m_timer.stop();
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(3000);
        delete m_process;
    }
    cleanUp();
    m_launch.copy.remove();
}

bool IkemenDebugSession::isIkemen(const QString& executable)
{
    return QFileInfo(executable).fileName().startsWith(QLatin1String("ikemen"), Qt::CaseInsensitive);
}

QString IkemenDebugSession::modPath(const QString& engineDir)
{
    return QDir(engineDir).filePath(QStringLiteral("external/mods/ofs_debug.lua"));
}

QString IkemenDebugSession::exchangeDir() const
{
    return m_exchange ? m_exchange->path() : QString();
}

bool IkemenDebugSession::canDebug(const RunConfiguration& run) const
{
    return isIkemen(run.executable) && QFileInfo(run.executable).isFile() && QFileInfo::exists(m_modSource);
}

bool IkemenDebugSession::start(const RunConfiguration& run, Prepare prepare, QString* error)
{
    Q_UNUSED(run)
    if (m_process)
        return false;
    m_prepare = std::move(prepare);
    return launchEngine(error);
}

bool IkemenDebugSession::launchEngine(QString* error)
{
    EngineLaunch launch;
    if (!m_prepare || !m_prepare(&launch, error))
        return false;
    auto fail = [&](const QString& message) {
        cleanUp();
        launch.copy.remove();
        if (error)
            *error = message;
        return false;
    };
    m_exchange = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/ofs-ikemen-XXXXXX"));
    if (!m_exchange->isValid())
        return fail(tr("Cannot make a folder for the debugger: %1").arg(m_exchange->errorString()));
    const QString mod = modPath(launch.workingDir);
    QFile source(m_modSource);
    // Ikemen GO stops at a mod it cannot read, so the file goes in whole or not at all.
    QSaveFile target(mod);
    QDir().mkpath(QFileInfo(mod).absolutePath());
    if (!source.open(QIODevice::ReadOnly))
        return fail(tr("Cannot read %1: %2").arg(QDir::toNativeSeparators(m_modSource), source.errorString()));
    const QByteArray script = source.readAll();
    if (!target.open(QIODevice::WriteOnly) || target.write(script) != script.size() || !target.commit())
        return fail(tr("Cannot write %1: %2").arg(QDir::toNativeSeparators(mod), target.errorString()));
    m_mod = mod;

    const QSet<int> slots = IkemenDebugger::playerSlots(launch.arguments, launch.copy.name);
    m_debugger.reset();
    m_debugger.setBreakpoints(m_breakpoints);
    m_debugger.setProjectSlots(slots);
    m_debugger.setResolvers([this](const QString& file, int line) { return m_states.atLine(file, line); },
                            [this](int state) { return m_states.find(state); });
    m_commands = IkemenDebugger::Commands();
    for (int slot : slots)
        m_commands.players << slot + 1;
    std::sort(m_commands.players.begin(), m_commands.players.end());
    m_commands.watch = m_debugger.watchedStates();
    m_sent.clear();
    m_report.clear();
    m_heard = false;
    m_errorShown = false;
    sendCommands();
    if (m_sent.isEmpty())
        return fail(tr("Cannot write the debugger's commands in %1.").arg(QDir::toNativeSeparators(exchangeDir())));

    // A quick match ("-p1 x -p2 y") starts before Ikemen GO loads its mods, unless it loads everything first.
    if (!launch.arguments.contains(QLatin1String("-loadmotif")))
        launch.arguments << QStringLiteral("-loadmotif");
    launch.arguments << flag() << exchangeDir();
    auto* process = new QProcess(this);
    process->setProgram(launch.program);
    process->setArguments(launch.arguments);
    process->setWorkingDirectory(launch.workingDir);
    process->setProcessChannelMode(QProcess::MergedChannels);
    m_output.clear();
    m_started = QDateTime::currentDateTime().addSecs(-1);
    process->start();
    if (!process->waitForStarted(10000)) {
        const QString why = process->errorString();
        delete process;
        return fail(why);
    }
    connect(process, &QProcess::readyRead, this,
            [this, process] { m_output += QString::fromLocal8Bit(process->readAll()); });
    connect(process, &QProcess::finished, this, [this, process] {
        if (process == m_process)
            engineEnded();
    });
    m_launch = launch;
    m_process = process;
    m_refreshed.start();
    m_running.start();
    m_timer.start();
    setState(Debug::SessionState::Running);
    Q_EMIT debugVariablesChanged();
    return true;
}

void IkemenDebugSession::stopEngine()
{
    if (m_process) {
        m_process->kill();
        m_process->waitForFinished(5000);
    }
}

void IkemenDebugSession::engineEnded()
{
    m_timer.stop();
    if (m_process) {
        m_output += QString::fromLocal8Bit(m_process->readAll());
        m_process->deleteLater();
    }
    m_process = nullptr;
    cleanUp();
    m_debugger.reset();
    m_launch.copy.remove();
    m_launch.copy.files.clear();
    m_launch.copy.folders.clear();
    setState(Debug::SessionState::None);
    Q_EMIT debugLineChanged(QString(), 0);
    Q_EMIT finished();
    if (m_restarting) {
        m_restarting = false;
        QString error;
        if (!launchEngine(&error))
            Q_EMIT failed(error);
    }
}

void IkemenDebugSession::cleanUp()
{
    if (!m_mod.isEmpty())
        QFile::remove(m_mod);
    m_mod.clear();
    m_exchange.reset();
}

void IkemenDebugSession::setState(Debug::SessionState state)
{
    if (m_state == state)
        return;
    m_state = state;
    Q_EMIT debugStateChanged();
}

void IkemenDebugSession::interrupted(const std::optional<IkemenDebugger::Location>& where)
{
    setState(Debug::SessionState::Interrupted);
    Q_EMIT debugLineChanged(where ? where->place.file : QString(), where ? where->place.line : 0);
    Q_EMIT debugVariablesChanged();
}

void IkemenDebugSession::running()
{
    m_debugger.clearLocation();
    setState(Debug::SessionState::Running);
    Q_EMIT debugLineChanged(QString(), 0);
}

void IkemenDebugSession::sendCommands()
{
    if (!m_exchange)
        return;
    m_commands.hits = m_debugger.handledHits();
    IkemenDebugger::Commands unnumbered = m_commands;
    unnumbered.write = 0;
    const QByteArray content = IkemenDebugger::text(unnumbered);
    if (content == m_sent)
        return;
    ++m_commands.write;
    const QByteArray text = IkemenDebugger::text(m_commands);
    // The mod may be reading the file. A write that fails is tried again on the next look.
    QFile file(m_exchange->filePath(QStringLiteral("commands.txt")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(text) == text.size() && file.flush())
        m_sent = content;
}

void IkemenDebugSession::poll()
{
    if (!m_exchange || m_state == Debug::SessionState::None)
        return;
    m_commands.watch = m_debugger.watchedStates();
    sendCommands();
    QFile file(m_exchange->filePath(QStringLiteral("state.txt")));
    const QByteArray report = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    file.close();
    if (!m_heard && !m_errorShown && m_running.elapsed() > SilenceMs) {
        m_errorShown = true;
        Q_EMIT failed(tr("Ikemen GO has not run the debugger's mod. Its save/config.ini needs \"Lua = loop()\" "
                         "in [Common], which runs the mods each frame."));
    }
    if (report.isEmpty() || report == m_report)
        return;
    std::optional<IkemenDebugger::Snapshot> snapshot = IkemenDebugger::parse(report);
    if (!snapshot)
        return;
    m_report = report;
    m_heard = true;
    if (!snapshot->error.isEmpty() && !m_errorShown) {
        m_errorShown = true;
        Q_EMIT failed(tr("The debugger's script stopped in Ikemen GO: %1").arg(snapshot->error));
    }
    // An older report may still show the pause the last command changed.
    const bool current = snapshot->ack == m_commands.seq;
    const bool paused = snapshot->paused;
    const IkemenDebugger::Look look = m_debugger.look(std::move(*snapshot), m_state == Debug::SessionState::Running);
    if (look.hit) {
        // Also when the mod stopped the game itself: a Continue it holds back must not go on afterwards.
        if (!m_commands.pause) {
            m_commands.pause = true;
            ++m_commands.seq;
        }
        sendCommands();
        interrupted(m_debugger.location());
        return;
    }
    if (look.resume && m_state == Debug::SessionState::Running) {
        m_commands.pause = false;
        ++m_commands.seq;
        sendCommands();
    } else if (current && paused && m_state == Debug::SessionState::Running) {
        // The engine's own Pause key interrupts the session, and resuming there lets it go on.
        interrupted(m_debugger.currentLocation());
        return;
    } else if (current && !paused && m_state == Debug::SessionState::Interrupted) {
        running();
    } else if (look.newFrame && m_state == Debug::SessionState::Interrupted) {
        m_debugger.clearLocation();
        interrupted(m_debugger.currentLocation());
        return;
    }
    if (m_state == Debug::SessionState::Interrupted || m_refreshed.elapsed() >= RefreshIntervalMs) {
        m_refreshed.restart();
        Q_EMIT debugVariablesChanged();
    }
}

void IkemenDebugSession::setBreakpoints(Debug::BreakpointList* breakpoints)
{
    m_breakpoints = breakpoints;
    m_debugger.setBreakpoints(breakpoints);
}

QList<Debug::Variable> IkemenDebugSession::debugVariables() const
{
    return m_debugger.variables();
}

std::optional<Debug::Variable> IkemenDebugSession::debugVariable(const QString& path) const
{
    return m_debugger.variable(path);
}

QList<Debug::StackFrame> IkemenDebugSession::debugStack() const
{
    return m_debugger.stack();
}

bool IkemenDebugSession::perform(const QString& actionId)
{
    if (m_state == Debug::SessionState::None)
        return false;
    const bool isRunning = m_state == Debug::SessionState::Running;
    if (actionId == QLatin1String("debug_stop")) {
        stopEngine();
    } else if (actionId == QLatin1String("debug_restart")) {
        m_restarting = true;
        stopEngine();
    } else if (actionId == QLatin1String("debug_interrupt")) {
        if (isRunning) {
            m_commands.pause = true;
            ++m_commands.seq;
            sendCommands();
            interrupted(m_debugger.currentLocation());
        }
    } else if (actionId == QLatin1String("debug_continue") || actionId == QLatin1String("debug_start")) {
        if (!isRunning) {
            m_commands.pause = false;
            ++m_commands.seq;
            sendCommands();
            running();
        }
    } else if (actionId == QLatin1String("debug_step_frame")) {
        if (!isRunning) {
            ++m_commands.steps;
            sendCommands();
        }
    } else if (actionId == QLatin1String("debug_step_over") || actionId == QLatin1String("debug_step_into") ||
               actionId == QLatin1String("debug_step_out")) {
        // These need the lines a session runs, which the engine does not show.
    } else {
        return false;
    }
    return true;
}

} // namespace OFS::Mugen
