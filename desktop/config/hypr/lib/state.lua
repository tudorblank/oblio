-- State that outlives a config reload (a reload starts a fresh Lua state): one table in
-- $XDG_RUNTIME_DIR/oblio-windows.lua (oblio.paths.state; emptied at logout). Read back as data only
-- (empty environment, text only), written whole and renamed over, so a crash mid-write leaves the
-- last good file. The state of another Hyprland (a restart within the login) is dropped: window
-- addresses get reused. Without XDG_RUNTIME_DIR nothing is kept.
-- Modules take their part with map(name) (address -> value) or list(name) (addresses); prune()
-- drops windows that are gone from both.

require("lib.oblio")

local state = {}
local FILE = oblio.paths.state
local INSTANCE = os.getenv("HYPRLAND_INSTANCE_SIGNATURE") or ""

local function load()
    local chunk = FILE and loadfile(FILE, "t", {})
    local ok, t = pcall(chunk or error)
    if not ok or type(t) ~= "table" then return nil end
    -- a file from before the instance was kept is this Hyprland's (written by the config it replaced)
    if t.instance ~= nil and t.instance ~= INSTANCE then return nil end
    return t
end

local function dump(v)
    if type(v) ~= "table" then return type(v) == "string" and string.format("%q", v) or tostring(v) end
    local out = {}
    for k, x in pairs(v) do out[#out + 1] = "[" .. dump(k) .. "]=" .. dump(x) end
    return "{" .. table.concat(out, ",") .. "}"
end

state.data = load() or {}
state.data.instance = INSTANCE
state.data.seq = nil -- numbered the shell's messages before epochs (lib/channel.lua)

local maps, lists = {}, {}
function state.map(name)
    state.data[name] = state.data[name] or {}
    maps[name] = true
    return state.data[name]
end
-- a list may be absent (nil) between uses: read it as state.data[name]
function state.list(name)
    lists[name] = true
    return state.data[name]
end

function state.save()
    if not FILE then return end
    local tmp = FILE .. ".new"
    local f = io.open(tmp, "w")
    if not f then return end
    local ok = f:write("return ", dump(state.data))
    if f:close() and ok then os.rename(tmp, FILE) else os.remove(tmp) end
end

-- live: address -> true for every window that exists
function state.prune(live)
    for name in pairs(maps) do
        for address in pairs(state.data[name] or {}) do
            if not live[address] then state.data[name][address] = nil end
        end
    end
    for name in pairs(lists) do
        local l = state.data[name] or {}
        for i = #l, 1, -1 do if not live[l[i]] then table.remove(l, i) end end
    end
end

return state
