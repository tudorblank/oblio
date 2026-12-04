-- Environment variables: https://wiki.hypr.land/configuring/core/environment-variables/
-- Also works out what kind of machine this is, for the other modules.

require("lib.oblio")

-- Machine facts from files only (no commands: this runs at every config load, and a process here
-- blocks the compositor; three took ~6-8 ms a load). desktop/greeter/hyprland.lua reads them alike.
local function read(path)
    local f = io.open(path)
    if not f then return nil end
    local text = f:read("a")
    f:close()
    return text
end

-- a virtual machine: the CPU's "hypervisor" flag (x86), else the maker the firmware names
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

-- the GPUs' PCI vendors (/sys/class/drm/cardN; numbers can have gaps)
local GPU_SLOTS = 16
local function gpus()
    local list = {}
    for n = 0, GPU_SLOTS - 1 do
        local dir = "/sys/class/drm/card" .. n
        if read(dir .. "/dev") then list[#list + 1] = (read(dir .. "/device/vendor") or ""):gsub("%s+$", "") end
    end
    return list
end

local NVIDIA = "0x10de"
local cards = gpus()
oblio.vm = virtual()
oblio.nvidia = read("/proc/driver/nvidia/version") ~= nil
-- NVIDIA is the only GPU (no AMD/Intel one next to it, as on PRIME laptops)
oblio.nvidia_only = oblio.nvidia and #cards > 0
-- (a card without a PCI vendor, like the firmware's framebuffer, doesn't count)
for _, v in ipairs(cards) do if v ~= "" and v ~= NVIDIA then oblio.nvidia_only = false end end
-- more than one GPU (a PRIME laptop): the second one sleeps until something asks for it
oblio.hybrid = #cards > 1

-- the variables set here, for autostart.lua to hand on to D-Bus and systemd services
oblio.exported = {}
local function env(name, value)
    hl.env(name, value)
    oblio.exported[#oblio.exported + 1] = name
end

-- Qt apps take colors, light/dark, accent, fonts and file dialogs from the GTK theme
-- (Settings > Appearance), and follow it live
env("QT_QPA_PLATFORMTHEME", "gtk3")

-- GTK 4 draws with Vulkan by default, and starting Vulkan wakes every GPU: on a hybrid laptop each
-- GTK 4 app (Files) waited ~1.4 s for the sleeping NVIDIA GPU (2.2 s to open, measured). OpenGL draws
-- on the GPU that drives the screen and lets the other one sleep (0.7 s)
if oblio.hybrid then env("GSK_RENDERER", "ngl") end

env("XCURSOR_THEME", "capitaine-cursors")
env("XCURSOR_SIZE", "24")
env("HYPRCURSOR_SIZE", "24")

-- only when NVIDIA drives everything: on a PRIME laptop these would send every video and
-- X11 app to the NVIDIA GPU and keep it awake; there `prime-run APP` uses it for one app
if oblio.nvidia_only then
    env("LIBVA_DRIVER_NAME", "nvidia")         -- video decoding
    env("__GLX_VENDOR_LIBRARY_NAME", "nvidia") -- OpenGL
    env("NVD_BACKEND", "direct")
end
