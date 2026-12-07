#include "shell/MainWindow.h"

#include "core/app/AppContext.h"
#include "core/app/Paths.h"
#include "core/engine/Engine.h"
#include "core/engine/EngineDebugSession.h"
#include "core/engine/RunConfiguration.h"
#include "core/project/Project.h"
#include "core/settings/Config.h"
#include "shell/BottomDock.h"
#include "shell/EngineErrorBox.h"
#include "shell/FileDialogs.h"
#include "shell/ProjectView.h"
#include "shell/dialogs/OptionsDialog.h"
#include "shell/dialogs/RunChooserDialog.h"
#include "shell/dialogs/RunPlayersDialog.h"

#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QStatusBar>
#include <QTextCursor>
#include <QTextEdit>
#include <QTimer>

#include <memory>

namespace OFS {

namespace {

bool executableExists(const RunConfiguration& run)
{
    return !run.executable.trimmed().isEmpty() && QFileInfo(run.executable).isFile();
}

// The other engine folders of the run configurations, which a missing character or stage can be copied from.
QList<RunSource> otherEngines(Config& engineConfig, const QString& engineDir)
{
    QList<RunSource> out;
    QStringList seen{QFileInfo(engineDir).canonicalFilePath()};
    for (const RunConfiguration& run : RunConfiguration::load(engineConfig)) {
        if (!executableExists(run))
            continue;
        const QString folder = QFileInfo(run.executable).absolutePath();
        const QString key = QFileInfo(folder).canonicalFilePath();
        if (seen.contains(key, Qt::CaseInsensitive))
            continue;
        seen << key;
        out << RunSource{run.name, folder};
    }
    return out;
}

} // namespace

std::optional<RunConfiguration> MainWindow::chooseRunConfiguration(Engine* engine)
{
    Config& engineConfig = m_context.engineConfig(engine->name());
    QList<RunConfiguration> runs = RunConfiguration::load(engineConfig);
    if (runs.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, tr("Warning!"),
                        tr("Oops, you need to add an engine first. Do it in Tools / Options."), QMessageBox::Cancel,
                        this);
        QPushButton* add = box.addButton(tr("Add an engine..."), QMessageBox::AcceptRole);
        box.setDefaultButton(add);
        box.exec();
        if (box.clickedButton() != add)
            return std::nullopt;
        showOptionsAt(OptionsDialog::EngineTab);
        runs = RunConfiguration::load(engineConfig);
        if (runs.isEmpty())
            return std::nullopt;
    }
    int index = 0;
    const QString lastKey = QStringLiteral("last_") + engine->displayName();
    if (runs.size() > 1) {
        RunChooserDialog chooser(runs, m_context.config().intValue(lastKey, 0), this);
        if (chooser.exec() != QDialog::Accepted)
            return std::nullopt;
        index = chooser.selectedIndex();
        m_context.config().setValue(lastKey, index);
    }
    if (!executableExists(runs.at(index)) && !locateEngine(engine, runs, index))
        return std::nullopt;
    return runs.at(index);
}

bool MainWindow::locateEngine(Engine* engine, QList<RunConfiguration>& runs, int index)
{
    Config& engineConfig = m_context.engineConfig(engine->name());
    const RunConfiguration& run = runs.at(index);
    QMessageBox box(QMessageBox::Critical, tr("Error!"), tr("Executable not found!"), QMessageBox::Cancel, this);
    box.setInformativeText(
        run.executable.trimmed().isEmpty()
            ? tr("The run configuration \"%1\" names no engine.").arg(run.name)
            : tr("%1 isn't there anymore. Find where the engine is now, or change the run configuration.")
                  .arg(QDir::toNativeSeparators(run.executable)));
    QPushButton* find = box.addButton(tr("Find it..."), QMessageBox::AcceptRole);
    QPushButton* options = box.addButton(tr("Options..."), QMessageBox::ActionRole);
    box.setDefaultButton(find);
    box.exec();
    if (box.clickedButton() == find) {
        const QString start = QFileInfo(run.executable).absolutePath();
        const QString path = FileDialogs::getOpenFileName(this, tr("Where is the engine?"), start,
                                                          tr("Programs (*.exe);;All files (*)"));
        if (path.isEmpty())
            return false;
        runs[index].executable = QDir::toNativeSeparators(path);
        RunConfiguration::save(engineConfig, runs);
        RunConfiguration::writeEngineSettings(engineConfig, engineConfig.userPath());
    } else if (box.clickedButton() == options) {
        showOptionsAt(OptionsDialog::EngineTab);
        runs = RunConfiguration::load(engineConfig);
        if (index >= runs.size())
            return false;
    } else {
        return false;
    }
    return executableExists(runs.at(index));
}

