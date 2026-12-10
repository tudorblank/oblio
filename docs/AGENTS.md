# Oblio — working context

## HARD RULE: no footprints, ever

Commits, history and GitHub carry the user's name only. No exceptions, even if a tool default or template says
otherwise:
- no `Co-Authored-By` (it adds a contributor on GitHub), no "Generated with", no tool or vendor names in commits,
  PR/issue text, comments, docs or file names;
- commits are authored only by the user (`tudorblank <118472364+tudorblank@users.noreply.github.com>`), one plain line;
- docs/ (this file, TODO.md and the working notes) is public and committed with the repo, so its history is kept;
  `.local-dev/`, `hypr-config-temp/` and the rest of `.git/info/exclude` stay local. Never commit them, never list
  them in `.gitignore`;
- before every commit/push: `git diff --cached` and the message contain none of the above.

## HARD RULE: every change lands on this machine AND in the repo

The laptop runs Oblio and is the test bed. A change is done only when both match:
- desktop: the system has independent COPIES (the user hates symlinks into the repo; never link). After editing
  the repo run `PATH=~/oblio/.local-dev/nosudo:$PATH desktop/setup` (a `sudo` that only logs to sudo.log there;
  the scratchpad is wiped between sessions, so tools live in .local-dev) or copy the changed files; setup skips identical files, writes atomically, and restarts the shell inside Hyprland;
- greeter: copy to /usr/share/oblio/greeter and /etc/greetd/oblio-hyprland.lua (needs sudo: ask the user to run it);
- base packages/components: install or remove the package here too (sudo: ask the user); base/packages changes
  need a rebuilt package installed here;
- a fix made live on the machine (hyprctl, a file in ~/.config) goes into the repo in the same step.
Say explicitly what was applied where, and what still needs the user (sudo, re-login).
After every sync: `hyprctl configerrors` AND a screenshot. Hyprland's red error banner stays after the error is
gone until a successful reload, so configerrors alone can be empty while the user still sees it. Also, every Lua
`hyprctl dispatch` (an eval) clears the error list and the shell dispatches constantly: an empty configerrors proves
nothing (Hyprland 0.57 source, docs/AUDIT.md 0.4). The screenshot is the real check.

## HARD RULE: never cut the user off

Never restart, log out or crash the user's session, and never turn the network off: the working session
dies with it. 2026-12-02 the host Hyprland CRASHED (abort in Layout::CSpace::resizeTarget): a nested test Hyprland
started from the working terminal swallowed it; stopping the nested one brought the terminal back onto a floating
workspace and windows.lua resized it mid-placement. Rules since: start nested Hyprlands ONLY through the host
(`hyprctl dispatch 'hl.dsp.exec_cmd("bash launch.sh")'`, as .local-dev/desktop-spike/session.sh and
swallow-crash/run.sh do), never from the terminal; never resize/float a hidden or unmapped window in Lua.

## The user and the rules

- Building **Oblio**, a personal Arch distro on CachyOS repos/kernels/tuning, plus its own desktop on Hyprland.
  Written "Oblio" wherever people read it; lowercase only where required (os-release ID, package/file names).
- Commit/push only when asked. The repo is public: https://github.com/tudorblank/oblio
- Style: terse, minimal comments, no "fingerprints" (explanatory essay comments). Comments only where non-obvious.
- The user wants things **tested, not assumed**. When something can't be tested, say so. They get frustrated by
  being asked to relay test results: test yourself in the VM harness (below) whenever possible.
- Plain language in explanations; the user is learning Linux internals as they go.
- Philosophy: minimal, fast, best practices, but **works on any hardware** like CachyOS (hardware detection via chwd,
  full firmware, all Cachy kernels). Don't trim things just because the user's own machine doesn't need them.

## The user's machine (host)

A laptop running **Oblio itself** (installed from the Oblio ISO, desktop via `oblio-desktop`). Work happens on it
directly, on real hardware.
- Ryzen 7 5800H (Vega iGPU) + RTX 3050 Ti Mobile (PRIME hybrid, chwd nvidia-open-dkms.prime), ~6 GB RAM,
  512 GB NVMe, MT7921 Wi-Fi (iwd), battery BAT1, backlight amdgpu_bl1. Screen eDP-1 1920x1080@165 at scale 1
  (the user's choice: layout coords = pixels, 1920x1080). The iGPU drives the screen. dGPU runtime D3 works (suspended at idle);
  NVIDIA env vars are only set when NVIDIA is the only GPU (oblio.nvidia_only), tested with nested Hyprland.
- Desktop apps: Files = Nautilus (2026-11-25: Thunar was too slow and awkward, removed with oblio-gtk-module; Dolphin
  was planned then dropped: its theming outside Plasma needs plasma-integration = 164 pkgs incl. KWin and a KDE portal),
  GTK-first, adw-gtk-theme, ffmpeg explicit
  (Zen loads system libavcodec for H.264).
- Desktop installed as copies: ~/.config/hypr, ~/.config/oblio-shell (shell state: ~/.local/state/quickshell/by-shell/oblio).
- .local-dev/ has vpointer/ (clicks) and nosudo/ (setup sync); the VM harness and hypr-config-temp/ aren't here.
- Updates live: /etc/pacman.conf has [oblio] (backup .bak.20261123-231736), key lsigned, oblio-update installed.
- Locale: Europe/Bucharest, en_US.UTF-8 with ro_RO formats, `us` keymap, fish shell.
- Desktop defaults the user chose: click to focus with scroll following the pointer (follow_mouse 2), touchpad
  natural scrolling, 100% scale. Battery: `acpi -b` (in the base); the bar will use UPower.
- Build/lint tools installed 2026-12-08: cmake, ninja, clang (clang-tidy), clazy, shellcheck.
- Before VM tests: `sudo pacman -S qemu-desktop edk2-ovmf` (not in the base) and check KVM works.
Previous machine (desktop PC, CachyOS + KDE, Ryzen 9 5950X, RTX 2080 Super, two 1440p monitors DP-2/DP-3) is no
longer the work machine.

## Layout

```
Four top-level folders: base/ (what an installed system is made of), desktop/, tools/ (installer + tooling),
iso/ (only ISO things), assets/ (the user's logo PNGs; README header = <picture>, a <source> per theme: follows the system theme, so it only switches for
                           GitHub users on "Sync with system", tested by the user).
base/config/components/*.conf  one per component (no number prefixes; order doesn't matter): NAME, INFO, OPTIONAL,
                           PACKAGES, SERVICES, USER_SERVICES, DISABLE_SERVICES
base/config/pacman.conf    template; Cachy repos inserted per CPU at "# @CACHYOS_REPOS@"
base/config/btrfs.conf     subvolumes (@ @home @root @srv @cache @log @tmp @docker), mount options
base/config/limine.conf    timeout 1, quiet, default_entry 2, Oblio branding
base/packages/oblio-hooks  os-release/lsb-release branding hooks, reboot-required notice
base/packages/oblio-settings  oblio-update, oblio-desktop (downloads an exact commit, runs desktop/setup; --update SHA;
                           OBLIO_SOURCE overrides the URL for tests), fish prompt (/etc/fish/functions, no exit status), mkinitcpio drop-in, Limine cmdline +
                           BOOT_ORDER, networkd files, resolved drop-in, snapper template, oblio-snapshot, paccache drop-in
tools/installer/oblio-install  gum TUI (keyboard, locale, timezone, disk erase/manual, LUKS, kernel, components,
                           user); `--answers FILE` = unattended (used for VM tests). OBLIO_ROOT = repo root (../..)
tools/installer/engine.sh  the install steps (home_folders: trims TEMPLATES/PROJECTS from /etc/xdg/user-dirs.defaults,
                           runs xdg-user-dirs-update as the user); works from the Oblio ISO (prebuilt repo) or a plain Arch ISO (builds
                           base/packages in ~/oblio-packages, removed afterwards)
tools/installer/oblio-repos  CPU level (znver4/v4/v3/generic) -> repo blocks, mirrorlist packages
desktop/config/fastfetch/  config.jsonc + oblio.txt: the ball, 43x20, FINAL version refined by hand by the user (2026-11-25):
                           never regenerate or overwrite it. Colors are the terminal's own (ANSI "green"), never hex.
                           Earlier attempts and the user's favourites live in the local fastfetch/ folder (not committed).
tools/build-packages, tools/oblio-vm (run/install/reset; run uses virgl 3D + grab-on-hover)
iso/build-iso              overlay on archiso releng (iso/airootfs, iso/packages.x86_64), needs sudo + archiso; the
                           ISO's /usr/share/oblio mirrors the repo (base/, tools/installer/, repo/)
desktop/setup              (since 2026-12-04: step_* functions, build_component NAME SRC PKGS DEST = mktemp build +
                           mv --exchange, stamp = sources + pacman -Q of ABI packages; no-op runs do no sudo/reload/
                           restart; dropped unedited files removed via the manifest; keeps the desktop source in
                           ~/.local/share/oblio-desktop/src; `setup --rebuild` = builds only, run by oblio-desktop
                           --rebuild after every oblio-update pacman run. oblio-desktop installs only SIGNED releases:
                           CI .github/workflows/desktop.yml publishes oblio-desktop-SHA.tar.gz + .sig + latest.asc to
                           release "desktop" (newest 5), verified with gpgv against the oblio-keyring key;
                           OBLIO_SOURCE = a release-like folder URL, OBLIO_KEYRING overrides the key)
                           installs the desktop on any Arch-based system; desktop/config/X -> ~/.config/X,
                           desktop/oblio-shell -> ~/.config/oblio-shell (copies only, no --link; identical files
                           skipped, others replaced via rename; a hypr file is kept as .bak.DATE only if the user
                           edited it since the last install: checksums in ~/.local/state/oblio-desktop/installed.sha256;
                           the shell folder is never backed up). Downloads SF Pro + WhiteSur (pinned, sha256), sets
                           restarts the portal if it lacks
                           Settings, records the desktop version, restarts the shell LAST. The theme itself is
                           applied by the shell (SystemTheme/apply-theme), not by setup.
desktop/config/hypr/       (since 2026-12-04 late: modules/windows.lua is gone: windows/{focus,mode,fx,api}.lua +
                           lib/state.lua + lib/channel.lua; channel v1 = "oblio1 EPOCH SEQ VERB ARGS" (spec in
                           lib/channel.lua, verbs leave/arrive carry a deadline ms, epoch lines on rotation, the shell
                           reads from an offset); the shell enters Lua ONLY through oblio.call(1, verb, ...) (verbs listed
                           in windows/api.lua: toggle_app focus restore close ready done desktop_keys display_try/keep/
                           revert); menu keys = Quickshell GlobalShortcuts via hl.dsp.global("quickshell:oblio-search|
                           -settings|-close") (`qs ipc call menus request search toggle` still works); display tries
                           live in modules/display.lua (deadline survives shell crashes and reloads); binds.lua is one
                           table {keys, action, desc, opts} (duplicates reported; mouse:272 hook lives there); env.lua
                           reads sysfs/cpuinfo, no processes. Settings: services/SettingsSchema.qml = every key's
                           default/range/label, settings.json version 2 (focusMode hover|clickScroll|click, lockWallpaper
                           same|own, terminal, fileManager), `qs ipc call settings set K V` answers ok or the error;
                           pages registered by id in services/SettingsPages.qml, most rows generated from the schema)
                           (since 2026-12-04: lib/oblio.lua first = paths, oblio.shq, constants; modules/apply.lua
                           applies settings.lua, which is DATA `return { version = 1, settings, monitors, styles }`
                           loaded with an empty env (old code format still runs once); the modules keep only what
                           Settings doesn't manage; shell side: services/Hypr.qml = the only Lua encoder/dispatcher +
                           Hypr.request over the socket, services/HyprConfig.qml writes/applies settings.lua (its text is a function built only when written or
                           on configreloaded, NOT a binding: as a binding it cost 8.6 ms per slider step),
                           Settings.qml is a store only; rules in docs/CONVENTIONS.md)
                           hyprland.lua requires modules/*.lua (env monitors input layout decorations animations misc
                           windowrules windows binds autostart), then dofile()s settings.lua (panel output, not in repo).
                           Machine bits are detected at runtime in env.lua (oblio.vm, oblio.nvidia) and input.lua
                           (kb_layout from vconsole). windows.lua = minimize/show desktop/tiling<->floating (global `oblio`).
                           NEVER create ~/.config/oblio. Panel state: Quickshell.statePath("settings.json").
desktop/greeter/            login screen: shell.qml/Login.qml/Backdrop.qml -> /usr/share/oblio/greeter, hyprland.lua
                           template -> /etc/greetd/oblio-hyprland.lua; greetd runs `start-hyprland -- --config ...`
                           as user `greeter` (home is /, not writable); state in /var/lib/oblio-greeter.
                           Redesigned 2026-11-25 (Noctalia-like: clock top, one frosted card 84 px above the bottom,
                           palette copied from Theme.qml in shell.qml `theme`). Per user: /var/lib/oblio-greeter/users/NAME
                           (setup makes it, owned by the user) gets `wallpaper` + `look.json` {mode, accent} from
                           apply-theme (OBLIO_LOCK_WALLPAPER). PAM: first hidden prompt gets the password, later
                           prompts show in the field (root.prompt). Test: copy to scratch, sed the /var/lib path, run
                           `timeout 7 qs -p DIR` (Overlay + exclusive keyboard for those seconds; Greetd unavailable).
desktop/oblio-shell/       (since 2026-12-08: controls/ = primitives reading only Theme/Icons; surfaces/ = Overlay, Card,
                           GlassShape, Popover, ColorPicker, Avatar, Swatches, MenuEntry; settings/kit/ = rows, groups,
                           OptionRow/OptionList, SchemaPage, PartPage, DraftBanner; settings/bar|styles|edges = editors;
                           every file Bound + typed: follow docs/CONVENTIONS.md)
desktop/oblio-shell/       Quickshell shell -> ~/.config/oblio-shell, run as `env QML_IMPORT_PATH=~/.local/lib/oblio-core/qml
                           qs -p ~/.config/oblio-shell` (oblio.qs in lib/oblio.lua; env keeps qs's cmdline `qs -p ...`). `//@ pragma ShellId oblio` pins the state dir to by-shell/oblio (default id
                           = md5 of the shell.qml path). Folders, imported as `import qs.<folder>` (singletons work):
                           services/ (Settings, Theme, Displays), controls/ (primitives: Theme + Icons only), surfaces/
                           (Overlay, Card, GlassShape, Popover, MenuEntry, ColorPicker, Swatches, Avatar: read services),
                           dock/ (Dock, DockItem, DockMenu), settings/ (SettingsPanel), settings/kit/ (SettingGroup,
                           SettingRow, OptionRow, OptionList, SchemaPage, PartPage, DraftBanner), settings/pages/ (one
                           file per page), settings/bar|styles|edges/ (page editors). Nested folders: qs.settings.kit.
                           Dock drag: one list pinned + "|" + others (shownList), drop left of "|" pins; nothing pinned
                           = no "|" (first pin via right-click). Under each icon one dot per window (max 4; accent when focused, faint when all minimized), no badge. Settings.qml applies Hyprland choices live (hyprctl
                           dispatch hl.config) and writes ~/.config/hypr/settings.lua (dofile'd: no auto-reload, which
                           would wipe windows.lua state). `qs -p ~/.config/oblio-shell ipc call settings set K JSON`
