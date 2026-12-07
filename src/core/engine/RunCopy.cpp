#include "core/engine/Engine.h"

#include "core/project/ContentPaths.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>

#include <algorithm>
#include <memory>

namespace OFS {

namespace {

qint64 ownPid()
{
    return QCoreApplication::applicationPid();
}

QString recordPath(const QString& userDir)
{
    return userDir + QStringLiteral("/run-copies.txt");
}

QString lockPath(const QString& userDir, qint64 pid)
{
    return QStringLiteral("%1/run-copies-%2.lock").arg(userDir).arg(pid);
}

// Held while the program has copies written down, so another start tells them from those of a program that crashed.
struct ProcessLock
{
    std::unique_ptr<QLockFile> lock;
    int copies = 0;
};

ProcessLock& processLock()
{
    static ProcessLock held;
    return held;
}

bool holdLock(const QString& userDir)
{
    ProcessLock& held = processLock();
    if (!held.lock) {
        auto lock = std::make_unique<QLockFile>(lockPath(userDir, ownPid()));
        if (!lock->tryLock(0))
            return false;
        held.lock = std::move(lock);
    }
    ++held.copies;
    return true;
}

void releaseLock()
{
    ProcessLock& held = processLock();
    if (held.copies > 0 && --held.copies == 0)
        held.lock.reset(); // unlocks and deletes the lock file
}

// False when the record is there but can't be read, so it must not be written over.
bool readLines(const QString& path, QStringList* lines)
{
    QFile file(path);
    if (!file.exists())
        return true;
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    *lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    return true;
}

void writeLines(const QString& path, const QStringList& lines)
{
    if (lines.isEmpty()) {
        QFile::remove(path);
        return;
    }
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write((lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
        file.commit();
    }
}

// Several windows of the program can share the record, so it changes under a lock of its own.
template <typename Change>
bool changeRecord(const QString& path, Change change)
{
    QLockFile guard(path + QStringLiteral(".lock"));
    if (!guard.tryLock(2000))
        return false;
    QStringList lines;
    if (!readLines(path, &lines))
        return false;
    change(lines);
    writeLines(path, lines);
    return true;
}

QStringList pathsOf(const QJsonArray& files)
{
    QStringList out;
    for (const QJsonValue& value : files)
        out << value.toObject().value(QStringLiteral("path")).toString();
    return out;
}

bool isEntryOf(const QString& line, const QStringList& files)
{
    const QJsonObject entry = QJsonDocument::fromJson(line.toUtf8()).object();
    return entry.value(QStringLiteral("pid")).toInteger() == ownPid() &&
           pathsOf(entry.value(QStringLiteral("files")).toArray()) == files;
}

bool isCopyPath(const QString& path, const QString& root)
{
    return !path.isEmpty() && QDir::isAbsolutePath(path) && QDir::cleanPath(path) != QDir::cleanPath(root) &&
           isInsideFolder(QDir::cleanPath(path), root);
}

// Only inside the engine folder, and only files nothing changed since the run.
// False when a file that is still the copy couldn't be deleted, like one the engine still has open.
bool removeEntry(const QJsonObject& entry, const QString& root)
{
    bool done = true;
    for (const QJsonValue& value : entry.value(QStringLiteral("files")).toArray()) {
        const QJsonObject file = value.toObject();
        const QString path = file.value(QStringLiteral("path")).toString();
        const QFileInfo info(path);
        if (!isCopyPath(path, root) || !info.isFile())
            continue;
        const bool same = info.size() == file.value(QStringLiteral("size")).toInteger(-1) &&
                          info.lastModified().toMSecsSinceEpoch() == file.value(QStringLiteral("time")).toInteger(-1);
        if (same && !QFile::remove(path))
            done = false;
    }
    QStringList folders;
    for (const QJsonValue& value : entry.value(QStringLiteral("folders")).toArray())
        folders << value.toString();
    for (auto it = folders.crbegin(); it != folders.crend(); ++it) {
        if (isCopyPath(*it, root))
            QDir().rmdir(*it); // only when empty
    }
    return done;
}

} // namespace

void RunCopy::remember(const QString& userDir)
{
    if ((files.isEmpty() && folders.isEmpty()) || root.isEmpty() || !QDir::isAbsolutePath(root) || !holdLock(userDir))
        return;
    QJsonArray fileList;
    for (const QString& path : std::as_const(files)) {
        const QFileInfo info(path);
        fileList << QJsonObject{{QStringLiteral("path"), path},
                                {QStringLiteral("size"), info.size()},
                                {QStringLiteral("time"), info.lastModified().toMSecsSinceEpoch()}};
    }
    const QJsonObject entry{{QStringLiteral("pid"), ownPid()},
                            {QStringLiteral("root"), QDir::cleanPath(root)},
                            {QStringLiteral("files"), fileList},
                            {QStringLiteral("folders"), QJsonArray::fromStringList(folders)}};
    const QString line = QString::fromUtf8(QJsonDocument(entry).toJson(QJsonDocument::Compact));
    if (!changeRecord(recordPath(userDir), [&line](QStringList& lines) { lines << line; })) {
        releaseLock();
        return;
    }
    record = recordPath(userDir);
}

void RunCopy::remove() const
{
    for (auto it = files.crbegin(); it != files.crend(); ++it)
        QFile::remove(*it);
    for (auto it = folders.crbegin(); it != folders.crend(); ++it)
        QDir().rmdir(*it); // only when empty: files the copy did not create stay
    if (record.isEmpty())
        return;
    changeRecord(record, [this](QStringList& lines) {
        lines.erase(
            std::remove_if(lines.begin(), lines.end(), [this](const QString& line) { return isEntryOf(line, files); }),
            lines.end());
    });
    record.clear(); // a second remove() changes nothing
    releaseLock();
}

void RunCopy::removeLeftovers(const QString& userDir)
{
    const QString path = recordPath(userDir);
    if (!QFileInfo::exists(path))
        return;
    changeRecord(path, [&userDir](QStringList& lines) {
        QStringList kept;
        for (const QString& line : std::as_const(lines)) {
            const QJsonObject entry = QJsonDocument::fromJson(line.toUtf8()).object();
            const qint64 pid = entry.value(QStringLiteral("pid")).toInteger();
            const QString engineRoot = entry.value(QStringLiteral("root")).toString();
            // A line that isn't one this program writes is dropped, and nothing it names is touched.
            if (pid <= 0 || engineRoot.isEmpty() || !QDir::isAbsolutePath(engineRoot))
                continue;
            if (pid == ownPid()) {
                kept << line;
                continue;
            }
            // Nobody holds the lock of the program that made the copy, so that program is gone.
            QLockFile lock(lockPath(userDir, pid));
            lock.setStaleLockTime(0); // only a program that stopped running leaves a lock behind, whatever its age
            if (!lock.tryLock(0)) {
                kept << line;
                continue;
            }
            if (!removeEntry(entry, engineRoot))
                kept << line; // tried again at the next start
            lock.unlock();
        }
        lines = kept;
    });
}

} // namespace OFS
