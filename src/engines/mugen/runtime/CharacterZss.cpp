#include "engines/mugen/runtime/Character.h"

#include <climits>

namespace OFS::Mugen::Runtime {

namespace {

// Ikemen GO stops a loop after this many rounds.
constexpr int ZssMaxLoop = 2500;
constexpr int ZssMaxCalls = 64;
// Statements in one run of a state, its new states and its calls.
constexpr int ZssMaxSteps = 200000;

// Like Ikemen GO's local variables, these read the same through a redirection ("parent, var($i)").
thread_local std::vector<Value>* t_locals = nullptr;
thread_local int t_calls = 0;
thread_local int t_runs = 0;
thread_local int t_steps = 0;

void note(QStringList& messages, const QString& message)
{
    if (!messages.contains(message))
        messages << message;
}

class LocalFrame
{
public:
    explicit LocalFrame(std::vector<Value>& frame)
        : m_saved(t_locals)
    {
        t_locals = &frame;
    }
    ~LocalFrame() { t_locals = m_saved; }
    LocalFrame(const LocalFrame&) = delete;
    LocalFrame& operator=(const LocalFrame&) = delete;

private:
    std::vector<Value>* m_saved;
};

bool inRange(int value, int last, int step)
{
    if (step > 0)
        return value <= last;
    if (step < 0)
        return value >= last;
    return true;
}

} // namespace

Value Character::local(int index)
{
    if (!t_locals || index < 0 || std::size_t(index) >= t_locals->size())
        return Value::undefined();
    return (*t_locals)[std::size_t(index)];
}

Value Character::assignLocal(int index, const Value& value)
{
    if (t_locals && index >= 0 && std::size_t(index) < t_locals->size())
        (*t_locals)[std::size_t(index)] = value;
    return value;
}

bool Character::runZss(const StateDef& def, std::vector<int>& counters)
{
    if (t_runs++ == 0)
        t_steps = 0;
    std::vector<Value> frame(std::size_t(def.zssVariables), Value::integer(0));
    LocalFrame scope(frame);
    const ZssFlow flow = runZssBlock(*def.zss, &counters, false);
    --t_runs;
    return flow == ZssFlow::ChangedState;
}

Character::ZssFlow Character::runZssBlock(const ZssBlock& block, std::vector<int>* counters, bool inHitPause)
{
    const bool paused = m_hitPauseTime > 0;
    for (const ZssStatement& s : block) {
        // In a hit pause only blocks that ignore it are entered, and only their own statements run.
        if (paused && s.kind != ZssStatement::Kind::Block && !inHitPause)
            continue;
        const ZssFlow flow = runZssStatement(s, counters);
        if (flow != ZssFlow::Next)
            return flow;
    }
    return ZssFlow::Next;
}

Character::ZssFlow Character::runZssStatement(const ZssStatement& s, std::vector<int>* counters)
{
    if (++t_steps > ZssMaxSteps) {
        note(m_messages, QStringLiteral("state %1 stopped after %2 statements").arg(m_runningState).arg(ZssMaxSteps));
        return ZssFlow::Stopped;
    }
    if (m_match && s.controller && s.kind != ZssStatement::Kind::Block)
        m_match->observeLine(*this, *s.controller, s.controller->line);
    switch (s.kind) {
    case ZssStatement::Kind::Block:
        return runZssBlockStatement(s, counters);
    case ZssStatement::Kind::Controller:
        return execute(*s.controller) ? ZssFlow::ChangedState : ZssFlow::Next;
    case ZssStatement::Kind::Let:
        for (std::size_t i = 0; i < s.variables.size() && i < s.values.size(); ++i) {
            const Value value = s.values[i].evaluate(*this);
            if (s.variables[i] >= 0)
                assignLocal(s.variables[i], value);
        }
        return ZssFlow::Next;
    case ZssStatement::Kind::Expression:
        s.expression.evaluate(*this);
        return ZssFlow::Next;
    case ZssStatement::Kind::Call:
        return callZss(s);
    case ZssStatement::Kind::Break:
        return ZssFlow::Break;
    case ZssStatement::Kind::Continue:
        return ZssFlow::Continue;
    }
    return ZssFlow::Next;
}

Character::ZssFlow Character::runZssBlockStatement(const ZssStatement& s, std::vector<int>* counters)
{
    if (m_hitPauseTime > 0 && !s.runsInHitPause)
        return ZssFlow::Next;
    int* counter = counters && s.persistentIndex >= 0 && std::size_t(s.persistentIndex) < counters->size()
                       ? &(*counters)[std::size_t(s.persistentIndex)]
                       : nullptr;
    if (counter) {
        if (*counter != INT_MAX)
            --*counter;
        if (*counter > 0)
            return ZssFlow::Next;
    }
    auto holds = [this, &s] {
        if (m_match && s.controller)
            m_match->observeLine(*this, *s.controller, s.controller->line);
        return s.condition.evaluate(*this).toBool();
    };
    if (s.loop == ZssStatement::Loop::None) {
        if (s.conditional && !holds())
            return s.otherwise ? runZssStatement(*s.otherwise, counters) : ZssFlow::Next;
        const ZssFlow flow = runZssBlock(s.body, counters, s.statementsInHitPause);
        // A new state replaced the counters. A break or continue of the loop around still ran this block.
        if (flow == ZssFlow::ChangedState || flow == ZssFlow::Stopped)
            return flow;
        if (flow != ZssFlow::Next) {
            if (counter)
                *counter = s.persistent;
            return flow;
        }
    } else {
        int value = 0;
        int last = 0;
        int step = 1;
        const bool isFor = s.loop == ZssStatement::Loop::For;
        if (isFor) {
            value = s.forValues[0].evaluate(*this).toInt();
            if (s.forVariable >= 0)
                assignLocal(s.forVariable, Value::integer(value));
            last = s.forValues[1].evaluate(*this).toInt();
            step = s.forValues[2].evaluate(*this).toInt();
            if (!inRange(value, last, step))
                return ZssFlow::Next;
        }
        for (int rounds = 0;;) {
            bool stop = !isFor && s.conditional && !holds();
            if (!stop) {
                const ZssFlow flow = runZssBlock(s.body, counters, s.statementsInHitPause);
                if (flow == ZssFlow::ChangedState || flow == ZssFlow::Stopped)
                    return flow;
                stop = flow == ZssFlow::Break;
            }
            if (isFor) {
                // The body may change the variable, and the next round counts on from there.
                value = (s.forVariable >= 0 ? local(s.forVariable).toInt() : value) + step;
                if (!inRange(value, last, step))
                    stop = true;
                else if (!stop && s.forVariable >= 0)
                    assignLocal(s.forVariable, Value::integer(value));
            }
            if (stop)
                break;
            if (++rounds >= ZssMaxLoop) {
                note(m_messages, QStringLiteral("loop stopped after %1 rounds").arg(rounds));
                break;
            }
        }
    }
    if (counter)
        *counter = s.persistent;
    return ZssFlow::Next;
}

Character::ZssFlow Character::callZss(const ZssStatement& s)
{
    const ZssFunction* f = runningStateData().function(s.function);
    if (!f) {
        note(m_messages, QStringLiteral("called undefined function: %1").arg(s.function));
        return ZssFlow::Next;
    }
    if (int(s.values.size()) != f->arguments) {
        note(m_messages, QStringLiteral("function %1 expected %2 arguments but got %3")
                             .arg(s.function)
                             .arg(f->arguments)
                             .arg(s.values.size()));
        return ZssFlow::Next;
    }
    if (!s.variables.empty() && int(s.variables.size()) != f->returns) {
        note(m_messages, QStringLiteral("function %1 expected %2 returns but got %3")
                             .arg(s.function)
                             .arg(f->returns)
                             .arg(s.variables.size()));
        return ZssFlow::Next;
    }
    if (t_calls >= ZssMaxCalls) {
        note(m_messages, QStringLiteral("function %1 called itself too many times").arg(s.function));
        return ZssFlow::Next;
    }
    std::vector<Value> frame(std::size_t(f->variables), Value::integer(0));
    for (std::size_t i = 0; i < s.values.size(); ++i)
        frame[i] = s.values[i].evaluate(*this);
    std::vector<Value>* caller = t_locals;
    ZssFlow ended = ZssFlow::Next;
    {
        LocalFrame scope(frame);
        ++t_calls;
        for (const ZssStatement& statement : f->body) {
            const ZssFlow flow = runZssStatement(statement, nullptr);
            if (flow == ZssFlow::ChangedState || flow == ZssFlow::Stopped) {
                ended = flow;
                break;
            }
        }
        --t_calls;
    }
    if (ended != ZssFlow::Next)
        return ended;
    if (caller) {
        for (std::size_t i = 0; i < s.variables.size(); ++i) {
            const int to = s.variables[i];
            if (to >= 0 && std::size_t(to) < caller->size())
                (*caller)[std::size_t(to)] = frame[std::size_t(f->arguments) + i];
        }
    }
    return ZssFlow::Next;
}

Value Character::assignMap(const QString& name, const Value& value)
{
    m_maps[name] = value.toFloat();
    return value;
}

} // namespace OFS::Mugen::Runtime
