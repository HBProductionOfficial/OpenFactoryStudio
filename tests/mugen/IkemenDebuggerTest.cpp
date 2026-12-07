#include "engines/mugen/debugger/IkemenDebugger.h"
#include "core/debug/Breakpoints.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <lua.hpp>

using namespace OFS;
using namespace OFS::Mugen;

namespace {

// frame() runs one frame the way Ikemen GO does: the game moves on unless paused, then the "loop" hooks run.
const char* const kFakeIkemen = R"lua(
game = {time = 0, paused = false, running = true}
chars = {
    [1] = {
        {number = 1, id = 56, name = 'Test Fighter', state = 0, prev = 0, time = 0, life = 1000, vars = {[3] = 5}},
        {number = 1, id = 57, name = 'Test Fighter', state = 1000, prev = 0, time = 0, parent = 56},
    },
    [2] = {{number = 2, id = 58, name = 'Kung Fu Man', state = 0, prev = 0, time = 0, life = 1000}},
}
local selected = chars[1][1]
local function all()
    local out = {}
    for n = 1, 12 do
        for _, c in ipairs(chars[n] or {}) do out[#out + 1] = c end
    end
    return out
end
function getCommandLineValue(key) if key == '-ofsdebug' then return FOLDER end end
hook = {lists = {}}
function hook.add(list, name, f) hook.lists[list] = hook.lists[list] or {}; hook.lists[list][name] = f end
function hook.run(list) for _, f in pairs(hook.lists[list] or {}) do f() end end
function gameRunning() return game.running end
function paused() return game.paused end
function togglePause(on) if on == nil then game.paused = not game.paused else game.paused = on end end
function gameTime() return game.time end
function roundState() return 2 end
function roundNo() return 1 end
function player(n)
    local c = chars[n] and chars[n][1]
    if c then selected = c return true end
    return false
end
function numHelper() return #chars[selected.number] - 1 end
function helper(id, index)
    local c = chars[selected.number][index + 2]
    if c then selected = c return true end
    return false
end
function playerId(n)
    for _, c in ipairs(all()) do if c.id == n then selected = c return true end end
    return false
end
function parent()
    parentCalls = (parentCalls or 0) + 1
    return selected.parent ~= nil and playerId(selected.parent)
end
function id() return selected.id end
function name() return selected.name end
local function value(key, default)
    return function()
        local v = selected[key]
        if v == nil then return default end
        return v
    end
end
life, lifeMax, power, powerMax = value('life', 1000), value('lifemax', 1000), value('power', 0), value('powermax', 3000)
posX, posY, posZ, velX, velY, velZ = value('x', 0), value('y', 0), value('z', 0), value('vx', 0), value('vy', 0), value('vz', 0)
facing, stateNo, prevStateNo, time = value('facing', 1), value('state', 0), value('prev', 0), value('time', 0)
stateType, moveType, physics = value('statetype', 'S'), value('movetype', 'I'), value('physics', 'S')
ctrl, alive, palNo, anim, animTime = value('ctrl', true), value('alive', true), value('palno', 1), value('anim', 0), value('animtime', -1)
teamSide, hitPauseTime = function() return selected.number % 2 == 1 and 1 or 2 end, value('hitpause', 0)
moveContact, moveHit, moveGuarded = value('contact', 0), value('movehit', 0), value('guarded', 0)
function animElemNo(offset) return 1 end
function getStateOwnerPlayerNo() return selected.number end
function var(i) return (selected.vars or {})[i] or 0 end
function fvar(i) return 0.5 end
function sysVar(i) return 0 end
function sysFvar(i) return 0 end

function frame()
    if not game.paused then
        game.time = game.time + 1
        for _, c in ipairs(all()) do c.time = c.time + 1 end
    end
    hook.run('loop')
end
-- The character changes state in the next frame.
function enter(id, state)
    for _, c in ipairs(all()) do
        if c.id == id then c.prev, c.state, c.time = c.state, state, 0 end
    end
end
)lua";

const char* const kStates = "[Statedef 0]\ntype = S\n[State 0, 1]\ntype = Null\ntrigger1 = 1\n"
                            "\n[Statedef 200]\ntype = S\n[State 200, 1]\ntype = Null\ntrigger1 = 1\n";
const char* const kFile = "C:/chars/fighter/fighter.cns";

class FakeIkemen
{
public:
    explicit FakeIkemen(const QString& folder)
        : m_folder(folder)
    {
        luaL_openlibs(m_lua);
        lua_pushstring(m_lua, folder.toUtf8().constData());
        lua_setglobal(m_lua, "FOLDER");
        run(kFakeIkemen);
    }
    ~FakeIkemen() { lua_close(m_lua); }
    FakeIkemen(const FakeIkemen&) = delete;
    FakeIkemen& operator=(const FakeIkemen&) = delete;

