#include "engines/mugen/MugenOptimize.h"

#include "core/code/LineDiff.h"
#include "core/project/Project.h"
#include "core/project/ProjectSearch.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStringDecoder>

namespace OFS::Mugen::Optimize {

namespace {

struct Texts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::OptimizeTexts)
};

// Folders as big as this hold more than one character, so their files aren't listed.
constexpr int MaxFolderFiles = 5000;
constexpr int MaxDefinitions = 8;
constexpr int MaxReadDefinitions = 64;

bool isBlank(const QString& line)
{
    return line.trimmed().isEmpty();
}

bool isComment(const QString& line, QChar comment)
{
    return line.trimmed().startsWith(comment);
}

// The comment lines right above a header go with it when an empty line comes before them.
// At the top of the file they are more likely the author's notes.
int startOf(const QStringList& lines, int header, QChar comment)
{
    int start = header;
    while (start > 0 && isComment(lines.at(start - 1), comment))
        --start;
    return start > 0 && start < header && isBlank(lines.at(start - 1)) ? start : header;
}

int endBefore(const QStringList& lines, int boundary, QChar comment)
{
    return boundary >= lines.size() ? int(lines.size()) : startOf(lines, boundary, comment);
}

// Text that ends with a line break splits into an empty last item, which isn't a line.
int linesIn(const QStringList& lines, const Block& block)
{
    const bool past = block.end == lines.size() && block.end > block.start && lines.last().isEmpty();
    return block.end - block.start - (past ? 1 : 0);
}

// A controller doesn't take the comments above it, which are often a controller left commented out.
QList<Block> blocks(const QStringList& lines, const QList<int>& boundaries, const QList<Block>& headers, QChar comment,
                    bool takeComments = true)
{
    QList<Block> out;
    for (Block block : headers) {
        const auto next = std::upper_bound(boundaries.cbegin(), boundaries.cend(), block.header);
        block.start = takeComments ? startOf(lines, block.header, comment) : block.header;
        block.end = endBefore(lines, next == boundaries.cend() ? int(lines.size()) : *next, comment);
        out << block;
    }
    return out;
}

QString readDefinition(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray data = file.readAll();
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8(data);
    return utf8.hasError() ? QString::fromLocal8Bit(data) : text;
}

QStringList blockLines(const QStringList& lines, const Block& block)
{
    return lines.mid(block.start, block.end - block.start);
}

void addFound(QSet<QString>& named, const QString& path)
{
    named.insert(QDir::cleanPath(path).toLower());
}

void namedBy(const QString& def, QSet<QString>& named)
{
    const QString folder = QFileInfo(def).absolutePath();
    for (const QString& raw : readDefinition(def).split(QLatin1Char('\n'))) {
        const QString line = raw.section(QLatin1Char(';'), 0, 0).trimmed();
        const int equals = line.indexOf(QLatin1Char('='));
        if (line.startsWith(QLatin1Char('[')) || equals < 0)
            continue;
        QString value = line.mid(equals + 1).trimmed().replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
            value = value.mid(1, value.size() - 2);
        if (!value.isEmpty())
            addFound(named, QDir(folder).absoluteFilePath(value));
    }
}

} // namespace

QString textOf(const Project& project, const QString& path)
{
    return ProjectSearch::fileText({const_cast<Project*>(&project)}, path);
}

QChar commentOf(const QString& path)
{
    return path.endsWith(QLatin1String(".zss"), Qt::CaseInsensitive) ? QLatin1Char('#') : QLatin1Char(';');
}

