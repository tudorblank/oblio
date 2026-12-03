# oblio-core: plan

In docs/ with DESKTOP.md and GLASS.md. Read it, AGENTS.md and TODO.md before
starting. The user decided on 2026-12-02: keep QML as the view, give the shell a C++ "backend" as a QML
module called oblio-core. Not Rust (cxx-qt adds a big toolchain to every install and a second language),
not a separate daemon (every update would cross a process boundary; only worth it for things that must
outlive the shell).

## What it is

A C++ QML module (`import Oblio.Core`), built by desktop/setup the way the glass plugin is built, loaded
by Quickshell like any QML import. The shell's services that do I/O move their work into it:

- native calls instead of helper processes (gio, busctl, networkctl, iwctl, sh, getent, fc-list, ...);
- the work runs off the main thread (the bar, dock, desktop and notifications all share one thread
  today: a long folder read or JSON parse delays the dock's frames);
- QML gets ready-made models (QAbstractListModel) and plain properties, so delegates update per row
  instead of a Repeater/ScriptModel re-reading a whole JS map.

QML stays the view and keeps the logic that is about looks and gestures. The singletons in services/
stay the shell's API: they become thin wrappers over oblio-core types, so the rest of the shell
(DesktopIcon, bar widgets, settings pages) doesn't change.

## Step 0: measure before writing any C++

The reason for oblio-core is speed and smoothness, so first prove where time goes. Measure:

1. Minimize and restore a test window (started by Hyprland, never from the terminal) with desktop icons
   on, then off: Hyprland frame times and the shell's CPU (`QSG_RENDER_TIMING=1` in the nested harness,
   `pidstat -p <qs pid> 1` live). Live, this needs a brief switch to an empty workspace and desktop icons
   off for a moment: ask the user first.
2. The desktop with ~300 files: time from a file change to its icon (gio monitor -> gio info -> layout).
3. Network and Bluetooth popups open: CPU of the polling (busctl/networkctl every few seconds).
4. Shell start time (qs start to first frame), cold.

Write the numbers here. If the cost is the full-screen desktop layer on the GPU (blending under every
window, glass sampling it), oblio-core won't fix it: that's a drawing fix in DesktopWindow instead.
Desktop numbers from Phase 0 (DESKTOP.md): idle 0 %, hover 4.7 % CPU, frames 3.3 ms avg, +83 MB.

## What moves, in order

1. **Desktop files** (services/Desktop.qml, 960 lines, the most I/O):
   - today: `gio monitor -d` on the folder + its parent (two processes, setpriv-wrapped), one
     `gio info` over the whole folder after every change, parsed in JS; thumbnails by
     ffmpegthumbnailer processes; file actions via `gio`, `sh`, `awk`; clipboard via wl-copy/wl-paste.
   - core: `DesktopFolder` (GFileMonitor or inotify, incremental: only the changed entries are re-read,
     on a worker thread) exposing a model of entries {path, name, display, hidden, exec, size, modified,
     icon, type, thumb}; `FileOps` (trash, delete, copy, move, rename with GIO, progress signals for big
     copies: that's the TODO item "progress for big copies"); the launcher (.desktop) reader.
   - stays in QML: layout(), placement, selection, carry/drag, menus. Those are the shell's design and
     already cheap; move them only if a measurement says so.
2. **Network** (services/Network.qml): today busctl/networkctl JSON polls + iwctl actions. Core: iwd and
   networkd over D-Bus (QtDBus) with signals instead of polling; an iwd agent for passwords (fixes the
   TODO item: Wi-Fi passwords reach iwctl as an argument).
3. **Notification history** (services/Notifications.qml): JSON file written from JS; core: load/save off
   the main thread.
4. Small ones, only if they show up in measurements: User (getent), font lists (fc-list), Displays
   (hyprctl monitors), Brightness (brightnessctl).

Not moving: Bluetooth (Quickshell.Bluetooth is already native), PipeWire, Hyprland IPC (Quickshell
does these in C++ already), windows.lua (Hyprland's side stays Lua).

## How it's built and installed

- Source: `desktop/core/` (CMake + Qt6 `qt_add_qml_module`, URI `Oblio.Core`), GPL-3.0-or-later like
  the shell.
- Build deps on top of setup's current ones: cmake, qt6-base, qt6-declarative (already there for
  Quickshell), glib2 if GIO is used.
- setup builds it like the glass plugin: a stamp = sha of the sources + `pacman -Q qt6-base
  qt6-declarative quickshell`; rebuild only when that changes; build in a temp dir; install atomically
  to `~/.local/lib/oblio-core/qml/Oblio/Core`; restart the shell last (already the case).
- Quickshell finds it through `QML_IMPORT_PATH` in the qs launch line (oblio.qs in env.lua), or a
  `//@ pragma` if Quickshell offers one for import paths (check first).
- Only public Qt API (QAbstractListModel, QML_ELEMENT, QtDBus, QThread/QtConcurrent): survives Qt 6.x
  updates; the stamp still rebuilds after one.
- oblio-update: a pacman update of Qt or Quickshell must trigger a rebuild too (setup's stamp check
  covers it when oblio-update runs setup).

## Decisions to make with the user before coding

1. Without the module (build failed, or a system without a compiler): the shell refuses to start the
   desktop part and says why, or each service keeps its current QML path as a fallback? A fallback means
   two implementations of everything (the user dislikes duplicates); refusing is simpler.
2. GIO (what Files/Nautilus use: trash, mounts, MIME types, thumbnails all match) or raw inotify +
   our own code? Recommendation: GIO.
3. A prebuilt module in the [oblio] repo (an oblio-core package from CI, like oblio-settings) instead of
   building on every machine? Faster installs, no compiler needed; but the shell's version and the
   package's must match.

## Tests (the same rules as before: tested, not assumed)

- Nested harness (.local-dev/desktop-spike, own HOME, private D-Bus, host-started; wintest.sh +
  reshell.sh for a copy of windows.lua and the shell): every Phase 1-4 desktop behaviour again, with
  the module.
- Before/after numbers from step 0, same machine, same files.
- A file burst (burst.sh, delburst.sh): 300 creates/deletes, no missed or ghost icons.
- Network: connect, forget, wrong password, hidden network in the Wi-Fi lab (AGENTS.md, mac80211_hwsim).
- Setup: a fresh build, a no-op second run (stamp), a rebuild after a fake Qt version change.
- A dirty-shutdown check: kill qs during a big copy; nothing half-written left behind.

## Not part of this

The Windows/KDE-style grid check, the special desktop icons (Home, Trash, drives), the KWin blur match:
separate TODO items.
