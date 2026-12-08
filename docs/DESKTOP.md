# Desktop icons: research and plan

Working notes (docs/, like GLASS.md). The plan for Oblio's desktop icons: files from the Desktop
folder drawn over the wallpaper, under the windows, as a part of Oblio's shell.

## 1. Decisions (the user's, 2026-11-26)

| Question | Decision |
|---|---|
| Placement | **Free placement by default.** Two ways to keep them: *freeform* (anywhere, like macOS) or *snapped to a grid*. Plus **Arrange by** (name, kind, date modified, size) like GNOME. |
| Opening | **Double-click** opens (single click selects). |
| Special icons | Home, Trash, mounted drives, maybe Settings: **wanted, not now**. In TODO.md, after the main work. |
| Default | **On by default**, with a switch in Settings to turn them off. |
| Phase 4 look (2026-12-02) | Labels: white + soft shadow, always. Selection, hover, band and rename field drawn in the **Desktop style** (Styles.look("desktop")). Selected icon shows its **full name**; a **tooltip** shows it on hover. Several icons dragged: held icon + **count badge**. |
| Phase 4 behaviour (2026-12-02) | Keep arranged on: a dragged icon **snaps back**. Renaming a launcher edits its **Name=** (file name stays). Right-click menu: **top-left corner at the pointer**. New files and orphaned icons go to the **focused screen**. Opening more than 10 files asks first; a full screen spills onto the next screen, then the last cell (defaults, not asked). |
| Drag to Files | **Moves** (like Files and macOS); **Ctrl copies**. Ctrl must be down when the drag starts (section 7: a key pressed mid-drag never reaches our side). |

## 2. Research

### Is it possible in Hyprland?
Yes. Hyprland has no desktop of its own, and doesn't need one: desktop icons are a full-screen
**layer-shell** surface (the wlr-layer-shell protocol, which Hyprland implements) on the **Bottom**
layer, above the wallpaper (Background layer, `oblio-wallpaper`) and below windows. The same mechanism
already draws Oblio's wallpaper, bar and dock, so Quickshell can do it.