// A second run needs the engine closed first, since the copy of the project is in its folder.
bool MainWindow::stopEngineToRunAgain()
{
    QMessageBox box(QMessageBox::Information, tr("Run in engine"), tr("The engine is already running."),
                    QMessageBox::Cancel, this);
    QPushButton* again = box.addButton(tr("Stop it and run again"), QMessageBox::AcceptRole);
    box.setDefaultButton(again);
    box.exec();
    if (box.clickedButton() != again)
        return false;
    if (!m_engineProcess) // it closed while the question was open
        return true;
    m_stoppingEngine = true;
    m_engineProcess->kill();
    m_engineProcess->waitForFinished(3000);
    m_stoppingEngine = false;
    if (m_engineProcess)
        QMessageBox::warning(this, tr("Run in engine"), tr("The engine didn't stop. Close it, then run again."));
    return !m_engineProcess;
}

void MainWindow::runInEngine()
{
    ProjectView* view = currentProjectView();
    if (!view)
        return;
    if (m_engineProcess && !stopEngineToRunAgain())
        return;
    Engine* engine = view->engine();
    const std::optional<RunConfiguration> run = chooseRunConfiguration(engine);
    if (!run)
        return;
    EngineLaunch launch;
    QString error;
    if (!prepareLaunch(view, *run, &launch, &error)) {
        if (!error.isEmpty()) // nothing to say when a question was answered with Cancel
            QMessageBox::warning(this, tr("Run in engine"), error);
        return;
    }

    auto* process = new QProcess(this);
    process->setProgram(launch.program);
    process->setArguments(launch.arguments);
    process->setWorkingDirectory(launch.workingDir);
    process->setProcessChannelMode(QProcess::MergedChannels);
    m_engineProcess = process;
    m_runCopy = launch.copy;
    m_runLog = engine->runLogFile(launch.workingDir);
    m_runStarted = QDateTime::currentDateTime().addSecs(-1);
    m_runOutput.clear();
    connect(process, &QProcess::readyRead, this,
            [this, process] { m_runOutput += QString::fromLocal8Bit(process->readAll()); });
    connect(process, &QProcess::finished, this, [this, process] { finishEngineRun(process); });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        const QString message = process->errorString();
        finishEngineRun(process);
        QMessageBox::critical(this, tr("Error!"), message);
    });
    m_engineMessage.clear();
    process->start();
    // M.U.G.E.N shows its errors in a message box and not in its log, so its text is read while it is open.
    auto* watch = new QTimer(process);
    watch->setInterval(500);
    connect(watch, &QTimer::timeout, this, [this, process] {
        if (m_engineMessage.isEmpty())
            m_engineMessage = engineMessageBoxText(process->processId());
    });
    watch->start();
}

