// A throw's ChangeAnim2 shows the thrower's animation with the target's sprites.
#include "engines/mugen/MugenOptimize.h"

#include "core/project/Project.h"
#include "engines/mugen/DefFile.h"
#include "engines/mugen/runtime/Files.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QtConcurrent/QtConcurrentMap>

#include <climits>
#include <optional>

namespace OFS::Mugen::Optimize {

namespace {

constexpr int FolderDepth = 3; // chars/<name>/<file>.def, and one folder more for packs of characters

// `ok` turns false when the file has bytes that couldn't be read, like one another program holds open.
QString readText(const QString& path, bool* ok = nullptr)
{
    const QByteArray data = Runtime::readBytes(path);
    if (ok && data.isEmpty() && QFileInfo(path).size() > 0)
        *ok = false;
    return QString::fromLatin1(data);
}

QString charsFolder(const QString& defPath)
{
    QDir dir = QFileInfo(defPath).absoluteDir();
    for (int up = 0; up < FolderDepth; ++up) {
        if (!dir.cdUp())
            return {};
        if (dir.dirName().compare(QLatin1String("chars"), Qt::CaseInsensitive) == 0)
            return dir.absolutePath();
    }
    return {};
}

int number(const QString& value)
{
    bool ok = false;
    const int n = value.trimmed().toInt(&ok);
    return ok ? n : INT_MIN;
}

QSet<int> numbersOf(const QString& value)
{
    static const QRegularExpression whole(QStringLiteral("(?<![\\w.])\\d+(?![\\w.])"));
    QSet<int> out;
    const int plain = number(value);
    if (plain != INT_MIN) {
        out.insert(plain);
        return out;
    }
    for (auto it = whole.globalMatch(value); it.hasNext();)
        out.insert(it.next().captured().toInt());
    return out;
}

// `files` gets every file it reads, and `ok` turns false when one of them couldn't be read.
void readCharacter(const QString& defPath, GameUse& use, QStringList& files, bool& ok)
{
    files << defPath;
    DefFile def;
    if (!def.load(defPath)) {
        ok = !QFileInfo::exists(defPath);
        return;
    }
    const QDir folder = QFileInfo(defPath).absoluteDir();
    QString air;
    QStringList code;
    for (const DefFile::Section& section : def.sections()) {
        if (section.name.compare(QLatin1String("Files"), Qt::CaseInsensitive) != 0)
            continue;
        for (const auto& [key, value] : section.values) {
            const QString k = key.trimmed().toLower();
            const QString path =
                folder.absoluteFilePath(DefFile::unquote(value).replace(QLatin1Char('\\'), QLatin1Char('/')));
            if (k == QLatin1String("anim"))
                air = path;
            else if (k == QLatin1String("cmd") || k == QLatin1String("cns") ||
                     (k.startsWith(QLatin1String("st")) && k != QLatin1String("stcommon")))
                code << path;
        }
    }
    files << code;
    if (!air.isEmpty())
        files << air;
    if (air.isEmpty() || code.isEmpty())
        return; // not a character, like a storyboard
    ++use.characters;

    // Plain string checks: thousands of lines are read for every character of the game.
    struct Line
    {
        QString key;
        QString value;
        bool section = false;
        int statedef = INT_MIN;
        QString text;
        // `type` is its controller's, which the section may give below the line.
        int state = INT_MIN;
        bool inStatedef = false;
        QString type;
    };
    QList<Line> lines;
    for (const QString& path : std::as_const(code)) {
        for (const QString& full : readText(path, &ok).split(QLatin1Char('\n'))) {
            const QString text = full.section(QLatin1Char(';'), 0, 0).trimmed();
            if (text.isEmpty())
                continue;
            Line line;
            line.text = text;
            if (text.startsWith(QLatin1Char('['))) {
                line.section = true;
                const QString header = text.mid(1).trimmed();
                if (header.startsWith(QLatin1String("statedef"), Qt::CaseInsensitive))
                    line.statedef =
                        number(header.mid(8).section(QLatin1Char(']'), 0, 0).section(QLatin1Char(','), 0, 0));
            } else if (const qsizetype equals = text.indexOf(QLatin1Char('=')); equals > 0) {
                line.key = text.left(equals).trimmed().toLower();
                line.value = text.mid(equals + 1).trimmed();
            }
            lines << line;
        }
    }
    int state = INT_MIN;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (!lines.at(i).section)
            continue;
        const bool statedef = lines.at(i).statedef != INT_MIN;
        if (statedef)
            state = lines.at(i).statedef;
        qsizetype end = i + 1;
        while (end < lines.size() && !lines.at(end).section)
            ++end;
        QString type; // a [Statedef]'s type is S, C, A or L
        for (qsizetype j = i + 1; j < end && !statedef && type.isEmpty(); ++j) {
            if (lines.at(j).key == QLatin1String("type"))
                type = lines.at(j).value.toLower();
        }
        for (qsizetype j = i; j < end; ++j) {
            lines[j].state = state;
            lines[j].inStatedef = statedef;
            lines[j].type = type;
        }
    }
    QSet<int> targets;
    QHash<int, QSet<int>> next;
    QSet<int> changeAnim2;
    for (const Line& line : std::as_const(lines)) {
        const QString& type = line.type;
        if (line.section || line.key == QLatin1String("type"))
            continue;
        if (line.key == QLatin1String("p2stateno") ||
            (line.key == QLatin1String("value") && type == QLatin1String("targetstate")))
            targets.unite(numbersOf(line.value));
        else if (line.key == QLatin1String("value") && type == QLatin1String("changeanim2"))
            changeAnim2.unite(numbersOf(line.value));
        else if (line.key == QLatin1String("value") && type == QLatin1String("changestate"))
            next[line.state].unite(numbersOf(line.value));
    }
    // A custom state that goes on with ChangeState keeps the opponent in this character's states.
    // The chain ends at the states every character has, like 0 or 5050: there the custom state is over.
    for (QList<int> queue = targets.values(); !queue.isEmpty();) {
        for (int to : next.value(queue.takeLast())) {
            if (to < 200 || (to >= 5000 && to <= 5999))
                continue;
            if (!targets.contains(to)) {
                targets.insert(to);
                queue << to;
            }
        }
    }
    // What its custom states use on the opponent, which runs them with its own animations and commands.
    static const QRegularExpression command(QStringLiteral("command\\s*!?=\\s*\"([^\"]+)\""),
                                            QRegularExpression::CaseInsensitiveOption);
    // In a custom state, anim = 5000 checks this character's animation and "enemy, anim = 5000" the state owner's.
    static const QRegularExpression animCheck(QStringLiteral("\\b(?:prevanim|anim)\\s*!?=\\s*(\\d+)\\b"),
                                              QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression redirect(QStringLiteral("(\\w+)\\s*(?:\\([^()]*\\))?\\s*,\\s*$"));
    static const QSet<QString> others{
        QStringLiteral("enemy"),   QStringLiteral("enemynear"), QStringLiteral("p2"),        QStringLiteral("target"),
        QStringLiteral("partner"), QStringLiteral("playerid"),  QStringLiteral("stateowner")};
    for (const Line& line : std::as_const(lines)) {
        const QString& type = line.type;
        const bool statedef = line.inStatedef;
        if (line.section || !targets.contains(line.state))
            continue;
        if (line.text.contains(QLatin1String("command"), Qt::CaseInsensitive)) {
            for (auto it = command.globalMatch(line.text); it.hasNext();)
                use.commands.insert(it.next().captured(1).toLower());
        }
        if (line.text.contains(QLatin1String("anim"), Qt::CaseInsensitive)) {
            for (auto it = animCheck.globalMatch(line.text); it.hasNext();) {
                const QRegularExpressionMatch m = it.next();
                const QRegularExpressionMatch before = redirect.match(line.text.left(m.capturedStart()));
                if (before.hasMatch() && others.contains(before.captured(1).toLower()))
                    continue;
                use.animations.insert(m.captured(1).toInt());
                use.animationChecks.insert(m.captured(1).toInt());
            }
        }
        if ((line.key == QLatin1String("anim") && statedef) ||
            (line.key == QLatin1String("value") && type == QLatin1String("changeanim")))
            use.animations.unite(numbersOf(line.value));
        else if (line.key == QLatin1String("value") && type == QLatin1String("selfstate"))
            use.states.unite(numbersOf(line.value));
    }
    if (changeAnim2.isEmpty())
        return;
    int action = INT_MIN;
    for (const QString& full : readText(air).split(QLatin1Char('\n'))) {
        const QString text = full.section(QLatin1Char(';'), 0, 0).trimmed();
        if (text.startsWith(QLatin1Char('['))) {
            const QString header = text.mid(1).trimmed();
            action = header.startsWith(QLatin1String("begin action"), Qt::CaseInsensitive)
                         ? number(header.mid(12).section(QLatin1Char(']'), 0, 0))
                         : INT_MIN;
            continue;
        }
        if (!changeAnim2.contains(action) || text.isEmpty() ||
            !(text.at(0).isDigit() || text.at(0) == QLatin1Char('-')))
            continue;
        const QStringList fields = text.split(QLatin1Char(','));
        if (fields.size() < 2)
            continue;
        const int group = number(fields.at(0));
        const int index = number(fields.at(1));
        if (group >= 0 && index != INT_MIN)
            use.sprites.insert(pair(group, index));
    }
}

} // namespace

namespace {

QString stampOf(const QString& path)
{
    const QFileInfo info(path);
    return info.exists()
               ? QStringLiteral("%1|%2|%3").arg(path).arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch())
               : path + QStringLiteral("|-");
}

constexpr qint64 SettleMs = 2000; // a file changed more recently may still be being written

struct ReadCharacter
{
    QStringList files;
    QStringList stamps;
    GameUse use;
};

QMutex& readMutex()
{
    static QMutex mutex;
    return mutex;
}

QHash<QString, ReadCharacter>& readCharacters()
{
    static QHash<QString, ReadCharacter> characters;
    return characters;
}

GameUse readCached(const QString& defPath)
{
    std::optional<ReadCharacter> known;
    {
        const QMutexLocker lock(&readMutex());
        if (const auto found = readCharacters().constFind(defPath); found != readCharacters().cend())
            known = *found;
    }
    if (known) {
        bool same = true;
        for (qsizetype i = 0; same && i < known->files.size(); ++i)
            same = stampOf(known->files.at(i)) == known->stamps.at(i);
        if (same)
            return known->use;
    }
    ReadCharacter read;
    bool ok = true;
    readCharacter(defPath, read.use, read.files, ok);
    for (const QString& file : std::as_const(read.files))
        read.stamps << stampOf(file);
    read.use.stamp = read.stamps.join(QLatin1Char('\n')).toUtf8();
    const qint64 settled = QDateTime::currentMSecsSinceEpoch() - SettleMs;
    bool keep = ok;
    for (qsizetype i = 0; keep && i < read.files.size(); ++i) {
        const QFileInfo info(read.files.at(i));
        keep = !info.exists() || info.lastModified().toMSecsSinceEpoch() < settled;
    }
    if (keep) {
        const QMutexLocker lock(&readMutex());
        readCharacters().insert(defPath, read);
    }
    return read.use;
}

} // namespace

