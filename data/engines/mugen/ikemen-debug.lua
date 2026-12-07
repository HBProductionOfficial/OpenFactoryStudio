-- Open Factory Studio puts it in external/mods for Debug > Start on Engine and removes it when the engine closes.
-- state.txt and commands.txt start and end with the same number, so a file read while it is being written is skipped.

if type(hook) ~= 'table' or type(getCommandLineValue) ~= 'function' then
    return
end
local folder = getCommandLineValue('-ofsdebug')
if folder == nil or folder == '' or folder == 'true' then
    return
end

local statePath = folder .. '/state.txt'
local commandPath = folder .. '/commands.txt'

-- ESC doesn't open the pause menu, which would stop the game without the pause the debugger watches.
if type(main) == 'table' then
    main.pauseMenu = false
    hook.add('main.f_default', 'ofs_debug_pausemenu', function()
        main.pauseMenu = false
    end)
end

local MaxPlayers = 12
-- time() reads one more than the Time trigger after the frame has run.
local Fields = {
    {'life', life}, {'lifemax', lifeMax}, {'power', power}, {'powermax', powerMax},
    {'posx', posX}, {'posy', posY}, {'posz', posZ}, {'velx', velX}, {'vely', velY}, {'velz', velZ},
    {'facing', facing}, {'stateno', stateNo}, {'prevstateno', prevStateNo}, {'statetype', stateType},
    {'movetype', moveType}, {'physics', physics}, {'time', function() return time() - 1 end},
    {'ctrl', ctrl}, {'alive', alive}, {'palno', palNo}, {'anim', anim},
    {'animelem', function() return animElemNo(0) end}, {'animtime', animTime}, {'team', teamSide},
    {'hitpause', hitPauseTime}, {'movecontact', moveContact}, {'movehit', moveHit},
    {'moveguarded', moveGuarded}, {'stateowner', getStateOwnerPlayerNo},
}
local Arrays = {{'var', var, 60}, {'fvar', fvar, 40}, {'sysvar', sysVar, 5}, {'sysfvar', sysFvar, 5}}

local link = {seq = -1, pause = 0, steps = 0, hits = 0, watch = {}, players = {}}
local stepsDone = 0
local stepping = nil
local hits = {count = 0, entries = ''}
local seen = {}
local checkedTime = nil
local body = nil
local bodyTime = nil
local lastText = nil
local reports = 0
local failed = false

local function write(text)
    local file = io.open(statePath, 'w')
    if not file then
        return false
    end
    local ok = file:write(text) ~= nil
    file:close()
    return ok
end

local function report(lines)
    reports = reports + 1
    return 'report ' .. reports .. '\n' .. table.concat(lines, '\n') .. '\nend ' .. reports .. '\n'
end

local function readCommands()
    local file = io.open(commandPath, 'r')
    if not file then
        return
    end
    local text = file:read('*a')
    file:close()
    local first = text and text:match('^write (%d+)')
    if not first or first ~= text:match('\nend (%d+)%s*$') then
        return
    end
    local commands = {seq = -1, pause = 0, steps = 0, hits = 0, watch = {}, players = {}}
    for line in text:gmatch('[^\r\n]+') do
        local key, rest = line:match('^(%S+)%s*(.*)$')
        if key == 'seq' or key == 'pause' or key == 'steps' or key == 'hits' then
            commands[key] = tonumber(rest) or 0
        elseif key == 'watch' or key == 'players' then
            for n in rest:gmatch('%-?%d+') do
                commands[key][tonumber(n)] = true
            end
        end
    end
    if commands.seq ~= link.seq then
        -- Going on waits until OFS has seen the last stop, so a stop it hasn't shown yet isn't lost.
        if commands.pause == 1 or hits.count <= commands.hits then
            togglePause(commands.pause == 1)
            stepping = nil
            stepsDone = commands.steps
        else
            commands.seq = link.seq
        end
    end
    link = commands
end

local function text(value)
    local kind = type(value)
    if kind == 'number' then
        return tostring(value)
    elseif kind == 'boolean' then
        return value and '1' or '0'
    elseif value == nil then
        return '0'
    end
    return (tostring(value):gsub('%s+', '_'))