QList<Block> stateBlocks(const QStringList& lines, bool zss)
{
    static const QRegularExpression statedef(QStringLiteral("^\\s*\\[\\s*statedef\\s+(-?\\d+)"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression section(QStringLiteral("^\\s*\\[\\s*([^\\s,\\]]*)"));
    static const QRegularExpression zssHeader(QStringLiteral("^\\s*\\[\\s*(statedef|function)\\b"),
                                              QRegularExpression::CaseInsensitiveOption);
    QList<int> boundaries; // ZSS headers, or CNS sections other than [State ...]
    QList<int> statedefs;
    QList<int> controllers;
    QList<Block> headers;
    for (int i = 0; i < lines.size(); ++i) {
        const QString& line = lines.at(i);
        if (const QRegularExpressionMatch m = statedef.match(line); m.hasMatch()) {
            Block block;
            block.number = m.captured(1).toInt();
            block.header = i;
            headers << block;
            statedefs << i;
        }
        if (zss) {
            if (zssHeader.match(line).hasMatch())
                boundaries << i;
        } else if (const QRegularExpressionMatch s = section.match(line); s.hasMatch()) {
            if (s.captured(1).compare(QLatin1String("State"), Qt::CaseInsensitive) == 0)
                controllers << i;
            else
                boundaries << i;
        }
    }
    if (zss)
        return blocks(lines, boundaries, headers, QLatin1Char('#'));
    // The engine gives controllers after another section to the same state, so such a state isn't in one piece.
    QList<Block> out;
    for (Block block : std::as_const(headers)) {
        const auto nextDef = std::upper_bound(statedefs.cbegin(), statedefs.cend(), block.header);
        const int limit = nextDef == statedefs.cend() ? int(lines.size()) : *nextDef;
        int lastController = block.header;
        for (int line : std::as_const(controllers)) {
            if (line > block.header && line < limit)
                lastController = line;
        }
        int end = limit;
        for (int line : std::as_const(boundaries)) {
            if (line > block.header && line < limit) {
                if (line < lastController)
                    block.whole = false;
                else if (end == limit)
                    end = line;
            }
        }
        block.start = startOf(lines, block.header, QLatin1Char(';'));
        block.end = endBefore(lines, end, QLatin1Char(';'));
        out << block;
    }
    return out;
}

QList<Block> controllerBlocks(const QStringList& lines)
{
    static const QRegularExpression controller(QStringLiteral("^\\s*\\[\\s*(state\\s[^\\]]*)\\]?"),
                                               QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression section(QStringLiteral("^\\s*\\["));
    QList<int> boundaries;
    QList<Block> headers;
    for (int i = 0; i < lines.size(); ++i) {
        if (!section.match(lines.at(i)).hasMatch())
            continue;
        boundaries << i;
        if (const QRegularExpressionMatch m = controller.match(lines.at(i)); m.hasMatch()) {
            Block block;
            block.header = i;
            block.name = m.captured(1).trimmed();
            headers << block;
        }
    }
    return blocks(lines, boundaries, headers, QLatin1Char(';'), false);
}

QList<Block> commandBlocks(const QStringList& lines)
{
    static const QRegularExpression command(QStringLiteral("^\\s*\\[\\s*command\\s*\\]"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression section(QStringLiteral("^\\s*\\["));
    static const QRegularExpression name(QStringLiteral("^\\s*name\\s*=\\s*\"([^\"]*)\""),
                                         QRegularExpression::CaseInsensitiveOption);
    QList<int> boundaries;
    QList<Block> headers;
    for (int i = 0; i < lines.size(); ++i) {
        if (!section.match(lines.at(i)).hasMatch())
            continue;
        boundaries << i;
        if (command.match(lines.at(i)).hasMatch()) {
            Block block;
            block.header = i;
            headers << block;
        }
    }
    QList<Block> out = blocks(lines, boundaries, headers, QLatin1Char(';'));
    for (Block& block : out) {
        for (int i = block.header + 1; i < block.end && block.name.isEmpty(); ++i) {
            if (const QRegularExpressionMatch m = name.match(lines.at(i)); m.hasMatch())
                block.name = m.captured(1);
        }
    }
    return out;
}

void listStates(const Project& project, const QStringList& files, const QSet<int>& used, const Unknown& unknown,
                bool character, QList<OptimizeItem>& out)
{
    struct Copy
    {
        QString path;
        Block block;
        QStringList text;
        QChar comment;
        int saves = 0;
    };
    // The engine reads the files in order and keeps the first [Statedef] with a number.
    QHash<int, QList<Copy>> byNumber;
    QList<int> order;
    for (const QString& path : files) {
        const QChar comment = commentOf(path);
        const QStringList lines = textOf(project, path).split(QLatin1Char('\n'));
        for (const Block& block : stateBlocks(lines, comment == QLatin1Char('#'))) {
            if (!byNumber.contains(block.number))
                order << block.number;
            byNumber[block.number].append({path, block, blockLines(lines, block), comment, linesIn(lines, block)});
        }
    }
    QList<OptimizeItem> unused;
    for (int number : std::as_const(order)) {
        const QList<Copy>& copies = byNumber[number];
        const Copy& first = copies.first();
        // States -1 to -3 are left alone: they always run, and an engine may join them.
        // A copy whose lines aren't in one piece is listed too: the engine runs it once the copies before it go.
        const bool canGo = std::any_of(copies.cbegin() + 1, copies.cend(), [](const Copy& c) { return c.block.whole; });
        if (number >= 0 && copies.size() > 1 && canGo) {
            OptimizeItem item;
            item.kind = OptimizeItem::Kind::State;
            item.number = number;
            item.index = first.block.header;
            item.position = first.block.start;
            item.length = first.block.end - first.block.start;
            item.filePath = first.path;
            item.usedFilePath = first.path;
            item.usedPosition = first.block.start;
            item.usedLength = item.length;
            for (const Copy& copy : copies) {
                OptimizeCopy c;
                c.number = number;
                c.index = copy.block.header;
                c.position = copy.block.start;
                c.length = copy.block.end - copy.block.start;
                c.filePath = copy.path;
                c.saves = copy.saves;
                if (!copy.block.whole)
                    c.mustStay = Texts::tr("Other sections sit between its controllers, so it can't go in one piece");
                if (&copy == &first) {
                    c.note = Texts::tr("The engine runs this one");
                } else {
                    const int differ = diffLines(first.text, copy.text, copy.comment).changes;
                    c.note =
                        differ == 0 ? Texts::tr("Same as the first") : Texts::tr("Lines that differ: %1").arg(differ);
                }
                item.copies << c;
            }
            item.note = copies.size() == 2
                            ? Texts::tr("[Statedef %1] comes twice, and the engine runs the first one.").arg(number)
                            : Texts::tr("[Statedef %1] is in the code %2 times, and the engine runs the first one.")
                                  .arg(number)
                                  .arg(copies.size());
            item.saves = item.groupSaves();
            out << item;
        }
        // Below 200 and 5000 to 5999 the engine and the common states go to them, -1 to -3 always run.
        const bool kept = number < 200 || (number >= 5000 && number <= 5999);
        if (character && first.block.whole && !kept && !used.contains(number)) {
            OptimizeItem item;
            item.kind = OptimizeItem::Kind::State;
            item.number = number;
            item.index = first.block.header;
            item.position = first.block.start;
            item.length = first.block.end - first.block.start;
            item.saves = first.saves;
            item.filePath = first.path;
            item.note = Texts::tr("Nothing in the code goes to this state.");
            caution(item, unknown.note());
            unused << item;
        }
    }
    out << unused;
}

void listControllers(const Project& project, const QStringList& files, QList<OptimizeItem>& out)
{
    static const QRegularExpression trigger(QStringLiteral("^\\s*trigger\\s*(all|\\d+)\\s*=\\s*([^;]*)"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression type(QStringLiteral("^\\s*type\\s*=\\s*([^;\\s]+)"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression statedef(QStringLiteral("^\\s*\\[\\s*statedef\\s+(-?\\d+)"),
                                             QRegularExpression::CaseInsensitiveOption);
    for (const QString& path : files) {
        if (commentOf(path) == QLatin1Char('#'))
            continue; // ZSS has no trigger lines
        const QStringList lines = textOf(project, path).split(QLatin1Char('\n'));
        for (const Block& block : controllerBlocks(lines)) {
            // A group fails when one of its lines is 0. trigger1 = 0 with trigger2 = 1 still runs.
            QHash<QString, bool> failing;
            QString controllerType;
            QString zero;
            for (int i = block.header + 1; i < block.end; ++i) {
                if (const QRegularExpressionMatch t = type.match(lines.at(i)); t.hasMatch())
                    controllerType = t.captured(1);
                const QRegularExpressionMatch m = trigger.match(lines.at(i));
                if (!m.hasMatch())
                    continue;
                const QString group = m.captured(1).toLower();
                const bool isZero = m.captured(2).trimmed() == QLatin1String("0");
                failing[group] = failing.value(group) || isZero;
                if (isZero && zero.isEmpty())
                    zero = lines.at(i).section(QLatin1Char(';'), 0, 0).trimmed();
            }
            bool numbered = false;
            bool allFail = true;
            for (auto it = failing.cbegin(); it != failing.cend(); ++it) {
                if (it.key() == QLatin1String("all"))
                    continue;
                numbered = true;
                allFail = allFail && it.value();
            }
            if (!failing.value(QStringLiteral("all")) && !(numbered && allFail))
                continue;
            OptimizeItem item;
            item.kind = OptimizeItem::Kind::Controller;
            item.name = block.name;
            item.index = block.header;
            item.position = block.start;
            item.length = block.end - block.start;
            item.saves = linesIn(lines, block);
            item.filePath = path;
            for (int i = block.header; i >= 0; --i) {
                if (const QRegularExpressionMatch m = statedef.match(lines.at(i)); m.hasMatch()) {
                    item.number = m.captured(1).toInt();
                    break;
                }
            }
            item.note = controllerType.isEmpty()
                            ? Texts::tr("It can never run, because %1 is never true.").arg(zero)
                            : Texts::tr("This %1 can never run, because %2 is never true.").arg(controllerType, zero);
            out << item;
        }
    }
}

void listCommands(const Project& project, const QStringList& files, const QSet<QString>& used, QList<OptimizeItem>& out)
{
    // The engine reads these itself, and the common states check recovery.
    static const QStringList engine{QStringLiteral("holdfwd"), QStringLiteral("holdback"), QStringLiteral("holdup"),
                                    QStringLiteral("holddown"), QStringLiteral("recovery")};
    for (const QString& path : files) {
        const QStringList lines = textOf(project, path).split(QLatin1Char('\n'));
        for (const Block& block : commandBlocks(lines)) {
            const QString key = block.name.toLower();
            if (block.name.isEmpty() || used.contains(key) || engine.contains(key))
                continue;
            OptimizeItem item;
            item.kind = OptimizeItem::Kind::Command;
            item.name = block.name;
            item.index = block.header;
            item.position = block.start;
            item.length = block.end - block.start;
            item.saves = linesIn(lines, block);
            item.filePath = path;
            item.note = Texts::tr("No trigger checks this command.");
            out << item;
        }
    }
}

void listCommentedCode(const Project& project, const QStringList& files, QList<OptimizeItem>& out)
{
    static const QRegularExpression header(
        QStringLiteral("^\\s*;+\\s*\\[\\s*((?:state|statedef|command)\\b[^\\]]*)\\]"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression keyLine(QStringLiteral("^\\s*;+\\s*[\\w.]+\\s*(\\(\\s*\\d+\\s*\\))?\\s*="));
    for (const QString& path : files) {
        if (commentOf(path) == QLatin1Char('#'))
            continue;
        const QStringList lines = textOf(project, path).split(QLatin1Char('\n'));
        for (int i = 0; i < lines.size(); ++i) {
            const QRegularExpressionMatch m = header.match(lines.at(i));
            if (!m.hasMatch())
                continue;
            int end = i + 1;
            while (end < lines.size() && keyLine.match(lines.at(end)).hasMatch())
                ++end;
            OptimizeItem item;
            item.kind = OptimizeItem::Kind::CommentedCode;
            item.name = QLatin1Char('[') + m.captured(1).simplified() + QLatin1Char(']');
            item.index = i;
            item.position = i;
            item.length = end - i;
            item.saves = item.length;
            item.filePath = path;
            item.note = Texts::tr("It's commented out, so the engine skips it.");
            out << item;
            i = end - 1;
        }
    }
}

void listFiles(const Project& project, QList<OptimizeItem>& out)
{
    static const QStringList kinds{QStringLiteral("sff"), QStringLiteral("snd"), QStringLiteral("air"),
                                   QStringLiteral("cns"), QStringLiteral("cmd"), QStringLiteral("st"),
                                   QStringLiteral("zss"), QStringLiteral("act"), QStringLiteral("const")};
    const QDir folder = QFileInfo(project.filePath()).absoluteDir();
    if (folder.dirName().compare(QLatin1String("chars"), Qt::CaseInsensitive) == 0)
        return;
    const QStringList definitions = folder.entryList({QStringLiteral("*.def")}, QDir::Files);
    if (definitions.size() > MaxDefinitions)
        return;
    QSet<QString> named;
    QDirIterator defs(folder.absolutePath(), {QStringLiteral("*.def")}, QDir::Files | QDir::NoSymLinks,
                      QDirIterator::Subdirectories);
    for (int read = 0; defs.hasNext() && read < MaxReadDefinitions; ++read)
        namedBy(defs.next(), named);
    for (const QString& editor : project.editorIds()) {
        for (const QString& path : project.editorFiles(editor))
            addFound(named, path);
    }
    QStringList found;
    QDirIterator it(folder.absolutePath(), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    for (int seen = 0; it.hasNext(); ++seen) {
        if (seen >= MaxFolderFiles)
            return;
        const QString path = it.next();
        if (kinds.contains(QFileInfo(path).suffix().toLower()) && !named.contains(QDir::cleanPath(path).toLower()))
            found << path;
    }
    found.sort(Qt::CaseInsensitive);
    for (const QString& path : std::as_const(found)) {
        OptimizeItem item;
        item.kind = OptimizeItem::Kind::File;
        item.filePath = path;
        item.name = folder.relativeFilePath(path);
        item.saves = QFileInfo(path).size();
        item.note = Texts::tr("No .def in the folder names it.");
        out << item;
    }
}

} // namespace OFS::Mugen::Optimize
