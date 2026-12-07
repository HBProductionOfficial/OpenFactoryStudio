#include "shell/dialogs/RunPlayersDialog.h"

#include "shell/FileDialogs.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace OFS {

namespace {

// Marks the item that keeps the name as the command line has it.
constexpr int AsWrittenRole = Qt::UserRole + 1;

QString introText(const RunPlan& plan, const QString& folder)
{
    const bool characters = std::any_of(plan.players.cbegin(), plan.players.cend(), [](const RunPlayer& player) {
        return !player.found && !player.name.isEmpty();
    });
    if (plan.needsPlayers() && plan.characters.isEmpty())
        return RunPlayersDialog::tr("%1 has no characters in its chars folder to run with. Add one to it, or change "
                                    "the run configuration in Tools > Options.")
            .arg(folder);
    if (characters && plan.needsStage())
        return RunPlayersDialog::tr("These characters and the stage aren't in %1. Pick others to use instead.")
            .arg(folder);
    if (characters)
        return RunPlayersDialog::tr("These characters aren't in %1. Pick the characters to use instead.").arg(folder);
    if (plan.needsStage())
        return RunPlayersDialog::tr("The stage isn't in %1. Pick the stage to use instead.").arg(folder);
    return RunPlayersDialog::tr("Pick the characters that fight on the stage.");
}

// A folder far bigger than a character, like a whole downloads folder, is copied only when the user says so.
bool confirmBigCopy(QWidget* parent, const RunInstall& install, const QString& folder)
{
    constexpr qsizetype manyFiles = 1000;
    constexpr qint64 manyBytes = qint64(512) * 1024 * 1024;
    if (install.files.size() <= manyFiles && install.bytes <= manyBytes)
        return true;
    const QString size = QLocale().formattedDataSize(install.bytes);
    const QString question = install.files.size() == 1
                                 ? RunPlayersDialog::tr("%1 is %2. Copy it into %3?").arg(install.name, size, folder)
                                 : RunPlayersDialog::tr("%1 has %2 files, %3 in all. Copy all of them into %4?")
                                       .arg(install.name, QLocale().toString(install.files.size()), size, folder);
    return QMessageBox::question(parent, RunPlayersDialog::tr("Add to engine"), question) == QMessageBox::Yes;
}

QString addedNote(const RunInstall& install, const QString& folder)
{
    QStringList note{RunPlayersDialog::tr("Copied %1 to %2.").arg(install.name, folder)};
    const QString comma = QStringLiteral(", ");
    if (!install.notFound.isEmpty())
        note << RunPlayersDialog::tr("It names files that weren't there to copy, so the engine may stop: %1")
                    .arg(install.notFound.join(comma));
    if (!install.kept.isEmpty())
        note << RunPlayersDialog::tr("The engine already had these, which stay as they are: %1")
                    .arg(install.kept.join(comma));
    if (!install.leftOut.isEmpty())
        note << RunPlayersDialog::tr("Only sprite and music files inside the engine folder come along, so these "
                                     "didn't: %1")
                    .arg(install.leftOut.join(comma));
    return note.join(QLatin1Char(' '));
}

QComboBox* listBox(const QStringList& names, const QString& written, const QString& previous, QWidget* parent)
{
    auto* box = new QComboBox(parent);
    for (const QString& name : names)
        box->addItem(name, name);
    // The engine may still find a name this program doesn't, so it can stay as written, last in the list.
    if (!written.isEmpty()) {
        box->addItem(RunPlayersDialog::tr("%1, as written").arg(written), written);
        box->setItemData(box->count() - 1, true, AsWrittenRole);
    }
    box->setMaxVisibleItems(20);
    box->setCurrentIndex(std::max(0, int(names.indexOf(previous))));
    return box;
}

QString menuText(QString text)
{
    return text.replace(QLatin1Char('&'), QLatin1String("&&"));
}

} // namespace

