-- Applies the shell's settings, which are data: services/HyprConfig.qml writes them to settings.lua
-- (`return { version = 1, settings = ..., monitors = ..., styles = ... }`) and sends the same tables
-- live (`oblio.apply_styles({ ... })`). Every item is tried; the failures are raised together at the
-- end, so a dispatch's reply and the loader below both see them, and the rest still applies.
require("lib.oblio")

local FORMAT = 1

local function each(list, fn, what, errors)
    for i, v in ipairs(list or {}) do
        local ok, err = pcall(fn, v)
        if not ok then errors[#errors + 1] = what .. " " .. i .. ": " .. tostring(err) end
    end
end
local function raise(errors) if #errors > 0 then error(table.concat(errors, "; "), 0) end end

-- a list of strings, or nil
local function argv(v)
    if type(v) ~= "table" or #v == 0 then return nil end
    for _, a in ipairs(v) do if type(a) ~= "string" then return nil end end
    return v
end

-- { config = <hl.config table>, animations = { enabled, factor }, apps = { terminal, fileManager } }:
-- factor = how long animations take against their own pace (modules/animations.lua); apps = command
-- lines (argument lists) binds.lua starts, kept in oblio.settings.apps
function oblio.apply_settings(t)
    local errors = {}
    each({ t.config }, hl.config, "config", errors)
    if type(t.apps) == "table" then
        local apps = {}
        for k, v in pairs(t.apps) do apps[k] = argv(v) end
        oblio.settings = oblio.settings or {}
        oblio.settings.apps = apps
    end
    local a = t.animations
    if a and oblio.animate then
        each({ a }, function(x) oblio.animate(x.factor or 1, x.enabled ~= false) end, "animations", errors)
    end
    raise(errors)
end

-- a list of hl.monitor rules, every field given (Hyprland keeps fields a newer rule leaves out)
function oblio.apply_monitors(t)
    local errors = {}
    each(t, hl.monitor, "monitor", errors)
    raise(errors)
end

-- { blur = <decoration.blur>, layers = { layer rules }, windows = { window rules },
--   presets = { { name, preset } } (oblio-glass styles), off = { layers = { names }, windows = { names }, styles = { names } } }
-- Rules are named: sending a name again replaces that rule, `off` switches gone ones off (and drops gone glass styles)
function oblio.apply_styles(t)
    local errors = {}
    if t.blur then each({ { decoration = { blur = t.blur } } }, hl.config, "blur", errors) end
    local off = t.off or {}
    each(off.layers, function(name) hl.layer_rule({ name = name, match = { namespace = "^$" }, enabled = false }) end, "off layer", errors)
    each(off.windows, function(name) hl.window_rule({ name = name, match = { class = "^$" }, enabled = false }) end, "off window", errors)
    each(t.layers, hl.layer_rule, "layer rule", errors)
    each(t.windows, hl.window_rule, "window rule", errors)
    local og = hl.plugin and hl.plugin.oblio_glass
    -- a style oblio-glass refuses is in Hyprland's log, not an error here: those end up in the
    -- config error banner (an older settings.lua's styles are refused until the shell sends them again)
    if og and og.unstyle then
        each(t.presets, function(p) og.style(p.name, p.preset) end, "glass style", errors)
        each(off.styles, function(name) og.unstyle(name) end, "glass style off", errors)
    end
    raise(errors)
end

-- all of settings.lua's data, settings first and styles last (as the file is written)
function oblio.apply(data)
    if type(data) ~= "table" then error("not a table", 0) end
    if (tonumber(data.version) or FORMAT) > FORMAT then print("oblio: settings.lua is a newer format (" .. tostring(data.version) .. "), applying what fits") end
    local errors = {}
    for _, part in ipairs({ "settings", "monitors", "styles" }) do
        if type(data[part]) == "table" then
            local ok, err = pcall(oblio["apply_" .. part], data[part])
            if not ok then errors[#errors + 1] = part .. ": " .. tostring(err) end
        end
    end
    raise(errors)
end

-- reads settings.lua as data: an empty environment, text only, so it can't run anything. A file
-- an older shell wrote is Lua code: that one runs as code, once, until the shell writes it again
function oblio.load_settings(path)
    path = path or oblio.paths.settings
    local f = io.open(path)
    if not f then return end
    local text = f:read("a") or ""
    f:close()
    local body, before = text, nil
    repeat
        before = body
        body = body:gsub("^%s+", ""):gsub("^%-%-[^\n]*", "")
    until body == before
    if body:match("^return[%s{]") or body == "" then
        local chunk, err = load(text, "=settings.lua", "t", {})
        local ok, data = false, err
        if chunk then ok, data = pcall(chunk) end
        if not ok then return oblio.report("settings.lua could not be read", data) end
        ok, err = pcall(oblio.apply, data or {})
        if not ok then oblio.report("settings.lua", err) end
        return
    end
    print("oblio: settings.lua is in the old format (code): run as code until the shell writes it again")
    local chunk, err = load(text, "=settings.lua", "t")
    local ok = chunk ~= nil
    if chunk then ok, err = pcall(chunk) end
    if not ok then oblio.report("settings.lua could not be loaded", err) end
end
