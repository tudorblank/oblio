# oblio-core

Status (2026-12-09): built and live (AUDIT Phase 3 closed): UserInfo, desktop files, network, notification store,
backlight. The plan below is kept for the record; the sections from "How it's built" on describe what exists.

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

1. **Desktop files** — **done in 3.1** (desktop/core/files: DesktopFolder, FolderWorker, FileEntry, Thumbnails,
   FileOps, Launch, FileClipboard, UserDirs; tests tst_desktopfolder, tst_fileops, tst_launch; docs/DESKTOP.md
   section 9). Each class: GIO only off the GUI thread (own thread or the thread pool), results posted back
   queued; destroyed with its engine (a reload cancels and joins). The plan, kept for the record
   (services/Desktop.qml, 960 lines, the most I/O):
   - today: `gio monitor -d` on the folder + its parent (two processes, setpriv-wrapped), one
     `gio info` over the whole folder after every change, parsed in JS; thumbnails by
     ffmpegthumbnailer processes; file actions via `gio`, `sh`, `awk`; clipboard via wl-copy/wl-paste.
   - core: `DesktopFolder` (GFileMonitor or inotify, incremental: only the changed entries are re-read,
     on a worker thread) exposing a model of entries {path, name, display, hidden, exec, size, modified,
     icon, type, thumb}; `FileOps` (trash, delete, copy, move, rename with GIO, progress signals for big
     copies: that's the TODO item "progress for big copies"); the launcher (.desktop) reader.
   - stays in QML: layout(), placement, selection, carry/drag, menus. Those are the shell's design and
     already cheap; move them only if a measurement says so.
2. **Network** — **done in 3.2** (desktop/core/network: Connectivity, NetworkModel). Was: busctl/networkctl JSON polls + iwctl actions. Core: iwd and
   networkd over D-Bus (QtDBus) with signals instead of polling; an iwd agent for passwords (fixes the
   TODO item: Wi-Fi passwords reach iwctl as an argument).
3. **Notification history** — **done in 3.3** (NotificationStore; no model: see its section). Was: JSON file written
   from JS; core: load/save off the main thread.
4. Small ones, only if they show up in measurements: font lists (fc-list: dropped, no measured cost), Displays
   (hyprctl monitors), Brightness (brightnessctl: done in 3.4). User (getent) moved in 3.0 as the proof of the whole chain
   (UserInfo), not for speed.

Not moving: Bluetooth (Quickshell.Bluetooth is already native), PipeWire, Hyprland IPC (Quickshell
does these in C++ already), windows.lua (Hyprland's side stays Lua).

## How it's built, installed, loaded and tested (since 2026-12-08, task 3.0)

Source `desktop/core/`, GPL-3.0-or-later:
```
CMakeLists.txt        the module: qt_add_qml_module(URI Oblio.Core, VERSION 1.0), one SHARED library that is both
                      the code and the plugin (liboblio_core.so; the tests link it), C++20, AUTOMOC,
                      QT_NO_CAST_FROM_ASCII/TO_ASCII, QT_NO_KEYWORDS, -Wall -Wextra -Wpedantic -Wshadow;
                      options OBLIO_CORE_TESTS, OBLIO_CORE_WERROR (on with the tests), OBLIO_CORE_SANITIZE
                      (ASan + UBSan); one add_subdirectory per domain
.clang-tidy           the checks (bugprone, cppcoreguidelines, modernize, performance, clang-analyzer) and why
                      each turned-off one is off
user/                 UserInfo (QML singleton): login name, full name (first GECOS field), home, from
                      getpwuid_r on Qt's thread pool (NSS can block); available + error (NotFound, LookupFailed)
tests/                QtTest per class (oblio_core_test(tst_x)), ctest
```
A static backing library with a separate plugin doesn't work for this: Qt makes the plugin static too and
refuses a shared plugin around a static library. So one shared library is both.

**Built on each machine** by desktop/setup (`build_component core`): `cmake -G Ninja -DCMAKE_BUILD_TYPE=Release`,
`nice -n 10 cmake --build -j2`, `cmake --install` into a stage folder, renamed over `~/.local/lib/oblio-core`
(`qml/Oblio/Core/{liboblio_core.so, qmldir, oblio_core.qmltypes}` + `stamp`). Stamp = the sources +
`pacman -Q qt6-base qt6-declarative quickshell`: rebuilt after any Qt or Quickshell update
(`setup --rebuild`, which oblio-update runs after pacman). setup installs `cmake ninja` (gcc is already
there). A fresh build: about 4 s, peak 700 MB for the whole build (two compilers of about 350 MB) on the laptop.

**D3, no fallback.** If core doesn't build, the previous build stays (the stage is never renamed in) and setup
stops with an error before it installs any config or shell file, so a new shell never meets an old or
missing module; with no build at all it says the shell can't start until it builds. `setup --rebuild` exits
non-zero and leaves the shell alone. A new build restarts the shell (a running qs keeps the old .so mapped),
in setup and in `--rebuild` when a session is live. Without the module the shell doesn't start at all: qs
logs `module "Oblio.Core" is not installed` (the last line of the cause chain, after a list of types it
couldn't make) and exits; the user sees Hyprland's empty background, no bar, dock or wallpaper.

**Loaded** through `QML_IMPORT_PATH`, set in the launch line `oblio.qs` (lib/oblio.lua:
`env QML_IMPORT_PATH='<home>/.local/lib/oblio-core/qml' qs -p '<home>/.config/oblio-shell'`, from $HOME; `env`
so it works after `exec` and qs keeps the command line `qs -p PATH` that setup and the restart key look for).
Not `//@ pragma Env` in shell.qml: tested with the real .so, the pragma loads an absolute path but takes
`$HOME`, `${HOME}` and `~` literally ("module not installed"), and a home path can't be written into the
repo. Apps the shell starts inherit the variable (harmless: one more QML folder). Test copies of the shell
load a lane's build with an absolute `//@ pragma Env QML_IMPORT_PATH=<build>/qml` in the copy.

**Tested** by `tools/core-check [DIR]`: a Debug build with the tests and -Werror, ctest, then the same with
ASan + UBSan (leaks are errors). CI (`.github/workflows/desktop.yml`, job `core`) builds and tests on Arch's
current Qt before the desktop is packed and signed. `tools/lint/run` builds it in its cache for qmllint
(`Oblio.Core` resolves) and runs clang-tidy and clazy over it. Checklist for a new class:
docs/CONVENTIONS.md "Add an oblio-core class".

### Facts found in 3.1 (tested)
- GLib caches a folder's `.hidden` for seconds: the folder worker reads `.hidden` itself.
- `g_desktop_app_info_new_from_keyfile` accepts `Hidden=true` and a missing `Exec`: checked by hand;
  `g_key_file_get_locale_for_key` answers "C" for an untranslated key (that's plain `Name`).
- GLib finds an app's MIME types through its folder's `mimeinfo.cache` (update-desktop-database), not by
  reading the entries: an app in ~/.local/share/applications without the cache is not "for" any type.
- GLib's terminal list for `Terminal=true` apps has no Alacritty (it tries xdg-terminal-exec first).
- GIO's in-process modules (gvfs, libproxy) cost the shell about +25 MiB RSS and a few threads, measured
  against the old `gio` child processes.
- Tests that use GIO or the clipboard set HOME/XDG_*, `GIO_USE_VFS=local`, a dead `DBUS_SESSION_BUS_ADDRESS` and
  no `QT_QPA_PLATFORMTHEME` BEFORE the application object exists: a QGuiApplication loads the gtk3 platform
  theme, which reads the real session bus and folders (one test run did open a Files window on the host
  that way; tests/TestEnv.h).
- QFileSystemWatcher drops a file that is replaced by a rename (user-dirs.dirs): UserDirs re-adds it, 100 ms
  after the last change.

### Network on oblio-core (3.2, tested)
`desktop/core/network/`: `Connectivity` (QML singleton) + `NetworkModel` (the networks, one row per iwd object path,
updated by removes/moves/inserts and per-role `dataChanged`, never a reset). services/Network.qml only wraps it.
- **Its own bus connection per instance** (`connectToBus` with a unique name, closed in the destructor). iwd drops
  an agent when its connection closes, so a shell reload never leaves two agents registered: the old shell's
  agents leave with it, the new one registers its own (tested: 10 reloads, always 1 agent + 1 signal agent).
- **Reads:** ObjectManager GetManagedObjects + InterfacesAdded/Removed + PropertiesChanged (any path, iwd only),
  GetOrderedNetworks after a scan ends or a network appears, a SignalLevelAgent with -60/-67/-75 dBm (the bars).
  networkd: Manager.ListLinks, each link's `Describe` JSON for its type ("ether" = cable), GetAll +
  PropertiesChanged for carrier/operational state. Online = cable up, or Wi-Fi connected and its link routable
  (or unknown to networkd: iwd's own DHCP).
- **Agent:** RequestPassphrase is answered only for the attempt Oblio started, from memory; the password is wiped
  right after the answer, never logged, never a process argument. A request Oblio didn't start (a saved network
  whose password changed) shows the password row (`phase` NeedsPassword); clicking the row again cancels it.
  Enterprise requests are refused (iwd needs a provisioning file). Requests from anyone but iwd's unique name get
  AccessDenied. Re-registered when iwd comes back (NameOwnerChanged).
- **Every action is async** (no blocking calls on the GUI thread) and ends by iwd's answer or a named deadline
  (connect 40 s, waiting for a password 90 s, others 10 s); errors come as `actionFailed(Error, path, name)`.
- **Test switches** (never set in the real launch): `OBLIO_NETWORK_BUS=<address>` puts it on a private bus (logged
  as a warning); `OBLIO_NETWORK_READONLY=1` refuses every action and scan (logged) and registers no agent: used to
  run a nested copy against the real iwd. tests/mock_iwd.py is a mock iwd + networkd for a private dbus-daemon;
  tst_connectivity refuses to run unless the class is on that bus (and kills the real bus addresses first). The
  mock needs `dbus` (dbus-daemon) and `python-gobject`; without them tst_connectivity skips (set
  OBLIO_CORE_REQUIRE_MOCK=1 to make that a failure).
- Facts (iwd 3.12): a wrong password answers Connect with `net.connman.iwd.Failed` (no own error name), so a
  Failed after our agent gave a password counts as WrongPassword; InvalidFormat = a malformed one (not 8-63
  characters); only one SignalLevelAgent per station: AlreadyExists right after a reload until the old connection
  is gone (retried 6 x 500 ms). The signal agent belongs to the Station object, which goes away when Wi-Fi powers
  off: Oblio registers it again when the Station comes back (the mock does the same; NOT TESTED on the real iwd).
- Enum values with the same name in two enums of one class (Connecting, NoDevice) clash in QML: Connectivity sets
  `RegisterEnumClassesUnscoped false`, so QML writes `Connectivity.Phase.Connecting`.

### Notification store and backlight on oblio-core (3.3, 3.4, tested)
`desktop/core/notifications/NotificationStore` (QML element) and `desktop/core/backlight/Backlight` (QML singleton);
services/Notifications.qml and services/Brightness.qml keep their names and API.
- **Only the store moved** (decided on PN's numbers): Notifications.qml keeps the server, cards, release policy, relinks
  and the history as a JS array; a NotificationModel would only replace a 100-entry ScriptModel diff while the bell's
  popup is open. The store: `load()` once (synchronous, the file is ~25 KB at the cap, over 4 MiB counts as broken),
  `save(items, readAt)` writes the newest snapshot at most once per 100 ms on the thread pool with QSaveFile.
- **File:** `{ version: 1, items, readAt }`. A file without `version` (before 3.3) loads as it is and gets the field at
  the next write; older shells ignore it. A broken file is renamed to `notifications.json.bak-YYYYMMDD-HHMMSS` (never
  over another) and the history starts empty; a newer version or an unreadable file is never written (`held`).
- **Reload:** Quickshell makes the new engine before it destroys the old one, so the new store asks the old one (same
  path, same process) to write what it still holds before it reads. A killed shell (SIGTERM runs no destructors) loses
  at most the last 100 ms of changes. QSaveFile leaves no temp file when killed (tested: 12 SIGKILLs mid-write, the
  file was always a whole old or new history, nothing else in the folder).
- **Backlight device:** by sysfs `type` (firmware > platform > raw), then a lit panel (the parent DRM connector
  `status` connected and `enabled`), then the name; devices with `max_brightness` 0 are skipped. Value = `brightness`
  (kept by the backlight core); `actual_brightness` asks the driver and differs on amdgpu (18504 vs 18611 here).
- **Events:** a libudev monitor (netlink group "udev", kernel-side filter subsystem backlight; libudev comes with
  systemd-libs): change -> read `brightness`, add/remove -> choose again. Nothing polls. Also read after each answered write.
- **Writes:** logind `Session.SetBrightness("backlight", device, raw)` on `/org/freedesktop/login1/session/auto`, async,
  one in flight and at most one per 16 ms, newest wins, a value equal to the last asked one isn't sent. `step()` starts
  from the last asked value while the kernel hasn't shown it yet, and always moves at least one raw level (a 0-7 ACPI
  device would get stuck on the curve otherwise).
- **Curve, one place:** percent = round(100 (raw/max)^(1/4)) (brightnessctl -e4), raw = max(1, round(max (p/100)^4)),
  1..100 %. Raw 1 shows as 6 % on a 65535 range (the old minimum, raw 2, showed 7 %).
- **Keys:** binds.lua sends `quickshell:oblio-brightness-up/-down` (hl.dsp.global); services/Brightness.qml has the
  GlobalShortcuts and is started with the shell (shell.qml) so they work without the widget. One call per press and
  per key repeat (tested in the nested session). No fallback while the shell is down: brightnessctl left setup's list.
- **Test switches** (never set in a session, logged): `OBLIO_BACKLIGHT_ROOT=<dir>` reads a fake class folder and
  watches its files (QFileSystemWatcher) instead of udev; `OBLIO_BACKLIGHT_BUS=<address>` sends the writes to that bus.
  tst_backlight runs an in-process mock logind on a private dbus-daemon (needs `dbus`; OBLIO_CORE_REQUIRE_MOCK=1 makes
  its absence a failure).
- NOT TESTED: the udev change event on real hardware (it needs a real brightness change, which the lane may not make;
  the kernel event itself was measured on 2026-12-03, MEASUREMENTS "Other measured facts"), SetBrightness against the
  real logind (same reason), a multi-backlight laptop (choice tested with data and a fake folder only).

## Decisions (made with the user)

1. Without the module: **no QML fallback** (AUDIT D3). The shell requires oblio-core; see above.
2. Files: **GIO** (what Files/Nautilus use: trash, mounts, MIME types, thumbnails all match).
3. **Built on each machine** by setup, not a prebuilt package: the module always matches the installed Qt and
   the shell's own version; cmake and ninja are the cost.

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