RunPlayersDialog::RunPlayersDialog(const RunPlan& plan, const QString& engineDir, const RunAsk& ask, QWidget* parent)
    : QDialog(parent)
    , m_plan(plan)
    , m_engineDir(engineDir)
    , m_ask(ask)
{
    setObjectName(QStringLiteral("runPlayers"));
    setWindowTitle(tr("Run in Engine"));
    auto* text = new QLabel(introText(plan, QDir::toNativeSeparators(engineDir)), this);
    text->setObjectName(QStringLiteral("runPlayersText"));
    text->setTextFormat(Qt::PlainText); // names from the run configuration are text
    text->setWordWrap(true);

    QList<std::pair<QString, Row>> rows;
    for (const RunPlayer& player : plan.players) {
        if (player.found)
            continue;
        Row row{RunItem::Character, player.argument, player.number, player.name, nullptr};
        row.box = listBox(plan.characters, player.name, ask.previous.value(player.number - 1), this);
        row.box->setObjectName(QStringLiteral("runPlayer%1").arg(player.number));
        rows << std::pair{player.name.isEmpty()
                              ? tr("Player %1:").arg(player.number)
                              : tr("Player %1, instead of %2:").arg(QString::number(player.number), player.name),
                          row};
    }
    if (plan.needsStage()) {
        Row row{RunItem::Stage, plan.stage.argument, 0, plan.stage.name, nullptr};
        row.box = listBox(plan.stages, plan.stage.name, ask.previousStage, this);
        row.box->setObjectName(QStringLiteral("runStage"));
        rows << std::pair{tr("Stage, instead of %1:").arg(plan.stage.name), row};
    }

    auto* form = new QFormLayout;
    for (const auto& [label, row] : std::as_const(rows)) {
        m_rows << row;
        auto* name = new QLabel(label, this);
        name->setTextFormat(Qt::PlainText);
        connect(row.box, &QComboBox::currentIndexChanged, this, &RunPlayersDialog::updateRun);
        if (!ask.engine) {
            form->addRow(name, row.box);
            continue;
        }
        auto* field = new QHBoxLayout;
        field->addWidget(row.box, 1);
        field->addWidget(addButton(int(m_rows.size()) - 1));
        form->addRow(name, field);
    }

    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("runPlayersNote"));
    m_note->setTextFormat(Qt::PlainText);
    m_note->setWordWrap(true);
    m_note->setVisible(false);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("buttonBox"));
    m_run = buttons->button(QDialogButtonBox::Ok);
    m_run->setText(tr("Run"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(text);
    layout->addLayout(form);
    layout->addWidget(m_note);
    layout->addWidget(buttons);
    setMinimumWidth(420);
    updateRun();
}

QWidget* RunPlayersDialog::addButton(int row)
{
    const Row& r = m_rows.at(row);
    auto* button = new QToolButton(this);
    button->setObjectName(r.item == RunItem::Stage ? QStringLiteral("runAddStage")
                                                   : QStringLiteral("runAddPlayer%1").arg(r.number));
    button->setText(tr("Add..."));
    button->setToolTip(tr("Copy a character or stage into the folder of this engine"));
    button->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(button);
    connect(menu, &QMenu::aboutToShow, this, [this, row, menu] {
        menu->clear();
        const Row& r = m_rows.at(row);
        for (const RunSource& source : std::as_const(m_ask.sources)) {
            const QString file =
                r.name.isEmpty() ? QString() : m_ask.engine->runItemFile(source.folder, r.item, r.name);
            if (!file.isEmpty())
                menu->addAction(menuText(tr("Copy %1 from %2").arg(r.name, source.name)), this,
                                [this, row, file] { add(row, file); });
        }
        if (!menu->isEmpty())
            menu->addSeparator();
        menu->addAction(r.item == RunItem::Stage ? tr("Stage from a file...") : tr("Character from a file..."), this,
                        [this, row] { addFromFile(row); });
    });
    button->setMenu(menu);
    return button;
}

void RunPlayersDialog::addFromFile(int row)
{
    const bool stage = m_rows.at(row).item == RunItem::Stage;
    const QString path =
        FileDialogs::getOpenFileName(this, stage ? tr("Stage to add") : tr("Character to add"), QString(),
                                     stage ? tr("Stages (*.def)") : tr("Characters (*.def *.zip *.7z)"));
    if (!path.isEmpty())
        add(row, path);
}

void RunPlayersDialog::add(int row, const QString& source)
{
    const RunItem item = m_rows.at(row).item;
    const RunInstall install = m_ask.engine->planRunInstall(item, source, m_engineDir);
    if (!install.isValid()) {
        QMessageBox::warning(this, tr("Add to engine"),
                             install.error.isEmpty() ? tr("There is nothing to copy.") : install.error);
        return;
    }
    const QString folder = QDir::toNativeSeparators(m_engineDir);
    if (!confirmBigCopy(this, install, folder))
        return;
    QProgressDialog progress(tr("Copying %1 to %2...").arg(install.name, folder), tr("Cancel"), 0,
                             int(install.files.size()), this);
    progress.setObjectName(QStringLiteral("runAddProgress"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);
    // Reaching the end would clear a Cancel pressed during the last file.
    progress.setAutoReset(false);
    QString error;
    const bool copied = install.copy(&error, [&progress](int done) {
        progress.setValue(done);
        return !progress.wasCanceled();
    });
    progress.reset();
    if (!copied) {
        if (!error.isEmpty())
            QMessageBox::warning(this, tr("Add to engine"), error);
        return;
    }

    for (int at = 0; at < m_rows.size(); ++at) {
        const Row& other = m_rows.at(at);
        if (other.item != item)
            continue;
        for (int i = other.box->count() - 1; i >= 0; --i) {
            if (other.box->itemData(i).toString().compare(install.name, Qt::CaseInsensitive) == 0)
                other.box->removeItem(i);
        }
        const int last = other.box->count() - 1;
        const bool asWritten = last >= 0 && other.box->itemData(last, AsWrittenRole).toBool();
        other.box->insertItem(asWritten ? last : last + 1, install.name, install.name);
        if (at == row || other.name.compare(install.name, Qt::CaseInsensitive) == 0)
            other.box->setCurrentIndex(other.box->findData(install.name));
    }
    const QString note = addedNote(install, folder);
    m_note->setText(m_note->text().isEmpty() ? note : m_note->text() + QLatin1Char('\n') + note);
    m_note->setVisible(true);
    // Word-wrapped labels don't make a dialog taller, so it grows here to show the note.
    if (const int needed = heightForWidth(width()); needed > height())
        resize(width(), needed);
    updateRun();
}

void RunPlayersDialog::updateRun()
{
    const bool ready = std::all_of(m_rows.cbegin(), m_rows.cend(),
                                   [](const Row& row) { return !row.box->currentData().toString().isEmpty(); });
    m_run->setEnabled(ready);
}

QStringList RunPlayersDialog::arguments() const
{
    QStringList out = m_plan.arguments;
    for (const Row& row : m_rows)
        out[row.argument] = row.box->currentData().toString();
    return out;
}

QStringList RunPlayersDialog::picks() const
{
    QStringList out;
    for (const Row& row : m_rows) {
        if (row.item != RunItem::Character)
            continue;
        while (out.size() < row.number)
            out << QString();
        out[row.number - 1] = row.box->currentData().toString();
    }
    return out;
}

QString RunPlayersDialog::stage() const
{
    for (const Row& row : m_rows) {
        if (row.item == RunItem::Stage)
            return row.box->currentData().toString();
    }
    return {};
}

} // namespace OFS