### What exists
- **No dedicated desktop-icon tool for Hyprland** turned up. Shells built on layer-shell (AGS shells
  like Marble, Quickshell shells like Noctalia and Caelestia) draw their own desktop pieces; desktop
  icons there are the shell's own job.
  Sources: [Arch wiki: Hyprland](https://wiki.archlinux.org/title/Hyprland),
  [Marble Shell](https://awesome.ecosyste.ms/projects/github.com%2Faylur%2Fmarble-shell),
  [n7n AGS Shell](https://github.com/nine7nine/n7n-AGS-Shell), [nwg-shell](https://wiki.archlinux.org/title/Nwg-shell).
- **PCManFM-Qt's desktop** (2.0+) runs on Hyprland through layer-shell-qt; LXQt says any wlroots
  compositor works, Hyprland included.
  Sources: [pcmanfm-qt](https://github.com/lxqt/pcmanfm-qt),
  [LXQt Wayland FAQ](https://lxqt-project.org/blog/2024/04/15/wayland_faq/),
  [pcmanfm-qt 2.0.0](https://lxqt-project.org/release/2024/04/15/pcmanfm-qt-2-0-0),
  [LXQt Wayland session](https://lxqt-project.org/wiki/Wayland-Session).
  **Rejected:** a second file manager plus LXQt libraries (libfm-qt, layer-shell-qt, menu-cache),
  its own Qt widget look (no glass, no styles, no Oblio theme), its settings outside ours.
- GNOME draws its desktop with an extension (DING) inside GNOME Shell; Nautilus no longer draws one.
  Nothing to reuse on Hyprland.

### Risks found
- **Dragging files between apps under Hyprland can be fragile.** Reports: a Quickshell drag of a
  toplevel window crashing Hyprland ([hyprwm/Hyprland#13324](https://github.com/hyprwm/Hyprland/discussions/13324));
  a GTK app getting no drop events on Hyprland while it worked elsewhere
  ([GNOME discourse](https://discourse.gnome.org/t/drag-and-drop-not-getting-event-files-when-using-hyprland-works-on-wayland-x11-any-clue/32192));
  drag tools failing into Xwayland windows ([qxdrag](https://github.com/DreamMaoMao/qxdrag)).
- Qt's side is standard: a `Drag` with `dragType: Drag.Automatic` and `mimeData` `text/uri-list`
  drags out; a `DropArea` with `keys: ["text/uri-list"]` takes drops in
  ([Qt DropArea](https://doc.qt.io/qt-6/qml-qtquick-droparea.html),
  [Qt forum: drag to file manager](https://forum.qt.io/topic/116890/drag-and-drop-to-desktop-or-file-manager)).
  Oblio already takes `text/uri-list` drops on the Wallpaper page.
- **Hence Phase 0**: prove drag out / drag in / keyboard on the real laptop before building on them.

## 3. Design

### Where it lives
- `services/Parts.qml`: a **`desktop` part** (name "Desktop", namespace `oblio-desktop`). From that
  entry alone: a style target (Appearance > Styles), Hyprland's rule for its layer (no_anim), and a
  generated Settings page (settings/kit/PartPage.qml) with its options:
  - `enabled` (toggle, default on), `placement` (free | grid, default free), `arrange` (none | name |
    kind | modified | size, default none), `keepArranged` (toggle: re-arrange when files change),
    `iconSize` (px), `spacing` (px), `labelLines` (1..3), `hidden` (show dotfiles, default off).
- `services/Desktop.qml` (singleton): the folder, its items, positions, selection, file operations.
- `desktop/DesktopWindow.qml`: one Bottom-layer PanelWindow per screen (Variants in shell.qml, like
  WallpaperWindow), anchored to all four edges with `ExclusionMode.Normal` + `exclusiveZone: 0`:
  Hyprland itself places and sizes it to the usable area (the same area windows get) and resizes it
  live when the bar/dock change (spike, section 7). No IPC `reserved`, no Space.qml.
  Keyboard `OnDemand` + the click hook in windows.lua (section 7: a click on the window Hyprland
  still counts as active doesn't take the keys back by itself).
- `desktop/DesktopIcon.qml`: icon/thumbnail + label + selection.
- Menus reuse surfaces/Popover.qml + MenuEntry; rename reuses controls/TextBox.qml.

### The folder and its items (built, Phase 1; on oblio-core since 3.1, section 9)
- Desktop folder: `xdg-user-dir DESKTOP`; a folder equal to $HOME counts as none (since 3.1: UserDirs).
- **All from GIO, like Files**: since 3.1 oblio-core's DesktopFolder (section 9). Before: `gio monitor -d`
  reported every change, then ONE `gio info` over the whole folder (debounced 100 ms) gave name, is-hidden
  (honours `.hidden`), time::modified, icon names (most specific first, resolved by Apps.themed), content
  type, thumbnail::path/is-valid.
  FolderListModel was dropped: it starts over on every add/remove (every icon rebuilt) and never
  notices a file's contents changing.
- Icons are keyed by path: `Desktop.paths` (folders first, natural name order, compareNames) through
  `ScriptModel` → only changed icons are made/destroyed (tested: add 1, rename 1+1, edit 0).
- **Thumbnails**: a valid one from the shared cache (Nautilus made it) first; pictures
  (Wallpaper.isImage) drawn themselves; videos: ffmpegthumbnailer into
  `Quickshell.cachePath("thumbnails")/<md5(uri)>-<mtime>.png` (one batch process, stale ones
  pruned). NOT the shared cache: ffmpegthumbnailer writes the decoded path as Thumb::URI, so GLib
  calls it invalid. A picture that fails to decode falls back to its icon.
- **`.desktop` files**: Name and Icon read with the folder (since 3.1 by GKeyFile/GDesktopAppInfo in the core,
  before by a FileView per icon); untrusted ones ask first (D1: executable AND metadata::trusted).

### Layout and positions (built, Phase 2)
Built as below, with these specifics: options `placement` (Anywhere | Grid) and `arrange` ("Keep
arranged by": None | Name | Kind | Date modified | Size; one option instead of arrange +
keepArranged, like macOS's Sort By). The one-time "Arrange by" is `Desktop.arrange(key)` (Phase 3's
desktop menu; `qs ipc call desktop arrange name`). Sorting: folders first, then the key (newest /
largest first), then name. Positions = px from the top left of the screen's free area, by screen
name then file name, in statePath desktop.json written with FileView.setText (a JsonAdapter `var`
holding the map silently ignored a second assignment right after the first). Shown spots are fit()
into a shrunken area without saving. Turning "keep arranged" off saves the arranged spots. Every
screen gets a DesktopWindow; layout waits until each has reported its area.
- Cell size from iconSize + spacing + labelLines; the grid fills the usable area, columns from the
  top-left (option later: start from the right like macOS).
- **free** (default): drop anywhere, the exact spot is kept. **grid**: drops snap to the nearest
  free cell. Switching free → grid snaps everything once.
- **Arrange by**: a one-time sort into the grid (name, kind, modified, size); `keepArranged` keeps it
  sorted as files come and go (positions then aren't stored).
- Positions saved in the shell's state (statePath `desktop.json`), keyed by file name, per screen
  name. New files take the first free cell; a renamed file keeps its spot (rename goes through us);
  files from a monitor that's gone show on the primary screen until it's back.
- Overlaps in free mode are allowed (macOS does too); a new file never lands on an occupied cell.

### Interaction
- Click selects; Ctrl+click toggles; Shift+click selects a range (grid order); drag on empty space =
  rubber band; click on empty space clears.
- **Double-click opens**: folders in Files (`nautilus --new-window PATH`), files with `gio open`,
  launchers with `gio launch`.
- Keyboard: arrows move the selection, Enter opens, F2 renames in place, Delete → `gio trash`,
  Shift+Delete asks then deletes, Ctrl+A, Ctrl+C / Ctrl+X / Ctrl+V, Escape clears.
- Clipboard, Nautilus-compatible both ways: `wl-copy` with `text/uri-list` and
  `x-special/gnome-copied-files` ("copy\n" / "cut\n" + URIs); paste reads the same with `wl-paste`
  and runs `gio copy` / `gio move` into the Desktop folder (name clashes get " (2)" like Files).
- Drag: moving icons (several at once, ghost under the pointer); onto a folder icon = move into it
  (Ctrl = copy); out to an app = `text/uri-list`; in from an app = copy (move with Shift), dropped
  where released.
- Right-click on an icon: Open, Open with (apps for its mime type), Rename, Copy, Cut,
  Move to Trash, Show in Files. On the desktop: New Folder, Paste, Arrange by (submenu), Keep
  arranged, Open Terminal Here, Change Wallpaper, Desktop Settings.
- All file operations through `gio` (glib2, already there with Nautilus): the same Trash, copy and
  move as Files; nothing is deleted outright except Shift+Delete after asking.

### Look
- Labels readable on any wallpaper: text in Theme.fontUi with a soft shadow (MultiEffect), up to
  labelLines lines then elided; the full name on hover (tooltip) and on the selected icon.
- Selection: rounded rectangle in the accent (Theme.tint(Theme.accent, 0.2) + border); rubber band
  the same, lighter.
- Every move through Theme.ms / controls/Anim.qml / controls/Spring.qml (arranging animates the icons
  to their new cells).
- The style part `desktop` styles what the desktop draws as surfaces (its menus are "menus"); icons
  themselves aren't glass.

### Works with the rest
- windows.lua `toggle_desktop` (show desktop) already uncovers it.
- The bar, dock and their reserved space: icons only use the free area (the zone-0 window is sized to it).
- windows.lua owns focus: `oblio.desktop_keys(on)` (the shell calls it through services/Windows.qml
  when the desktop gains/loses the keyboard) + a non-consuming `mouse:272` bind that, while the
  desktop holds the keys and the click lands inside the active window, refocuses that window quietly.
- The submap rule: the desktop isn't a menu (no oblio-menu submap); its menus are Popovers, which are.
- Wallpaper page: "Change Wallpaper" opens Settings on it (Menus.openSettings("Wallpaper")).

## 4. Phases

0. **Spike (risks first)**, on the laptop: a bare Bottom-layer test window; drag a file out to
   Nautilus, Zen, Alacritty; drop in from Nautilus; keyboard focus after a click, and back to a
   window on click; 300 files scroll/paint cost. If drag-out crashes or fails: ship without it
   (copy/paste and drag-in still work) and note the Hyprland issue.
1. Folder + items + icons + thumbnails + `.desktop` launchers; the `desktop` part, its Settings page,
   on by default.
2. Layout: grid, free/grid placement, positions per file per screen, Arrange by, keep arranged,
   multi-monitor.
3. Interaction: select, rubber band, double-click open, keyboard, rename, trash, clipboard, drag
   move/into folder/out/in, both right-click menus.
4. Look and polish: labels, selection, animations, empty states, light/dark.
5. Tests: nested harness with its own HOME/XDG config (its own Desktop folder; the real one is never
   touched), then live on the laptop with screenshots: create/rename/trash/paste/drag between
   Desktop and Nautilus and Zen.

## 5. Later (TODO.md)
- Special icons: Home, Trash (empty/full, count from ~/.local/share/Trash/files), mounted drives
  (`gio mount -l` / UDisks2 over D-Bus; eject from the menu), maybe Settings.
- Icons starting from the right edge; per-monitor arrange; desktop widgets.

## 6. Handover (state when the planning session ended, 2026-11-26)

### Where things stand
- **Phase 4 in progress (2026-12-02)**: decisions taken (section 1); look, motion and robustness built and
  tested nested; synced to the laptop, NOT committed. Status in section 8. Phases 0-3 are done, tested, on the
  laptop and committed + pushed (2026-11-26). Untested items are in TODO.md.
- Phase 0 done (section 7). **Phase 1 done** (2026-11-26, uncommitted, synced to the laptop):
  services/Desktop.qml, desktop/DesktopWindow.qml + DesktopIcon.qml, the `desktop` part (Settings >
  Desktop: on/off, icon size, spacing, name lines, hidden files), Apps.themed, Icons.desktop. Icons
  on the first screen only, plain top-to-bottom grid, no input handling yet, white labels with a
  Text.Raised edge (Phase 4 restyles).
- **Phase 2 done** (2026-11-26, uncommitted, synced): positions (free/grid), new files on the first
  free cell, keep arranged / arrange once, every screen (files of a missing screen borrow a cell on
  the first one, unsaved), grid re-snap on cell size change, clamping into a smaller area. Tested
  nested (2 headless screens; SPIKE2 via `hyprctl output create headless SPIKE2`, rule in hypr.lua).
  Next: **Phase 3** (interaction). Seen meanwhile: removing a screen logs EdgePanel.qml:66 TypeError
  (screen null during teardown; bar/dock, not the desktop).
- **Phase 3 done** (2026-11-26, uncommitted, synced): see section 3 Interaction; specifics:
  clipboard = x-special/gnome-copied-files only (Files pastes it, copy and cut, tested; wl-copy
  offers one type), paste reads it or text/uri-list; file transfers through one queued sh script
  (cp -a / mv, free names "x (2).ext", failures notified); own drags carry
  application/x-oblio-desktop + text/uri-list, so the one Wayland drag (Drag.Automatic) moves
  icons, crosses screens, drops into folders and leaves to apps; untrusted launcher: Trust and Run
  = chmod +x; Shift+Delete = rm -rf of Desktop-folder paths only, after asking; Open with = gio mime
  + gio launch; Show in Files = FileManager1 ShowItems; prompts centered (Popover edge "center").
  The window's place on its screen (for menus) = Hyprland reserved [left, top], refreshed on
  resize. Keyboard: OnDemand + windows.lua's non-consuming mouse:272 hook (oblio.desktop_keys,
  from Desktop.keys), tested nested and LIVE. Shared controls extended: MenuEntry.iconColumn,
  TextBox.select(from, to). Next: **Phase 4** (look and polish).
- Harness fixes from Phase 3: vclick sends real timestamps (Qt finds double clicks by them; with
  0 a double click never fired) and has `double`; the nested config updates ONLY the private bus's
  activation environment (dbus-update-activation-environment, never --systemd): before that a
  D-Bus-started test Files (FileManager1) opened its window on the HOST display (closed at once;
  test HOME only). Drags across screens: one early 10-step attempt missed, 6/6 later ones worked.
- Test gotcha: options over IPC need the JSON quotes escaped through x.sh
  (`./x.sh "qs ipc -p $T call settings set parts '{\"desktop\":{\"arrange\":\"size\"}}'"`); a helper that
  passes `$*` loses them and the call is silently ignored. Two keys at once: edit the test HOME's
  settings.json (Settings watches it).
- Nested tests of the real shell: `T=$(TMPDIR=<scratch> ./testshell.sh)` (copy with apply-theme
  stubbed: it writes the user's greeter look), `SPIKE_SHELL=$T SPIKE_FILES=$PWD/files.sh
  ./session.sh start` (files.sh = one of every kind); hypr.lua disables WAYLAND-1 so SPIKE is the
  first screen. Options: `qs ipc -p $T call settings set parts '{"desktop":{"KEY":V}}'` (replaces
  all parts options; one key, no commas).
- Repo: last commit `f23c719` (glass crease fix, Settings page list, "Search Tool"), pushed; laptop,
  repo and GitHub on the same commit. Uncommitted: TODO.md (the two desktop items). DESKTOP.md and
  GLASS.md were local then (now in docs/, committed).
- rofi is uninstalled; Search (SUPER+R) replaced it.

### Verified on the laptop (no need to check again)
- Tools all installed, from packages Oblio already has: `gio` (glib2), `file` (file), `wl-copy` /
  `wl-paste` (wl-clipboard, in setup), `ffmpegthumbnailer` (in setup), `xdg-user-dir`
  (xdg-user-dirs), `nautilus`.
- `xdg-user-dir DESKTOP` = /home/tudor/Desktop: exists and is **empty** (safe for live tests; put
  test files there and remove them after, or better, use the nested harness's own HOME).
- Thumbnail cache exists: ~/.cache/thumbnails/{large,normal}. /usr/share/mime/generic-icons exists.
- Hyprland reserved area per monitor: see section 3.

### Existing code to build on (read before writing)
- `services/Parts.qml`: the part registry (copy the `search` entry's shape for `desktop`; options
  schema → settings/kit/PartPage.qml + settings/kit/OptionRow.qml; values via Parts.option/Parts.set).
- `surfaces/Card.qml`, `surfaces/Overlay.qml` (menus/overlays), `surfaces/Popover.qml` (right-click
  menus: open(screen, rect, edge, owner)), `surfaces/MenuEntry.qml` (icon, text, danger, dim),
  `controls/TextBox.qml` (rename), `controls/Spring.qml` + `controls/Anim.qml` + `Theme.ms` (motion).
- `wallpaper/WallpaperWindow.qml`: the per-screen Background layer to mirror (Variants in shell.qml).
- `settings/pages/WallpaperPage.qml`: FolderListModel (line ~266), DropArea with
  `keys: [page.dragKey, "text/uri-list"]` (line ~172), Drag.keys (line ~367): working examples.
- `dock/DockMenu.qml`: a right-click menu built from Popover + MenuEntry.
- `services/Apps.qml` (icons by name: Apps.icon(name, fallback)), `services/Icons.qml` (glyphs),
  `services/Menus.qml` (openSettings(page), request(part, action, arg)).
- windows.lua `toggle_desktop` (show desktop).

### How to test (from AGENTS.md, the parts that matter here)
- Nested harness: `.local-dev/nested/glass-shot.sh VARIANT` with `GLASS_HOME=DIR` (own config/ and
  state/: give it its own Desktop folder via DIR/config/user-dirs.dirs), `ACT="..."` (qs ipc in the
  nested shell), `POST='...'` (commands against the nested session: vpointer clicks, vkey keys,
  grim). Variants: `integration` (with oblio-glass), `fallback` (without). Shots land in
  .local-dev/nested/shots/. A fresh nested shell can take >1.5 s to draw Settings: sleep 3 in POST.
- Live: `.local-dev/vpointer/click X Y [left|right|move|drag X2 Y2|hold X2 Y2 MS|scroll 1]`,
  `.local-dev/vkey/vkey super+r escape ...`, `grim -o eDP-1 OUT.png`, close-ups with
  `.local-dev/zoom.py IN.ppm X Y W H SCALE OUT.png` (grim -t ppm).
- Back up `~/.local/state/quickshell/by-shell/oblio/settings.json` before live UI tests, diff after.
- Shell errors: `qs log -p ~/.config/oblio-shell | grep -iE 'error|caused'`.
- Sync after every change: `PATH=~/oblio/.local-dev/nosudo:$PATH desktop/setup`, then
  `hyprctl configerrors` + a screenshot; `.local-dev/audit.sh` for machine vs repo.

### Rules that apply (full list in AGENTS.md)
- Commit/push only when asked; commits authored only by tudorblank, one plain line, no footprints.
- Every change on the laptop AND in the repo. Test, don't assume; say what couldn't be tested.
- One source of truth, no duplicate code, no magic numbers (sizes from Theme / the part's options).
- QML traps: no `{` above `pragma Singleton`; never name a signal `set`; never name a property
  `on<Capital>` or `left`.

## 7. Phase 0 results (spike, 2026-11-26)

Spike: `.local-dev/desktop-spike/` (local). `session.sh start [N]` = nested Hyprland on a headless
output SPIKE (1600x900 at 4000,0) with its OWN HOME (`home/`, made fresh, its Desktop holds N test
files) and a PRIVATE D-Bus (`dbus-run-session`: without it Nautilus hands its window to the host's
running instance); `x.sh 'CMD'` runs against it (click/vkey on PATH, layout coords);
`session.sh stop`. shell/shell.qml = the bare Bottom-layer window (logs "SPIKE ..." to spike.log).
Zen there: `--no-remote --profile home/zenprofile` + user.js `zen.welcome-screen.seen` (the
fullscreen welcome page ignores drops). Don't run the real oblio-shell with a test HOME: apply-theme
writes /var/lib/oblio-greeter/users/$(id -un) (the user's real greeter look).

| Test | Result |
|---|---|
| Drag out → Nautilus | **Works.** The file lands in the folder. Nautilus MOVES it when the source offers Move (same filesystem, like Files↔Files); Qt reports action 0 back (Wayland doesn't return it): rely on the folder model, not dragFinished. |
| Drag out → Zen | **Works.** Opens the file in a tab (file:// URL); the file stays. |
| Drag out → Alacritty | **Doesn't work, and not ours:** Nautilus → Alacritty fails the same way. Alacritty 0.17 takes no file drops on Wayland. |
| Drag picture | `Drag.imageSource: <icon url>` + `Drag.imageSourceSize` shows the icon under the pointer. `grabToImage` in onPressed is too late (async): no picture. |
| Drop in from Nautilus | **Works.** `text/uri-list` (+ gtk/portal formats), drop point in window coords, proposed Copy, supported Copy\|Move; `gio copy` → FolderListModel updates in ~10 ms. |
| Own drag onto the desktop | Comes back through the same Wayland path into our DropArea: Phase 3 must tell it apart (drop.source) and move the icon instead of copying. |
| Keyboard after a click | Desktop click → keys reach the FocusScope (`OnDemand`). Click on ANOTHER window → keys go there. **Click on the window Hyprland still counts as active → keys STAY on the desktop** (Hyprland skips refocusing its active window). `layers_hog_keyboard_focus false` doesn't help; there's no "focus nothing" dispatcher. |
| Fix tried: release on hover-out | Setting keyboardFocus None gives keys back, but switching to OnDemand again needs a pointer MOTION over the layer before the press (a click right after entering misses). Rejected. |
| **Fix: click hook** | Non-consuming `hl.bind("mouse:272", fn, { non_consuming = true })`: runs BEFORE Hyprland's own click handling; if the desktop holds keys and the cursor is inside the active window, `hl.dsp.focus` it under `cursor:no_warps` (the dispatch alone warps the pointer). Tested: desktop/Alacritty/desktop/Nautilus clicks all route keys right, no warp. Edge: a floating window over the active one gets the hook's refocus first, then Hyprland's own: ends right. |
| Usable area | `lastIpcObject.reserved` is right at start but NEVER updates when a zone changes (Hyprland sends no event). A zone-0 layer (`ExclusionMode.Normal`, `exclusiveZone: 0`) is placed and resized by Hyprland live (top 40→80, bottom +60, back). Live on the laptop: 0,43 1920x977 between the real bar and dock. The window knows only its size, not its offset: draw everything inside it. |
| Cost, 300 files (50 PNGs, 30 folders) | Listed + 301 delegates in ~300 ms, every icon/picture decoded (async, sourceSize 112) by 360 ms. RSS +20 MB over a 1-file baseline (316 MB = Qt + GL, like the live shell's 307). Idle 0 % CPU; hover sweep 2.5 % CPU, frames avg 1.9 ms, max 3 ms. `file --mime-type` ~0.28 ms/file (~85 ms for 300, one batched Process). |

Modifiers and Xwayland (second spike run; `vkey hold:MOD:MS` holds a modifier during a parallel
`click ... hold`, `VCLICK_STEPS=N` glides in N moves; `reset.sh` + `modtest.sh MOD pre|mid X Y X2 Y2`):

| Test | Result |
|---|---|
| Out → Nautilus, Ctrl held at the press | **Copies** when we offer Copy only: `Drag.supportedActions` from the press's `mouse.modifiers` (OnDemand focus arrives with the press, so Qt knows Ctrl). Offering all actions + Ctrl → Nautilus still MOVES: Nautilus never sees the key (the source keeps the keyboard) and Hyprland doesn't pick actions by modifier. |
| Out, Ctrl pressed mid-drag | **No effect** (moves): the key never reaches QML during Qt's drag loop, and wl_data_source.set_actions can't change after start_drag (protocol). |
| In from Nautilus | proposedAction Copy for no key AND Ctrl (we can't tell them apart: Nautilus holds the keyboard); **Shift → Move, also mid-drag**. Honour proposedAction: Copy → gio copy, Move → gio move. |
| Escape mid-drag | Cancels, both ways (file stays). |
| Out → X11 Nautilus (GDK_BACKEND=x11) | **Works but COPIES** without Ctrl (Hyprland's XWayland bridge); Qt's dragFinished never arrives (next drag still works). Don't depend on it. |
| In from X11 apps | **Not testable here:** X11 windows get no held-button motion from the virtual pointer (rubber band and in-app drags fail too). Needs a real hand: `GDK_BACKEND=x11 nautilus`, drag onto the desktop. |
| X11 Zen (MOZ_ENABLE_WAYLAND=0) | Didn't draw in the nested session: inconclusive. |

Not tested: multi-monitor, a real hand's drag (virtual pointer goes through the same seat), drags out of X11 apps.

## 8. Phase 4 and after (2026-12-02/03; PHASE4.md folded in here)

Done and tested nested + live on the laptop:
- Look: names white, Medium weight, one tight dark shadow layer per screen (DesktopWindow namesLayer,
  NativeRendering = grayscale edges); selection, drop target and band = accent only (no material);
  rename pill grows with the text, centred, Enter applies, Esc/click elsewhere cancels; full name when
  one icon is selected + tooltip (controls/Tooltip); grid landing outline; menus at the pointer.
- Motion: fade in/out (deleted items fade as themselves: Desktop.leaving keeps info + picture), quiet
  marks for renames consumed once; band fades out on release (KDE-like), appears instantly.
- Moving icons = live carry (AGENTS.md): GPU translate, no badge, room for crowded secondaries,
  folder = into, trusted launcher whose Exec takes files = open with it, hand-off to a Wayland drag
  over app windows or past the edge.
- Keys: Shift+arrows range, arrows across screens, type-ahead, Menu key / Shift+F10. Focus: windows.lua
  sends "keys" on every focus it gives (new windows, restores) and the desktop drops the keyboard for
  100 ms (Hyprland leaves the keys on a layer that holds them even for a window it focuses).
- Robustness: parent watch, off = no watchers, ?v=mtime, focused screen for new icons, spill to next
  screen then last cell, names from decoded URIs, act() notifies failures, open > 10 asks, "#listed"
  gate, EdgePanel null-screen guard.
- Cost, 300 files, names drawn: idle 0 %, hover 4.7 % CPU, frames avg 3.3 ms (max 7), RSS +83 MB over
  1 file; select all = one 26-31 ms frame.

Open (ask or decide):
- Ctrl+Z undo (probably not: Files has its own) and double-click on empty space (nothing?): confirm.
- A long copy into ~/Desktop (many change events) not measured; copy progress is a TODO item.
- Split file operations out of Desktop.qml into a Files service Search could use: decide with oblio-core
  (OBLIO-CORE.md), which moves that I/O to C++ anyway.
- nautilus / alacritty hard-coded here and in binds.lua: one place for "file manager" and "terminal"?
- Untested: drags out of X11 apps, real multi-monitor, a real hand's drags (TODO.md).

## 9. On oblio-core (Phase 3.1, 2026-12-08)

The desktop's file I/O moved to oblio-core (desktop/core/files, docs/OBLIO-CORE.md); services/Desktop.qml keeps
layout, positions, selection, carry and menus, and talks to five classes:
- **DesktopFolder** (model): GIO on its own thread. Rows only after a whole listing; then one file at a time
  (a change re-reads that file only, ~16 ms coalescing); a rename keeps its row (`renamed(from, to)`: the
  icon's spot, selection and rename go with it, also for renames by other apps); a removed file stays `gone`
  for the fade, then goes. The parent folder is watched (folder deleted and made again). Videos' thumbnails:
  ffmpegthumbnailer one at a time (PDEATHSIG, `.part` + rename) into `Quickshell.cachePath("thumbnails")`,
  `<md5(uri)>-<mtime usec>.png`; a valid shared thumbnail (Files') wins. A line break in a name shows as ↵.
  Desktop.qml mirrors the rows into `info` per change (`changed(paths)` + `get(path)`), and re-sorts `paths`
  only when a file comes, goes, or changes name, kind or hidden.
- **FileOps**: one job queue on its own thread: copy, move, trash, delete, rename, new folder/file, trust
  (chmod + metadata::trusted), a launcher's Name. Free names "x (2).ext" on the disk; copies (and moves to
  another disk) go whole into `.oblio-part-<pid>-XXXXXX` in the target and are renamed into place; `placed`
  comes before that rename, so the icon lands on its spot. A reload or quit cancels and removes the part
  folder; a killed shell's part folders are swept at the next start (dead pid). Trash/delete only inside the
  folder they were asked for.
- **Launch**: open (default app), a launcher (D1 checked again in C++, or after "Trust and Run"), open with,
  apps for a type (the menu's "Open with"), Show in Files (FileManager1 over D-Bus), a command in a folder
  (terminal, Files for folders). Started apps are detached (not the shell's children). Failures -> a notice.
- **FileClipboard**: Files' format + uri-list + text via Qt's clipboard; read only while the desktop holds
  the keys (a key, or the right-click that opens the menu, takes them first).
- **UserDirs**: the Desktop folder from user-dirs.dirs, followed live.

Behaviour changes: none meant, except: renames by other apps keep the icon's spot; failures say what GIO
said (e.g. a .txt whose default app is a terminal app: GLib knows no terminal for it, "Unable to find
terminal required for application"; the old `gio open` failed the same way, silently). Tested nested
(`.local-dev/phase3/3A`): every action above, a 300-file burst, outside renames, folder moved away and
back, 10 reloads flat (0 children), SIGTERM mid-copy, reload mid-copy. Numbers: docs/MEASUREMENTS.md
"After 3.1". Left for 5.6: icons still read the shared `info` map (about 8 ms of bindings per change with 300
icons); delegates from model roles would make a change cost one icon.