desktop/oblio-shell/bar/    Bar.qml (EdgePanel on any edge). ISLANDS = groups of widgets, any number, in order along the bar:
                           Settings.opts.barWidgets = [{ uid, style: continuous|scattered, widgets: [{ uid, type, ...options }] }]
                           (the old { start, center, end } object still reads as 3 islands; JsonAdapter gives back a
                           list that is NOT a JS Array: Array.isArray fails, test .length). Since 2026-12-10 one file per piece:
                           BarLane (an island; registers itself with the bar), BarSlot (padding + island/hover + widget
                           file; closes its popup when it dies), BarMetrics (typed sizes, bar.m), bar/parts/ (IconValue,
                           BarFlow, BarCell, BarLabel), bar/popups/<Type>Popup.qml, one shared Popover, right-click menu.
                           Placement (Bar.starts, the one source; follows the bar's ANIMATED length on purpose): island i of n at i/(n-1) of the free travel
                           (first at start, last at end, 3 = middle centered), clamped by neighbours; a lone island
                           centered; only the first and last stretch (spacers with expand) into the room next to them.
                           Fit length packs them. barIslands "bar" (one surface) | "sections" (each island its own;
                           scattered = one per widget). BarWidget.qml (base: `length` along the bar, `vertical`, entry,
                           opt(), popup, activated/scrolled), widgets/*.qml one per type.
                           Catalog + editing in services/BarWidgets.qml (add/move/remove widgets, addIsland/removeIsland/
                           moveIsland/setStyle); settings/bar/BarLayout.qml = editor (island rows: style, move, delete; drag
                           chips between islands; Add island). Tested 1/2/3/4 islands, full/fixed/fit, left edge.
                           Island spacing (px) = Grid spacing, only BETWEEN widgets. BarWidget.reveal (0..1) scales the
                           slot's padding: a widget that comes and goes animates reveal + length (Media: lingers 1.5 s after
                           it would hide, keeps its last title/art meanwhile, slides open/shut). Clock option size = % of the
                           bar's thickness (25-75). Bluetooth popup: adapter name = BlueZ Alias, set with busctl as the user
                           (Quickshell's adapter.name is read-only), discoverable toggle; bar option battery of the device.
Battery                    services/Battery.qml (singleton, started from shell.qml so alerts work without the widget):
                           state/estimate/short(); alerts via notify-send (Oblio's own cards) when `low` (discharging and
                           <= batteryLow) or `high` (charging and >= batteryHigh) becomes true, and at start. Settings >
                           Battery page; keys batteryAlertLow/batteryLow/batteryAlertHigh/batteryHigh. Tested: low alert card.
                           Since 2026-12-04: once per discharge/charge, re-armed 3 % back past the level or on a phase
                           change, "already alerted" kept across reloads (PersistentProperties), levels taken after 1 s still.
Wallpaper                  services/Wallpaper.qml (draft/edited/dirty/apply like Displays; pick() opens QtQuick.Dialogs
                           FileDialog/FolderDialog = GTK's chooser via QT_QPA_PLATFORMTHEME, window class "qs", floated
                           by windowrules; SettingsPanel hides while Wallpaper.picking). wallpaper/WallpaperWindow.qml =
                           Background layer "oblio-wallpaper" per screen, crossfade. settings/pages/WallpaperPage.qml:
                           two slots (DropArea keys oblio/wallpaper + text/uri-list), folder grid (since 2026-12-09:
                           a GridView as tall as the visible part, following the Settings page's Flickable (found by
                           walking up parents), thumbnails cache: false; the FolderListModel lives in Wallpaper.qml:
                           pictures, pictureCount, need/release, only while the page is shown;
                           DragArea + a ghost Thumb with Drag.active/drop()). misc force_default_wallpaper 0, no logo.
                           Settings keys wallpaper, wallpaperLock (the lock picture), lockWallpaper same|own, wallpaperFolder.
Profile + colors           services/User.qml (name, getent full name, ~/.face copy via FileDialog, version bumps faceUrl
                           "?v=N" so images reload; apply-theme copies ~/.face -> greeter users/NAME/avatar),
                           surfaces/Avatar.qml, sidebar header in SettingsPanel (hover = Edit). surfaces/ColorPicker.qml:
                           own overlay window (wheel = Shapes ConicalGradient + RadialGradient, hue 0 at 3 o'clock going
                           counter-clockwise = atan2(-dy, dx)); Swatches' rainbow swatch opens it; Enter in its hex
                           field applies.
Dock previews              dock/DockPreviews.qml: strip layer "oblio-previews" along the dock's edge, mask = card; tiles
                           per window (ScriptModel over app.windows), ScreencopyView of toplevel.wayland (works for
                           minimized windows too), captureFrame() on a shared 30 fps timer (live = screen rate, ~15 %
                           CPU; 30 fps ~9 % with 2 tiles, 0 when closed). Hover logic in Dock.qml (hoverIcon/pressIcon/
                           syncPreview: 450 ms to open, instant switch, 280 ms grace, 1.5 s hold after an X).
                           describe() splits "X — App" titles into title App + note X. Motion: layout() is the one
                           source (length/depth from the tile count, middle from the icon); ONLY length, depth and
                           middle animate (Behaviors enabled once settled and open), x/y are arithmetic on them.
                           Never put Behaviors on x and on something x depends on: they fight (the "struggling"
                           card). Tiles = ListView (add/remove/displaced transitions, clip). Fresh card appears in
                           place; closing freezes (shownApp, shownIcon) and only fades + sinks.
Minimize / restore         CONTRACT (header of windows.lua + services/Windows.qml): windows.lua owns windows, phases
                           (s.fx: covering -> leaving | placing -> arriving -> showing), focus, layout and ALL timings
                           (FLIGHT 200 sent with go, HOLD 250 = showing, ends with drop; SETTLE 160:
                           tiled neighbours ~85 % moved, measured; DEADLINE per phase: no report -> Lua finishes the phase).
                           The shell (dock/Genie.qml) only draws and reports ready / done; Lua answers ready with go.
                           finish(address) ends any phase at once (deadlines, finish_running, reload); phase numbers keep an
                           old deadline off a re-entered phase. A new minimize/restore/focus/toggle_app first finishes
                           every running one (finish_running); toggle_desktop's batch runs side by side (`together`).
                           Reports carry the way (out|in) so a dropped flight's late report can't end the next.
                           Hyprland window objects are userdata, not tables (type(w) ~= "string").
                           minimize: leave -> picture over window -> ready -> conceal (tag "oblio-hidden" rule:
                           opacity 0 override both states, no_anim) + focus_previous -> go -> flight -> done -> move to
                           special (gap closes after). restore: conceal, place, arrive at once (picture readied
                           unseen in the icon) -> ready; go when ready AND (only if tiled neighbours move or the
                           workspace switches) SETTLE passed -> flight into the real rect -> done -> unconceal (showing) -> drop.
                           services/Windows.qml is the shell's ONLY way to windows.lua (toggleApp/focus/restore/close,
                           address, isMinimized); everything goes over Hyprland.dispatch (socket), never a hyprctl process.
                           Preview tiles: a window that changes size loses its non-live capture for good: re-attach
                           captureSource when !hasContent. Middle click on a tile closes (Dock.closeWindow, like X).
                           Channel: Lua -> shell = lines `EPOCH SEQ VERB ARGS` appended to $XDG_RUNTIME_DIR/oblio-fx
                           (EPOCH = new hex id per Lua state, SEQ counts within it; the shell restarts on a new epoch
                           and ignores old-format lines; since 2026-12-04, fixes dropped messages after a reload) (FileView
                           watch, ~10 ms; `qs ipc call` cost ~50 ms per message and froze the window ~200 ms);
                           shell -> Lua = Hyprland.dispatch (socket, no process). Measured: motion starts at 68 ms,
                           minimize done at 328 ms. Hyprland IPC reports FINAL geometry at once (can't detect
                           animation end); the neighbour spring overshoots and settles ~550 ms.
                           set_prop: "opacity" = focused alpha only, "opacity_inactive" the other, -1 = blurred ghost,
                           no clean unset -> tag + rule. Local functions must be defined above callers (an error
                           there only shows when dispatching by hand). Capture letterboxes: draw at window size +
                           Scale. Hyprland fades in every newly mapped layer (no_anim rule doesn't stop it): the fx
                           layer stays mapped at 1x1 and grows. Preview tiles of minimized windows restore that
                           window; dockMutedMinimized desaturates them (MultiEffect saturation -0.7).
                           Showing a window again: a window back from special:minimized FADES IN (~150 ms) even with
                           no_anim (global or rule); untag under an "oblio-still" (no_anim) tag + the picture (live,
                           exact, click-through) stays 250 ms after done. Measured flat with a 1-px sampler
                           (grim -g "X,Y 1x1" -t ppm) across the swap. The window gets focus when its flight starts.
Motion                     controls/Anim.qml (Theme.motionNormal / motionQuick, OutCubic): the shell's one animation
                           spec. EVERY shell duration goes through Theme.ms(t) (t = ms at Oblio's own pace) so
                           Settings animations (on/off) + animationSpeed (50..200 %) scale it; never write a bare
                           `duration: N`. Hyprland: modules/animations.lua keeps a `base` table of leaves and
                           oblio.animate(factor, on) re-applies them (speed * factor) + animations.enabled, sets
                           oblio.motion (0 when off); settings.lua calls it (guarded). windows.lua ms() scales
                           FLIGHT/SETTLE/HOLD/deadlines by oblio.motion (tested: off -> go 1 ms, 200 % -> 100 ms,
                           minimize/restore fine both ways). Timer intervals (hover grace etc.) are NOT animations.
Dock icon position         Settings dockAlign start|center|end, used only when dockShape full or dockLength fixed
                           (Dock.qml align/place(); the Grid is placed by x/y, not centerIn).
services/Network.qml        thin wrapper over oblio-core Connectivity (since 2026-12-08, 3.2): iwd + networkd over QtDBus on
                           its own system-bus connection, signals only (no processes, no timers but named deadlines),
                           NetworkModel keyed by object path, an iwd password agent (/oblio/network/agent; the password
                           lives in memory for one connect only) + signal-level agent (/oblio/network/signal), busy
                           phase + actionFailed(code), enterprise = message only, one Wi-Fi device. TEST-ONLY env:
                           OBLIO_NETWORK_BUS=<private bus> (mock iwd: desktop/core/tests/mock_iwd.py),
                           OBLIO_NETWORK_READONLY=1 (every action refused: nested copies on the real bus). Never act on
                           the real iwd in tests. Introspecting qs's system-bus names is denied to the user (policy). Bluetooth: Quickshell.Bluetooth. Notifications:
                           services/Notifications.qml: each notification -> a plain ENTRY (key, app, icon, summary,
                           body, image, time, critical, transient); history (non-transient, max 100, files-only
                           images; since 2026-12-09 saved by oblio-core NotificationStore: {version:1, items, readAt},
                           QSaveFile off the GUI thread, 100 ms write delay, a broken file moved to .bak-DATE, a newer
                           or unreadable one held, the reloaded shell's store makes the old one flush first; was:
                           images) + readAt saved in statePath notifications.json; live[key] = the server object
                           while the app keeps it (actions); keepOnReload true since 2026-12-04 (re-linked to their
                           entries via PersistentProperties; history = plain property + FileView.setText, no JsonAdapter,
                           no self-watch; replaced notifications followed through the object's change signals;
                           expire on timeout / never shown, dismiss only on a user close). Toast timeout: app's (min 3 s) or
                           7 s. Since 2026-12-10 the SERVICE owns each card's time: clocks[key] (total, left, since; ElapsedTimer),
                           one expiry timer, hold(key, on) while hovered; leave(key, why) starts the fold, Toasts reports
                           folded(key) at its end and only then is the app's notification released (one replaced meanwhile
                           opens again in its place). Toasts only draws: a Column (a ListView's delayRemove froze the
                           place of cards folding at once), the line in 16 ms steps (an XAnimator saved nothing), the
                           cards stay on the screen they came on. `now` ticks only while a card exists (need()). Card = entry, never the server object. Tested: countdown, fold, restart keeps
                           history + unread, open = read, transient not stored.
Bar scale                  BarWidgets.metrics(thickness) = THE ONLY ratios on the bar (icon square, text, small
                           text, picture, cell, dot, pill, gap, pad, padIsland, inset). Bar.qml `m`, BarWidget `m`;
                           never `thickness * N` anywhere else. Icons in the bar are controls/Glyph.qml: fits the
                           glyph's INK (TextMetrics.tightBoundingRect) into a size square, centered (measured: all
                           icon ink mids equal, bar center within 0.5 px). Islands move by dragging their header
                           (BarLayout IslandMark, BarWidgets.placeIsland). Dropdown tags sit on the label's baseline.
services/Menus.qml          open shell menus -> Hyprland submap "oblio-menu" (binds.lua: SUPER+Q/I close; Escape leaves
                           it when no oblio-* layer exists = the shell is gone; SUPER+SHIFT+R restarts the shell by hand,
                           ALT+SHIFT+R in a VM: no automatic restart, user decision D5);
                           surfaces/Popover.qml = full-screen overlay + card (used by bar widgets, DockMenu).
desktop/oblio-shell/edges/  the desktop-space engine. EdgePanel.qml (Scope, per screen): settings by prefix
                           (Settings.opts.<prefix>Edge/Shape/Roundness/Length/LengthPercent/Mode/Size; bar and dock
                           never share an edge: Settings.keepEdgesApart over the list Settings.edgePanels; EdgeConfig.qml = the
                           typed settings; EdgeSurface.qml = Surface + glass, only while drawn; look = Styles.look(prefix), namespace
                           "oblio-<prefix>", ONE panel surface, no Variants),
                           space (reserves gap+thickness; floating gap 8, attached/full 0), placement (side panels
                           between top/bottom ones via services/Space.qml), always/autohide/smart, slide animation,
                           hover strip, mask. TWO layer surfaces: the panel (ExclusionMode.Ignore, so it sits exactly at
                           the screen edge and smart-hide math is exact) + a 1x1 "oblio-space" surface anchored to the
                           edge that only reserves (tested: Hyprland honours a single-edge 1x1 exclusive zone).
                           Surface.qml: shape only (fill + line given), drawn for the bottom edge and rotated. Smart hide: Space.covered().
                           Content (Dock, Bar) = children in contentItem + contentLength. Tested: gaps equal on all
                           sides (gaps_out + 2 px border), every shape on bar and dock, left/right dock (vertical drag),
                           aspects, autohide, smart. Settings: settings/edges/EdgeSettings.qml shared by BarPage/DockPage,
                           ShapePicker draws previews with Surface.
Styles (2026-11-25)        services/Styles.qml = the ONE source of material/opacity/tint (no look settings on Bar/Dock/
                           Windows pages any more; inactiveOpacity and the blur toggle are gone). USER RULES (they
                           decided): only Default ships (no bar/dock/panels styles); every shell part falls into
                           Default automatically, apps NEVER do (only added by hand); a target in a user style is
                           NOT offered by any other style's picker (Styles.free); Default takes no targets, its
                           chips aren't removable. ALL menu-like surfaces are ONE part "menus" (bar popups,
                           right-click menus, dock previews, notification toasts, color picker; namespaces
                           oblio-popup/-previews/-notifications); settings and search stay separate. A new menu
                           -> Styles.look("menus") + its namespace in Parts. Blur is per style now (Round 4
                           under desktop/glass: oblio-glass draws it; Hyprland's one blur follows Default).
                           Settings.opts.styles = [{ uid, name, material solid|blur|glass(disabled in UI), opacity,
                           tint, tintLight (theme|#hex), targets }], "default" always first. Targets: parts (bar dock
                           menus settings search: namespaces[] + floor = ignore_alpha), "apps", "app:CLASS"
                           (class = desktop entry startupClass || id, Apps.installed). Shell surfaces: Styles.look(part) -> { tint, fill, line } (fill
                           alpha kept above floor while blurred). Hyprland: one NAMED rule per target
                           ("oblio-style-<target>"): layer rule blur + ignore_alpha; window rule opacity "a override
                           a override" + no_blur, class "(?i)^(X)$", "apps" = negative:(?i)^(own classes)$ so rules
                           never overlap. Applied live (Hyprland.dispatch, gone ones sent with enabled = false) and
                           written into settings.lua (Settings.writeHypr, also on load). Genie flies window pictures
                           at Styles.appOpacity(appId). UI: settings/styles/StyleCard.qml (one per style, chips, rename,
                           trash) + TargetPicker.qml (PopupList with a search header). Theme.panel removed; Theme.popup
                           is only for lists/labels drawn INSIDE a surface (PopupList, tooltips, banners).
                           Tested live on the laptop: new style, search, add app (translucent + blur), solid (no blur),
                           × (opaque again), rename, trash, bar solid/blur via settings.json, hyprctl reload restores,
                           minimize/restore of a translucent window. Tint can't reach app windows (no Hyprland rule).
.github/workflows/packages.yml  on push touching base/packages or desktop/packages (gtk3 installed for the module): build in archlinux:base-devel as user builder,
                           sign (secret OBLIO_SIGNING_KEY, set with gh), publish to release "repo" = [oblio]
                           (symlinked db files copied, stale assets deleted). base/config/pacman.conf has [oblio]
                           first; engine.sh strips it from the live conf (ISO repo / local build there).
base/packages/oblio-keyring  public key (E2B2BA7A0B2272BCC7EAE55BC6FD18809924F914, ed25519, uid with the noreply
                           address); private key: ~/.local/share/oblio-signing (private.asc + gnupg/), never in the repo.
Files (Nautilus)           plain Nautilus in the Oblio GTK theme (libadwaita: dark/light live, accent at start); thumbnails
                           (+ ffmpegthumbnailer for video), extract/compress built in. Cold ~0.7 s (dock click ~0.9 s), ~210 ms
                           while it still runs; `--gapplication-service` is useless: it quits ~10-20 s idle. SLOW START CAUSE
                           (measured): GTK 4's default Vulkan renderer wakes the sleeping NVIDIA dGPU (runtime_status
                           suspended -> resuming -> active, +1.4 s). env.lua: oblio.hybrid (2+ DRM cards) -> GSK_RENDERER=ngl
                           (GL on the iGPU, dGPU stays suspended). cairo starts ~150 ms faster but draws on the CPU. localsearch (search index) is only
                           D-Bus started by a search (Hyprland skips /etc/xdg/autostart). Window rule: floats under the
                           pointer (class org.gnome.Nautilus). No desktop/packages left (build-packages uses nullglob).
                           Icon: WhiteSur maps Nautilus (and thunar/system-file-manager) to file-manager.svg = Finder face,
                           which the user dislikes; setup links apps/scalable/org.gnome.Nautilus.svg to
                           preferences/32/org.xfce.filemanager.svg (the blue folder the dock showed for Thunar).
oblio-quickshell (oblio-settings, 2026-12-08)  Quickshell uses private Qt API and must match the installed Qt; Arch/
                           CachyOS didn't rebuild it for Qt 6.12.1. `check` = the X.Y.Z string in /usr/bin/quickshell
                           vs qt6-base (0 match, 1 mismatch, 2 can't tell); `rebuild` = Arch's packaging for the
                           INSTALLED version (tag with Cachy's .N, else without), pkgrel kept as installed (Arch's 1 <
                           Cachy's 1.1 would be a downgrade; same version = reinstall, any later repo build replaces
                           it), makepkg as the user in ~/.cache (2 jobs, -flto=2, ~5.5 min, ~1.7 GB), sudo pacman -U,
                           check again; `restart` restarts the shell when its binary was replaced. oblio-update:
                           pacman -Syu -> rebuild --no-restart -> oblio-desktop --rebuild -> restart. Hook
                           oblio-quickshell.hook warns after a plain pacman -Syu (it can't build: pacman holds the lock).
                           Source = git.outfoxxed.me only (down 2026-12-08 afternoon; the GitHub quickshell-mirror tree
                           of v0.3.2 has the same NAR hash as nixpkgs' sha256-lPbqsy...: checked).
tools/package-version      pkgver from git (last change date + change count); build-packages seds it into a copy.
oblio-update (oblio-settings)  adds [oblio] to old pacman.confs, pacman -Syu, then the desktop: setup writes
                           ~/.local/state/oblio-desktop/version (commit, "-modified" from a dirty clone), compared with
                           GitHub's main via the API (commits/main, compare/A...B; messages at 8-space indent).
                           oblio-desktop --update SHA installs an exact commit. Tested: signed repo via fakeroot pacman
                           with a gpg-made keyring (pacman-key needs real root), tamper rejected, dry run with stub sudo.
docs/                      the working notes, public (history kept): AGENTS.md (this), TODO.md (feature plan),
                           AUDIT.md (desktop audit + the phased restructure plan: tick tasks there, log at the END),
                           RESTRUCTURE.md (how phases/lanes are run: follow it literally), CONVENTIONS.md (how code is
                           written + checklists), MEASUREMENTS.md (method + every before/after number), GLASS.md,
                           DESKTOP.md, OBLIO-CORE.md, PRACTICES-B.md (QML/C++ research), PRACTICES-C.md (the
                           engineering standard). README.md stays at the root
desktop/core/              oblio-core (since 2026-12-08, Phase 3): C++ QML module Oblio.Core, ONE shared library (Qt
                           makes the plugin static around a static backing lib); one folder per domain via
                           add_subdirectory (user/ = UserInfo: passwd entry off the GUI thread, used by User.qml).
                           D3: the shell needs it, no QML fallback. setup build_in = CMake (Ninja, Release, cmake
                           --install into the stage) or make (glass); stamp qt6-base qt6-declarative quickshell;
                           installed to ~/.local/lib/oblio-core/qml/Oblio/Core; a failed core build stops setup
                           BEFORE config/shell files; a new core restarts the shell (also after --rebuild).
                           autostart shows a Hyprland notice when the qmldir is missing. tools/core-check DIR = Debug
                           + -Werror tests, then ASan/UBSan (tests/ QtTest, OBLIO_CORE_TESTS / OBLIO_CORE_SANITIZE).
                           Lint gate builds core in its cache: qmllint resolves Oblio.Core, clang-tidy
                           (desktop/core/.clang-tidy) + clazy + shellcheck gated. CI (desktop.yml job core, Arch
                           container) builds and tests it; pack-and-sign needs it. Read docs/OBLIO-CORE.md first.
desktop/glass/             oblio-glass Hyprland plugin (fork of hyprglass, BSD-3); see docs/GLASS.md 11e (11c/11d = history).
                           Slimmed in Phase 4 (2026-12-09): 13,354 -> 4,797 lines. Lua og = hl.plugin.oblio_glass:
                           og.style(id, all 34 STYLE_FIELDS), og.unstyle(id), og.shapes(ns, monitor, {{x,y,w,h,radius,strength}},
                           styleId), og.shapes(ns, monitor) takes them away; each answers true or false + why (logged, never
                           configerrors). No og.config/og.layer/og.preset: settings go through hl.config({ plugin = { oblio_glass
                           = ... } }) (layers.enabled, layers|windows.live_resample(_fps), debug.timers). Layers glassed ONLY with
                           shapes; a window by the tag `oblio_glass:<styleId>`. A layer is sampled over its shapes' box out
                           to a 32 px grid (sampleGridBox), never the shapes' box itself (moving glass flickered).
                           `hyprctl -j oblio_glass status` = the probe;
                           bump STATUS_SCHEMA (Diagnostics.cpp) and Glass.schema (Glass.qml) together when the API changes.
                           `make test` in desktop/glass = the pure logic, plain + ASan/UBSan. The Makefile's SOURCES stays
                           one literal line (tools/lint reads it; a wildcard made lint check nothing).
                           Built by setup (gcc make pkgconf) into ~/.local/share/oblio-glass/oblio-glass.so, stamp =
                           sha of sources + `pacman -Q hyprland aquamarine hyprutils hyprlang hyprgraphics
                           hyprcursor` + version.h (since 2026-12-04; builds `nice make -j2`); setup live-loads a new build
                           only when the running Hyprland's tag+abiHash equal the headers', else it waits for the next
                           login; the plugin itself pauses unless the commit (or full tag) matches exactly. setup does
                           ONE hyprctl reload per run (autoreload off while copying, restored by an EXIT trap);
                           modules/glass.lua loads it and switches an older build's drawing off. Shell: services/Glass.qml
                           (probe `oblio_glass status` on start + configreloaded, sends shapes per ns@screen at most
                           once a frame) + surfaces/GlassShape.qml (anchors.fill a card; reads rect + strength = product
                           of ancestor opacities after each frameSwapped). Styles: material glass when Glass.available
                           (else draws as blur); glass style -> og.style("oblio-style-<uid>", Styles.glassBase + tint + blur +
                           refraction%/25), surfaces draw no fill. Live on the laptop
                           since 2026-11-26 (loaded by hyprctl reload; tested Default=glass live, then restored Blur).
                           Round 2 (2026-11-26): LAG = Glass.changed() used Timer.restart() (debounce): at 165 Hz
                           (6 ms frames) it never fired during an animation; now Qt.callLater once per frame (tested
                           with 15 ms burst grabs of a popover: glass follows the fade). og.shapes damages only the
                           shaped layers' boxes; layers live_resample_fps 0. Style fields:
                           refraction_mode (1 concave = BBDX), refraction_falloff (pow), refraction_corner_radius,
                           pointer_glow (plugin reads the cursor itself: input.mouse.move listener damages only the
                           140 px reach clipped to glass boxes; shell hover was blocked by the dock's own MouseAreas).
                           setup swaps a new build live
                           (plugin unload/load + hyprctl reload; tested in harness REPLUG=1 and live). Style fields:
                           Styles.fresh lists them. Window shadow = Settings shadowOpacity/Size/Spread -> decoration.shadow.
                           The user runs Default = glass (blur 1.5, refraction 90, opacity 10): their choice, keep it.
                           Round 3: REFRACTION REWRITE (bar showed a black lower half + wedge streaks): hyprglass shifted
                           strength*50 px toward the box CENTRE (long bars pulled sideways, 180 px past a 35 px bar,
                           off-screen = black). Now: direction = outward normal of the shape SDF with radii x1.5,
                           shift = strength * bezel, capped at half the short side (bulge) or 60 px (concave =
                           samples OUTWARD past the edge, not BBDX's centre pull); uniform screenUV clamps every sample
                           to the monitor. highlightFollow toggles pointer_glow. Shadow colour black (00000) = only
                           darkens (dark grey #1a1a1a read as a glow on dark wallpapers). Shared blur colour:
                           blurBrightness/Contrast/Noise(%/500)/Saturation(vibrancy = %-100). Settings applies
                           hyprLua live on load too (setup's reload ran before the new shell). Settings scrollbar:
                           strip always takes the pointer, handle fades (1 s idle), drag maps to contentY.
                           Round 4: BLUR STYLES ARE DRAWN BY oblio-glass too (Styles.engine(s): glass, or blur below
                           100 %; blur preset = pomme with refraction/fringing/fresnel/specular/bevel/glow 0). Apps
                           get "<preset>-app" (tint alpha 0: the window draws its own background). Per-style blur
                           (0..12) + brightness/saturation/contrast/noise; the shared blur* Settings keys are gone.
                           Hyprland's blur = Styles.hyprBlur/blurLua from DEFAULT (fallback + unstyled apps).
                           Measured in .local-dev/calib (up.sh/go.sh/eng.sh/fill.sh, edge 10-90 % width):
                           engine 14.4 px per strength unit (linear 0.5..12); Hyprland 10.71*size+4.5 (3 passes),
                           5.02*size+2.5 (2), 2.8*size+0.4 (1). Tint/opacity match within 2/255. Engine contrast
                           = Hyprland's gain() curve, contrast before brightness, clamp 0..1 (then patches match
                           within 3/255). Hyprland noise shows 1/1.73 of engine noise and sits under the tint:
                           n = k*0.1*1.73/(1-a). Vibrancy only adds (1 ~ saturation 150 %, uneven per hue).
                           Engine: planBlur()/splitBlurPasses() = the ONE blur plan (tap cap 32, up to 16 passes),
                           SAMPLE_PADDING_PX 120, sampleBackground repeats edge rows/cols past the monitor (was
                           black: darkened the top bar under strong blur). Harness variants: integration (plugin) and
                           fallback (none); POST= runs vpointer clicks in the nested session.
                           Outline: style fields outlineWidth/Opacity/Color ("theme" = white dark / black light),
                           default 1 px 9 % = the old hairline. Styles.paint -> line + lineWidth for every material
                           (engine styles used to get none); Surface/Popover/ColorPicker/SettingsPanel/DockPreviews/
                           NotificationCard use lineWidth; rofi window border = @outline/@outline-width (whole px).
Parts + overlays (2026-11-26)  services/Parts.qml = THE registry of shell parts (id, name, icon, namespaces[0] = its
                           own layer, floor, subtitle, options schema like BarWidgets'). Styles.parts = Parts.list; each
                           part's named layer rule also carries no_anim (windowrules.lua keeps only wallpaper + fx).
                           Option values: Settings.opts.parts[part][key], Parts.option() falls back to the schema
                           default, Parts.set(). A part with options gets a Settings page (settings/kit/PartPage.qml,
                           rows = settings/kit/OptionRow.qml, also used by the bar editor). surfaces/Overlay.qml = the ONE
                           full-screen overlay window (part, shown/open(screen?)/close/toggle, exclusive closes other
                           menus, dim, fading item, hidden; Menus registration; focused screen). surfaces/Card.qml =
                           a part-styled card + GlassShape (glass: false for cards inside cards). Popover, ColorPicker,
                           SettingsPanel, DockPreviews, NotificationCard use them. Menus.request(part, action, arg)
                           + signal requested (Settings: open/toggle page; Search: toggle/open/close);
                           `qs ipc call menus request search toggle`. controls/Spring.qml: SpringAnimation whose
                           stiffness scales with animation speed squared (for sizes that follow typing).
                           NEVER name a QML signal `set` (reserved: "Expected token :" and the whole shell fails).
Search (2026-11-26)        search/Search.qml + SearchRow.qml (from the user's tutorial launcher, rebuilt): SUPER+R =
                           `qs ipc call search toggle`, submap oblio-menu also closes on R. Pill (60 % width, widens
                           to option width with Spring while typing) + results Card under it; Apps.search() ranks
                           name prefix > word prefix > name > genericName/comment/keywords; ScriptModel keeps rows.
                           A row takes the pick only after the pointer MOVES (a list appearing under a resting pointer
                           once picked Micro over Files). rofi removed: scripts/launcher, config/rofi, apply-theme's
                           rofi theme and its OBLIO_* vars, setup package, bar widget "launcher" -> "search".
                           Tested live: SUPER+R open/type/close, Esc, pointer pick; nested: Enter launches + closes.
                           Nested harness: Settings' first open in a fresh nested shell can take >1.5 s to draw (live: instant).
                           Settings sidebar: profile fixed + page list in a clipped Flickable (9 pages bled past a
                           480 px panel). Part name "Search Tool" (user's choice; bar widget stays "Search").
                           Glass CREASE fix: refraction fades to 0 at the shape's middle line (smoothstep 0.35..1 of
                           shortHalf): on thin shapes (pill, bar) the bends from opposite edges flipped there with
                           ~37 % strength left = a hard seam + pointed "crystal" facets. Icon colour fringes on the
                           bar are subpixel font AA (same without the plugin), not glass. .local-dev/zoom.py crops and
                           enlarges a grim -t ppm shot into a PNG (no ImageMagick here).
Desktop files (2026-12-08)  ON oblio-core now (desktop/core/files: DesktopFolder model over GIO, FileOps job queue with
                           .oblio-part-<pid>-* + rename and a start-up sweep, Launch (D1 trust, Show in Files over
                           D-Bus), FileClipboard, UserDirs; DESKTOP.md section 9). No gio/sh/awk/wl-copy/ffmpegthumbnailer-
                           script processes; the gio monitor/gio info/act()/mover notes below are HISTORY. Facts: a core
                           test's env must be set before QGuiApplication exists (one test reached the host bus); GLib
                           needs mimeinfo.cache for user apps' types and caches .hidden; GLib's terminal list lacks
                           Alacritty (terminal apps like micro fail to open: "Unable to find terminal").
Desktop icons (2026-11-26)  docs/DESKTOP.md = plan, decisions, spike results, Phase 4 status (read it first). services/Desktop.qml: Desktop
                           folder via gio monitor + one gio info (no FolderListModel: it resets on every change);
                           paths keyed through ScriptModel; thumbnails: shared valid ones, pictures themselves,
                           videos via ffmpegthumbnailer into Quickshell.cachePath("thumbnails"). desktop/DesktopWindow
                           = Bottom layer, ExclusionMode.Normal + exclusiveZone 0: Hyprland sizes it to the usable
                           area live (lastIpcObject.reserved never updates). Part "desktop" (Settings page from its
                           options). Positions (Phase 2): Desktop.layout() is the one place icons get spots
                           (placed/onScreen), positions saved in desktop.json via FileView.setText, per folder since
                           2026-12-04: {folders:{<path>:{screen:{name:[x,y]}}}} (the old flat file migrates on the next
                           save; an unreadable one is kept as .bak). Spots are pruned only after a complete listing
                           (`#listed N STATUS` after gio). Launchers run only when executable AND gio metadata::trusted
                           (set by "Allow Launching", user decision D1; untrusted show their file name). Copies/moves go
                           into a hidden .oblio-part-* folder and are renamed into place; children run under setpriv
                           --pdeathsig.
                           Phase 3: selection/actions/clipboard/drops in Desktop.qml, menus + prompts in
                           desktop/DesktopMenu.qml (one instance in shell.qml), keyboard hook in windows.lua. Keyboard (Phase 3): OnDemand + a non-consuming mouse:272 bind in windows.lua
                           that refocuses the active window quietly (Hyprland skips refocusing its active window
                           while a layer holds the keys). Spike/nested tools: .local-dev/desktop-spike/
                           (session.sh; SPIKE_WINDOWS=FILE loads a copy of windows.lua in the nested
                           Hyprland: `eval "$(bash wintest.sh)"` makes it + a shell copy on a private
                           channel oblio-fx-spike; reshell.sh restarts ONLY the nested qs; focus2.sh,
                           seq.sh = focus tests typing into term.sh terminals).
docs/GLASS.md              glass engine research + plan: read it before glass work
docs/DESKTOP.md            desktop icons research, the user's decisions + plan: read it first
docs/OBLIO-CORE.md         oblio-core (the shell's C++ module): design, facts, test switches. Read it before core work
```

## Hard-won facts (verified, don't re-derive)

**Hyprland 0.57 (Cachy build)**
- Config is **Lua only**: `~/.config/hypr/hyprland.lua`. Default config + type stubs: `/usr/share/hypr/hyprland.lua`,
  `/usr/share/hypr/stubs/hl.meta.lua`. `require("x")` loads `~/.config/hypr/x.lua`.
- `hyprctl dispatch '<lua>'` runs Lua: a dispatcher expression or `'function() ... end'`. `io` works inside.
- Silent move: `hl.dsp.window.move({ workspace = "special:minimized", follow = false, window = "address:0x..." })`.
  `silent = true` is ignored.
- Float: `hl.dsp.window.float({ action = "enable" | "disable" | "toggle", window = ... })`. Unknown actions toggle.
- Resize only affects floating windows. `hl.dsp.window.move({ x, y, relative = true })` moves.
- `hl.get_window("address:0x...")` works (without `address:` it doesn't). `hl.get_workspace_windows(id)`.
- Events: `window.open(w)`, `window.minimize(w, bool)` (fired by app minimize buttons and foreign-toplevel
  set_minimized), `window.move_to_workspace(w, ws)`, `window.close(w)`. Only `window.update_state` is in the stubs.
- `hl.layer_rule({ match = { namespace = "..." }, blur = true, ignore_alpha = 0.3 })`.
- `ecosystem.no_update_news` / `no_donation_nag` hide the first-start pop-ups.
- Start from a TTY with `start-hyprland`. Session file uses it too.
- `hyprctl reload` starts a fresh Lua state: globals and `package.loaded` don't survive, modules re-run.
- `hl.dsp.window.fullscreen({ mode = "maximized"|"fullscreen", action = "toggle"|"set"|"unset" })`.
- follow_mouse (tested): 1 = keyboard focus follows hover; 2 = click to focus, wheel still goes to the window under
  the pointer; 0 = click to focus, wheel doesn't reach unfocused windows. Panel: focusMode hover|clickScroll|click.
- `hl.dsp.window.resize({ x, y, relative = true })` resizes tiled windows too; resize_on_border drag works.
- `hyprctl binds -j` shows keycode binds (code:86) with an empty key name.
- Focusing a window warps the pointer; there's no per-dispatch flag, so windows.lua wraps it in
  quietly() (cursor:no_warps true, then back). `hl.dsp.window.move({ x, y })` without relative = absolute
  layout coords. Lua window: w.at.x/.y, w.size.x/.y, w.monitor.x/.y, w.workspace.visible.
- Floating mode: s.placed[address] keeps each window's floating place when the workspace goes back to tiling;
  float_window restores it (tested: moved+resized window comes back exactly; tiled layout already survives).
  Its notice is notify-send -e (transient) from windows.lua, not hl.notification.
- Opening speed (measured, terminal): app ~210 ms; the old windowsIn spring took it to ~640 ms with overshoot,
  now easeOutQuint 2.5 settles ~500 ms.
- Z-order (tested with solid-colour windows): floating always draws above tiled; alter_zorder/bring_to_top can't
  change that. Focus by dispatch doesn't raise a floating window (a click does): windows.lua raises it on
  `window.active` with alter_zorder top. bring_to_top() takes no args (acts on the active window).
- Empty workspaces get destroyed; a restored window's workspace can come back on another monitor, so
  windows.lua saves floating positions relative to the monitor.

- Monitors (tested, headless outputs via `hyprctl output create headless NAME` / `output remove`):
  `hl.monitor({...})` inside `hyprctl dispatch 'function() ... end'` applies live; `output = "desc:<description>"`
  works. A newer rule for the same output keeps fields it leaves out (mirror, disabled): always write all fields,
  `mirror = ""` / `disabled = false` to clear. Invalid scales snap to the nearest valid one (1.75 -> 1.667 at 1080p);
  valid = k/120 giving whole logical pixels. Position `auto-left/right/up/down` works. At login no monitors exist
  while the config loads; `monitor.added` fires after the whole config (settings.lua included), then
  `hyprland.start`. `hyprctl monitors all -j`: mirrorOf is the mirrored monitor's id ("none" otherwise).
  Hyprland autoreloads when a module file is saved.
- Display settings: Displays.qml (singleton, draft + apply + 15 s revert); monitors.lua default is scale 1 (user's
  choice; ~115 ppi is only the "Recommended" tag). Revert restores the kept position
  ("auto"...), never coordinates: fixed coordinates on one monitor make Hyprland reshuffle the auto ones.

- Theming (tested live on the laptop): services/Theme.qml (mode, accent, palette, fonts) + services/SystemTheme.qml
  runs oblio-shell/scripts/apply-theme. GTK 3 + plain GTK 4: themes ~/.local/share/themes/Oblio and Oblio-Alt
  (@import adw-gtk3[-dark] + @define-color accent_*): GTK rereads a theme only when gtk-theme's NAME changes,
  so the new css goes into the unused copy and gsettings flips to it -> open apps restyle (no gtk4 patch; the
  user's gtk4-live-css repo replaces gtk4 with an unsigned build, rejected). libadwaita: color-scheme live (through the portal),
  accent only from ~/.config/gtk-4.0/gtk.css at app start (portal-gtk has no accent-color; gsettings
  accent-color is still set for GNOME-portal setups).
  Alacritty reloads imports written IN PLACE, not renamed over. Fonts: SF Pro (variable, family "SF Pro")
  downloaded by setup from a pinned commit + sha256 (Apple license: never commit it; the user's zip is
  excluded locally), JetBrains Mono; fontconfig conf.d/50-oblio-fonts.conf. setup restarts the shell LAST
  (Qt reads font families at start). The dock's icon theme pragma is WhiteSur (no fallback if missing; setup falls back to Papirus for apps).

- Qt: QT_QPA_PLATFORMTHEME=gtk3 (env.lua, built into qt6-base) gives Qt apps the GTK theme's palette,
  accent, fonts, dark/light, GTK dialogs, and follows live (tested with a small QtWidgets app in the
  scratchpad, qttest/). Qt's HighlightedText = foreground of a GtkEntry in state SELECTED (dump the mapping
  with QT_GUI_GTK_JSON_SAVE=file), Qt's Highlight = theme_selected_bg_color, (plain accent).
- Portal: xdg-desktop-portal loads backends only at start (setup restarts it when Settings is missing).
  portal-gtk 1.15 serves org.freedesktop.appearance color-scheme from gsettings, but NO accent-color.
- INCIDENT: a nested Hyprland test whose copied autostart.lua still ran
  `dbus-update-activation-environment --systemd --all` exported the tool shell's env (XDG_CONFIG_HOME=scratch, its own vars)
  into the user's systemd env; portals, gvfs, xfconfd, tumbler then ran with the scratch config dir (xfconf prefs
  landed there). Nested tests: never keep that line, run with `env -i` + only needed vars. Check afterwards with
  `systemctl --user show-environment`. `--all` only adds: stale vars (old NVIDIA ones) survive re-logins.

**Quickshell 0.3.2**
- oblio-core facts (tested 2026-12-08): `//@ pragma Env QML_IMPORT_PATH=` takes $HOME/${HOME}/~ literally (only
  absolute paths work), so the path lives in oblio.qs. `QFuture::then(this, ...)` lost the answer in 6 of 20 ASan runs:
  publish through a QFutureWatcher member. clang-tidy/clazy reject Qt's GCC-only `-mno-direct-extern-access` (and still
  exit 0): the lint tool strips it. clazy writes findings to stderr. Fresh core build ~4 s, ~700 MB peak at -j2.
- After a Qt update the Quickshell package must be rebuilt too (it uses private Qt API): qs logs "built against Qt X
  but the system has Y" at start (2026-12-08: built for 6.12.0, system 6.12.1; also breaks Quickshell.Hyprland in
  qmllint). Update with oblio-update, not plain pacman -Syu: it rebuilds glass and core right after.
- `Hyprland.toplevels.values` -> HyprlandToplevel (`address` without 0x, `workspace.name`, `activated`, `wayland`).
- `toplevel.wayland.minimized = true` sends a minimize request -> Hyprland `window.minimize` event.
- `DesktopEntries.byId(id)` / `heuristicLookup(appId)`, `entry.execute()`, `Quickshell.iconPath(name, fallback)`,
  `Quickshell.execDetached([...])`. `//@ pragma IconTheme breeze` or icons outside hicolor won't resolve.
- PanelWindow: `exclusiveZone`, `mask: Region { item: ... }`, `WlrLayershell.namespace`.
- console.log is hidden by default; log to a file with execDetached when debugging.
- Greetd: after authFailure greetd also emits error ("unable to send message: Connection refused") while tearing
  down; ignore it. launch(cmd, env) quits qs by default. Filter sessions by TryExec (hyprland-uwsm.desktop needs uwsm).
- JsonAdapter silently skips `property list<string>` (never saved); use `property var` for arrays.
- A Quickshell Socket closed inside its own read handler crashes qs: defer the close (Qt.callLater).
- Typed QML functions (Qt 6.12, tested 2026-12-08): a `string` parameter turns undefined into "undefined" and null into
  "null", `int` truncates, `real` gives NaN for undefined, a wrong object type becomes null: parameters callers may omit
  stay `var` (with a comment). Typed parameters without a return type log "should be coerced to void" on every return
  of a value. ScriptModel `values` needs a JS array (typed lists fail); typed lists fail Array.isArray.
- More typing facts (tested 2026-12-08): an empty typed `list<T>` inside a JS object sent through a `var` signal
  argument arrives as undefined (send `Array.from(x)`); a typed QObject property becomes null when its object dies and
  bindings re-run (guard with `?.`; a `var` kept the dead wrapper); a MouseArea id `mouse` (or `drag`) is shadowed by
  the injected handler parameter (give handlers formal parameters); `locale` is not a property type; `as` works with a
  file's own inline component; a child holding a property of its parent's type lints clean with `import qs.<own folder>`
  (non-singletons only); qmllint can't see members of `PanelWindow.screen`: add `readonly property ShellScreen x: screen`.
- A list typed with one of OUR OWN QML types (`property list<BarLane>`) breaks after a shell reload ("Cannot append
  BarLane to a QML list of BarLane", nulls inside; a fresh start shows nothing): `var` + a comment. list<QtObject> and
  C++ types are fine. Files loaded by name (bar widgets) can import only `qs.<folder>`s that something reachable from
  shell.qml imports ("module not installed"). (2026-12-10)
- An `id` inside a Process/Component that matches a property name of an outer object shadows it: `job = ...` then threw
  "not an lvalue" and desktop paste/copy-into-folder silently did nothing (fixed 2026-12-08 with qualified names).
- FileView `reload()` without a watch keeps its last written text, and `setText` of the same text writes nothing:
  set `path` again to re-read.
- Hyprland's socket path is limited to ~107 chars: a nested XDG_RUNTIME_DIR must be short (/tmp/o2A).
  Hyprland takes plain Lua integers for float options.
- Verified 2026-12-03 in Quickshell v0.3.2 source + live (docs/AUDIT.md 0.4):
  - JsonAdapter on a parse error fires `loaded` (not `loadFailed`) and keeps its defaults/previous values.
  - A JsonAdapter write while another write is in flight reloads the OLDER bytes into the adapter (no
    `adapterUpdated`): the newer value is lost. State that changes: a plain property + `FileView.setText`.
  - FileView's own writes (atomic rename) fire `fileChanged` when watching.
  - A destroyed Process SIGKILLs only its direct child (grandchildren under `sh` are orphaned); on SIGTERM qs runs
    no destructors and every child survives.
  - NotificationServer: `expireTimeout` is ms; a replaced notification (`replaces_id`) is updated IN PLACE with no
    new `notification` signal; `keepOnReload: true` re-emits tracked ones with `lastGeneration = true`.
  - Text with AutoText (the default) renders `<img src=http...>` from untrusted strings and fetches it: use PlainText.
  - Request/reply to Hyprland without a process: Quickshell.Io Socket on `Hyprland.requestSocketPath`, one
    connection per request; a Lua bind can fire a GlobalShortcut with `hl.dsp.global("quickshell:NAME")`.
  - Each shell reload leaks one fd (vfs tooling.lock) and about 1 MB; a test copy with the same ShellId shares the vfs dir.
  - The desktop layer can write the clipboard always but read it only while it holds the keyboard.
- A PopupWindow with grabFocus closes when another surface appears (e.g. .local-dev/shot.sh), so don't
  screenshot between opening a menu and clicking in it.
- `qs ipc call` splits arguments on commas: JSON arrays can't be passed as one argument.
- Repeater over a fresh JS array rebuilds every delegate on each change: the dock uses ScriptModel over string keys
  (app ids) and each DockItem looks its app up by key, so icons survive recomputes.
- A layer surface whose size follows an animated item resizes every frame (jank): the dock spans the bottom
  edge at a fixed height and uses `mask` for input. `hl.layer_rule({ ..., no_anim = true })` stops Hyprland
  animating layers that animate themselves.
- Settings.set() ignores a value equal to the current one, so nothing is saved; the state file only exists after a
  real change. `qs ipc call ... "[]"` arrives as no argument.
- Keys built as mod .. " + ALT + X" break in VMs (mod is ALT: "Repeated key"); binds.lua uses CONTROL there.
- A `{` anywhere above `pragma Singleton` (even in a comment) makes Quickshell miss the pragma: the
  name then resolves to the type, silently (`typeof X.fn` undefined). Keep braces out of singleton headers.
  A singleton file must not import its own folder (`import qs.services` inside services/ fails to compile).
- PipeWire: an app's playback stream is isStream && isSink (it takes audio in). Node properties
  (application.name ...) can be empty: fall back to description/name.
- A handler that makes its own delegate disappear (hideToast, invoke() closing a notification)
  must keep what it needs in locals: ids are gone right after.
- Repeater over a JS array hands delegates copies: compare by a key, not by identity.
- Quickshell does NOT stop child processes when qs is terminated (pkill qs, setup): a long-running
  Process is orphaned forever. Wrap it: `setpriv --pdeathsig TERM -- CMD` (tested; reload keeps one).
- A `running:` binding on a Process can fire before its `command:` binding catches up (started
  `gio monitor -d` with no path): set command, then running, in a function.
- JsonAdapter `property var` holding a nested map: a second assignment right after the first was
  silently ignored (read back old). For such state keep a plain property + FileView.setText(JSON).
- A QML binding used to remember "the value before a change" already holds the new value in the
  change handler: keep it a plain value assigned in the handler.
- Nested tests with a private D-Bus: apps the BUS starts (Files via FileManager1, DBusActivatable)
  get the bus daemon's environment: update it (dbus-update-activation-environment WAYLAND_DISPLAY
  ..., never --systemd) or their windows open on the host display.
- vclick needs real event timestamps for Qt double clicks (`click X Y double`).
- Hyprland 0.57 ABORTS on a resize of a window that isn't in the layout: a hidden one (a terminal swallowed by
  what it started) or one still being placed (window.move_to_workspace fires mid-assignment, e.g. a swallowed
  terminal coming back). windows.lua: float/tile skip hidden/unmapped windows, the move handler runs a timer
  later, hidden ones get their mode on their next focus (pending). Repro: .local-dev/swallow-crash/run.sh
  [old|fixed] with TILED/PARENT_TILED/ACROSS (ACROSS + old = the crash, in the nested Hyprland only).
- White text on the wallpaper: plain Text uses subpixel AA (colour fringes); inside a layer
  renderType NativeRendering is grayscale. One MultiEffect on a layer holding ALL names per screen (300
  per-label MultiEffects = 16 ms frames, 19 % CPU on hover). A delegate property named like an id it's given
  (`names: names`) binds to itself: name ids differently. Readable (user asked 2026-12-03): Medium
  weight + a tight shadow (blurMax 4, shadowBlur 0.7, offset 1); the wide soft one vanished on bright red.
- gio info: standard::name is \x-escaped for non-ASCII and "local path" shows ↵ for a newline: take path and
  name from the decoded `uri:` line, show standard::display-name.
- FOCUS (golden rule, user): every window that opens or is restored gets focus AND the keys. Hyprland
  leaves the keyboard on a layer that holds it (the desktop, OnDemand, after a click; also right
  after qs starts) even for a window it marks active, and a focus dispatch to the active window is
  skipped. windows.lua focus_quietly() always appends "keys" to oblio-fx; DesktopWindow then sets
  keyboardFocus None for 100 ms (Hyprland hands the keys to the window). window.open focuses new
  windows (a timer later; not hidden, not on a hidden workspace, not the no_focus X11 helpers).
  Windows.qml re-sends desktop_keys on configreloaded (a reload resets it in Lua). Left: a click on the
  desktop with NO pointer motion since a restore doesn't take the keys (Hyprland, not ours).
  misc.layers_hog_keyboard_focus false made it worse (tested). NEVER `pkill -x qs` in tests: it kills
  the host shell too; kill the nested qs by its exact cmdline (reshell.sh).
- Desktop icon moves are a CARRY (Desktop.carryStart/Move/End): the selection is only translated (GPU),
  files and spots change at release; each icon keeps its on-screen place through the spot change (lift,
  set in ONE function with x/y: a binding for x plus a handler for the lift showed a 1-frame jump) and
  glides only if it had to find room (land(): held icon exact, others keep offsets, crowded ones take
  nearestFree biased toward the move). Over an app window or past the window's edge it becomes a real
  Wayland drag (Drag.Automatic set active mid-press works). Selection/band = accent only (no material).
- Toasts (and any shell surface whose content folds/grows): the LAYER must keep one size; animate inside
  it and mask the input (Toasts.qml spans its screen side, ExclusionMode.Normal + zone 0, mask = list).
- Glass on small shapes (oblio-glass ShaderSource.hpp): roomy = shortHalf/(2*rim),
  rounded = shortHalf/(3.5*rim): smaller shapes bend less (x0.2..1) and take their bend direction from a
  fully round outline (the corner diagonals made an X on a 60x40 box). Shapes from 3.5 rims across:
  pixel-identical to before (measured). Harness: .local-dev/glass-small/run.sh NAME [SO] (test cards
  in the user's style over their wallpaper, host-started).
- gio monitor -d on a folder that doesn't exist (or was deleted and re-made) reports nothing ever: watch the
  parent too.
- Qt's JS localeCompare ignores options (no numeric): Desktop.compareNames sorts names like Files.
- `left` and `top` are FINAL property names in QML items ("Cannot override FINAL property"): don't name one left/top.
- Live reload misses file copies often (cp in place too): restart qs to test anything for sure.
- NEVER click inside the network popover rows at guessed coordinates: a crop-offset mistake once
  disconnected the Wi-Fi (and this session). Connected row clicks are now no-ops, disconnect/forget
  ask twice. Compute coordinates from a full-screen grim shot.
- NEVER name a QML property on<Capital...>: QML takes it as a change handler (onAccentHex = handler for
  accentHex) and it silently stays empty. It once blanked the accent text color in GTK and Alacritty.
- Brightness (since 2026-12-09, 3.4) = oblio-core Backlight: device by sysfs type (firmware > platform > raw, then the
  lit panel), libudev events (no poll), writes via logind Session.SetBrightness (session/auto, one in flight, <= 1 per
  16 ms), the -e4 curve in one place; binds send XF86MonBrightness keys as global shortcuts oblio-brightness-up/-down
  (nothing while the shell is down; brightnessctl left setup's list). Tested live 2026-12-09: key -> raw 18611 ->
  24258 -> back, bar followed. Exact restore: busctl call org.freedesktop.login1 /org/freedesktop/login1/session/auto
  org.freedesktop.login1.Session SetBrightness ssu backlight amdgpu_bl1 RAW. TEST-ONLY env: OBLIO_BACKLIGHT_ROOT,
  OBLIO_BACKLIGHT_BUS.
- Shared shell pieces: services/Icons (every glyph), Apps (desktop entries + icons), Brightness,
  DockState; controls/ SectionLabel, Divider, PopupHeader, ListRow, PopupList, DragArea,
  PlusMark; surfaces/ MenuEntry; Theme type scale (textCaption..textHeading), controlHeight, disabledOpacity,
  accentText (readable accent on light surfaces), rounded(). apply-theme gets Theme's values as OBLIO_* env vars.
- windows.lua keeps its state in $XDG_RUNTIME_DIR/oblio-windows.lua (reloads start a fresh Lua
  state); the windows.lua actions (an explicit list, not desktop_keys) save after running (tested: minimize, hyprctl
  reload, restore). Since 2026-12-04: written to a temp file + rename, loaded with loadfile(..., "t", {}) (never run as
  code), tagged with HYPRLAND_INSTANCE_SIGNATURE (another instance's state is dropped), pruned on hyprland.start; no
  /tmp fallback. geometry(w, fn) is the one way to float/resize/move: hidden or unmapped windows wait in s.pending.
- Settings (services/Settings.qml, since 2026-12-04): `opts` is a plain QtObject (typed properties = defaults), the file
  is parsed by the shell itself and written with FileView.setText once per event-loop turn (no JsonAdapter, own writes
  ignored); a file that doesn't parse is copied to settings.json.bad-DATE and nothing is written until a change.
  `Settings.ready`, `readOnly`, `set(k, v, preview)`: sliders preview while dragged and save on release. settings.lua is
  one text (config + displays + style rules) written only after the glass probe answered, re-sent on configreloaded.
  settings.lua also carries `apps = { terminal = {argv}, fileManager = {argv} }` (from the Settings terminal/fileManager
  desktop ids via Apps.command(id), field codes dropped): binds.lua reads oblio.settings.apps at key press, fallback
  alacritty / nautilus --new-window. Fonts: services/Fonts.qml (families from Qt.fontFamilies() for installed(); ui/mono
  lists from one fc-list run on first Fonts.load()). Theme popup widths: popupWidthS/M/L, popupWidthPower, menuWidthBar.
  Quickshell mis-parses an Exec with a ' inside double quotes (affects Apps.command): known, not fixed.
- oblio-desktop --latest prints main's newest commit (oblio-update uses it); tools/build-packages base
  builds only base/packages (ISO, old installs).
- Layer namespace can't change on a live surface (tested). Not needed for blur any more: Hyprland rules
  with a `name` added live (hyprctl dispatch 'function() hl.layer_rule({ name = ... }) end') apply AT ONCE to
  existing layers and windows (tested: bar blur on/off, window opacity/no_blur); sending the same name again
  REPLACES the rule; `enabled = false` (any match) removes it. Layer `namespace` and window `class` match as
  regex: "^(oblio-bar)$" doesn't match "oblio-bar-blur"; "(?i)" works; "negative:(?i)^(a|b)$" works.
  The "oblio-hidden" tag rule (opacity 0) still wins over a later named opacity rule (pixel-tested).
- Cachy's Hyprland 0.57 has blur variants (decoration.blur.variant + blur.glass/acrylic/... options), but
  only GLOBAL: no per-layer/per-window variant, so it can't give one style glass and another blur.
- ListView: setting a new model resets it and steals focus from its own header: PopupList puts a header
  ABOVE the list (Loader in a Column). TextBox: watch `editing` (input.activeFocus), not the box's activeFocus.
- Hyprland binds run before any client sees keys: a shell menu blocks them with the "oblio-menu" submap.
  Search too (an Overlay, so it registers in Menus like the others).
- Card corners: Theme.radius (22, the settings panel's) for settings, popovers, notification cards,
  dropdown lists and search; rows inside use Theme.inner(padding).
- `DesktopEntries.byId()` returns null at startup (entries load async) and isn't reactive:
  reference `DesktopEntries.applications.values` in the binding so it re-runs.
- Inside Quickshell.Widgets ClippingRectangle a child's `parent` is its inner content item, not the
  rectangle: reach the rectangle's properties by id.
- CurveRenderer strokes a path in pieces: a see-through stroke doubles up where pieces meet (bright dots at
  tiny arcs). Draw it opaque in its own Shape with layer.enabled + opacity (Surface.qml attached outline).
- ShapePath has no `parent` (use the Shape's id). No Behavior on a readonly property. Grid rows/columns -1 =
  unset. vclick `scroll -N` doesn't scroll up (only down works), and multi-notch scrolls (scroll 6) often
  get dropped: send `scroll 1` per run with ~0.15 s between, or drag a Flickable with `hold X Y X2 Y2 150`.
- Live reload: in-place saves always reload; write-to-temp-and-rename saves are sometimes missed by the running dock
  (not by a minimal config; cause unknown). Save again or `pkill -x qs; hyprctl dispatch 'function() hl.exec_cmd(oblio.qs) end'`.

**Installer/boot**
- Snapshots reach the Limine menu via the snapper plugin /usr/lib/snapper/plugins/10-limine-snapper-sync (tested with
  limine-snapper-sync.service disabled); the service is only a watcher for changes made by other tools.
- EDITOR=micro comes from oblio-settings (/etc/profile.d + fish vendor_conf.d); sudoers keeps EDITOR/VISUAL.
- Install steps after packages: home_folders (xdg dirs, then copies /etc/skel into the user's home with cp -rn: the
  user exists before packages, so skel files from packages like cachyos-micro-settings would be missed), tool_data
  (pkgfile -u, tldr --update; warn on failure), firewall (ufw.conf ENABLED=yes; `ufw enable` can't run in a chroot).
- Console font: engine.sh console_font() picks ter-v16n/20n/28n/32n from the live screen height
  (/sys/class/graphics/fb0/virtual_size) into vconsole.conf; sd-vconsole puts it in the initramfs.
- fish `string match` globs don't support [0-9]; use -r. arch-update was removed on purpose (no AUR in base).
- fish 4 on a serial console stalls on terminal queries: test login greetings on tty1 (vmctl type + vmctl shot).
- Arch ISO's pacman must stay vanilla (Cachy's pacman needs OpenSSL 4 -> breaks the ISO). pacstrap uses a
  separate live config with explicit Architecture list and `$arch_v3/$arch_v4` substituted.
- limine-entry-tool names the boot entry from os-release at the first kernel install -> oblio-hooks goes in first.
  Default entry 1 is the OS folder (can't boot) -> `default_entry: 2`.
- limine-mkinitcpio-hook wraps `mkinitcpio` with a [Y/n] prompt -> run `chwd -a < /dev/null`.
- fstab must not contain `subvolid=` (snapshot restore changes IDs).
- Install runs under `set -Ee` + ERR trap: a failing command inside `< <(...)` / `$(...)` fires the trap in the
  subshell (its `echo` lands in the captured output). Use plain loops/globs there.
- Wi-Fi: installer lists `iwctl station DEV get-networks` (strip ANSI), connects with `iwctl --passphrase`,
  forgets networks without internet; engine copies /var/lib/iwd/*.psk|*.open into the target (iwd +
  89-oblio-wireless.network connect on first boot, tested). Wi-Fi lab: scratchpad vmtest/srv/wifi-lab.sh
  (mac80211_hwsim radios=3, two wpa_supplicant APs in netns "ap", dnsmasq, web page at 192.168.77.1:8000;
  OBLIO_NET_CHECK=http://192.168.77.1:8000 points the installer's online check at it). Restarting iwd
  renames the station (wlanN); stop iwd before reloading hwsim. iwd autoconnect takes ~20 s.

## Environment gotchas (tool shell)

The tool shell runs **zsh**: unquoted `$var` does not word-split (use `bash -c`/heredoc or arrays), unmatched globs error,
`grep` may be aliased to ugrep. `pkill -f PATTERN` can match its own shell -> use `[q]emu-...` bracket trick.
Romanian locale: `sort -n` needs `LC_ALL=C` (decimal comma). Downloaded binaries may be blocked by the permission system.

## VM test harness (`.local-dev/`)

Self-contained testing without involving the user's VM:
1. Unattended install: boot the Arch ISO by direct kernel boot (kernel/initramfs + `archisosearchuuid` from the ISO,
   `script=http://10.0.2.2:8765/auto.sh`), serve the repo tarball + `answers.conf` with `python -m http.server 8765
   --bind 127.0.0.1`. auto.sh mirrors output to ttyS0 -> `-serial file:...`.
2. Boot the installed disk headless: `-device virtio-vga-gl -display egl-headless -qmp unix:...,server,nowait
   -virtfs local,path=SHARE,mount_tag=share,security_model=none`. QMP screendump fails with 3D ("no surface"):
   use `-device virtio-vga` for console screenshots, grim inside Hyprland for desktop screenshots.
3. `vmctl.py SOCK type|key|click|move|shot`: types via QMP send-key (type slowly; long lines drop keys,
   use `curl -s 10.0.2.2:8765/x.sh | bash` for anything long), mouse via usb-tablet absolute coords (1280x800).
4. In-session agent: add `hl.on("hyprland.start", ... "bash /mnt/agent.sh")` to the test user's config; then
   `run.sh NAME <<'EOF' ... EOF` runs commands inside the Hyprland session (hyprctl, grim, qs) and prints output.
   Test user: test / test, root same.
Limine in old test disks waits at the menu (pre-fix install): send `down ret`.

VM serial shell: boot with `-chardev socket,id=s0,path=SOCK,server=on,wait=off -serial chardev:s0`, enable
serial-getty@ttyS0 once from tty1 (vmctl type root/test), then `.local-dev/serial.py SOCK login|run 'CMD' [T]`.
Installer TUI test: boot the Arch ISO by direct kernel boot with `console=tty0 console=ttyS0` + `-device virtio-vga`,
`serial.py SOCK login` (root, no password; run `exec bash` first, the ISO's zsh mangles long lines), start the
installer on tty1 with `vmctl.py type`, then `.local-dev/tty.sh DIR [keys...]` presses keys and prints tty1's text
(/dev/vcs1), so no screenshots needed. gum filter screens need Esc twice (first Esc only leaves the search box).
Greeter screenshot: `XDG_RUNTIME_DIR=/run/user/<greeter uid> WAYLAND_DISPLAY=wayland-1 grim` as root (grim installed).
Glass harness (host, no VM): .local-dev/nested/glass-shot.sh VARIANT (see docs/GLASS.md 11b). A nested Hyprland
whose window is hidden gets NO frames: render on a headless output inside it. Never `pgrep -f`/`pkill -f`
a pattern that appears in your own command line (it killed the tool shell twice, exit 144): kill by $!.
qs ipc reaches a nested shell with WAYLAND_DISPLAY=<nested socket> (its display filter excludes the host's).
Fresh-install test files for a run live in the scratchpad (vmtest/: disk, vars, srv/ with tarball + auto.sh).
Scratchpad files (vmtest/: Arch ISO kernel/initramfs, disks, srv/ with tarball, answers.conf, auto.sh,
wifi-lab.sh) don't survive the move: recreate them from these notes. The Arch ISO lived at
~/.local/share/oblio-vm/archlinux-x86_64.iso.
Host clicks: `.local-dev/vpointer/click X Y [left|right|middle|move|scroll N|drag X2 Y2|hold X2 Y2 MS]` (layout
coords; a hold/drag that starts on a slider MOVES it (once left Default's opacity at 61 % unnoticed): back up
settings.json before UI tests and diff it after; hold = press, glide, wait MS, release: screenshot mid-drag from a parallel shell; separate down/up runs
don't work, each run is its own device and its buttons are released when it exits; the
wrapper offsets by the layout's min x/y, which goes negative when a monitor sits left). vclick.c + a hand-written
wlr-virtual-pointer XML, rebuilt on the laptop. Screenshots: `grim -o eDP-1 OUT.png` (scale 1: pixels = layout
coords; `-s 0.5` for a smaller overview, `-g "X,Y WxH"` for a region; no ImageMagick). After editing QML wait ~2 s before `ipc call settings open`: a reload resets the panel to closed.
If ~/.config/oblio-shell is replaced as a folder, restart qs: it keeps watching the old one (setup does this).
kbuildsycoca6 waits forever while a KDE app holds ~/.cache/ksycoca6_*.lock (setup caps it at 30 s).
Keys: `.local-dev/vkey/vkey super+q escape ...` (wlr virtual keyboard, goes through Hyprland binds;
mods super/ctrl/alt/shift + xkb keysym names). A test window must be started by Hyprland
(`hyprctl dispatch 'hl.dsp.exec_cmd("alacritty --title oblio-victim -e sleep 600")'`): started from the
working terminal it gets swallowed (enable_swallow) and hides that terminal. Fake media player:
`.local-dev/mpris-test.py [ART.png]` (MPRIS on D-Bus, no sound; Quit via gdbus). Host screenshots: grim. Motion: `.local-dev/phase5/harness` (cap = every damaged
frame through wlr-screencopy without forcing any; flip/ab = flicker counts; README there). Hover: `hl.dsp.cursor.move({ x, y })` twice (second call sends the motion), restore from `hyprctl cursorpos`.

## Status / next

Done and tested: base, installer (VMs + real hardware), Hyprland config, windows.lua, dock (drag, pins, counts),
bar (widgets on any edge, editor, islands), notifications, network (iwd, native agent), Bluetooth, Search (the shell's
own, rofi removed), settings panel, greeter, theme system (shell/GTK/Qt/terminal/icons/fonts), Files (Nautilus),
desktop icons (docs/DESKTOP.md), signed [oblio] repo + oblio-update, signed desktop releases (CI green 2026-12-09).
Changing a file in base/packages/*: run `updpkgsums` in that package (CI fails on stale sha256sums otherwise).
Audit: .local-dev/audit.sh (after a nosudo setup run) compares machine and repo; run it during maintenance (its
[oblio] version check reads the local pacman db, which can be stale: compare with `gh release view repo`).
GTK rule (user agreed): CSS first (apply-theme still appends oblio-shell/theme/<gtk version>/*.css if that folder exists).
RESTRUCTURE (docs/AUDIT.md, run as docs/RESTRUCTURE.md says): Phases 0-4 closed (Phase 4 = slim oblio-glass, 2026-12-09,
its flicker fixed the same evening). Phase 5 (view refactors, three waves, RESTRUCTURE.md section 7): wave 1 done
2026-12-10 (bar, edges, notifications, search, wallpaper window); NEXT: wave 2 (dock + Hyprland leftovers, settings UI),
wave 3 (desktop icons, greeter), Phase 6 (close-out). After that docs/TODO.md (idle/lock
(use Wallpaper.lock + the greeter's look), OSD, glass vs KWin on thin bars, reference shot .local-dev/kwin-bbdx-reference.png); rebuild the ISO (keyring, [oblio]).