    bool run(const QByteArray& code)
    {
        if (luaL_dostring(m_lua, code.constData()) == LUA_OK)
            return true;
        qWarning("%s", lua_tostring(m_lua, -1));
        lua_pop(m_lua, 1);
        return false;
    }
    bool loadMod()
    {
        QFile mod(QStringLiteral(OFS_SOURCE_DATA_DIR "/engines/mugen/ikemen-debug.lua"));
        return mod.open(QIODevice::ReadOnly) && run(mod.readAll());
    }
    bool frame(int count = 1)
    {
        for (int i = 0; i < count; ++i) {
            if (!run("frame()"))
                return false;
        }
        return true;
    }
    bool send(const IkemenDebugger::Commands& commands)
    {
        QFile file(m_folder + QStringLiteral("/commands.txt"));
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(IkemenDebugger::text(commands)) > 0;
    }
    QByteArray rawReport() const
    {
        QFile file(m_folder + QStringLiteral("/state.txt"));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    IkemenDebugger::Snapshot report() const
    {
        return IkemenDebugger::parse(rawReport()).value_or(IkemenDebugger::Snapshot());
    }
    bool gamePaused()
    {
        lua_getglobal(m_lua, "game");
        lua_getfield(m_lua, -1, "paused");
        const bool paused = lua_toboolean(m_lua, -1);
        lua_pop(m_lua, 2);
        return paused;
    }

private:
    QString m_folder;
    lua_State* m_lua = luaL_newstate();
};

struct Session
{
    Debug::BreakpointList breakpoints;
    IkemenDebugger debugger;

    Session()
    {
        const QList<StatePlace> places = statedefs(QString::fromLatin1(kStates));
        debugger.setBreakpoints(&breakpoints);
        debugger.setProjectSlots({0});
        debugger.setResolvers(
            [places](const QString& file, int line) {
                std::optional<StatePlace> place = stateOfLine(places, line);
                if (place)
                    place->file = file;
                return place;
            },
            [places](int state) -> std::optional<StatePlace> {
                for (const StatePlace& p : places) {
                    if (p.state == state)
                        return StatePlace{state, QString::fromLatin1(kFile), p.line};
                }
                return std::nullopt;
            });
    }
};

// A report of P1 (56) with a helper (57) and P2 (58).
QByteArray report(int time, int p1State, int hits = 0, int hitState = 0, int life = 1000, int var3 = 5)
{
    QByteArray out = "report 7\nack 0\ntime " + QByteArray::number(time) + "\nround 2 1\nhit " +
                     QByteArray::number(hits) + (hits > 0 ? " 56:" + QByteArray::number(hitState) : QByteArray()) +
                     "\npaused " + QByteArray::number(hits > 0 ? 1 : 0) + "\n";
    auto player = [&out](const char* head, int state, int playerLife, int v3) {
        out += head;
        out += "\nlife " + QByteArray::number(playerLife) + "\nstateno " + QByteArray::number(state) +
               "\nstatetype S\nmovetype I\ntime 3\npalno 2\nposx 1.5\nposy 0\nvelx 2\n";
        out += "var 0 0 0 " + QByteArray::number(v3) + " 0\nfvar 0.5 0\n";
    };
    player("player 1 0 56 - Test Fighter", p1State, life, var3);
    player("player 1 1 57 56 Test Fighter", 1000, 1000, 0);
    player("player 2 0 58 - Kung Fu Man", 0, 1000, 0);
    return out + "end 7\n";
}

IkemenDebugger::Snapshot snapshot(const QByteArray& text)
{
    return IkemenDebugger::parse(text).value_or(IkemenDebugger::Snapshot());
}

} // namespace

class IkemenDebuggerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void reportText()
    {
        const std::optional<IkemenDebugger::Snapshot> s = IkemenDebugger::parse(report(12, 200, 1, 200));
        QVERIFY(s);
        QCOMPARE(s->time, 12);
        QCOMPARE(s->ack, 0);
        QVERIFY(s->paused);
        QCOMPARE(s->roundState, 2);
        QCOMPARE(s->hits, 1);
        QCOMPARE(s->entries, (QList<std::pair<int, int>>{{56, 200}}));
        QCOMPARE(s->players.size(), 3);
        const IkemenDebugger::Player& p1 = s->players[0];
        QCOMPARE(p1.name, QStringLiteral("Test Fighter"));
        QVERIFY(!p1.helper);
        QVERIFY(!p1.parent);
        QCOMPARE(p1.field("stateno"), QStringLiteral("200"));
        QCOMPARE(p1.arrays.value("var").value(3), QStringLiteral("5"));
        QVERIFY(s->players[1].helper);
        QCOMPARE(s->players[1].parent, std::optional<int>(56));
        QCOMPARE(s->players[2].name, QStringLiteral("Kung Fu Man"));
        // A report read while the mod writes it, cut short or with the end of the next one.
        QVERIFY(!IkemenDebugger::parse(report(12, 200).chopped(5)));
        QVERIFY(!IkemenDebugger::parse(report(12, 200).replace("end 7", "end 8")));
        QVERIFY(!IkemenDebugger::parse("ack 0\nend 7\n"));
        QCOMPARE(snapshot("report 4\nerror attempt to call a nil value\nend 4\n").error,
                 QStringLiteral("attempt to call a nil value"));
        QCOMPARE(snapshot("report 1\nhit 3 57:200 56:210\nend 1\n").entries,
                 (QList<std::pair<int, int>>{{57, 200}, {56, 210}}));
    }

