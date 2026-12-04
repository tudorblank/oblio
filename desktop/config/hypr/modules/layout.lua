-- Tiling layouts and gaps: https://wiki.hypr.land/configuring/layouts/dwindle-layout/
-- Oblio's per-workspace floating mode (SUPER+T) is in windows/mode.lua.

-- the layout and the gaps are Settings' (SUPER+I): settings.lua applies them (modules/apply.lua)
hl.config({
    dwindle = {
        preserve_split = true,
    },
    master = {
        new_status = "master",
    },
    scrolling = {
        fullscreen_on_one_column = true,
    },
})
