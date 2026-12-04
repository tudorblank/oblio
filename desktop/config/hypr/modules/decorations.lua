-- Borders, rounding, shadows, blur: https://wiki.hypr.land/configuring/core/variables/#decoration

hl.config({
    -- border size and colours, rounding, the shadow and the blur's look come from Settings
    -- (settings.lua, modules/apply.lua)
    general = {
        -- drag a window's border or the gap next to it to resize
        resize_on_border        = true,
        extend_border_grab_area = 30,
        allow_tearing = false,
    },

    decoration = {
        rounding_power = 2,

        active_opacity   = 1.0,
        inactive_opacity = 1.0,
        dim_special      = 0.3, -- dims what's behind the scratchpad

        blur = {
            enabled = true,
            special = true,
        },
    },
})
