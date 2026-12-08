-- Shared by every module: the `oblio` table, paths (worked out once), names the shell and Lua both
-- use, shell quoting and error reports. Modules read these, never their own copies.

oblio = oblio or {}

local home = os.getenv("HOME") or ""
local function dir(var, fallback)
    local v = os.getenv(var)
    return (v and v ~= "") and v or fallback
end
local runtime = dir("XDG_RUNTIME_DIR", nil)
local config = dir("XDG_CONFIG_HOME", home .. "/.config")

-- a folder xdg-user-dirs names (user-dirs.dirs: NAME="$HOME/..."), as the variable or the file says
local function user_dir(name, fallback)
    local v = os.getenv(name)
    if not v or v == "" then
        local f = io.open(config .. "/user-dirs.dirs")
        if f then
            for line in f:lines() do
                local x = line:match("^" .. name .. '="(.*)"%s*$')
                if x then v = x:gsub("^%$HOME", function() return home end) end
            end
            f:close()
        end
    end
    return (v and v ~= "") and v or fallback
end

oblio.paths = {
    config = config,
    -- written by the shell (services/HyprConfig.qml), applied by modules/apply.lua
    settings = config .. "/hypr/settings.lua",
    -- the shell, copied here by desktop/setup
    shell = config .. "/oblio-shell",
    -- screenshots go into its Screenshots folder
    pictures = user_dir("XDG_PICTURES_DIR", home .. "/Pictures"),
    glass = dir("XDG_DATA_HOME", home .. "/.local/share") .. "/oblio-glass/oblio-glass.so",
    -- oblio-core's QML modules (Oblio/Core), built and installed here by desktop/setup
    core = home .. "/.local/lib/oblio-core/qml",
    -- nil without XDG_RUNTIME_DIR: no channel to the shell, no window state across reloads
    runtime = runtime,
    channel = runtime and runtime .. "/oblio-fx",
    state = runtime and runtime .. "/oblio-windows.lua",
}

-- where minimized windows wait (services/Windows.qml has the same name)
oblio.MINIMIZED = "special:minimized"
-- windows/fx.lua's tags: invisible in place while a picture flies, no animation while it shows again
oblio.TAG_HIDDEN = "oblio-hidden"
oblio.TAG_STILL = "oblio-still"

-- one shell word: 'it''s' style quoting, safe for any value in exec_cmd
function oblio.shq(s)
    return "'" .. tostring(s):gsub("'", "'\\''") .. "'"
end

-- the one command that starts the shell (autostart, binds, desktop/setup). The shell needs oblio-core, found
-- through QML_IMPORT_PATH: here, because `//@ pragma Env` in shell.qml takes no $HOME or ~ (tested). env, so it
-- also works after `exec` and qs keeps the command line `qs -p PATH`
oblio.qs = "env QML_IMPORT_PATH=" .. oblio.shq(oblio.paths.core) .. " qs -p " .. oblio.shq(oblio.paths.shell)

-- a failure worth seeing: Hyprland's log and a notification
function oblio.report(what, err)
    local text = "Oblio: " .. what .. ": " .. tostring(err)
    print(text)
    if hl and hl.notification then
        pcall(hl.notification.create, { text = text, timeout = 15000, icon = "warn" })
    end
end

return oblio