    void commandText()
    {
        IkemenDebugger::Commands c;
        c.seq = 3;
        c.pause = true;
        c.steps = 2;
        c.watch = {0, 200};
        c.players = {1};
        c.write = 9;
        c.hits = 4;
        QCOMPARE(IkemenDebugger::text(c),
                 QByteArray("write 9\nseq 3\npause 1\nsteps 2\nhits 4\nwatch 0 200\nplayers 1\nend 9\n"));
        QCOMPARE(IkemenDebugger::text({}),
                 QByteArray("write 0\nseq 0\npause 0\nsteps 0\nhits 0\nwatch\nplayers\nend 0\n"));
    }

    void playerSlots()
    {
        QCOMPARE(IkemenDebugger::playerSlots({"-p1", "ofs_0", "-p2", "kfm"}, "ofs_0"), QSet<int>{0});
        QCOMPARE(IkemenDebugger::playerSlots({"kfm", "ofs_0"}, "ofs_0"), QSet<int>{1});
        QCOMPARE(IkemenDebugger::playerSlots({"kfm", "ofs_0", "-p3", "ofs_0"}, "ofs_0"), (QSet<int>{1, 2}));
        QCOMPARE(IkemenDebugger::playerSlots({"-p1", "x", "-p5", "ofs_0", "-p2", "y"}, "ofs_0"), QSet<int>{2});
        QCOMPARE(IkemenDebugger::playerSlots({"-p1", "ofs_0/ofs_0.def", "-p2", "kfm", "-p1.ai", "8"}, "ofs_0"),
                 QSet<int>{0});
        QCOMPARE(IkemenDebugger::playerSlots({"-p2", "ofs_0", "-s", "stage0", "-p1", "kfm"}, "ofs_0"), QSet<int>{1});
        // No quick match: a plain word after a flag is not a player, and -p1 needs -p2.
        QVERIFY(IkemenDebugger::playerSlots({"-windowed", "ofs_0", "kfm"}, "ofs_0").isEmpty());
        QVERIFY(IkemenDebugger::playerSlots({"-p1", "ofs_0"}, "ofs_0").isEmpty());
    }

    void everyEntryIsChecked()
    {
        // P1 and its helper came into 200 on the same frame. The condition holds for the helper only.
        Session s;
        s.breakpoints.toggle(kFile, 9);
        Debug::Breakpoint b = s.breakpoints.breakpoints().front();
        b.condition = QStringLiteral("ishelper");
        s.breakpoints.update(b);
        QByteArray text = report(4, 200);
        text.replace("hit 0", "hit 1 56:200 57:200");
        QVERIFY(s.debugger.look(snapshot(text), true).hit);
        QCOMPARE(s.debugger.location()->playerId, 57);
        // Another player in the project's own custom state counts as the project's.
        IkemenDebugger::Player p2 = snapshot(report(4, 200)).players.value(2);
        QVERIFY(!s.debugger.isProject(p2));
        p2.fields << std::pair{QStringLiteral("stateowner"), QStringLiteral("1")};
        QVERIFY(s.debugger.isProject(p2));
    }