GameUse gameUse(const Project& project, OptimizeProgress* progress, bool fresh)
{
    if (fresh) {
        const QMutexLocker lock(&readMutex());
        readCharacters().clear();
    }
    GameUse use;
    const QString chars = charsFolder(project.filePath());
    if (chars.isEmpty())
        return use;
    const QString own = QFileInfo(project.filePath()).absolutePath();
    QStringList defs;
    QList<std::pair<QString, int>> folders{{QDir(chars).absolutePath(), 0}};
    while (!folders.isEmpty()) {
        const auto [folder, level] = folders.takeLast();
        // The character's own folder and those in it, but not chars/kfm720 next to chars/kfm.
        if (folder.compare(own, Qt::CaseInsensitive) == 0 ||
            folder.startsWith(own + QLatin1Char('/'), Qt::CaseInsensitive))
            continue;
        const QDir dir(folder);
        for (const QString& name : dir.entryList({QStringLiteral("*.def")}, QDir::Files))
            defs << dir.filePath(name);
        if (level < FolderDepth - 1) {
            for (const QString& sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                folders.append({dir.filePath(sub), level + 1});
        }
    }
    defs.sort(Qt::CaseInsensitive);
    const QList<GameUse> parts = QtConcurrent::blockingMapped<QList<GameUse>>(defs, [progress](const QString& path) {
        return progress && progress->canceled ? GameUse() : readCached(path);
    });
    QCryptographicHash stamp(QCryptographicHash::Sha1);
    for (const GameUse& part : parts) {
        stamp.addData(part.stamp);
        stamp.addData(QByteArrayView("\n"));
        use.sprites.unite(part.sprites);
        use.animations.unite(part.animations);
        use.states.unite(part.states);
        use.commands.unite(part.commands);
        use.animationChecks.unite(part.animationChecks);
        use.characters += part.characters;
    }
    use.stamp = stamp.result();
    return use;
}

} // namespace OFS::Mugen::Optimize
