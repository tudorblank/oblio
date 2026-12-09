# oblio-glass

Oblio's glass: one renderer for app windows and the shell's own surfaces (bar, dock, menus,
settings), drawn by Hyprland as a plugin. A fork of [hyprglass](https://github.com/hyprnux/hyprglass)
(BSD-3-Clause, see LICENSE). setup builds it against the installed Hyprland.

Its Lua API (`og` is `hl.plugin.oblio_glass`; live calls answer `true`, or `false` and the reason,
which is also logged, never Hyprland's config errors):

- `og.style(id, { field = number, ... })`: adds or replaces a style, at once. Every field in
  `STYLE_FIELDS` (src/Style.hpp) is required, nothing else is taken. `og.unstyle(id)` drops one.
  settings.lua declares the styles on every reload; the plugin keeps exactly those.
- `og.shapes(namespace, monitor, { { x, y, w, h, radius, strength }, ... }, styleId)`: the exact glass
  of a layer on a monitor ("" or nil: every monitor without its own), layer-local px; `radius` a
  number or `{ tl, tr, br, bl }` (negative = capsule), `strength` 0..1. Only these shapes get glass.
  `og.shapes(namespace, monitor)` takes them away.
- A window gets glass in a style by the tag `oblio_glass:<styleId>` (a window rule).
- Settings: `hl.config({ plugin = { oblio_glass = { layers = { enabled, live_resample, live_resample_fps },
  windows = { live_resample, live_resample_fps }, debug = { timers } } } })` (src/Config.hpp).
- `hyprctl -j oblio_glass status`: whether it runs, and why not. `hyprctl oblio_glass stats`: frame counts and
  GPU time, with `debug.timers` on.

Build: `make` (needs Hyprland's headers, `pkg-config hyprland`). `make test` checks the parts that
need no Hyprland (tests/), plain and with the address and undefined-behaviour sanitizers.
