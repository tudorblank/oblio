-- SPDX-License-Identifier: GPL-3.0-or-later
--
-- Hyprland for Oblio's login screen, run by greetd as the "greeter" user.
-- desktop/setup installs it as /etc/greetd/oblio-hyprland.lua.

local function exists(path)
    local f = io.open(path)
    if f then f:close() end
    return f ~= nil
end

-- keyboard layout: the console's, when it is also a desktop layout
local layout = "us"
local vconsole = io.open("/etc/vconsole.conf")
if vconsole then
    local keymap = vconsole:read("*a"):match("KEYMAP=\"?([%w_-]+)")
    vconsole:close()
    if keymap and exists("/usr/share/X11/xkb/symbols/" .. keymap) then layout = keymap end
end

-- machine facts from files only, as desktop/config/hypr/modules/env.lua reads them (no commands:
-- a process here blocks the compositor)
local function read(path)
    local f = io.open(path)
    if not f then return nil end
    local text = f:read("a")
    f:close()
    return text
end

local function virtual()
    local f = io.open("/proc/cpuinfo")
    local flags = ""
    if f then
        for line in f:lines() do
            if line:match("^flags") then flags = line .. " "; break end
        end
        f:close()
    end
    if flags:find(" hypervisor ", 1, true) then return true end
    local maker = (read("/sys/class/dmi/id/sys_vendor") or "") .. " " .. (read("/sys/class/dmi/id/product_name") or "")
    for _, name in ipairs({ "QEMU", "KVM", "VirtualBox", "innotek", "VMware", "Xen", "Parallels", "Bochs", "Virtual Machine" }) do
        if maker:find(name, 1, true) then return true end
    end
    return false
end
local vm = virtual()

-- NVIDIA as the only GPU; on PRIME laptops these would wake it (see env.lua)
local nvidia_only = exists("/proc/driver/nvidia/version")
local cards = 0
for n = 0, 15 do
    local dir = "/sys/class/drm/card" .. n
    if exists(dir .. "/dev") then
        cards = cards + 1
        local vendor = (read(dir .. "/device/vendor") or ""):gsub("%s+$", "")
        if vendor ~= "" and vendor ~= "0x10de" then nvidia_only = false end
    end
end
if cards == 0 then nvidia_only = false end

if nvidia_only then
    hl.env("LIBVA_DRIVER_NAME", "nvidia")
    hl.env("__GLX_VENDOR_LIBRARY_NAME", "nvidia")
    hl.env("NVD_BACKEND", "direct")
end

-- every monitor at 100%, like the desktop (desktop/config/hypr/modules/monitors.lua)
hl.monitor({
    output   = "",
    mode     = "preferred",
    position = "auto",
    scale    = 1,
})

hl.config({
    input = {
        kb_layout = layout,
    },
    cursor = {
        no_hardware_cursors = vm,
    },
    misc = {
        disable_hyprland_logo = true,
        force_default_wallpaper = 0,
        disable_splash_rendering = true,
    },
    ecosystem = {
        no_update_news = true,
        no_donation_nag = true,
    },
    animations = {
        enabled = true,
    },
})

hl.on("hyprland.start", function()
    -- the greeter exits once you log in; then this Hyprland exits and greetd starts your session
    hl.exec_cmd("qs -p /usr/share/oblio/greeter; hyprctl dispatch 'hl.dsp.exit()'")
end)
