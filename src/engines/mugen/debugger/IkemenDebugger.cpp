#include "engines/mugen/debugger/IkemenDebugger.h"

#include "engines/mugen/runtime/Expr.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <list>

namespace OFS::Mugen {

using namespace Runtime;

namespace {

struct IkemenDebuggerTexts
{
    Q_DECLARE_TR_FUNCTIONS(OFS::Mugen::IkemenDebuggerTexts)
};

struct Row
{
    const char* key;
    const char* name;
    const char* type;
};

// The values the mod writes, in its order.
constexpr Row kRows[] = {
    {"life", "life", "int"},
    {"lifemax", "life max", "int"},
    {"power", "power", "int"},
    {"powermax", "power max", "int"},
    {"posx", "pos x", "float"},
    {"posy", "pos y", "float"},
    {"posz", "pos z", "float"},
    {"velx", "vel x", "float"},
    {"vely", "vel y", "float"},
    {"velz", "vel z", "float"},
    {"facing", "facing", "int"},
    {"stateno", "stateno", "int"},
    {"prevstateno", "prevstateno", "int"},
    {"statetype", "statetype", "char"},
    {"movetype", "movetype", "char"},
    {"physics", "physics", "char"},
    {"time", "time", "int"},
    {"ctrl", "ctrl", "int"},
    {"alive", "alive", "int"},
    {"palno", "palno", "int"},
    {"anim", "anim", "int"},
    {"animelem", "animelemno", "int"},
    {"animtime", "animtime", "int"},
    {"team", "team", "int"},
    {"hitpause", "hit pause time", "int"},
    {"movecontact", "move contact", "int"},
    {"movehit", "move hit", "int"},
    {"moveguarded", "move guarded", "int"},
    {"stateowner", "state owner", "int"},
};

constexpr Row kArrays[] = {
    {"var", "var", "int"},
    {"fvar", "fvar", "float"},
    {"sysvar", "sysvar", "int"},
    {"sysfvar", "sysfvar", "float"},
};

QString notAvailable()
{
    return IkemenDebuggerTexts::tr("N/A");
}

Value numberValue(const QString& text)
{
    bool ok = false;
    if (!text.contains(QLatin1Char('.')) && !text.contains(QLatin1Char('e'), Qt::CaseInsensitive)) {
        const int i = text.toInt(&ok);
        if (ok)
            return Value::integer(i);
    }
    const float f = text.toFloat(&ok);
    return ok ? Value::real(f) : Value::undefined();
}

class SnapshotContext : public Context
{
public:
    SnapshotContext(const IkemenDebugger& debugger, const IkemenDebugger::Player& player)
        : m_debugger(debugger)
        , m_player(player)
    {}

    Value trigger(const TriggerCall& call) override
    {
        auto arg = [&call](int i) {
            return i < int(call.args.size()) ? call.args[std::size_t(i)] : Value::undefined();
        };
        auto field = [this](const char* key) {
            return numberValue(m_player.field(QLatin1String(key)));
        };
        auto item = [this](const char* array, int index) {
            const QStringList values = m_player.arrays.value(QLatin1String(array));
            return index >= 0 && index < values.size() ? numberValue(values[index]) : Value::undefined();
        };
        auto letter = [&](const char* key) {
            const QString value = m_player.field(QLatin1String(key));
            if (value.isEmpty())
                return Value::undefined();
            return Value::boolean(call.keyword.startsWith(value, Qt::CaseInsensitive) != call.negate);
        };
        auto axis = [&](const char* x, const char* y, const char* z) {
            if (call.keyword == QLatin1String("y"))
                return field(y);
            return field(call.keyword == QLatin1String("z") ? z : x);
        };
        const IkemenDebugger::Snapshot& snapshot = m_debugger.snapshot();
        switch (call.trigger) {
        case Trigger::Time:
            return field("time");
        case Trigger::StateNo:
            return field("stateno");
        case Trigger::PrevStateNo:
            return field("prevstateno");
        case Trigger::Life:
            return field("life");
        case Trigger::LifeMax:
            return field("lifemax");
        case Trigger::Power:
            return field("power");
        case Trigger::PowerMax:
            return field("powermax");
        case Trigger::Facing:
            return field("facing");
        case Trigger::Alive:
            return field("alive");
        case Trigger::Ctrl:
            return field("ctrl");
        case Trigger::PalNo:
            return field("palno");
        case Trigger::Anim:
            return field("anim");
        case Trigger::AnimTime:
            return field("animtime");
        case Trigger::TeamSide:
            return field("team");
        case Trigger::HitPauseTime:
            return field("hitpause");
        case Trigger::MoveContact:
            return field("movecontact");
        case Trigger::MoveHit:
            return field("movehit");
        case Trigger::MoveGuarded:
            return field("moveguarded");
        case Trigger::ID:
            return Value::integer(m_player.id);
        case Trigger::IsHelper:
            // The mod does not know the helper's own ID.
            return call.args.empty() ? Value::boolean(m_player.helper) : Value::undefined();
        case Trigger::GameTime:
            return snapshot.time >= 0 ? Value::integer(snapshot.time) : Value::undefined();
        case Trigger::RoundState:
            return Value::integer(snapshot.roundState);
        case Trigger::RoundNo:
            return Value::integer(snapshot.roundNo);
        case Trigger::Var:
            return item("var", arg(0).toInt());
        case Trigger::FVar:
            return item("fvar", arg(0).toInt());
        case Trigger::SysVar:
            return item("sysvar", arg(0).toInt());
        case Trigger::SysFVar:
            return item("sysfvar", arg(0).toInt());
        case Trigger::StateType:
            return letter("statetype");
        case Trigger::MoveType:
            return letter("movetype");
        case Trigger::Vel:
            return axis("velx", "vely", "velz");
        case Trigger::Pos:
            return axis("posx", "posy", "posz");
        default:
            break;
        }
        return Value::undefined();
    }

