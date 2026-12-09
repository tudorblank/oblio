-- Oblio's glass: the oblio-glass plugin (desktop/glass), built by desktop/setup against this
-- Hyprland. It draws glass behind the shapes the shell sends (og.shapes) and behind windows a glass
-- style tags oblio_glass:<style> (Settings > Appearance > Styles; the styles come with og.style).
-- Missing, or paused after a Hyprland update until setup builds it again: glass styles draw as blur.
require("lib.oblio")
local so = oblio.paths.glass
local f = io.open(so)
if f then
    f:close()
    hl.plugin.load(so)
end

local og = hl.plugin.oblio_glass
if og and og.unstyle then
    -- layers: only the shapes the shell sends; what moves behind them resampled at the screen's rate
    hl.config({ plugin = { oblio_glass = { layers = { enabled = true, live_resample_fps = 0 } } } })
elseif og then
    og.config({ enabled = false }) -- an older build, which draws until the next login: no glass
end
