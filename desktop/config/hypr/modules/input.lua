-- Keyboard, mouse, touchpad: https://wiki.hypr.land/configuring/core/variables/#input

-- keyboard layout: the console's (KEYMAP in /etc/vconsole.conf), when it is also a desktop layout
local function console_layout()
    local f = io.open("/etc/vconsole.conf")
    if not f then return "us" end
    local layout = f:read("*a"):match("KEYMAP=\"?([%w_-]+)")
    f:close()
    local xkb = layout and io.open("/usr/share/X11/xkb/symbols/" .. layout)
    if not xkb then return "us" end
    xkb:close()
    return layout
end

hl.config({
    input = {
        kb_layout  = console_layout(),
        kb_variant = "",
        kb_options = "",
        -- focus, pointer speed, scrolling and key repeat are Settings' (SUPER+I, settings.lua)
    },
})

-- touchpad: three fingers sideways switches workspace, up makes the window fullscreen,
-- down closes it
hl.gesture({ fingers = 3, direction = "horizontal", action = "workspace" })
hl.gesture({ fingers = 3, direction = "up",         action = "fullscreen" })
hl.gesture({ fingers = 3, direction = "down",       action = "close" })
