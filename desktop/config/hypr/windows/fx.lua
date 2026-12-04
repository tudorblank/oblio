-- Minimize / restore (any number of windows) and show desktop, animated by the shell
-- (dock/Genie.qml), which flies a live picture of the window into or out of its dock icon. This file
-- owns everything else: which window, its state, focus, the layout, and every timing. The shell only
-- draws and reports back. Minimized windows live on the hidden workspace "special:minimized" and
-- come back where they were: same workspace, and for floating windows the same place and size.
-- Each window being animated is in one phase (fx). Each phase ends when the shell reports, or at its
-- deadline; finish() ends any phase at once, the same way. A new minimize or restore finishes every
-- running one first: two flights at once fly to places the other is changing.
--
--   minimize  shown --(shell: leave)--> covering   the picture lies exactly over the window
--             covering --ready--> leaving          the window turns invisible in its place (the
--                                                  layout doesn't move); focus goes back; shell: go
--             leaving --done--> minimized          the window goes; only now the gap closes
--   restore   minimized --(shell: arrive)--> placing  the window comes back invisible and, if the
--                                                  layout moves, Hyprland makes room meanwhile;
--                                                  the picture waits unseen in the icon
--             placing --ready + settled--> arriving  the window takes focus; shell: go
--             arriving --done--> showing           the window shows under the picture
--             showing --HOLD--> shown              shell: drop (the picture goes)
--
-- The messages (leave, arrive, go, drop) are in lib/channel.lua; windows/api.lua exposes the calls. Without XDG_RUNTIME_DIR
-- minimize and restore still work, without pictures; nothing survives a reload.

require("lib.oblio")
local state = require("lib.state")
local channel = require("lib.channel")
local focus = require("windows.focus")

local fx = {}
local s = state.data
local MINIMIZED = oblio.MINIMIZED
local HIDDEN, STILL = oblio.TAG_HIDDEN, oblio.TAG_STILL
local sel, win, is_minimized, geometry = focus.sel, focus.win, focus.is_minimized, focus.geometry
local shell = channel.send

local phases = state.map("fx")   -- address -> its phase (see the top), while animated
local phase_ns = state.map("fx_n") -- address -> the number of its phase (an older deadline leaves it alone)
local waits = state.map("waits")  -- address -> what a placing window still waits for: { picture, layout }
local saved = state.map("saved")  -- address -> where it was when minimized: workspace, floating, place, size
s.order = s.order or {}           -- minimized addresses, oldest first
state.list("order")
state.list("desktop")             -- addresses hidden by show desktop, to bring back together

-- The contract's window rules (the shell relies on them): invisible in its place while its picture
-- flies, and no animation while it shows again, so it appears at once under the picture
hl.window_rule({
    name     = HIDDEN,
    match    = { tag = HIDDEN },
    opacity  = "0.0 override 0.0 override",
    no_anim  = true,
})
hl.window_rule({ name = STILL, match = { tag = STILL }, no_anim = true })

-- timings (ms) at the animations' own pace, all of them; ms() scales one to the speed set in
-- Settings (oblio.motion from animations.lua; 0 with animations off):
--   FLIGHT  a picture's flight
--   SETTLE  how long a flight in waits for the layout to make room (measured: tiled neighbours have
--           moved ~85 % by 160 ms, and the picture only reaches full size halfway through its flight)
--   HOLD    a window back from special:minimized fades in (~150 ms, whatever its rules say;
--           measured): the picture stays over it this long
-- and how long each phase may wait for the shell before it finishes here; COVER (waiting for the
-- picture to be up) isn't an animation, so it isn't scaled
local FLIGHT, SETTLE, HOLD = 200, 160, 250
local COVER, LATE = 300, 500
local function ms(t) return math.max(1, math.floor(t * (oblio.motion or 1) + 0.5)) end
local function deadline(name)
    return ({ covering = COVER, leaving = ms(FLIGHT) + LATE, placing = ms(SETTLE) + COVER,
              arriving = ms(FLIGHT) + LATE, showing = ms(HOLD) })[name]
end

local function tag(address, t) hl.dispatch(hl.dsp.window.tag({ tag = t, window = sel(address) })) end

-- invisible in its place (the HIDDEN rule above), or visible again. Showing holds STILL for HOLD:
-- without it Hyprland fades the window in, and the picture over it is gone by then (measured: a
-- see-through flash)
function fx.conceal(address, on)
    if on then return tag(address, "+" .. HIDDEN) end
    tag(address, "+" .. STILL)
    tag(address, "-" .. HIDDEN)
    hl.timer(function() if win(address) then tag(address, "-" .. STILL) end end, { timeout = ms(HOLD), type = "oneshot" })
end
local conceal = fx.conceal

local finish

-- enters a phase; when its deadline passes and it's still in it, it finishes here. A phase entered
-- again later gets a new number, so an old deadline doesn't end it.
local function phase(address, name)
    s.phase_n = (s.phase_n or 0) + 1
    local n = s.phase_n
    phases[address] = name
    phase_ns[address] = n
    hl.timer(function()
        if phases[address] == name and phase_ns[address] == n then finish(address); state.save() end
    end, { timeout = deadline(name), type = "oneshot" })
end

-- how long the shell keeps a picture at most when nothing more comes (Lua finishes before): every
-- phase left of a minimize or a restore, and HOLD again as a margin
local function budget(names)
    local total = ms(HOLD)
    for _, name in ipairs(names) do total = total + deadline(name) end
    return total
end

function fx.forget(address)
    saved[address] = nil
    for i = #s.order, 1, -1 do
        if s.order[i] == address then table.remove(s.order, i) end
    end
end
local forget = fx.forget

-- ends a window's phase at once, where its animation would have ended: minimized, or shown with focus
finish = function(address)
    local kind = phases[address]
    if not kind then return end
    phases[address], phase_ns[address], waits[address] = nil, nil, nil
    shell("drop", address)
    local w = win(address)
    if not w then return end
    if kind == "covering" then
        conceal(address, true)
        if w.active then focus.focus_previous(address) end
    end
    if kind == "covering" or kind == "leaving" then
        hl.dispatch(hl.dsp.window.move({ workspace = MINIMIZED, follow = false, window = sel(address) }))
    elseif kind == "placing" or kind == "arriving" then
        conceal(address, false)
        if kind == "placing" then focus.focus_quietly(address) end
    end
end

-- before a new minimize or restore. Show desktop's windows go together: it finishes the running
-- ones once, then lets its own run side by side.
local together = false
function fx.finish_running()
    if together then return end
    local running = {}
    for address in pairs(phases) do table.insert(running, address) end
    for _, address in ipairs(running) do finish(address) end
end
local finish_running = fx.finish_running

function fx.minimize(w)
    finish_running()
    if w and type(w) ~= "string" then w = w.address end
    w = w and win(w) or not w and hl.get_active_window() or nil
    if not w or not w.workspace or w.workspace.special or phases[w.address] then return end
    forget(w.address)
    local m = w.monitor
    saved[w.address] = {
        workspace = w.workspace.id,
        floating  = w.floating,
        -- relative to the monitor: the workspace may come back on another one
        x = w.at.x - (m and m.x or 0), y = w.at.y - (m and m.y or 0),
        width = w.size.x, height = w.size.y,
    }
    table.insert(s.order, w.address)
    phase(w.address, "covering")
    shell("leave", w.address, w.at.x, w.at.y, w.size.x, w.size.y, w.active == true, budget({ "covering", "leaving" }))
end

-- a placing window flies in once its picture is up and the layout has made room
local function arrive(address)
    local wait = waits[address]
    if phases[address] ~= "placing" or not wait or wait.picture or wait.layout then return end
    waits[address] = nil
    phase(address, "arriving")
    -- focused as its picture sets off: its border has the focused color when it shows
    focus.focus_quietly(address)
    shell("go", address, ms(FLIGHT))
end

-- a report from the shell about a flight that has since been finished (drop) and replaced by one
-- the other way: "out" belongs to a minimize, "in" to a restore
local function stale(address, way)
    local kind = phases[address]
    if way == "out" then return kind ~= "covering" and kind ~= "leaving" end
    if way == "in" then return kind ~= "placing" and kind ~= "arriving" and kind ~= "showing" end
    return false
end

-- the shell's picture is up. Leaving: it lies over the window, which turns invisible in its place
-- (nothing in the layout moves), focus goes back to the window used before it and the picture
-- flies. Placing: it waits in the icon until the layout has made room.
function fx.ready(address, way)
    if stale(address, way) then return end
    local kind = phases[address]
    if kind == "placing" then
        if waits[address] then waits[address].picture = false end
        return arrive(address)
    end
    if kind ~= "covering" then return end
    local w = win(address)
    if not w then phases[address] = nil; return end
    conceal(address, true)
    if w.active then focus.focus_previous(address) end
    phase(address, "leaving")
    shell("go", address, ms(FLIGHT))
end

-- the end of a flight: a minimized window goes (the gap closes now; it stays concealed until it
-- has arrived again); a restored one shows under the picture, which stays for HOLD
function fx.done(address, way)
    if stale(address, way) then return end
    local kind = phases[address]
    if kind == "leaving" then return finish(address) end
    if kind ~= "arriving" then return end
    conceal(address, false)
    phase(address, "showing")
end

-- restoring: the window comes back invisible to where it was (its workspace shown, the same place
-- and size if it floated). The shell readies its picture meanwhile. Only when something else moves
-- (tiled neighbours making room, another workspace coming into view) the flight waits for it.
function fx.restore(w)
    finish_running()
    if w and type(w) ~= "string" then w = w.address end
    w = w and win(w)
    -- a hidden one stays with the window that swallowed it (it comes back when that one closes)
    if not is_minimized(w) or phases[w.address] or w.hidden then return end
    local address = w.address
    local was = saved[address]
    local here = hl.get_active_workspace()
    local target = (was and was.workspace) or (here and here.id) or 1
    local ws = hl.get_workspace(target)
    local moves = not (ws and ws.visible)
    if not moves and not (was and was.floating) then
        for _, o in ipairs(hl.get_workspace_windows(target)) do
            if not o.floating and o.mapped and not o.hidden then moves = true; break end
        end
    end
    forget(address)
    conceal(address, true)
    phase(address, "placing")
    waits[address] = { picture = true, layout = moves }
    focus.quietly(function()
        if not (ws and ws.visible) then hl.dispatch(hl.dsp.focus({ workspace = target })) end
        hl.dispatch(hl.dsp.window.move({ workspace = target, follow = false, window = sel(address) }))
        if was and was.floating then
            geometry(win(address), function(x)
                hl.dispatch(hl.dsp.window.float({ action = "enable", window = sel(address) }))
                hl.dispatch(hl.dsp.window.resize({ x = was.width, y = was.height, window = sel(address) }))
                local m = (win(address) or x).monitor
                hl.dispatch(hl.dsp.window.move({
                    x = was.x + (m and m.x or 0), y = was.y + (m and m.y or 0), window = sel(address),
                }))
            end)
        end
    end)
    local p = win(address)
    if p then shell("arrive", address, p.at.x, p.at.y, p.size.x, p.size.y, budget({ "placing", "arriving", "showing" })) end
    if moves then
        hl.timer(function()
            if waits[address] then waits[address].layout = false; arrive(address); state.save() end
        end, { timeout = ms(SETTLE), type = "oneshot" })
    end
end

-- minimize every window on this workspace; run again to bring them all back. A hidden window
-- (swallowed) goes along with the one that swallowed it
function fx.toggle_desktop()
    finish_running()
    together = true
    local ok, err = pcall(function()
        if s.desktop then
            local batch = s.desktop
            s.desktop = nil
            for _, address in ipairs(batch) do fx.restore(address) end
        else
            local ws = hl.get_active_workspace()
            local batch = {}
            for _, w in ipairs(ws and hl.get_workspace_windows(ws.id) or {}) do
                if w.mapped and not w.hidden then
                    fx.minimize(w)
                    table.insert(batch, w.address)
                end
            end
            if #batch > 0 then s.desktop = batch end
        end
    end)
    together = false
    if not ok then error(err, 0) end
end

-- a closed window is no longer minimized, nor animated. One that swallowed another (a terminal
-- hidden while it ran, moved along with it) hands its minimized place on: the terminal shows again
-- where it went
function fx.closed(w)
    local p = w.swallowing
    if p and saved[w.address] and not saved[p.address] then
        saved[p.address] = saved[w.address]
        for _, list in ipairs({ s.order, s.desktop or {} }) do
            for i, address in ipairs(list) do if address == w.address then list[i] = p.address end end
        end
    end
    forget(w.address)
    if phases[w.address] then shell("drop", w.address) end
    phases[w.address], phase_ns[w.address], waits[w.address] = nil, nil, nil
end

function fx.animating(address) return phases[address] ~= nil end

-- a concealed window that reaches a normal workspace any other way shows again
function fx.moved(w)
    if phases[w.address] then return end
    local tags = type(w.tags) == "table" and table.concat(w.tags, " ") or tostring(w.tags or "")
    if tags:find(HIDDEN, 1, true) then conceal(w.address, false) end
end

-- a reload drops the timers: anything still animated finishes now
finish_running()
-- and nothing on screen stays concealed
for _, w in ipairs(hl.get_windows({ tag = HIDDEN })) do
    if not is_minimized(w) then conceal(w.address, false) end
end

return fx
