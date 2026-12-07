#include "shell/UpdatePrompt.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QUrl>

namespace OFS {

namespace {

struct UpdateTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::UpdateTexts)
};

void restartInto(QWidget* parent, Updater::Kind kind, const QString& version, const QString& setup,
                 const std::function<bool()>& closeWindow)
{
    if (kind == Updater::Kind::Installer) {
        const auto answer = QMessageBox::information(
            parent, UpdateTexts::tr("Update"),
            UpdateTexts::tr(
                "Version %1 is downloaded. Open Factory Studio closes while it installs, then starts again.")
                .arg(version),
            QMessageBox::Ok | QMessageBox::Cancel);
        if (answer != QMessageBox::Ok || !closeWindow())
            return;
        QProcess::startDetached(setup, {QStringLiteral("/SILENT"), QStringLiteral("/SUPPRESSMSGBOXES"),
                                        QStringLiteral("/NORESTART"), QStringLiteral("/SP-")});
        QCoreApplication::quit();
        return;
    }
    const auto answer = QMessageBox::question(
        parent, UpdateTexts::tr("Update"),
        UpdateTexts::tr("Version %1 is installed. Restart Open Factory Studio now to use it?").arg(version),
        QMessageBox::Yes | QMessageBox::No);
    if (answer != QMessageBox::Yes || !closeWindow())
        return;
    const QString program =
        kind == Updater::Kind::AppImage ? qEnvironmentVariable("APPIMAGE") : QCoreApplication::applicationFilePath();
    QProcess::startDetached(program, {});
    QCoreApplication::quit();
}

} // namespace

void offerUpdate(QWidget* parent, const QList<Updater::Asset>& assets, const QString& version, const QString& pageUrl,
                 const std::function<bool()>& closeWindow)
{
    const Updater::Kind kind = Updater::installKind();
    const int index = Updater::pickAsset(assets, kind);
    if (index < 0) {
        const auto answer = QMessageBox::information(
            parent, UpdateTexts::tr("Check updates"),
            UpdateTexts::tr("Version %1 is available. Do you want to open the download page?").arg(version),
            QMessageBox::Yes | QMessageBox::No);
        if (answer == QMessageBox::Yes)
            QDesktopServices::openUrl(QUrl(pageUrl));
        return;
    }
    QMessageBox box(QMessageBox::Information, UpdateTexts::tr("Check updates"),
                    UpdateTexts::tr("Version %1 is available. Do you want to update now?").arg(version),
                    QMessageBox::NoButton, parent);
    QPushButton* update = box.addButton(UpdateTexts::tr("Update"), QMessageBox::AcceptRole);
    QPushButton* page = box.addButton(UpdateTexts::tr("Open download page"), QMessageBox::ActionRole);
    box.addButton(UpdateTexts::tr("Later"), QMessageBox::RejectRole);
    box.setDefaultButton(update);
    box.exec();
    if (box.clickedButton() == page)
        QDesktopServices::openUrl(QUrl(pageUrl));
    if (box.clickedButton() != update)
        return;

    auto* updater = new Updater(parent);
    auto* progress = new QProgressDialog(UpdateTexts::tr("Downloading version %1...").arg(version),
                                         UpdateTexts::tr("Cancel"), 0, 0, parent);
    progress->setWindowTitle(UpdateTexts::tr("Update"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    QObject::connect(progress, &QProgressDialog::canceled, updater, &Updater::cancel);
    QObject::connect(updater, &Updater::progress, progress, [progress](qint64 done, qint64 total) {
        if (total > 0) {
            progress->setMaximum(1000);
            progress->setValue(int(done * 1000 / total));
        }
    });
    auto finished = [updater, progress] {
        progress->hide();
        progress->deleteLater();
        updater->deleteLater();
    };
    QObject::connect(updater, &Updater::failed, parent, [parent, finished](const QString& message) {
        finished();
        QMessageBox::warning(parent, UpdateTexts::tr("Update"),
                             UpdateTexts::tr("The update didn't work: %1").arg(message));
    });
    QObject::connect(updater, &Updater::ready, parent,
                     [parent, finished, kind, version, closeWindow](const QString& setup) {
                         finished();
                         restartInto(parent, kind, version, setup, closeWindow);
                     });
    progress->show();
    updater->start(assets, index, kind);
}

} // namespace OFS
