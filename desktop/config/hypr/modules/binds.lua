-- Keybinds: https://wiki.hypr.land/configuring/core/binds/
-- Every bind is one row { keys, action, what it does, options }; "MOD" in keys is the main key.
-- A key combination used twice is reported, not bound twice.
require("lib.oblio")

-- in a VM the host desktop keeps Super for itself, so the VM uses Alt
local mod = oblio.vm and "ALT" or "SUPER"
-- the second modifier where Alt is free; in a VM Alt already is the main key
local alt = oblio.vm and "CONTROL" or "ALT"
local shq = oblio.shq

local browser  = 'gtk-launch "$(xdg-settings get default-web-browser)"' -- the default browser

-- pixels a window grows or shrinks per key press
local RESIZE_STEP = 40
-- screen zoom: per key press, and its range
local ZOOM_STEP, ZOOM_MIN, ZOOM_MAX = 0.3, 1.0, 3.0

local function run(cmd) return hl.dsp.exec_cmd(cmd) end
-- the terminal or file manager chosen in Settings (oblio.settings.apps, from settings.lua), read at
-- each press; fallback = the command line without one; extra = arguments after it
local function app(name, fallback, extra)
    return function()
        local apps = oblio.settings and oblio.settings.apps or {}
        local words = {}
        for _, a in ipairs(apps[name] or fallback) do words[#words + 1] = shq(a) end
        for _, a in ipairs(extra or {}) do words[#words + 1] = shq(a) end
        hl.exec_cmd(table.concat(words, " "))
    end
end
local terminal = { "alacritty" }
local files    = { "nautilus", "--new-window" }
-- the shell's menus (services/Menus.qml) and brightness (services/Brightness.qml), as Hyprland global
-- shortcuts the shell listens to: no process per key
local function shell(name) return hl.dsp.global("quickshell:oblio-" .. name) end

-- restarts the shell by hand (a crashed or stuck one): stops only this config's qs, waits for it,
-- starts it again; also leaves the menu submap a gone shell can't close
local function restart_shell()
    hl.dispatch(hl.dsp.submap("reset"))
    hl.exec_cmd("for p in $(pgrep -x qs); do [ \"$(tr '\\0' ' ' < /proc/$p/cmdline)\" = \"qs -p \"" .. shq(oblio.paths.shell)
        .. "\" \" ] && kill $p && { timeout 2 tail --pid=$p -f /dev/null || kill -9 $p; }; done; exec " .. oblio.qs)
end

-- the shell is running when one of its layers is (the wallpaper, bar, dock: oblio-*)
local function shell_running()
    for _, l in ipairs(hl.get_layers()) do
        if type(l.namespace) == "string" and l.namespace:find("^oblio%-") then return true end
    end
    return false
end

local function zoom(step)
    local z = hl.get_config("cursor:zoom_factor")
    if type(z) ~= "number" then return end
    hl.config({ cursor = { zoom_factor = math.max(ZOOM_MIN, math.min(ZOOM_MAX, z + step)) } })
end

-- screenshots: saved to Pictures/Screenshots (xdg-user-dirs) and copied
local shot = "d=" .. shq(oblio.paths.pictures .. "/Screenshots")
    .. '; mkdir -p "$d"; f="$d/$(date +%Y-%m-%d_%H-%M-%S).png"; '
local region = run(shot .. 'grim -g "$(slurp)" "$f" && wl-copy < "$f"')
local screen = run(shot .. 'grim "$f" && wl-copy < "$f"')

-- media keys work while a shell menu is open and on the lock screen; these repeat while held
local media = { locked = true, submap_universal = true }
local held = { locked = true, repeating = true, submap_universal = true }
local repeating = { repeating = true }

local binds = {
    -- apps
    { "MOD + Return", app("terminal", terminal), "terminal" },
    { "MOD + E",      app("fileManager", files), "files" },
    { "MOD + W",      run(browser),  "web browser" },
    { "MOD + R",      shell("search"),   "search" },
    { "MOD + I",      shell("settings"), "settings" },

    -- windows
    { "MOD + Q",           hl.dsp.window.close(), "close the window" },
    { "MOD + D",           hl.dsp.window.fullscreen({ mode = "maximized", action = "toggle" }), "maximize" },
    { "MOD + F",           hl.dsp.window.fullscreen({ mode = "fullscreen", action = "toggle" }), "fullscreen" },
    { "MOD + C",           function() oblio.minimize() end, "minimize" },
    { "MOD + " .. alt .. " + C", function() oblio.restore_last() end, "bring back the last minimized window" },
    { "MOD + SHIFT + D",   function() oblio.toggle_desktop() end, "show the desktop" },
    { "MOD + T",           function() oblio.toggle_mode() end, "this workspace: tiling or floating" },
    { "MOD + V",           hl.dsp.window.float({ action = "toggle" }), "float the window" },
    { "MOD + X",           hl.dsp.layout("togglesplit"), "split the other way (dwindle)" },
    { "MOD + J",           hl.dsp.layout("togglesplit"), "split the other way (dwindle)" },
    { "MOD + SHIFT + J",   hl.dsp.window.pseudo(), "pseudo-tile (dwindle)" },
    { "MOD + Escape",      run("hyprctl kill"), "kill: then click a frozen window" },
    { "ALT + Tab",         hl.dsp.window.cycle_next(), "next window" },

    -- workspaces
    { "MOD + CONTROL + right", hl.dsp.focus({ workspace = "m+1" }), "next workspace" },
    { "MOD + CONTROL + left",  hl.dsp.focus({ workspace = "m-1" }), "previous workspace" },
    { "MOD + CONTROL + down",  hl.dsp.focus({ workspace = "emptym" }), "an empty workspace" },
    { "MOD + mouse_down",      hl.dsp.focus({ workspace = "e+1" }), "next workspace" },
    { "MOD + mouse_up",        hl.dsp.focus({ workspace = "e-1" }), "previous workspace" },
    { "MOD + SHIFT + mouse_down", hl.dsp.window.move({ monitor = "+1" }), "window to the next monitor" },
    { "MOD + SHIFT + mouse_up",   hl.dsp.window.move({ monitor = "-1" }), "window to the previous monitor" },
    { "MOD + P",           hl.dsp.workspace.toggle_special("magic"), "scratchpad" },
    { "MOD + SHIFT + P",   hl.dsp.window.move({ workspace = "special:magic" }), "window to the scratchpad" },

    -- the mouse: drag to move, right-drag to resize
    { "MOD + mouse:272", hl.dsp.window.drag(),   "move the window", { mouse = true } },
    { "MOD + mouse:273", hl.dsp.window.resize(), "resize the window", { mouse = true } },
    -- a click in the active window takes the keys back from the desktop (windows/focus.lua)
    { "mouse:272", function() oblio.desktop_click() end, "keys back from the desktop", { non_consuming = true } },

    -- zoom
    { "MOD + equal",   function() zoom(ZOOM_STEP) end,  "zoom in",  repeating },
    { "MOD + minus",   function() zoom(-ZOOM_STEP) end, "zoom out", repeating },
    { "MOD + code:86", function() zoom(ZOOM_STEP) end,  "zoom in (keypad +)",  repeating },
    { "MOD + code:82", function() zoom(-ZOOM_STEP) end, "zoom out (keypad -)", repeating },

    -- tools
    { "CONTROL + SHIFT + Escape", app("terminal", terminal, { "-e", "btop" }), "task manager" },
    { "MOD + SHIFT + I", run("hyprpicker -a -n"), "color picker (copies the color)" },
    { "MOD + SHIFT + R", restart_shell, "restart the shell", { submap_universal = true } },
    { "MOD + S",     region, "screenshot of a region" },
    { "MOD + Print", screen, "screenshot" },
    { "Print",       screen, "screenshot" },

    -- media keys
    { "XF86AudioRaiseVolume",  run("wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+"), "volume up", held },
    { "XF86AudioLowerVolume",  run("wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-"), "volume down", held },
    { "XF86AudioMute",         run("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle"), "mute", held },
    { "XF86AudioMicMute",      run("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle"), "mute the microphone", held },
    { "XF86MonBrightnessUp",   shell("brightness-up"), "brighter", held },
    { "XF86MonBrightnessDown", shell("brightness-down"), "darker", held },
    { "XF86AudioNext",  run("playerctl next"), "next track", media },
    { "XF86AudioPause", run("playerctl play-pause"), "play or pause", media },
    { "XF86AudioPlay",  run("playerctl play-pause"), "play or pause", media },
    { "XF86AudioPrev",  run("playerctl previous"), "previous track", media },
}

-- focus and move with the arrows, resize with CONTROL + SHIFT + arrows (dragging a window's edge, or
-- MOD + right-drag, works too)
local grow = { left = { -RESIZE_STEP, 0 }, right = { RESIZE_STEP, 0 }, up = { 0, -RESIZE_STEP }, down = { 0, RESIZE_STEP } }
for _, dir in ipairs({ "left", "right", "up", "down" }) do
    table.insert(binds, { "MOD + " .. dir, hl.dsp.focus({ direction = dir }), "focus " .. dir })
    table.insert(binds, { "MOD + SHIFT + " .. dir, hl.dsp.window.move({ direction = dir:sub(1, 1) }), "move the window " .. dir })
    table.insert(binds, { "MOD + CONTROL + SHIFT + " .. dir,
        hl.dsp.window.resize({ x = grow[dir][1], y = grow[dir][2], relative = true }), "resize " .. dir, repeating })
end
-- workspaces 1..10 (0 = 10); SHIFT takes the window along
for i = 1, 10 do
    table.insert(binds, { "MOD + " .. i % 10, hl.dsp.focus({ workspace = i }), "workspace " .. i })
    table.insert(binds, { "MOD + SHIFT + " .. i % 10, hl.dsp.window.move({ workspace = i }), "window to workspace " .. i })
end

-- the same key combination (modifiers in any order) bound twice is a mistake
local function canonical(keys)
    local parts = {}
    for p in keys:gmatch("[^+%s]+") do parts[#parts + 1] = p:upper() end
    local last = table.remove(parts)
    table.sort(parts)
    parts[#parts + 1] = last
    return table.concat(parts, "+")
end
local function bind_all(rows, where)
    local seen = {}
    for _, b in ipairs(rows) do
        local keys = b[1]:gsub("MOD", mod)
        local id = canonical(keys)
        if seen[id] then
            oblio.report("binds.lua", where .. keys .. " is bound twice (" .. seen[id] .. ", " .. b[3] .. ")")
        else
            seen[id] = b[3]
            hl.bind(keys, b[2], b[4])
        end
    end
end
bind_all(binds, "")

-- while a shell menu (settings, search, a popup) is open, this submap is on: no keybind reaches
-- the windows; MOD+Q, MOD+I and MOD+R close them (and leave the submap even if the shell doesn't
-- answer). Escape stays the menu's own key; with the shell gone it leaves the submap too
hl.define_submap("oblio-menu", function()
    local function close()
        hl.dispatch(hl.dsp.submap("reset"))
        hl.dispatch(shell("close"))
    end
    bind_all({
        { "MOD + Q", close, "close the menu" },
        { "MOD + I", close, "close the menu" },
        { "MOD + R", close, "close the menu" },
        { "Escape", function()
            if not shell_running() then hl.dispatch(hl.dsp.submap("reset")) end
        end, "leave the menu mode when the shell is gone", { non_consuming = true } },
    }, "oblio-menu: ")
end)
