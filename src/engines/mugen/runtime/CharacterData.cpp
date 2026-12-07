#include "engines/mugen/runtime/CharacterData.h"

#include "core/project/ContentPaths.h"
#include "core/project/ProjectFile.h"
#include "engines/mugen/runtime/Files.h"
#include "engines/mugen/runtime/IniText.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <utility>

namespace OFS::Mugen::Runtime {

namespace {

const QList<QPair<const char*, float>>& defaults()
{
    static const QList<QPair<const char*, float>> values = {
        {"data.life", 1000},
        {"data.power", 3000},
        {"data.attack", 100},
        {"data.defence", 100},
        {"data.fall.defence_up", 50},
        {"data.liedown.time", 60},
        {"data.airjuggle", 15},
        {"data.sparkno", 2},
        {"data.guard.sparkno", 40},
        {"data.ko.echo", 0},
        {"data.volume", 0},
        {"data.intpersistindex", 60},
        {"data.floatpersistindex", 40},
        {"size.xscale", 1},
        {"size.yscale", 1},
        {"size.ground.back", 15},
        {"size.ground.front", 16},
        {"size.air.back", 12},
        {"size.air.front", 12},
        {"size.height", 60},
        {"size.attack.dist", 160},
        {"size.proj.attack.dist", 90},
        {"size.proj.doscale", 0},
        {"size.head.pos.x", -5},
        {"size.head.pos.y", -90},
        {"size.mid.pos.x", -5},
        {"size.mid.pos.y", -60},
        {"size.shadowoffset", 0},
        {"size.draw.offset.x", 0},
        {"size.draw.offset.y", 0},
        {"velocity.air.gethit.groundrecover.x", -0.15f},
        {"velocity.air.gethit.groundrecover.y", -3.5f},
        {"velocity.air.gethit.airrecover.mul.x", 0.5f},
        {"velocity.air.gethit.airrecover.mul.y", 0.2f},
        {"velocity.air.gethit.airrecover.add.x", 0},
        {"velocity.air.gethit.airrecover.add.y", -4.5f},
        {"velocity.air.gethit.airrecover.back", -1},
        {"velocity.air.gethit.airrecover.fwd", 0},
        {"velocity.air.gethit.airrecover.up", -2},
        {"velocity.air.gethit.airrecover.down", 1.5f},
        {"movement.airjump.num", 0},
        {"movement.airjump.height", 35},
        {"movement.yaccel", 0.44f},
        {"movement.stand.friction", 0.85f},
        {"movement.crouch.friction", 0.82f},
        {"movement.stand.friction.threshold", 2},
        {"movement.crouch.friction.threshold", 0},
        {"movement.air.gethit.groundlevel", 25},
        {"movement.air.gethit.groundrecover.ground.threshold", -20},
        {"movement.air.gethit.groundrecover.groundlevel", 10},
        {"movement.air.gethit.airrecover.threshold", -1},
        {"movement.air.gethit.airrecover.yaccel", 0.35f},
        {"movement.air.gethit.trip.groundlevel", 15},
        {"movement.down.bounce.offset.x", 0},
        {"movement.down.bounce.offset.y", 20},
        {"movement.down.bounce.yaccel", 0.4f},
        {"movement.down.bounce.groundlevel", 12},
        {"movement.down.friction.threshold", 0.05f},
    };
    return values;
}

// Other names Const() accepts for some constants.
const QHash<QString, QString>& aliases()
{
    static const QHash<QString, QString> names = {
        {QStringLiteral("velocity.jump.y"), QStringLiteral("velocity.jump.neu.y")},
        {QStringLiteral("velocity.airjump.y"), QStringLiteral("velocity.airjump.neu.y")},
        {QStringLiteral("velocity.runjump.y"), QStringLiteral("velocity.runjump.fwd.y")},
        {QStringLiteral("size.attack.dist.width.front"), QStringLiteral("size.attack.dist")},
        {QStringLiteral("size.proj.attack.dist.width.front"), QStringLiteral("size.proj.attack.dist")},
    };
    return names;
}

} // namespace

const Param* Controller::param(const QString& name) const
{
    const auto it = params.constFind(name);
    return it != params.cend() ? &*it : nullptr;
}

const Param* StateDef::param(const QString& name) const
{
    const auto it = params.constFind(name);
    return it != params.cend() ? &*it : nullptr;
}

CharacterData::CharacterData()
{
    for (const auto& [name, value] : defaults())
        m_constants.insert(QString::fromLatin1(name), value);
}

namespace {

// "1.0", "1.1b1"...: a major and minor version, or -1 for an old engine's date (year or month first).
std::pair<int, int> engineVersion(const QString& text)
{
    const QStringList parts = text.split(QLatin1Char('.'));
    bool majorOk = false;
    const int major = parts.value(0).trimmed().toInt(&majorOk);
    int minor = 0;
    for (const QChar ch : parts.value(1)) {
        if (!ch.isDigit())
            break;
        minor = minor * 10 + ch.digitValue();
    }
    if (!majorOk || major < 1 || major >= 10)
        return {-1, 0};
    return {major, minor};
}

} // namespace

bool CharacterData::isMugen10() const
{
    return engineVersion(m_mugenVersion).first >= 1;
}

bool CharacterData::isMugen11() const
{
    const auto [major, minor] = engineVersion(m_mugenVersion);
    return major > 1 || (major == 1 && minor >= 1);
}

bool CharacterData::load(const QString& defPath, const QString& engineDir, QString* error)
{
    auto read = [this](const QString& path, bool* found = nullptr) -> QString {
        if (m_source) {
            if (std::optional<QString> text = m_source(QDir::cleanPath(path))) {
                if (found)
                    *found = true;
                return text->replace(QLatin1String("\r\n"), QLatin1String("\n"));
            }
        }
        return readText(path, found);
    };
    bool ok = false;
    const QString defText = read(defPath, &ok);
    if (!ok) {
        if (error)
            *error = QStringLiteral("cannot read %1").arg(QDir::toNativeSeparators(defPath));
        return false;
    }
    const IniText def = IniText::parse(defText);
    const QString folder = QFileInfo(defPath).absolutePath();
    auto resolve = [&](const QString& name, bool report = true) -> QString {
        const QString cleaned = cleanContentPath(unquote(name));
        if (cleaned.isEmpty())
            return {};
        if (isUnsafeName(cleaned)) {
            m_issues << LoadIssue{
                defPath, 0, QStringLiteral("not opening %1 because it can lead to another computer").arg(cleaned)};
            return {};
        }
        QStringList candidates{QDir(folder).filePath(cleaned)};
        if (!engineDir.isEmpty())
            candidates << QDir(engineDir).filePath(cleaned)
                       << QDir(engineDir).filePath(QStringLiteral("data/") + cleaned);
        for (const QString& candidate : candidates) {
            if (QFileInfo(candidate).isFile() || (m_source && m_source(QDir::cleanPath(candidate))))
                return QDir::cleanPath(candidate);
        }
        if (report)
            m_issues << LoadIssue{defPath, 0, QStringLiteral("cannot find %1").arg(cleaned)};
        return {};
    };
    const bool ikemen =
        !engineDir.isEmpty() && QFileInfo(QDir(engineDir).filePath(QStringLiteral("data/common1.cns.zss"))).isFile();
    if (const IniSection* info = def.section(QStringLiteral("Info"))) {
        m_name = unquote(info->value(QStringLiteral("name")));
        m_displayName = unquote(info->value(QStringLiteral("displayname"), info->value(QStringLiteral("name"))));
        m_author = unquote(info->value(QStringLiteral("author")));
        m_mugenVersion = unquote(info->value(QStringLiteral("mugenversion"))).trimmed();
        // Ikemen GO characters count as M.U.G.E.N 1.1 characters, as in Ikemen GO.
        const QStringList ikemenVersion =
            unquote(info->value(QStringLiteral("ikemenversion"))).trimmed().split(QLatin1Char('.'));
        if (std::any_of(ikemenVersion.cbegin(), ikemenVersion.cend(),
                        [](const QString& part) { return part.toInt() != 0; }))
            m_mugenVersion = QStringLiteral("1.1");
        const int width = info->value(QStringLiteral("localcoord")).split(QLatin1Char(',')).value(0).trimmed().toInt();
        if (width > 0)
            m_localCoordWidth = width;
    }
    const IniSection* files = def.section(QStringLiteral("Files"));
    if (!files) {
        if (error)
            *error = QStringLiteral("%1 has no [Files] section").arg(QDir::toNativeSeparators(defPath));
        return false;
    }
    if (const QString cns = resolve(files->value(QStringLiteral("cns"))); !cns.isEmpty())
        addConstants(read(cns), cns);
    // st, then st0 to st9 in order. The first definition of a state wins.
    static const QRegularExpression stKey(QStringLiteral("^st(\\d*)$"), QRegularExpression::CaseInsensitiveOption);
    QList<QPair<int, QString>> stFiles;
    for (const IniEntry& entry : files->entries) {
        const QRegularExpressionMatch m = stKey.match(entry.key);
        if (m.hasMatch())
            stFiles << qMakePair(m.captured(1).isEmpty() ? -1 : m.captured(1).toInt(), entry.value);
    }
    std::stable_sort(stFiles.begin(), stFiles.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [index, name] : std::as_const(stFiles)) {
        Q_UNUSED(index)
        if (const QString path = resolve(name); !path.isEmpty())
            addStates(read(path), path, false);
    }
    if (const QString cmd = resolve(files->value(QStringLiteral("cmd"))); !cmd.isEmpty()) {
        const QString text = read(cmd);
        setCommands(text, cmd);
        addStates(text, cmd, false);
    }
    const QString stcommon = unquote(files->value(QStringLiteral("stcommon"))).trimmed();
    QString common = resolve(stcommon, !ikemen);
    // Ikemen GO finds common1.cns as common1.cns.zss.
    if (common.isEmpty() && ikemen && !stcommon.isEmpty())
        common = resolve(stcommon + QStringLiteral(".zss"));
    if (!common.isEmpty())
        addStates(read(common), common, false);
    if (ikemen) {
        // The emulator skips Ikemen GO's other common files, which run its own systems such as dizzy and tag.
        const QString functions = QDir(engineDir).filePath(QStringLiteral("data/functions.zss"));
        if (QFileInfo(functions).isFile())
            addStates(read(functions), functions, false);
        const QString constants = QDir(engineDir).filePath(QStringLiteral("data/common.const"));
        if (QFileInfo(constants).isFile())
            addConstants(read(constants), constants, false);
    }
    if (const QString anim = resolve(files->value(QStringLiteral("anim"))); !anim.isEmpty())
        setAnimations(read(anim));
    m_spriteFile = resolve(files->value(QStringLiteral("sprite")));
    m_soundFile = files->has(QStringLiteral("sound")) ? resolve(files->value(QStringLiteral("sound"))) : QString();
    m_paletteFiles.clear();
    for (int i = 1; i <= 12; ++i) {
        const QString key = QStringLiteral("pal%1").arg(i);
        m_paletteFiles << (files->has(key) ? resolve(files->value(key)) : QString());
    }
    return true;
}

void CharacterData::addSection(const IniSection& section, const QString& prefix, bool replace)
{
    for (const IniEntry& entry : section.entries) {
        const QString key = prefix.isEmpty() ? entry.key.toLower() : prefix + QLatin1Char('.') + entry.key.toLower();
        if (!replace && m_constants.contains(key))
            continue;
        const QStringList parts = entry.value.split(QLatin1Char(','));
        QList<float> numbers;
        bool numeric = true;
        for (const QString& part : parts) {
            bool ok = false;
            const float value = part.trimmed().toFloat(&ok);
            if (!ok && !part.trimmed().isEmpty()) {
                numeric = false;
                break;
            }
            numbers << (ok ? value : 0.0f);
        }
        if (!numeric || numbers.isEmpty())
            continue;
        // One value is read with or without an axis ("velocity.walk.fwd" and ".x"). Several values are read
        // by axis ("size.head.pos.x", ".y").
        static const char* const axes[] = {".x", ".y", ".z"};
        m_constants.insert(key, numbers.first());
        for (int i = 0; i < numbers.size() && i < 3; ++i)
            m_constants.insert(key + QLatin1String(axes[i]), numbers[i]);
    }
}

void CharacterData::addConstants(const QString& text, const QString& file, bool replace)
{
    Q_UNUSED(file)
    const IniText ini = IniText::parse(text);
    for (const IniSection& section : ini.sections()) {
        const QString name = section.name.toLower();
        if (name == QLatin1String("data") || name == QLatin1String("size") || name == QLatin1String("velocity") ||
            name == QLatin1String("movement"))
            addSection(section, name, replace);
        else if (name == QLatin1String("constants"))
            addSection(section, QString(), replace);
    }
}

Param CharacterData::compileParam(const QString& text, int line, const QString& file, bool report,
                                  const LocalNames* locals)
{
    Param param;
    param.text = text;
    param.line = line;
    // "F5, 0": a sound, animation or spark from the common files.
    static const QRegularExpression prefixed(QStringLiteral("^\\s*([FfSs])(?=\\s*\\d)"));
    QString values = text;
    if (const QRegularExpressionMatch m = prefixed.match(text); m.hasMatch()) {
        param.prefix = m.captured(1).at(0).toUpper();
        values = text.mid(m.capturedEnd());
    }
    QString error;
    param.values = Expr::compileList(values, &error, locals);
    // "x, y, head": the values, then a word.
    static const QRegularExpression tailed(QStringLiteral("^(.*),\\s*([A-Za-z]+)\\s*$"));
    if (!error.isEmpty()) {
        if (const QRegularExpressionMatch m = tailed.match(values); m.hasMatch()) {
            QString tailError;
            std::vector<Expr> head = Expr::compileList(m.captured(1), &tailError, locals);
            if (tailError.isEmpty()) {
                param.values = std::move(head);
                param.tail = m.captured(2).toLower();
                error.clear();
            }
        }
    }
    if (!error.isEmpty()) {
        param.values.clear();
        if (report)
            m_issues << LoadIssue{file, line, error};
    }
    return param;
}

void CharacterData::addStates(const QString& text, const QString& file, bool replace)
{
    // Like Ikemen GO, a file is ZSS by its extension. Text without a file is looked at.
    if (file.isEmpty() ? isZssText(text) : file.endsWith(QLatin1String(".zss"), Qt::CaseInsensitive)) {
        addZssStates(text, file, replace);
        return;
    }
    static const QRegularExpression statedef(QStringLiteral("^statedef\\s+(-?\\d+)"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression stateHeader(QStringLiteral("^state\\s+[^,]*(?:,(.*))?$"),
                                                QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression triggerKey(QStringLiteral("^trigger(\\d+|all)$"),
                                               QRegularExpression::CaseInsensitiveOption);
    const IniText ini = IniText::parse(text);
    StateDef* current = nullptr;
    QMap<int, StateDef> loaded;
    for (const IniSection& section : ini.sections()) {
        if (const QRegularExpressionMatch m = statedef.match(section.name); m.hasMatch()) {
            // Like M.U.G.E.N, the first [Statedef] with a number in a file is the one that runs.
            if (loaded.contains(m.captured(1).toInt())) {
                current = nullptr;
                continue;
            }
            StateDef def;
            def.number = m.captured(1).toInt();
            def.file = file;
            def.line = section.line;
            for (const IniEntry& entry : section.entries) {
                const QString key = entry.key.toLower();
                const bool letters =
                    key == QLatin1String("type") || key == QLatin1String("movetype") || key == QLatin1String("physics");
                def.params.insert(key, letters ? Param{entry.value, {}, entry.line, QChar(), QString()}
                                               : compileParam(entry.value, entry.line, file, true));
            }
            loaded.insert(def.number, def);
            current = &loaded[def.number];
            continue;
        }
        const QRegularExpressionMatch m = stateHeader.match(section.name);
        if (!m.hasMatch() || !current)
            continue; // [Data], [Size]... or controllers before any state
        Controller controller;
        controller.label = m.captured(1).trimmed();
        controller.file = file;
        controller.line = section.line;
        QMap<int, std::vector<Expr>> groups;
        QMap<int, std::vector<int>> groupLines;
        for (const IniEntry& entry : section.entries) {
            const QString key = entry.key.toLower();
            if (key == QLatin1String("type")) {
                controller.type = entry.value.toLower().trimmed();
                continue;
            }
            if (const QRegularExpressionMatch t = triggerKey.match(key); t.hasMatch()) {
                QString error;
                Expr expr = Expr::compile(entry.value, &error);
                if (!error.isEmpty())
                    m_issues << LoadIssue{file, entry.line, error};
                if (t.captured(1).compare(QLatin1String("all"), Qt::CaseInsensitive) == 0) {
                    controller.triggerAll.push_back(expr);
                    controller.triggerAllLines.push_back(entry.line);
                } else {
                    groups[t.captured(1).toInt()].push_back(expr);
                    groupLines[t.captured(1).toInt()].push_back(entry.line);
                }
                continue;
            }
            if (key == QLatin1String("persistent")) {
                controller.persistent = entry.value.toInt();
                continue;
            }
            if (key == QLatin1String("ignorehitpause")) {
                controller.ignoreHitPause = entry.value.toInt() != 0;
                continue;
            }
            controller.params.insert(key, compileParam(entry.value, entry.line, file, false));
        }
        // Triggers count from 1 without gaps.
        for (int n = 1; groups.contains(n); ++n) {
            controller.triggers.push_back(groups.value(n));
            controller.triggerLines.push_back(groupLines.value(n));
        }
        if (controller.type.isEmpty())
            m_issues << LoadIssue{file, section.line, QStringLiteral("missing type for the controller")};
        else if (controller.triggers.empty())
            m_issues << LoadIssue{file, section.line, QStringLiteral("missing trigger1 for the controller")};
        current->controllers.push_back(controller);
    }
    for (auto it = loaded.cbegin(); it != loaded.cend(); ++it) {
        if (replace || !m_states.contains(it.key()))
            m_states.insert(it.key(), it.value());
    }
}

float CharacterData::constant(const QString& name, float fallback) const
{
    QString key = name.toLower();
    key = aliases().value(key, key);
    return m_constants.value(key, fallback);
}

bool CharacterData::hasConstant(const QString& name) const
{
    QString key = name.toLower();
    key = aliases().value(key, key);
    return m_constants.contains(key);
}

void CharacterData::setConstant(const QString& name, float value)
{
    m_constants.insert(name.toLower(), value);
}

void CharacterData::setCommands(const QString& text, const QString& file)
{
    m_commands = CommandList();
    QStringList errors;
    m_commands.load(text, &errors);
    for (const QString& error : std::as_const(errors)) {
        const int colon = int(error.indexOf(QLatin1Char(':')));
        m_issues << LoadIssue{file, error.left(colon).toInt() - 1, error.mid(colon + 2)};
    }
}

void CharacterData::setAnimations(const QString& text)
{
    m_animations = AirDocument::parse(text.split(QLatin1Char('\n')));
}

const AirAnimation* CharacterData::animation(int number) const
{
    const int index = m_animations.indexOf(number);
    return index >= 0 ? &m_animations.animations()[index] : nullptr;
}

const StateDef* CharacterData::state(int number) const
{
    const auto it = m_states.constFind(number);
    return it != m_states.cend() ? &*it : nullptr;
}

} // namespace OFS::Mugen::Runtime