    void watchedStates()
    {
        Session s;
        QVERIFY(s.debugger.watchedStates().isEmpty());
        s.breakpoints.toggle(kFile, 9);
        s.breakpoints.toggle(kFile, 3);
        s.breakpoints.toggle(kFile, 10);
        QCOMPARE(s.debugger.watchedStates(), (QList<int>{0, 200}));
        s.breakpoints.removeAll();
        Debug::Breakpoint frame;
        frame.type = Debug::BreakpointType::Frame;
        s.breakpoints.add(frame);
        QVERIFY(s.debugger.watchedStates().isEmpty());
    }

    void modStops()
    {
        Session s;
        s.breakpoints.toggle(kFile, 9);
        QVERIFY(!s.debugger.look(snapshot(report(1, 0)), true).hit);
        IkemenDebugger::Look look = s.debugger.look(snapshot(report(2, 200, 1, 200)), true);
        QVERIFY(look.hit);
        QVERIFY(!look.pause);
        QCOMPARE(s.debugger.location()->place.line, 7);
        QCOMPARE(s.debugger.location()->playerName, QStringLiteral("P1: Test Fighter (56)"));
        // The same stop is only counted once.
        QVERIFY(!s.debugger.look(snapshot(report(2, 200, 1, 200)), true).hit);

        Debug::Breakpoint b = s.breakpoints.breakpoints().front();
        b.condition = QStringLiteral("var(3) = 5 && life > 500 && statetype = S && pos x = 1.5");
        s.breakpoints.update(b);
        QVERIFY(s.debugger.look(snapshot(report(3, 200, 2, 200)), true).hit);
        look = s.debugger.look(snapshot(report(4, 200, 3, 200, 400)), true);
        QVERIFY(!look.hit);
        QVERIFY(look.resume);
        b.condition = QStringLiteral("playerid(58), name = \"Kung Fu Man\" || playerid(58), palno = 2");
        s.breakpoints.update(b);
        QVERIFY(s.debugger.look(snapshot(report(5, 200, 4, 200)), true).hit);
        b.condition.clear();
        b.oneShot = true;
        s.breakpoints.update(b);
        QVERIFY(s.debugger.look(snapshot(report(6, 200, 5, 200)), true).hit);
        QVERIFY(!s.breakpoints.breakpoints().front().enabled);
        // A stop in a state no breakpoint holds any more lets the game go on.
        QVERIFY(s.debugger.look(snapshot(report(7, 200, 6, 200)), true).resume);

        Session other;
        Debug::Breakpoint ignored;
        ignored.file = QString::fromLatin1(kFile);
        ignored.line = 9;
        ignored.ignoreCount = 1;
        other.breakpoints.add(ignored);
        QVERIFY(other.debugger.look(snapshot(report(1, 200, 1, 200)), true).resume);
        QVERIFY(other.debugger.look(snapshot(report(2, 200, 2, 200)), true).hit);
    }

    void frameAndDataBreakpoints()
    {
        Session s;
        Debug::Breakpoint frame;
        frame.type = Debug::BreakpointType::Frame;
        frame.ignoreCount = 1;
        const int number = s.breakpoints.add(frame);
        QVERIFY(!s.debugger.look(snapshot(report(1, 0)), true).hit);
        QVERIFY(!s.debugger.look(snapshot(report(2, 0)), true).hit);
        IkemenDebugger::Look look = s.debugger.look(snapshot(report(3, 0)), true);
        QVERIFY(look.hit);
        QVERIFY(look.pause);
        QCOMPARE(s.debugger.location()->place.line, 1);
        // Interrupted, nothing more is checked.
        QVERIFY(!s.debugger.look(snapshot(report(4, 0)), false).hit);
        s.breakpoints.remove(number);

        Debug::Breakpoint life;
        life.type = Debug::BreakpointType::Memory;
        life.address = QStringLiteral("56.life");
        s.breakpoints.add(life);
        QVERIFY(!s.debugger.look(snapshot(report(5, 0)), true).hit);
        QVERIFY(!s.debugger.look(snapshot(report(6, 0)), true).hit);
        look = s.debugger.look(snapshot(report(7, 0, 0, 0, 950)), true);
        QVERIFY(look.hit);
        QVERIFY(look.pause);
        QVERIFY(!s.debugger.look(snapshot(report(8, 0, 0, 0, 950)), true).hit);
    }

