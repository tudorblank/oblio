-- Finding and focusing windows, for the other windows/ modules: window helpers, the geometry guard,
-- focus without moving the pointer, and the desktop's keyboard (the "keys" rule). Puts nothing in
-- `oblio`; windows/api.lua exposes what the shell and the binds call.

require("lib.oblio")
local state = require("lib.state")
local channel = require("lib.channel")

local focus = {}
-- address -> the phase of a window being animated (windows/fx.lua)
local phases = state.map("fx")
-- address -> true: a hidden window that gets its workspace's mode on its next focus (windows/mode.lua)
local pending = state.map("pending")

function focus.sel(address) return "address:" .. address end
function focus.win(address) return hl.get_window(focus.sel(address)) end

function focus.is_minimized(w)
    return w and w.workspace and w.workspace.name == oblio.MINIMIZED
end

-- the most recently used of some windows
function focus.latest(list)
    table.sort(list, function(a, b) return a.focus_history_id < b.focus_history_id end)
    return list[1]
end

-- floating, resizing or moving a window that isn't in the layout aborts Hyprland: a hidden one (a
-- terminal swallowed by what it started) or one not mapped. Such a window is left alone and gets
-- its workspace's mode on its next focus (windows/mode.lua); fn(w) runs only for one that's safe
function focus.geometry(w, fn)
    if not w then return false end
    if w.hidden or not w.mapped then pending[w.address] = true; return false end
    fn(w)
    return true
end

-- runs fn without Hyprland moving the pointer onto the windows it focuses; the setting comes back
-- even when fn fails
function focus.quietly(fn)
    local before = hl.get_config("cursor:no_warps")
    hl.config({ cursor = { no_warps = true } })
    local ok, err = pcall(fn)
    hl.config({ cursor = { no_warps = before == true } })
    if not ok then error(err, 0) end
end

-- every window that gets focus gets the keys too: Hyprland leaves them on a layer that has them
-- (the desktop after a click on it, even once the window is active), so the shell lets go of them.
-- Always: the shell's word on whether it has them is lost on a reload
function focus.focus_quietly(address)
    focus.quietly(function() hl.dispatch(hl.dsp.focus({ window = focus.sel(address) })) end)
    channel.send("keys")
end

-- after a window goes away: the most recently used window that's still on screen gets focus
function focus.focus_previous(except)
    local candidates = {}
    for _, w in ipairs(hl.get_windows()) do
        if w.address ~= except and w.mapped and not w.hidden and not focus.is_minimized(w) and not phases[w.address]
            and w.workspace and w.workspace.visible and not w.workspace.special then
            table.insert(candidates, w)
        end
    end
    local w = focus.latest(candidates)
    if w then focus.focus_quietly(w.address) end
end

-- The desktop (the shell's desktop icons, a layer under the windows) takes the keyboard when it's
-- clicked. A click on another window takes it back, but Hyprland skips refocusing the window it still
-- counts as active, so the keys would stay on the desktop: while the desktop has them (the shell
-- says so), a left click inside the active window focuses it again (binds.lua). Not saved: a reload
-- starts with the windows having the keys, and the shell says it again (services/Windows.qml).
focus.desktop_keys = false

function focus.desktop_click()
    if not focus.desktop_keys then return end
    local w, c = hl.get_active_window(), hl.get_cursor_pos()
    if w and c and w.workspace and w.workspace.visible
        and c.x >= w.at.x and c.x < w.at.x + w.size.x and c.y >= w.at.y and c.y < w.at.y + w.size.y then
        focus.focus_quietly(w.address)
    end
end

return focus