    Context* redirect(Redirect kind, const Value& argument) override
    {
        const IkemenDebugger::Player* target = nullptr;
        switch (kind) {
        case Redirect::Parent:
            if (m_player.parent)
                target = m_debugger.playerById(*m_player.parent);
            break;
        case Redirect::Root:
            target = m_debugger.rootOf(m_player);
            break;
        case Redirect::PlayerID:
            target = m_debugger.playerById(argument.toInt());
            break;
        default:
            break;
        }
        if (!target)
            return nullptr;
        m_redirects.emplace_back(m_debugger, *target);
        return &m_redirects.back();
    }

    Value assign(Trigger kind, std::int32_t index, const Value& value) override
    {
        Q_UNUSED(kind)
        Q_UNUSED(index)
        Q_UNUSED(value)
        return Value::undefined();
    }

private:
    const IkemenDebugger& m_debugger;
    const IkemenDebugger::Player& m_player;
    std::list<SnapshotContext> m_redirects;
};

} // namespace

QString IkemenDebugger::Player::field(const QString& key) const
{
    for (const auto& [k, value] : fields) {
        if (k == key)
            return value;
    }
    return QString();
}

std::optional<IkemenDebugger::Snapshot> IkemenDebugger::parse(const QByteArray& text)
{
    Snapshot out;
    qsizetype current = -1;
    bool complete = false;
    QByteArray counter;
    for (const QByteArray& line : text.split('\n')) {
        const QByteArray row = line.trimmed();
        if (row.isEmpty())
            continue;
        if (counter.isEmpty()) {
            if (!row.startsWith("report "))
                return std::nullopt;
            counter = row.mid(7);
            continue;
        }
        if (row.startsWith("end ")) {
            complete = row.mid(4) == counter;
            break;
        }
        const qsizetype space = row.indexOf(' ');
        const QByteArray key = space < 0 ? row : row.left(space);
        const QString rest = space < 0 ? QString() : QString::fromUtf8(row.mid(space + 1));
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        auto number = [&parts](qsizetype i) {
            return i < parts.size() ? parts[i].toInt() : 0;
        };
        // The players come last, and their values may share a name with the game's ("time").
        if (current >= 0 && key != "player") {
            Player& p = out.players[current];
            const QString name = QString::fromLatin1(key);
            if (std::any_of(std::begin(kArrays), std::end(kArrays),
                            [&name](const Row& r) { return name == QLatin1String(r.key); }))
                p.arrays.insert(name, parts);
            else
                p.fields << std::pair{name, rest};
        } else if (key == "ack") {
            out.ack = number(0);
        } else if (key == "time") {
            out.time = number(0);
        } else if (key == "paused") {
            out.paused = number(0) != 0;
        } else if (key == "round") {
            out.roundState = number(0);
            out.roundNo = number(1);
        } else if (key == "hit") {
            out.hits = number(0);
            for (qsizetype i = 1; i < parts.size(); ++i) {
                const QString& entry = parts[i];
                const qsizetype colon = entry.indexOf(QLatin1Char(':'));
                if (colon > 0)
                    out.entries << std::pair{entry.left(colon).toInt(), entry.mid(colon + 1).toInt()};
            }
        } else if (key == "error") {
            out.error = rest;
        } else if (key == "player") {
            Player p;
            p.number = number(0);
            p.helper = number(1) != 0;
            p.id = number(2);
            if (parts.size() > 3 && parts[3] != QLatin1String("-"))
                p.parent = parts[3].toInt();
            // The name may hold spaces.
            p.name = rest.section(QLatin1Char(' '), 4);
            out.players << p;
            current = out.players.size() - 1;
        }
    }
    if (!complete)
        return std::nullopt;
    return out;
}

QByteArray IkemenDebugger::text(const Commands& commands)
{
    auto numbers = [](const QList<int>& list) {
        QByteArray out;
        for (int n : list)
            out += ' ' + QByteArray::number(n);
        return out;
    };
    const QByteArray write = QByteArray::number(commands.write);
    return "write " + write + "\nseq " + QByteArray::number(commands.seq) + "\npause " +
           QByteArray::number(commands.pause ? 1 : 0) + "\nsteps " + QByteArray::number(commands.steps) + "\nhits " +
           QByteArray::number(commands.hits) + "\nwatch" + numbers(commands.watch) + "\nplayers" +
           numbers(commands.players) + "\nend " + write + "\n";
}

QSet<int> IkemenDebugger::playerSlots(const QStringList& arguments, const QString& name)
{
    // Ikemen GO: a flag takes the next plain word, and the first two plain words before any flag are -p1 and -p2.
    static const QStringList boolFlags = {QStringLiteral("-windowed"),     QStringLiteral("-togglelifebars"),
                                          QStringLiteral("-maxpowermode"), QStringLiteral("-debug"),
                                          QStringLiteral("-nojoy"),        QStringLiteral("-nomusic"),
                                          QStringLiteral("-nosound")};
    QHash<QString, QString> flags;
    QString key;
    int plain = 1;
    bool flagged = false;
    for (const QString& a : arguments) {
        bool number = false;
        a.toDouble(&number);
        if (!key.isEmpty() && (number || !a.startsWith(QLatin1Char('-')))) {
            flags.insert(key, a);
            key.clear();
        } else if (a.startsWith(QLatin1Char('-'))) {
            flagged = true;
            if (boolFlags.contains(a)) {
                flags.insert(a, QStringLiteral("true"));
            } else {
                flags.insert(a, QString());
                key = a;
            }
        } else if (!flagged && plain <= 2) {
            flags.insert(QStringLiteral("-p%1").arg(plain++), a);
        }
    }
    QSet<int> out;
    if (!flags.contains(QStringLiteral("-p1")) || !flags.contains(QStringLiteral("-p2")))
        return out;
    static const QRegularExpression playerFlag(QStringLiteral("^-p(\\d+)$"));
    QMap<int, QString> numbered;
    for (auto it = flags.cbegin(); it != flags.cend(); ++it) {
        if (const QRegularExpressionMatch m = playerFlag.match(it.key()); m.hasMatch())
            numbered.insert(m.captured(1).toInt(), it.value());
    }
    int members[2] = {0, 0};
    for (auto it = numbered.cbegin(); it != numbered.cend(); ++it) {
        const int side = it.key() % 2 != 0 ? 0 : 1;
        const int playerNumber = side + 1 + 2 * members[side]++;
        const QString folder =
            QString(it.value()).replace(QLatin1Char('\\'), QLatin1Char('/')).section(QLatin1Char('/'), 0, 0);
        if (!name.isEmpty() && folder.compare(name, Qt::CaseInsensitive) == 0)
            out.insert(playerNumber - 1);
    }
    return out;
}

void IkemenDebugger::setResolvers(ExternalDebugger::LineResolver lines, ExternalDebugger::StateResolver states)
{
    m_lines = std::move(lines);
    m_states = std::move(states);
}

void IkemenDebugger::reset()
{
    m_snapshot = Snapshot();
    m_hasSnapshot = false;
    m_handledHits = 0;
    m_location.reset();
    m_hits.clear();
    m_dataValues.clear();
}

QList<int> IkemenDebugger::watchedStates() const
{
    QList<int> out;
    if (!m_breakpoints || !m_lines)
        return out;
    for (const Debug::Breakpoint& b : m_breakpoints->breakpoints()) {
        if (!b.enabled || b.type != Debug::BreakpointType::FileLine)
            continue;
        const std::optional<StatePlace> place = m_lines(b.file, b.line);
        // [Statedef -1] to -3 are never entered.
        if (place && place->state >= 0 && !out.contains(place->state))
            out << place->state;
    }
    std::sort(out.begin(), out.end());
    return out;
}

IkemenDebugger::Look IkemenDebugger::look(Snapshot snapshot, bool checkBreakpoints)
{
    Look out;
    const bool hadSnapshot = m_hasSnapshot;
    const int before = m_snapshot.time;
    m_snapshot = std::move(snapshot);
    m_hasSnapshot = true;
    out.newFrame = hadSnapshot && m_snapshot.time >= 0 && m_snapshot.time != before;
    const QList<Debug::Breakpoint> list = m_breakpoints ? m_breakpoints->breakpoints() : QList<Debug::Breakpoint>();
    bool stopped = false;
    std::optional<Location> where;
    if (m_snapshot.hits > m_handledHits) {
        m_handledHits = m_snapshot.hits;
        for (const auto& [id, state] : std::as_const(m_snapshot.entries)) {
            const Player* p = playerById(id);
            for (const Debug::Breakpoint& b : list) {
                if (stopped || !p || !m_lines || !b.enabled || b.type != Debug::BreakpointType::FileLine)
                    continue;
                const std::optional<StatePlace> place = m_lines(b.file, b.line);
                if (place && place->state == state && hit(b, p)) {
                    stopped = true;
                    where = Location{p->id, label(*p), *place};
                }
            }
        }
        out.resume = !stopped;
    }
    const QList<const Player*> mine = projectPlayers();
    const Player* first = !mine.isEmpty()                 ? mine.front()
                          : !m_snapshot.players.isEmpty() ? &m_snapshot.players.front()
                                                          : nullptr;
    for (const Debug::Breakpoint& b : list) {
        if (!b.enabled)
            continue;
        if (b.type == Debug::BreakpointType::Frame) {
            // Seen here a frame or two after the engine ran it.
            if (checkBreakpoints && !stopped && out.newFrame && hit(b, first)) {
                stopped = out.pause = true;
                where = currentLocation();
            }
        } else if (b.type == Debug::BreakpointType::Memory) {
            const QString key = b.address.trimmed();
            const QString value = dataValue(key);
            const bool known = m_dataValues.contains(key);
            const QString previous = m_dataValues.value(key);
            m_dataValues.insert(key, value);
            if (checkBreakpoints && !stopped && known && previous != value && hit(b, first)) {
                stopped = out.pause = true;
                where = currentLocation();
            }
        }
    }
    if (stopped) {
        m_location = where;
        out.hit = true;
        out.resume = false;
    }
    return out;
}

bool IkemenDebugger::hit(const Debug::Breakpoint& breakpoint, const Player* player)
{
    if (!breakpoint.condition.trimmed().isEmpty() && !conditionHolds(breakpoint.condition, player))
        return false;
    const int times = ++m_hits[breakpoint.number];
    if (times <= breakpoint.ignoreCount)
        return false;
    if (breakpoint.oneShot && m_breakpoints)
        m_breakpoints->setEnabled(breakpoint.number, false);
    return true;
}

bool IkemenDebugger::conditionHolds(const QString& condition, const Player* player) const
{
    if (!player)
        return false;
    QString error;
    const Expr expr = Expr::compile(condition, &error);
    if (!error.isEmpty() || expr.isEmpty())
        return false;
    SnapshotContext context(*this, *player);
    return expr.evaluate(context).toBool();
}

const IkemenDebugger::Player* IkemenDebugger::playerById(int id) const
{
    for (const Player& p : m_snapshot.players) {
        if (p.id == id)
            return &p;
    }
    return nullptr;
}

const IkemenDebugger::Player* IkemenDebugger::rootOf(const Player& player) const
{
    if (!player.helper)
        return &player;
    for (const Player& p : m_snapshot.players) {
        if (!p.helper && p.number == player.number)
            return &p;
    }
    return nullptr;
}

QString IkemenDebugger::label(const Player& player) const
{
    if (player.helper)
        return IkemenDebuggerTexts::tr("Helper of P%1 (%2)").arg(player.number).arg(player.id);
    return QStringLiteral("P%1: %2 (%3)").arg(player.number).arg(player.name).arg(player.id);
}

bool IkemenDebugger::isProject(const Player& player) const
{
    bool ok = false;
    const int owner = player.field(QStringLiteral("stateowner")).toInt(&ok);
    return m_projectSlots.contains((ok ? owner : player.number) - 1);
}

QList<const IkemenDebugger::Player*> IkemenDebugger::projectPlayers() const
{
    QList<const Player*> out;
    for (const Player& p : m_snapshot.players) {
        if (isProject(p))
            out << &p;
    }
    return out;
}

std::optional<IkemenDebugger::Location> IkemenDebugger::currentLocation() const
{
    std::optional<Location> first;
    for (const Player* p : projectPlayers()) {
        bool ok = false;
        const int state = p->field(QStringLiteral("stateno")).toInt(&ok);
        if (!ok)
            continue;
        Location here{p->id, label(*p), StatePlace{state, {}, 0}};
        if (m_states) {
            if (const std::optional<StatePlace> place = m_states(state))
                here.place = *place;
        }
        if (!here.place.file.isEmpty())
            return here;
        if (!first)
            first = here;
    }
    return first;
}

Debug::Variable IkemenDebugger::playerVariables(const Player& player) const
{
    const QString path = QString::number(player.id);
    auto row = [&path](const QString& name, const QString& value, const QString& type) {
        return Debug::Variable{
            path + QLatin1Char('.') + name, name, value.isEmpty() ? notAvailable() : value, type, {}};
    };
    Debug::Variable v{path, label(player), QString(), QString(), {}};
    v.children << row(QStringLiteral("id"), QString::number(player.id), QStringLiteral("int"))
               << row(QStringLiteral("player"), QString::number(player.number), QStringLiteral("int"));
    if (player.helper)
        v.children << row(QStringLiteral("parent"), player.parent ? QString::number(*player.parent) : QString(),
                          QStringLiteral("int"));
    for (const Row& r : kRows)
        v.children << row(QLatin1String(r.name), player.field(QLatin1String(r.key)), QLatin1String(r.type));
    for (const Row& array : kArrays) {
        const QString name = QLatin1String(array.name);
        const QStringList values = player.arrays.value(QLatin1String(array.key));
        Debug::Variable group{path + QLatin1Char('.') + name, name, QString(), QString(), {}};
        for (qsizetype i = 0; i < values.size(); ++i) {
            const QString item = QStringLiteral("%1(%2)").arg(name).arg(i);
            group.children << Debug::Variable{
                path + QLatin1Char('.') + item, item, values[i], QLatin1String(array.type), {}};
        }
        v.children << group;
    }
    return v;
}

QList<Debug::Variable> IkemenDebugger::variables() const
{
    Debug::Variable game{QStringLiteral("game"), QStringLiteral("Game"), QString(), QString(), {}};
    auto row = [&game](const QString& name, const QString& value) {
        game.children << Debug::Variable{QStringLiteral("game.") + name, name, value, QStringLiteral("int"), {}};
    };
    const bool known = m_hasSnapshot && m_snapshot.time >= 0;
    row(QStringLiteral("time"), known ? QString::number(m_snapshot.time) : notAvailable());
    row(QStringLiteral("pause"), m_hasSnapshot ? QString::number(m_snapshot.paused ? 1 : 0) : notAvailable());
    row(QStringLiteral("round state"), known ? QString::number(m_snapshot.roundState) : notAvailable());
    row(QStringLiteral("round no"), known ? QString::number(m_snapshot.roundNo) : notAvailable());
    QList<Debug::Variable> out{game};
    for (const Player& p : m_snapshot.players)
        out << playerVariables(p);
    return out;
}

std::optional<Debug::Variable> IkemenDebugger::variable(const QString& path) const
{
    const QString top = path.section(QLatin1Char('.'), 0, 0);
    QList<Debug::Variable> candidates;
    if (top == QLatin1String("game")) {
        candidates << variables().front();
    } else {
        bool number = false;
        const int id = top.toInt(&number);
        if (const Player* p = number ? playerById(id) : nullptr)
            candidates << playerVariables(*p);
    }
    if (const Debug::Variable* found = findVariable(candidates, path))
        return *found;
    return std::nullopt;
}

QString IkemenDebugger::dataValue(const QString& path) const
{
    const std::optional<Debug::Variable> v = variable(path);
    return v ? v->value : QString();
}

QList<Debug::StackFrame> IkemenDebugger::stack() const
{
    QList<const Player*> list = projectPlayers();
    if (m_location) {
        for (qsizetype i = 0; i < list.size(); ++i) {
            if (list[i]->id == m_location->playerId) {
                list.move(i, 0);
                break;
            }
        }
    }
    QList<Debug::StackFrame> out;
    for (const Player* p : list) {
        bool ok = false;
        const int state = p->field(QStringLiteral("stateno")).toInt(&ok);
        if (!ok)
            continue;
        StatePlace place{state, {}, 0};
        if (m_states) {
            if (const std::optional<StatePlace> found = m_states(state))
                place = *found;
        }
        out << Debug::StackFrame{QStringLiteral("%1: [Statedef %2]").arg(label(*p)).arg(state), place.file, place.line};
    }
    return out;
}

} // namespace OFS::Mugen
