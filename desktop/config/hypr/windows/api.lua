-- The windows' entry points: what the binds (binds.lua) and the shell call, and Hyprland's window
-- events. Every call saves the state when it's done.
--   oblio.minimize(w?) restore(w) restore_last() focus(address) toggle_app(addresses) close(addresses)
--   oblio.toggle_desktop() toggle_mode() ready(address, way) done(address, way)
--   oblio.desktop_keys(on) desktop_click()   (not saved: see windows/focus.lua)
-- The shell (services/Windows.qml, over Hyprland's socket) calls only oblio.call(1, verb, ...): the
-- version, the verb and every argument are checked here first (CALLS); a call that doesn't fit is
-- refused with an error, which comes back as the dispatch's reply.

require("lib.oblio")
local state = require("lib.state")
local channel = require("lib.channel")
local focus = require("windows.focus")
local mode = require("windows.mode")
local fx = require("windows.fx")

local s = state.data
local win, is_minimized, latest = focus.win, focus.is_minimized, focus.latest
-- a timer this short runs on the next turn of Hyprland's loop, once the event that set it is over
local NEXT_TICK = 1

-- an entry point: runs fn, then saves
local function api(name, fn)
    oblio[name] = function(...)
        local r = table.pack(fn(...))
        state.save()
        return table.unpack(r, 1, r.n)
    end
end

local function restore_last()
    local address = s.order[#s.order]
    if address then oblio.restore(address) end
end

-- focuses a window without moving the pointer; a minimized one is restored first
local function focus_window(address)
    fx.finish_running()
    local w = win(address)
    if not w then return end
    if is_minimized(w) then return fx.restore(w) end
    focus.focus_quietly(address)
end

-- the dock's left click on a running app (one that isn't running is started by the shell), with
-- its windows in the dock's order (its previews, left to right):
--   app not focused: the most recently used window on screen gets focus, else one on another
--   workspace (switching there), else the most recently used minimized one comes back
--   app focused, one window: it's minimized (clicks go minimize, restore, minimize...)
--   app focused, more windows: the next one in order, round and round: shown -> focus,
--   minimized -> restored
local function toggle_app(addresses)
    fx.finish_running()
    local all, shown, minimized, elsewhere, current = {}, {}, {}, {}, nil
    for _, address in ipairs(addresses) do
        local w = win(address)
        if w then
            table.insert(all, w)
            if w.active and not is_minimized(w) then current = #all end
            if is_minimized(w) then table.insert(minimized, w)
            elseif w.workspace and w.workspace.visible then table.insert(shown, w)
            else table.insert(elsewhere, w) end
        end
    end
    if current then
        if #all == 1 then return fx.minimize(all[1]) end
        return focus_window(all[current % #all + 1].address)
    elseif #shown > 0 then
        focus_window(latest(shown).address)
    elseif #elsewhere > 0 then
        focus_window(latest(elsewhere).address)
    elseif #minimized > 0 then
        fx.restore(latest(minimized))
    end
end

local function close(addresses)
    for _, address in ipairs(addresses) do
        hl.dispatch(hl.dsp.window.close({ window = focus.sel(address) }))
    end
end

api("minimize", fx.minimize)
api("restore", fx.restore)
api("restore_last", restore_last)
api("focus", focus_window)
api("toggle_app", toggle_app)
api("close", close)
api("toggle_desktop", fx.toggle_desktop)
api("toggle_mode", mode.toggle)
api("ready", fx.ready)
api("done", fx.done)

function oblio.desktop_keys(on) focus.desktop_keys = on == true end
oblio.desktop_click = focus.desktop_click

-- what the shell may call, version 1, and its arguments
local function address(v) return type(v) == "string" and v:match("^0x%x+$") ~= nil end
local function addresses(v)
    if type(v) ~= "table" then return false end
    for _, a in ipairs(v) do if not address(a) then return false end end
    return true
end
local function way(v) return v == "out" or v == "in" end
local function boolean(v) return type(v) == "boolean" end
local function text(v) return type(v) == "string" and v ~= "" end
local function rule(v) return type(v) == "table" end
local function seconds(v) return math.type(v) == "integer" and v > 0 end
local CALLS = {
    toggle_app = { addresses }, focus = { address }, restore = { address }, close = { addresses },
    ready = { address, way }, done = { address, way }, desktop_keys = { boolean },
    display_try = { text, rule, rule, seconds }, display_keep = { text }, display_revert = {},
}

function oblio.call(version, verb, ...)
    local function refuse(why)
        print("oblio.call: " .. why)
        error("oblio.call: " .. why, 0)
    end
    if version ~= 1 then refuse("version " .. tostring(version) .. " is not 1") end
    local spec = CALLS[verb]
    if not spec then refuse("unknown verb " .. tostring(verb)) end
    local args = table.pack(...)
    if args.n ~= #spec then refuse(verb .. " takes " .. #spec .. " arguments, not " .. args.n) end
    for i, check in ipairs(spec) do
        if not check(args[i]) then refuse(verb .. ": argument " .. i .. " doesn't fit (" .. tostring(args[i]) .. ")") end
    end
    return oblio[verb](table.unpack(args, 1, args.n))
end

-- the app's own minimize button, or a dock/taskbar asking (wlr foreign-toplevel)
hl.on("window.minimize", function(w, minimized)
    if minimized then oblio.minimize(w) else oblio.restore(w) end
end)

hl.on("window.close", function(w)
    if not w then return end
    fx.closed(w)
    mode.forget(w.address)
    state.save()
end)

hl.on("window.open", function(w)
    if not w then return end
    if w.workspace and mode.is_floating(w.workspace) then mode.float_window(w); state.save() end
    -- a new window gets focus and the keys (the desktop may hold them), once Hyprland has placed it
    local address = w.address
    hl.timer(function()
        local n = win(address)
        -- not the X11 helper windows windowrules.lua keeps unfocused (no title, floating)
        if n and n.mapped and not n.hidden and n.workspace and n.workspace.visible and not fx.animating(address)
            and not (n.xwayland and n.title == "" and n.floating) then focus.focus_quietly(address) end
    end, { timeout = NEXT_TICK, type = "oneshot" })
end)

-- moving a window into or out of a floating workspace follows that workspace's mode
hl.on("window.move_to_workspace", function(w, ws)
    if not w or not ws or ws.special then return end
    fx.moved(w)
    -- once the move is over: this fires while Hyprland is still placing the window (a swallowed
    -- terminal coming back), and resizing it then aborts Hyprland
    local address = w.address
    hl.timer(function() mode.follow(address) end, { timeout = NEXT_TICK, type = "oneshot" })
end)

-- a window that gets focus, however it got it:
--   floating, it comes to the front (a click already does that; the dock, keys and Alt+Tab
--   don't). Tiled windows can't: Hyprland always draws floating windows above tiled ones;
--   the keys come along while the desktop holds them (focus by arrows, Alt+Tab, a workspace);
--   a hidden one that shows again (a swallowed terminal, moved along) takes its workspace's mode
hl.on("window.active", function(w)
    if not w then return end
    if w.floating then hl.dispatch(hl.dsp.window.alter_zorder({ mode = "top", window = focus.sel(w.address) })) end
    if focus.desktop_keys then channel.send("keys") end
    if s.pending[w.address] then mode.follow(w.address) end
end)

-- a fresh Hyprland: nothing saved refers to its windows (addresses get reused)
hl.on("hyprland.start", function()
    local live = {}
    for _, w in ipairs(hl.get_windows()) do live[w.address] = true end
    state.prune(live)
    state.save()
end)

return oblio
