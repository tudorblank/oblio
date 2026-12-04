-- Settings > Display's "keep this change?": a monitor change is tried at once and goes back by
-- itself unless kept before its deadline. The deadline lives here, not in the shell, so a shell that
-- crashed or restarted can't leave a change nobody confirmed; it survives a config reload too
-- (lib/state). The shell (services/Displays.qml) only shows the countdown; it hears what happened
-- over the channel (display KEY trying|kept|reverted SECONDS, lib/channel.lua).
--   oblio.display_try(key, rule, previous, seconds)  rule/previous: full hl.monitor rules; another
--       monitor's change still waiting goes back first (nothing is kept without asking)
--   oblio.display_keep(key)   oblio.display_revert()
-- Rules go through oblio.apply_monitors (modules/apply.lua, loaded later; called only then).

require("lib.oblio")
local state = require("lib.state")
local channel = require("lib.channel")

local s = state.data
-- s.display = { key, previous, deadline (os.time, s), n } while a change waits

local function settle(how)
    local d = s.display
    if not d then return end
    s.display = nil
    state.save()
    channel.send("display", channel.word(d.key), how, 0)
end

function oblio.display_revert()
    local d = s.display
    if not d then return end
    local ok, err = pcall(oblio.apply_monitors, { d.previous })
    settle("reverted")
    if not ok then error(err, 0) end
end

function oblio.display_keep(key)
    if s.display and s.display.key == key then settle("kept") end
end

local function arm(ms, n)
    hl.timer(function()
        if s.display and s.display.n == n then oblio.display_revert() end
    end, { timeout = math.max(1, ms), type = "oneshot" })
end

function oblio.display_try(key, rule, previous, seconds)
    -- a disabled monitor reports 0x0: never a mode to set
    for _, r in ipairs({ rule, previous }) do
        if not r.disabled and tostring(r.mode or ""):match("^0x0") then error("display: no mode for " .. key, 0) end
    end
    local d = s.display
    if d and d.key ~= key then oblio.display_revert(); d = nil end
    -- going back always means the last kept state, however many tries came in between
    if d then previous = d.previous end
    oblio.apply_monitors({ rule })
    -- every try has its own number: an older try's timer leaves this one alone
    s.display_n = (s.display_n or 0) + 1
    local n = s.display_n
    s.display = { key = key, previous = previous, deadline = os.time() + seconds, n = n }
    state.save()
    arm(seconds * 1000, n)
    channel.send("display", channel.word(key), "trying", seconds)
end

-- a reload dropped the timer, not the deadline
if s.display then arm((s.display.deadline - os.time()) * 1000, s.display.n) end
