-- Oblio's Hyprland config: https://wiki.hypr.land/configuring/
-- Each part lives in modules/. settings.lua holds what you change in Oblio's
-- settings (SUPER+I) and wins over the modules.

require("lib.oblio")
require("modules.env")
require("modules.monitors")
require("modules.input")
require("modules.layout")
require("modules.decorations")
require("modules.glass")
require("modules.animations")
require("modules.misc")
require("modules.windowrules")
-- windows: focus helpers first, then floating mode and minimize/restore (fx), then the entry points
require("windows.focus")
require("windows.mode")
require("windows.fx")
require("windows.api")
-- Settings > Display's tries (it needs apply.lua's appliers only when called)
require("modules.display")
require("modules.binds")
require("modules.autostart")

-- what Settings manages, as data from the shell (modules/apply.lua): last, so it wins over the
-- modules; loaded by hand, so the shell saving it doesn't reload Hyprland
require("modules.apply")
oblio.load_settings()
