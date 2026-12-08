-- Started with Hyprland: https://wiki.hypr.land/configuring/core/autostart/
require("lib.oblio")

-- what apps started over D-Bus or by systemd (portals, file pickers, Files) get from this session:
-- these, and the variables env.lua sets. Named one by one: --all once handed a test session's own
-- variables (its config folder) to every service, and they stay until the next login
local SESSION = {
    "DISPLAY", "WAYLAND_DISPLAY", "HYPRLAND_INSTANCE_SIGNATURE",
    "XDG_CURRENT_DESKTOP", "XDG_SESSION_TYPE", "XDG_SESSION_DESKTOP", "PATH",
}

hl.on("hyprland.start", function()
    local names = {}
    for _, list in ipairs({ SESSION, oblio.exported or {} }) do
        for _, name in ipairs(list) do names[#names + 1] = oblio.shq(name) end
    end
    hl.exec_cmd("dbus-update-activation-environment --systemd " .. table.concat(names, " "))
    hl.exec_cmd("/usr/lib/hyprpolkitagent/hyprpolkitagent")
    hl.exec_cmd(oblio.qs)
    -- without oblio-core the shell can't start (no bar, no dock): say why on screen, Hyprland's own notice
    local core = io.open(oblio.paths.core .. "/Oblio/Core/qmldir")
    if core then core:close() else
        oblio.report("the shell needs oblio-core", "not built yet; run desktop/setup (or oblio-desktop --rebuild)")
    end
    -- admin apps run with sudo/pkexec (GParted, ...) can open windows
    hl.exec_cmd("xhost +SI:localuser:root")
end)