end

local function describe(number, isHelper, parentId, out)
    local label = (name() or ''):gsub('[\r\n]+', ' ')
    local me = {id = id(), state = stateNo(), time = time() - 1, owner = getStateOwnerPlayerNo()}
    out[#out + 1] = string.format('player %d %d %d %s %s', number, isHelper and 1 or 0, me.id, parentId or '-', label)
    for _, field in ipairs(Fields) do
        out[#out + 1] = field[1] .. ' ' .. text(field[2]())
    end
    for _, array in ipairs(Arrays) do
        local values = {}
        local get = array[2]
        for i = 0, array[3] - 1 do
            values[i + 1] = tostring(get(i))
        end
        out[#out + 1] = array[1] .. ' ' .. table.concat(values, ' ')
    end
    return me
end

-- Asked once per helper: asking for a parent that is gone writes a warning to Ikemen GO's log. false means none.
local parents = {}

local function players(out)
    local list = {}
    for number = 1, MaxPlayers do
        if player(number) then
            list[#list + 1] = describe(number, false, nil, out)
            local count = numHelper()
            for index = 0, count - 1 do
                if player(number) and helper(-1, index) then
                    local helperId = id()
                    local parentId = parents[helperId]
                    if parentId == nil then
                        parentId = false
                        if parent() then
                            parentId = tostring(id())
                        end
                        parents[helperId] = parentId
                    end
                    playerId(helperId)
                    list[#list + 1] = describe(number, true, parentId or nil, out)
                end
            end
        end
    end
    return list
end

-- Every character that just entered a watched state is reported, so OFS can check each breakpoint's condition.
local function checkStates(list)
    local entries = {}
    local now = {}
    for _, me in ipairs(list) do
        local before = seen[me.id]
        if link.players[me.owner] and link.watch[me.state] then
            local entered
            if before == nil then
                entered = me.time <= 0
            else
                entered = before.state ~= me.state or me.time < before.time
            end
            if entered then
                entries[#entries + 1] = me.id .. ':' .. me.state
            end
        end
        now[me.id] = {state = me.state, time = me.time}
    end
    seen = now
    if #entries > 0 then
        togglePause(true)
        stepping = nil
        stepsDone = link.steps
        hits = {count = hits.count + 1, entries = table.concat(entries, ' ')}
    end
end

local function tick()
    readCommands()
    local running = gameRunning()
    -- A single frame runs with the game unpaused until its time moves on.
    if stepping ~= nil and gameTime() ~= stepping then
        togglePause(true)
        stepping = nil
    end
    local now = running and gameTime() or -1
    if not running then
        body, bodyTime = {}, nil
    elseif body == nil or now ~= bodyTime then
        local selected = id()
        body = {}
        local list = players(body)
        playerId(selected)
        bodyTime = now
        -- Only a frame that ran can bring a character into a state.
        if now ~= checkedTime then
            checkedTime = now
            checkStates(list)
        end
    end
    -- The next single frame starts once this frame's states are checked.
    if stepping == nil and stepsDone < link.steps then
        if paused() and running then
            stepping = gameTime()
            togglePause(false)
        end
        stepsDone = stepsDone + 1
    end
    -- The players come last: every line after the first "player" line belongs to a player.
    local out = {}
    if running then
        out[#out + 1] = 'round ' .. roundState() .. ' ' .. roundNo()
    end
    out[#out + 1] = 'ack ' .. link.seq
    out[#out + 1] = 'time ' .. now
    out[#out + 1] = 'hit ' .. hits.count .. ' ' .. hits.entries
    out[#out + 1] = 'paused ' .. ((paused() or stepping ~= nil) and 1 or 0)
    for _, line in ipairs(body) do
        out[#out + 1] = line
    end
    local all = table.concat(out, '\n')
    if all ~= lastText and write(report(out)) then
        lastText = all
    end
end

hook.add('loop', 'ofs_debug', function()
    if failed then
        return
    end
    local ok, problem = pcall(tick)
    if not ok then
        failed = true
        write(report({'error ' .. tostring(problem):gsub('[\r\n]+', ' ')}))
    end
end)