    void variablesAndStack()
    {
        Session s;
        s.debugger.look(snapshot(report(12, 200)), true);
        const QList<Debug::Variable> list = s.debugger.variables();
        QCOMPARE(list.size(), 4);
        QCOMPARE(list[0].name, QStringLiteral("Game"));
        QCOMPARE(list[1].name, QStringLiteral("P1: Test Fighter (56)"));
        QCOMPARE(list[2].name, QStringLiteral("Helper of P1 (57)"));
        QCOMPARE(list[3].name, QStringLiteral("P2: Kung Fu Man (58)"));
        QCOMPARE(s.debugger.variable("game.time")->value, QStringLiteral("12"));
        QCOMPARE(s.debugger.variable("56.stateno")->value, QStringLiteral("200"));
        QCOMPARE(s.debugger.variable("56.var(3)")->value, QStringLiteral("5"));
        QCOMPARE(s.debugger.variable("56.fvar(0)")->type, QStringLiteral("float"));
        QCOMPARE(s.debugger.variable("57.parent")->value, QStringLiteral("56"));
        QCOMPARE(s.debugger.variable("56.power")->value, QStringLiteral("N/A"));
        QVERIFY(!s.debugger.variable("59.life"));
        const QList<Debug::StackFrame> stack = s.debugger.stack();
        QCOMPARE(stack.size(), 2);
        QCOMPARE(stack[0].function, QStringLiteral("P1: Test Fighter (56): [Statedef 200]"));
        QCOMPARE(stack[0].line, 7);
        QCOMPARE(stack[1].function, QStringLiteral("Helper of P1 (57): [Statedef 1000]"));
        QCOMPARE(stack[1].file, QString());
        QCOMPARE(s.debugger.currentLocation()->place.line, 7);
        s.debugger.reset();
        QCOMPARE(s.debugger.variables().size(), 1);
        QCOMPARE(s.debugger.variable("game.time")->value, QStringLiteral("N/A"));
    }

    void modParentsAndPauseMenu()
    {
        QTemporaryDir folder;
        FakeIkemen engine(folder.path());
        IkemenDebugger::Commands commands;
        commands.players = {1};
        QVERIFY(engine.send(commands));
        QVERIFY(engine.run("main = {pauseMenu = true}"));
        QVERIFY(engine.loadMod());
        QVERIFY(engine.run("assert(main.pauseMenu == false)"));
        QVERIFY(engine.frame(3));
        QCOMPARE(engine.report().players[1].parent, std::optional<int>(56));
        QVERIFY(engine.run("assert(parentCalls == 1, 'asked ' .. tostring(parentCalls) .. ' times')"));
        QVERIFY(engine.run("main.pauseMenu = true hook.run('main.f_default') assert(main.pauseMenu == false)"));
    }

