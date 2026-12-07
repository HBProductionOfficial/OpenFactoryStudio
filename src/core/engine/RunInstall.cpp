#include "core/engine/Engine.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

namespace OFS {

namespace {

struct RunInstallTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::RunInstallTexts)
};

// The folders that copying into `folder` makes, so taking the copy away can remove them again.
QStringList missingFolders(const QString& folder)
{
    QStringList out;
    for (QString dir = QDir::cleanPath(folder); !dir.isEmpty() && !QFileInfo::exists(dir);) {
        out << dir;
        const QString parent = QFileInfo(dir).absolutePath();
        if (parent == dir)
            break;
        dir = parent;
    }
    return out;
}

} // namespace

bool RunInstall::copy(QString* problem, const std::function<bool(int)>& progress) const
{
    QStringList copied;
    QStringList made;
    auto undo = [&copied, &made] {
        for (const QString& file : std::as_const(copied))
            QFile::remove(file);
        std::sort(made.begin(), made.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
        for (const QString& dir : std::as_const(made))
            QDir().rmdir(dir);
    };
    for (const auto& [from, to] : files) {
        if (QFileInfo::exists(to)) {
            *problem = RunInstallTexts::tr("%1 is already there.").arg(QDir::toNativeSeparators(to));
            undo();
            return false;
        }
    }
    auto stopped = [&] {
        undo();
        problem->clear();
        return false;
    };
    int done = 0;
    for (const auto& [from, to] : files) {
        if (progress && !progress(done))
            return stopped();
        const QString folder = QFileInfo(to).absolutePath();
        const QStringList newFolders = missingFolders(folder);
        if (!QDir().mkpath(folder) || !QFile::copy(from, to)) {
            *problem = RunInstallTexts::tr("Couldn't copy %1 to %2.")
                           .arg(QDir::toNativeSeparators(from), QDir::toNativeSeparators(to));
            made << newFolders;
            undo();
            return false;
        }
        made << newFolders;
        copied << to;
        ++done;
    }
    // Cancel pressed while the last file copied still takes it all back.
    if (progress && !progress(done))
        return stopped();
    return true;
}

} // namespace OFS
