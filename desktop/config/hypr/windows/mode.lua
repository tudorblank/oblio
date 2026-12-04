-- Per-workspace tiling <-> floating mode. Floating mode places windows like a normal desktop: where
-- the window was the last time this workspace floated, or else a comfortable size, centered, each
-- new one a step down and right of the last (cascade). Hidden or unmapped windows wait for their
-- next focus (focus.geometry). windows/api.lua exposes toggle_mode and wires the events.

require("lib.oblio")
local state = require("lib.state")
local focus = require("windows.focus")

local mode = {}
local sel, win, geometry = focus.sel, focus.win, focus.geometry

local floating = state.data.floating or {} -- workspace id -> true when the workspace is in floating mode
state.data.floating = floating
local floated = state.map("floated")       -- address -> true for windows floated by floating mode
local placed = state.map("placed")         -- address -> its floating place (relative to its monitor), kept while tiled
local pending = state.map("pending")

-- a new floating window's size, as a share of its monitor
local WIDTH, HEIGHT = 0.6, 0.65
-- cascade: each window this much (px) down and right of the last, starting over after this many
local CASCADE_STEP, CASCADE_COUNT = 32, 6

-- a short notification from the shell (a temporary one: it doesn't stay in the list)
local function notify(title, body, icon)
    local q = oblio.shq
    hl.dispatch(hl.dsp.exec_cmd("notify-send -e -t 1500 -a Windows -i " .. q(icon) .. " " .. q(title) .. " " .. q(body)))
end

-- how many other floating windows the workspace already has, for cascading
local function floating_count(ws, except)
    local n = 0
    for _, o in ipairs(hl.get_workspace_windows(ws.id)) do
        if o.floating and o.address ~= except then n = n + 1 end
    end
    return n
end

function mode.is_floating(ws) return ws ~= nil and floating[ws.id] == true end

function mode.float_window(w)
    if not w or w.floating then return end
    geometry(w, function()
        local m = w.monitor
        local step = w.workspace and (floating_count(w.workspace, w.address) % CASCADE_COUNT) * CASCADE_STEP or 0
        hl.dispatch(hl.dsp.window.float({ action = "enable", window = sel(w.address) }))
        local p = placed[w.address]
        if p then
            hl.dispatch(hl.dsp.window.resize({ x = p.width, y = p.height, window = sel(w.address) }))
            hl.dispatch(hl.dsp.window.move({ x = p.x + (m and m.x or 0), y = p.y + (m and m.y or 0), window = sel(w.address) }))
            floated[w.address] = true
            return
        end
        if m then
            hl.dispatch(hl.dsp.window.resize({
                x = math.floor(m.width / m.scale * WIDTH),
                y = math.floor(m.height / m.scale * HEIGHT),
                window = sel(w.address),
            }))
        end
        hl.dispatch(hl.dsp.window.center({ window = sel(w.address) }))
        if step > 0 then
            hl.dispatch(hl.dsp.window.move({ x = step, y = step, relative = true, window = sel(w.address) }))
        end
        floated[w.address] = true
    end)
end

function mode.tile_window(w)
    if not w or not floated[w.address] then return end
    geometry(w, function()
        floated[w.address] = nil
        if w.floating then
            -- its floating place, for the next time this workspace floats
            local m = w.monitor
            placed[w.address] = { x = w.at.x - (m and m.x or 0), y = w.at.y - (m and m.y or 0), width = w.size.x, height = w.size.y }
            hl.dispatch(hl.dsp.window.float({ action = "disable", window = sel(w.address) }))
        end
    end)
end

-- a window takes its workspace's mode (floating or tiled); a hidden one waits for its next focus
function mode.follow(address)
    local x = win(address)
    pending[address] = nil
    if not x or not x.workspace or x.workspace.special then return end
    if floating[x.workspace.id] then mode.float_window(x) else mode.tile_window(x) end
    state.save()
end

function mode.toggle()
    local ws = hl.get_active_workspace()
    if not ws or ws.special then return end
    local on = not floating[ws.id]
    floating[ws.id] = on or nil
    for _, w in ipairs(hl.get_workspace_windows(ws.id)) do
        if on then mode.float_window(w) else mode.tile_window(w) end
    end
    if on then notify("Floating windows", "Workspace " .. ws.id .. ": windows move freely, like on a desktop", "window-duplicate")
    else notify("Tiled windows", "Workspace " .. ws.id .. ": windows share the screen side by side", "view-grid") end
end

-- a closed window's places go with it
function mode.forget(address)
    floated[address] = nil
    placed[address] = nil
end

return mode