    void modReportsAndStops()
    {
        QTemporaryDir folder;
        FakeIkemen engine(folder.path());
        IkemenDebugger::Commands commands;
        commands.watch = {200};
        commands.players = {1};
        QVERIFY(engine.send(commands));
        QVERIFY(engine.loadMod());
        QVERIFY(engine.frame());
        IkemenDebugger::Snapshot s = engine.report();
        QCOMPARE(s.error, QString());
        QCOMPARE(s.time, 1);
        QVERIFY(!s.paused);
        QCOMPARE(s.players.size(), 3);
        QCOMPARE(s.players[0].name, QStringLiteral("Test Fighter"));
        QCOMPARE(s.players[1].parent, std::optional<int>(56));
        QCOMPARE(s.players[0].field("ctrl"), QStringLiteral("1"));
        QCOMPARE(s.players[0].field("team"), QStringLiteral("1"));
        QCOMPARE(s.players[0].arrays.value("var").size(), 60);
        QCOMPARE(s.players[0].arrays.value("var").value(3), QStringLiteral("5"));
        QCOMPARE(s.players[2].field("team"), QStringLiteral("2"));

        // P2 is not the project's character.
        QVERIFY(engine.run("enter(58, 200)"));
        QVERIFY(engine.frame());
        QCOMPARE(engine.report().hits, 0);
        QVERIFY(!engine.gamePaused());
        QVERIFY(engine.run("enter(56, 200)"));
        QVERIFY(engine.frame());
        s = engine.report();
        QCOMPARE(s.hits, 1);
        QCOMPARE(s.entries, (QList<std::pair<int, int>>{{56, 200}}));
        QCOMPARE(s.players[0].field("time"), QStringLiteral("0"));
        QVERIFY(s.paused);
        QVERIFY(engine.gamePaused());
        QVERIFY(engine.frame(3));
        QCOMPARE(engine.report().time, 3);

        commands.steps = 2;
        QVERIFY(engine.send(commands));
        QVERIFY(engine.frame(10));
        s = engine.report();
        QCOMPARE(s.time, 5);
        QVERIFY(s.paused);
        // Going on waits until OFS has seen the stop.
        commands.seq = 1;
        QVERIFY(engine.send(commands));
        QVERIFY(engine.frame(2));
        QVERIFY(engine.gamePaused());
        commands.hits = 1;
        QVERIFY(engine.send(commands));
        QVERIFY(engine.frame(2));
        QVERIFY(!engine.gamePaused());
        QCOMPARE(engine.report().time, 6);
        QCOMPARE(engine.report().ack, 1);

        QVERIFY(engine.run("enter(57, 200)"));
        QVERIFY(engine.frame());
        QCOMPARE(engine.report().hits, 2);
        QCOMPARE(engine.report().entries.value(0).first, 57);
        commands.seq = 2;
        commands.hits = 2;
        QVERIFY(engine.send(commands));
        QVERIFY(engine.frame(2));
        commands.seq = 3;
        commands.pause = true;
        QVERIFY(engine.send(commands));
        QVERIFY(engine.frame(3));
        QVERIFY(engine.gamePaused());
        QVERIFY(engine.report().paused);

        // While paused the mod keeps the players it read last.
        QVERIFY(engine.run("stateNo = nil"));
        QVERIFY(engine.frame());
        QCOMPARE(engine.report().error, QString());
        QVERIFY(engine.run("game.paused = false"));
        QVERIFY(engine.frame());
        QVERIFY(engine.report().error.contains(QLatin1String("stateNo")) ||
                engine.report().error.contains(QLatin1String("nil")));
    }

    void modStepsIntoStops()
    {
        // Two characters come in on one frame, and a single frame that stops drops the frames queued after it.
        QTemporaryDir folder;
        FakeIkemen engine(folder.path());
        IkemenDebugger::Commands commands;
        commands.watch = {200};
        commands.players = {1};
        commands.pause = true;
        QVERIFY(engine.send(commands));
        QVERIFY(engine.loadMod());
        QVERIFY(engine.frame(2));
        QVERIFY(engine.gamePaused());
        const int start = engine.report().time;
        QVERIFY(engine.run("enter(56, 200) enter(57, 200)"));
        commands.steps = 3;
        QVERIFY(engine.send(commands));
        QVERIFY(engine.frame(10));
        IkemenDebugger::Snapshot s = engine.report();
        QCOMPARE(s.hits, 1);
        QCOMPARE(s.entries, (QList<std::pair<int, int>>{{56, 200}, {57, 200}}));
        QCOMPARE(s.time, start + 1);
        QVERIFY(s.paused);
        commands.steps = 4;
        commands.hits = 1;
        QVERIFY(engine.send(commands));
        QVERIFY(engine.frame(10));
        QCOMPARE(engine.report().time, start + 2);
        QVERIFY(engine.gamePaused());
    }

    void modWaitsForTheFlag()
    {
        QTemporaryDir folder;
        FakeIkemen engine(folder.path());
        QVERIFY(engine.run("FOLDER = nil"));
        QVERIFY(engine.loadMod());
        QVERIFY(engine.run("assert(hook.lists.loop == nil)"));
        QVERIFY(engine.frame());
        QVERIFY(engine.rawReport().isEmpty());
    }
};

QTEST_GUILESS_MAIN(IkemenDebuggerTest)
#include "IkemenDebuggerTest.moc"