bool MainWindow::confirmRunProblems(const RunPlan& plan)
{
    const QString key = QStringLiteral("run_check_problems");
    if (plan.problems.isEmpty() || !m_context.config().boolValue(key, true))
        return true;
    QMessageBox box(QMessageBox::Warning, tr("Run in engine"), tr("The engine will probably stop with an error:"),
                    QMessageBox::Cancel, this);
    box.setObjectName(QStringLiteral("runProblems"));
    // The names come from the project's files, so they are shown as text, never as HTML.
    QStringList paragraphs;
    for (const QString& problem : plan.problems)
        paragraphs << QStringLiteral("<p>%1</p>").arg(problem.toHtmlEscaped());
    box.setInformativeText(paragraphs.join(QString()));
    QPushButton* anyway = box.addButton(tr("Run anyway"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    auto* quiet = new QCheckBox(tr("Don't warn me again"), &box);
    quiet->setObjectName(QStringLiteral("runProblemsQuiet"));
    box.setCheckBox(quiet);
    box.exec();
    if (quiet->isChecked())
        m_context.config().setValue(key, false);
    return box.clickedButton() == anyway;
}

// A character or stage the engine folder doesn't have would stop the engine with an error, so another one is picked
// or copied in.
bool MainWindow::pickPlayers(const Engine* engine, const RunPlan& plan, const QString& engineDir,
                             QStringList* arguments, QString* error, bool ask)
{
    if (!plan.needsPlayers() && !plan.needsStage())
        return true;
    // The last pick of each player number, which a file name can't hold a | of.
    const QString previousKey = QStringLiteral("run_players");
    const QString stageKey = QStringLiteral("run_stage");
    QStringList previous = m_context.config().value(previousKey).split(QLatin1Char('|'));
    if (!ask) {
        if (plan.needsPlayers() && plan.characters.isEmpty()) {
            *error = tr("%1 has no characters in its chars folder to run with. Put one there, or change the run "
                        "configuration in Tools > Options.")
                         .arg(QDir::toNativeSeparators(engineDir));
            return false;
        }
        *arguments = plan.arguments;
        for (const RunPlayer& player : plan.players) {
            const QString pick = previous.value(player.number - 1);
            if (!player.found)
                (*arguments)[player.argument] = plan.characters.contains(pick) ? pick : plan.characters.first();
        }
        if (plan.needsStage() && !plan.stages.isEmpty()) {
            const QString pick = m_context.config().value(stageKey);
            (*arguments)[plan.stage.argument] = plan.stages.contains(pick) ? pick : plan.stages.first();
        }
        return true;
    }
    RunAsk question;
    question.previous = previous;
    question.previousStage = m_context.config().value(stageKey);
    question.engine = engine;
    question.sources = otherEngines(m_context.engineConfig(engine->name()), engineDir);
    RunPlayersDialog dialog(plan, engineDir, question, this);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    if (!dialog.stage().isEmpty())
        m_context.config().setValue(stageKey, dialog.stage());
    const QStringList picks = dialog.picks();
    for (int i = 0; i < picks.size(); ++i) {
        while (previous.size() <= i)
            previous << QString();
        if (!picks.at(i).isEmpty())
            previous[i] = picks.at(i);
    }
    m_context.config().setValue(previousKey, previous.join(QLatin1Char('|')));
    *arguments = dialog.arguments();
    return true;
}

bool MainWindow::prepareLaunch(ProjectView* view, const RunConfiguration& run, EngineLaunch* launch, QString* error,
                               bool ask)
{
    const QString engineDir = QFileInfo(run.executable).absolutePath();
    RunCopy copy = view->engine()->prepareRun(*view->project(), engineDir);
    if (!copy.isValid()) {
        *error = copy.error;
        return false;
    }
    // Written down at once, so a crash while a question is open leaves nothing behind either.
    copy.remember(Paths::userDir());
    const RunPlan plan = view->engine()->planRun(*view->project(), copy, run.executable, run.parameters);
    QStringList arguments = plan.arguments;
    error->clear();
    if ((ask && !confirmRunProblems(plan)) || !pickPlayers(view->engine(), plan, engineDir, &arguments, error, ask)) {
        copy.remove();
        return false;
    }
    // Run in place: the engine reads the project's own files, so they are saved first.
    if (copy.inPlace) {
        waitForTasks();
        if (!view->project()->save(error))
            return false;
    }
    launch->program = run.executable;
    launch->arguments = arguments;
    launch->workingDir = engineDir;
    launch->copy = copy;
    return true;
}

void MainWindow::startOnEngine()
{
    ProjectView* view = currentProjectView();
    EngineDebugSession* session = view ? view->engineDebugSession() : nullptr;
    const Debug::Target* running = view ? view->debugTarget() : nullptr;
    if (!session || (running && running->debugState() != Debug::SessionState::None))
        return;
    const std::optional<RunConfiguration> chosen = chooseRunConfiguration(view->engine());
    if (!chosen)
        return;
    const RunConfiguration run = *chosen;
    if (!session->canDebug(run)) {
        QMessageBox box(QMessageBox::Warning, tr("Start on Engine"), tr("The debugger does not support this engine."),
                        QMessageBox::Ok, this);
        box.setInformativeText(tr("It works with WinMUGEN and Ikemen GO. Run in engine still runs the project in "
                                  "this engine, and the Emulator debugs it inside the program."));
        box.exec();
        return;
    }
    QPointer<ProjectView> target = view;
    QString error;
    auto asked = std::make_shared<bool>(false);
    const bool started = session->start(
        run,
        [this, target, run, asked](EngineLaunch* launch, QString* why) {
            const bool ready = target && prepareLaunch(target, run, launch, why, !*asked);
            *asked = *asked || ready;
            return ready;
        },
        &error);
    if (!started && !error.isEmpty())
        QMessageBox::warning(this, tr("Start on Engine"), error);
}

void MainWindow::finishEngineRun(QProcess* process)
{
    if (process != m_engineProcess)
        return;
    m_runOutput += QString::fromLocal8Bit(process->readAll());
    const QString log = showEngineOutput(m_runLog, m_runOutput, m_runStarted);
    m_runCopy.remove();
    m_runCopy = RunCopy();
    m_engineProcess = nullptr;
    const bool failed =
        !m_engineMessage.isEmpty() || (process->exitStatus() == QProcess::NormalExit &&
                                       (process->exitCode() != 0 || log.contains(QLatin1String("Exit with an error"))));
    if (failed && !m_stoppingEngine) {
        if (!m_engineMessage.isEmpty()) {
            QTextCursor end(m_dock->engineOutput()->document());
            end.movePosition(QTextCursor::End);
            end.insertText(QLatin1Char('\n') + tr("The engine said: %1").arg(m_engineMessage));
        }
        m_dock->showPage(BottomDock::EngineOutput);
        statusBar()->showMessage(m_engineMessage.isEmpty()
                                     ? tr("The engine stopped with an error. Engine Output shows what it wrote.")
                                     : tr("The engine stopped: %1").arg(m_engineMessage),
                                 15000);
    }
    process->deleteLater();
}

QString MainWindow::showEngineOutput(QString logPath, const QString& printed, const QDateTime& started)
{
    if (QFileInfo(logPath).isDir()) {
        const QFileInfoList files = QDir(logPath).entryInfoList(QDir::Files, QDir::Time);
        logPath = files.isEmpty() ? QString() : files.first().absoluteFilePath();
    }
    QString text = printed;
    QFile log(logPath);
    if (!logPath.isEmpty() && QFileInfo(logPath).lastModified() >= started && log.open(QIODevice::ReadOnly))
        text = QString::fromLocal8Bit(log.readAll());
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    if (!text.isEmpty())
        m_dock->engineOutput()->setPlainText(text);
    return text;
}

} // namespace OFS
