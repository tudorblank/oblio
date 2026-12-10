# Oblio desktop audit and restructure plan

Audit of the whole desktop side (2026-12-03): the Quickshell shell, the Hyprland Lua config, setup and updates, the
greeter and the oblio-glass plugin, checked against docs/PRACTICES-C.md. It was read-only: nothing was changed while
auditing. The only live reads were `~/.config/hypr/settings.lua`, `settings.json`, `hyprctl -j plugin list`,
`/proc/mounts`, sysfs and a few timed read-only queries.

This file is the working plan for the restructure. Tick tasks off here as they land (`- [x]`), and add a line under
**Log** at the end of each phase. Items marked *(unverified)* get tested first (task 0.1) before anyone acts on them.

How to read it:
1. **Decisions**: what the user decided.
2. **Summary**: structure, the 20 findings that matter most, root causes, target architecture.
3. **Plan**: phases and tasks, with the lanes that can run in parallel.
4. **Coverage index**: every finding mapped to the task that fixes it.
5. **Findings by area**: the eight area reviews in full (about 300 items with file:line and fixes).

Finding IDs are `AREA-ID`: `ST` state services, `IO` I/O services, `DT` desktop icons, `BAR` bar and edges,
`DK` dock/notification views/search/wallpaper, `SET` settings UI and controls, `HY` Hyprland/setup/greeter/updates,
`GL` oblio-glass. Severity: `C` critical (bug, crash, data loss, leak, unsafe), `M` major (breaks a PRACTICES-C rule
at real cost), `m` minor. SET findings are numbered 1-33.

---

## 1. Decisions

| # | Question | Decision |
|---|---|---|
| D1 | Desktop launchers (`.desktop` files on the Desktop): when may a double-click run them? | **Option A:** executable **and** trusted (`metadata::trusted`, set by "Allow Launching"). Explained below. |
| D2 | SUPER+M (ends the session at once, no confirmation) | **Remove the bind completely.** Logout stays in the power menu. |
| D3 | What if oblio-core is missing or fails to build? | **No QML fallback.** The shell requires oblio-core. setup and `oblio-desktop --rebuild` build it; a failed build keeps the previous working build in place (atomic install) and stops with a clear error; after a good build the shell is restarted. |
| D4 | Sign the desktop update? | **Yes.** The desktop tarball gets a detached signature from the existing repo key (CI); `oblio-desktop` verifies it before extracting or running anything. |
| D5 | Restart the shell automatically when it crashes? | **No.** Restarting stays manual: a keybind restarts the shell by hand, and the `oblio-menu` submap must never trap the keyboard when the shell is gone. |

**D1 in plain words.** A `.desktop` file is a shortcut: it has a name, an icon and a command to run. Today the
desktop runs such a file on double-click whenever the file has the "executable" permission. Files that come out of an
archive (zip, tar) keep that permission. So a downloaded archive could drop a file that shows as "Invoice.pdf" with a
PDF icon, and double-clicking it would run whatever command is inside. GNOME's rule: the file must be executable
**and** carry a "trusted" mark (a GIO file attribute, `metadata::trusted`) that is only set when you click
"Allow Launching" yourself. Files from archives or downloads never have that mark, so they show their real file name and
a generic icon until you allow them.
- Option A (chosen, what GNOME does): executable + trusted mark.
- Option B (before): executable bit alone.

---

## 2. Summary

### 2.1 Structure today

```
Hyprland (Lua)      hyprland.lua -> 12 modules -> settings.lua (written by the shell)
                    windows.lua 566 lines: minimize/restore phases, focus, floating mode, desktop key hook
       |            shell -> Lua: generated Lua code in 7 places  ·  Lua -> shell: lines appended to $XDG_RUNTIME_DIR/oblio-fx
oblio-glass (C++)   13,213 lines, a fork of hyprglass; Oblio uses about a quarter of it
Quickshell shell    services/ (21 singletons) -> bar/ edges/ dock/ desktop/ settings/ controls/ notifications/ search/ wallpaper/
setup / greeter     desktop/setup 309 lines, greeter 946 lines, oblio-desktop / oblio-update
```

| Area | Lines | `var` props | Functions (typed) | Processes / polling |
|---|---|---|---|---|
| State services + apply-theme | 1,400 + 131 | 39 | 98 (3) | apply-theme about 50 processes per run |
| I/O services | 840 | 20 | 68 (0) | network: 3 processes every 6 s, forever; brightness 1 Hz |
| Desktop icons | 1,801 | 39 | 87 (1) | 4 or more processes per folder change; 9 Process objects, 11 execDetached |
| Bar + edges | 2,179 | 44 | 20 (0) | 6 widgets talk to the system directly |
| Dock, toasts, search, wallpaper | 1,586 | 32 | 35 (0) | previews capture at 30 fps, minimized windows too |
| Settings + controls | 4,618 | 41 | 51 (5) | 2 `fc-list` runs in the Appearance page |
| Hyprland config / setup / greeter | 1,103 / 309 / 946 | | | 3 `io.popen` per config load |

Shell-wide: 0 files with `pragma ComponentBehavior: Bound`; about 215 `var` properties; about 9 of roughly 360
functions typed (only the IPC ones, which Quickshell requires); qmllint cannot resolve `qs.*`, so there is no lint gate.

### 2.2 The findings that matter most

**Security**
1. Wi-Fi passphrase in the iwctl argument list, readable by every account through `/proc` (no `hidepid`). IO-C1, BAR-C2.
2. Untrusted text (window titles, track names, SSIDs, device names, notification titles) shown with automatic rich
   text, so `<img src=...>` could make the shell fetch a remote image *(unverified)*. Notification bodies are StyledText
   with `<img>` unfiltered. BAR-C3, DK-M1, IO-m8.
3. Desktop launchers run on double-click when executable (D1: will need the trusted mark too). DT-C5.
4. Parsed `gio info` text could add fake desktop entries outside the Desktop folder *(unverified)*; `trash()` has no
   folder check; an empty folder makes erase's guard accept `/`. DT-C1, DT-C3.
5. windows.lua state is loaded with `dofile`, written non-atomically, and falls back to world-writable `/tmp`. HY-M3.

**Data loss**
6. A corrupt `settings.json` is overwritten with defaults; a save pending at reload is lost. ST-C3, ST-C4.
7. An incomplete desktop listing deletes saved icon positions; a corrupt `desktop.json` is replaced silently; changing
   the Desktop folder loses positions. DT-C2, DT-C8, DT-M10.
8. A reload during a copy or move leaves a half-written file under its final name; the launcher name is written in
   place. DT-C6, DT-C7.
9. Notification history may lose entries in a burst *(unverified)*. IO-C3.

**Wrong behaviour**
10. The windows.lua channel counter goes backwards after a Hyprland reload, and the shell drops messages (animations
    skipped, the desktop keeps the keyboard). ST-C2, DT-C4, HY-M1.
11. The live `settings.lua` has stale blur rules; after any reload Hyprland's blur draws under oblio-glass. ST-C1.
12. Bar widgets are created before they get their options (Media "hide when idle" shows, then slides shut). BAR-C1.
13. Esc in any `TextBox` disconnects it from its value for good. SET-1.
14. Greeter: Esc breaks the password field; a later attempt can send an empty password (counts toward faillock). HY-M16.
15. Renaming a file outside the shell moves its desktop icon; "Open with" can list another file's apps; a bad URI
    aborts paste or drop. DT-C9, DT-C11, DT-C12.
16. The display confirm-or-revert dies with the shell. IO-M4.
17. Leaks and repeats: notifications never released under Do Not Disturb or past the 100-entry cap; battery alerts
    repeat on every reload and around the threshold. IO-C2, IO-M13.

**Session and compositor**
18. SUPER+M logs out instantly (D2: removed). HY-C2.
19. Show desktop can minimize a hidden (swallowed) window and restoring it resizes it unguarded: the class of resize
    behind the 2026-12-02 abort *(unverified that it reaches the abort)*. HY-C1.
20. oblio-glass: a throw inside the render pass, unchecked casts, a framebuffer redirect with no guaranteed restore,
    a rebuild stamp that ignores Hyprland's libraries, live-loading into an older running Hyprland, a never-unloadable
    helper library and an unused Wayland global. GL-C1..C5.

### 2.3 Root causes

1. **Hyprland gets code, not data.** Lua is generated in 7 places with 4 escaping methods; every dispatch is
   fire-and-forget, so a bad value fails silently.
2. **The windows.lua channel has no version**: the counter goes backwards, rotation loses lines, the shell re-reads the
   whole file per message.
3. **Settings has no schema and two jobs**: a flat, stringly store with no validation, version or corrupt-file policy;
   nested maps copied whole on every slider tick; writing Hyprland config inside it makes 4 dependency cycles.
4. **Helper processes and polling** where events exist: network and brightness poll forever, apply-theme costs about
   50 processes per run, the desktop re-reads the whole folder on any change, each menu key starts a process, each
   config load starts 3, the shell notifies itself through `notify-send`.
5. **Services get bypassed**: six widgets call PipeWire, MPRIS, Bluetooth, UPower, Hyprland and systemctl directly;
   launching happens in 5 places, 2 ways; the app-id rule exists 3 ways; "desktop has the keyboard" has 3 owners;
   brightness has 2 writers.
6. **JavaScript every frame**: glass shapes serialized and dispatched per frame, the toast countdown, the genie, bar
   placement during animations, hidden panels still rendering.
7. **Built before needed**: the Settings window from startup, 2N+1 color pickers, a hidden Surface + glass shape per bar
   slot, a glass decoration on every window.
8. **The same thing written many times**: drafts, pickers, URL/path helpers, XDG lookups, "poll while shown", chips and
   rows, drag-and-drop, border colours, terminal and file-manager names.
9. **Not reload-safe**: stale settings.lua, lost pending saves, notifications dropped, alerts repeated, the display
   revert lost, desktop processes orphaned, Styles forgets which rules it sent.
10. **oblio-glass carries about 8,000 unused lines**, including a hook on Hyprland's busiest render function, a socket
    event every frame while a window is dragged, and 143 config keys of which Oblio sets 4.

### 2.4 Target architecture (the frontend/backend split)

```
Hyprland Lua (stays Lua; synchronous, owns windows)
  lib/ (paths, shell quoting, constants, guarded geometry), channel.lua (epoch + seq), state.lua (atomic, empty env)
  windows/ fx · mode · focus · api (one validated oblio.call entry)
  apply.lua: applies settings/styles/monitors DATA; display_try/keep/revert with a deadline

oblio-core (C++, module Oblio.Core, public Qt API only, built by setup like glass, required: D3)
  Files:   DesktopFolder (model, GIO, rename-aware) · FileOps (jobs, progress, atomic, the one freeName)
           Launch (open/launch/openWith/appsFor; the one trust check) · FileClipboard · Thumbnails · UserDirs/Paths
  System:  NetworkService + iwd agent + NetworkModel · Backlight (udev events, logind writes)
           NotificationModel + store · ThemeExporter/GreeterSync (GIO GSettings, no processes)
  Shell:   SettingsStore (schema, validation, migration, QSaveFile) · HyprConfig + Hypr request client
           WindowFx channel reader · GlassShape item (native per-frame geometry) · FontList · ImageFolderModel

QML services  thin wrappers, same names; new: Hypr, HyprConfig, Audio, Media, Session, Workspaces, DockApps,
              Picker, Draft, Paths, SettingsPages, Notifications.post()

QML views     controls/ = primitives only (Theme/Icons) · surfaces/ = Overlay/Card/GlassShape/Popover/ColorPicker/Avatar
              settings/kit + pages (most generated from the schema) · bar/parts + bar/popups · desktop split
              (Layout, Selection, Grid.js) · dock (PreviewController, DockItem with signals)

oblio-glass   slimmed to about 3,000-4,000 lines: layers by shape, windows by tag, one flat style, one program
```

---

## 3. Plan

### 3.1 Rules for every task

- **Every change lands on the machine and in the repo** (AGENTS.md): sync with
  `PATH=~/oblio/.local-dev/nosudo:$PATH desktop/setup`, then `hyprctl configerrors` and a screenshot. Greeter and
  system files need sudo: list them for the user.
- **Never cut the user off**: no session restarts, no network changes; nested Hyprland only through the host
  (`hyprctl dispatch 'hl.dsp.exec_cmd(...)'`); never `pkill -x qs`; never click guessed coordinates in the network popup.
- **Test, don't assume**: each task names its test. Shell changes: nested harness first, then live. Back up
  `settings.json` before UI tests and diff it after.
- **Measure** anything done for performance: before and after, same scenario (task 0.2).
- **Reload safety**: anything that touches lifecycle passes the N-reload test (fds, threads, child processes, RSS flat;
  no duplicate alerts or notifications).
- **Conventions**: from Phase 2 on, new and touched code follows docs/CONVENTIONS.md (task 2.1). Until it exists,
  follow PRACTICES-C.
- **Commits** only when the user asks, one plain line, the user's name only (AGENTS.md hard rule).
- **Parallel work**: lanes inside a phase own disjoint files and can run at the same time. A task that needs a file
  owned by another lane waits or is handed over. Each lane ends with its own sync + test; the phase ends with one joint
  sync, configerrors, screenshot, the reload test and a **Log** line here.

### Phase 0: verify and measure (no behaviour changes)

- [x] **0.1 Verify the unverified.** Results in 0.4. Nested harness or a scratch copy; nothing on the live session that could cut the
  user off. Each result goes into the finding (confirmed / not reproducible) before Phase 1 acts on it.
  - Desktop: `gio info` prints `standard::display-name` raw with a newline name (DT-C1); restart race reachable (DT-C3);
    what Quickshell's Process does to its child on destruction (DT-C6, IO tail note); GLib "changed" rate during a
    download (DT-M1); QClipboard works from the layer surface (DT 4.1 FileClipboard).
  - Notifications: burst of 20 `notify-send` keeps all entries (IO-C3); unit of `expireTimeout` with `-t 10000`
    (IO-M9, DK-M18); `notify-send -p` then `-r ID` updates text and countdown (IO-M10, DK-M17).
  - Text: a window title `<img src="http://127.0.0.1:9/x">` makes a connection (BAR-C3, DK-M1).
  - Settings: JsonAdapter path on a parse error (ST-C3); FileView `fileChanged` on own writes (ST uncertain list);
    lost second nested-var assignment with a fast slider drag (ST-M9, SET-2); startup flash of default styles (ST-M12);
    unchanged gsettings writes restyle GTK apps (ST-M3); hidden Swatches/PartPage warnings (SET-4, SET-5); closed
    Dropdowns create delegates (SET-17); QtQuick.Controls load cost (SET-25).
  - Hyprland: swallowed window + show desktop + restore in `.local-dev/swallow-crash` (HY-C1); keyboard after arrow
    focus / ALT+Tab / workspace switch while the desktop holds the keys (HY-M9); `latest()` with id -1 (HY minor);
    a Lua event for window geometry exists (ST-M11, BAR-M11); a Lua bind can trigger a Quickshell GlobalShortcut
    (ST-M13); greetd restart loop when qs fails (HY-M21).
  - Brightness: the backlight class emits a uevent / `sysfs_notify` on change (IO-M2).
  - Displays: re-enabling a disabled headless output writes `0x0` (IO-m19).
  - Battery: FullyCharged at 100 % fires the "Charged" alert (IO-m4).
  - Dock: preview re-attach loop on a slow first frame (DK-M3); toasts jump monitors (DK-m10); wallpaper double
    overdraw after a fade (DK-m16).
  - Glass: post element simplified while pre element drew (GL-C3); Hyprland refuses a mismatched plugin API hash (GL-C4);
    `og.*` errors raise the red banner (GL-M14); GL context current at plugin exit (GL minor).
- [x] **0.2 Baseline measurements** (also OBLIO-CORE step 0). A script in `.local-dev/measure/` that records, per
  scenario: qs and Hyprland CPU, RSS/PSS, fds, threads, child processes started per minute, wakeups, and frame times
  (`QSG_RENDER_TIMING`) where relevant. Scenarios: idle 10 min with the default bar; network popup open; desktop folder
  with 300 files + a download in progress; select-all on the desktop; StyleCard slider drag; Settings open/scroll;
  3 toasts counting down; minimize/restore; 2 and 8 preview tiles; Search typing; N=20 shell reloads; one
  `hyprctl reload`. Store results in `docs/MEASUREMENTS.md` (public; numbers only). Scripts: `.local-dev/measure/`
  (local) and `.local-dev/phase0-lab/` (nested scenarios). All scenarios measured; headlines in 0.4.
- [x] **0.3 Tooling gate.** Built as `tools/lint/run` (see tools/lint/README.md); baseline 488 warnings in
  `tools/lint/baseline.json`; `--check` fails when a category goes up. Original wording: qmllint that resolves `qs.*` (a generated import map/qmldir for the shell folders plus a
  `.qmllint.ini`), shellcheck for setup/scripts/oblio-*, luacheck or `luac -p` for the Lua config (check what is
  installed), compiler warnings for glass. One script `.local-dev/lint.sh` that runs them all and prints a count per
  category; the count only goes down from here. (ST-m13, IO-m23, DK-m20.)

- [x] **0.4 Results of 0.1 and what they change.** Source checked at the pinned versions (Quickshell v0.3.2, Hyprland
  v0.57.2, Qt 6.12.0); behaviour checked in the nested session. Scripts and evidence: `.local-dev/phase0-lab/`,
  `.local-dev/phase0-lab.md` (local).

  | Finding | Verdict | What it changes |
  |---|---|---|
  | BAR-C3, DK-M1 rich text | **Confirmed.** A window title `<img src=http://...>` made both the bar title and a dock preview tile fetch the URL; titles render bold. Qt's AutoText detects `img` and fetches remote images through Quickshell's network access. | 1B.8 stays first in 1B. |
  | ST-C3 corrupt settings | **Confirmed.** A parse error fires `loaded` (not `loadFailed`), the adapter keeps defaults, settings.lua is rewritten with defaults at once, the first `set()` overwrites the user's file. | 1B.2: read the file text and parse it ourselves, so a parse error is seen. |
  | ST-M9, SET-2 lost writes | **Confirmed by source** (not reproduced by script). While a FileView write is in flight, a new adapter write waits for it and then reloads the OLDER bytes into the adapter without `adapterUpdated`; the newer value is reverted in memory and may never be saved. Affects every JsonAdapter property, not only `var`. | Moved up into Phase 1: 1B.2 and 1D.3 stop using JsonAdapter for state that changes; the owner keeps a plain property and writes with `FileView.setText`. |
  | IO-C3 notification history | **Confirmed.** 20 notifications at once kept 12; bursts 40 ms apart lost up to 3. Two causes: own writes come back as `fileChanged` (confirmed) and the adapter revert above. | 1D.3: plain property + `setText`, no watch, no JsonAdapter. |
  | ST own-write reloads | **Confirmed.** Every settings save fires `fileChanged`, then `loaded`, which re-runs `writeHypr()` and the full hl.config dispatch. | Fixed by 1B.1 (one binding) + 1B.2 (no reload on own writes). |
  | IO-M9 timeout unit | **Not a bug.** `expireTimeout` is in ms (Quickshell's doc comment is wrong); a 10 s toast stayed 10 s. | Dropped. |
  | IO-M10, DK-M17 replaced notification | **Confirmed.** Quickshell updates the object in place and does not re-emit `notification`; toast and history keep the first text and the countdown is not restarted. | 1D.5: follow the tracked object's change signals (summary, body, image, actions, timeout), update the entry and restart the countdown. |
  | IO-M11 keepOnReload | **Confirmed by source.** `false` expires every tracked notification on reload; `true` re-emits them with `lastGeneration = true`. | 1D.4 must skip `lastGeneration` ones when adding to history (else duplicates). |
  | DT-C1 crafted names | **Not reproduced.** gio escapes the newline in every field it prints; no fake entry. | 1C.2 kept as a cheap guard (folder check on trash/transfer), no longer critical. |
  | DT-C3 restart race | **Confirmed.** Turning the desktop off mid-listing brings 1201 icons back; switching folder shows the old folder's icons for about 0.5 s; switching to "no folder" mid-listing leaves the old icons forever. `cd ""` fails in sh, so the home folder is not listed. | 1C.3 as planned. |
  | DT-C6 processes on reload | **Confirmed, partly.** A destroyed Process SIGKILLs only its direct child; grandchildren (the `cp` under `sh`) are orphaned and finish; queued transfers are dropped silently. On SIGTERM qs runs no destructors and every child survives. | 1C.10 wraps every long or multi-step child with `setpriv --pdeathsig` and no `sh` parent where possible; FileOps (3.1) owns the real fix. |
  | DT-M1 re-listing | **Confirmed.** A growing file gives about 1.3 `changed` events/s; each costs a full listing (4-5 processes). | 3.1 as planned. |
  | Clipboard from the desktop layer | Writing works always; **reading only while the layer holds the keyboard.** | FileClipboard (3.1): paste reads only after the desktop has the keys (it does, on right-click and Ctrl+V); keep a wl-paste fallback. |
  | ST-M12 startup flash | **Not reproduced** (3 restarts, 60 frames). | 2.4 keeps `Settings.loaded` as cheap ordering, no urgency. |
  | SET-4, SET-5 warnings | **Not reproduced.** | Cheap guards only. |
  | SET-17 closed Dropdowns | **Confirmed, small:** one delegate per closed Dropdown. | 5.5, low priority. |
  | HY-C1 swallowed window resize | **Not reproduced** (6 runs, nested survived). `toggle_desktop` does minimize the hidden parent. **New bug:** restoring a floating swallowed parent shows it while its child still runs (a tiled one stays hidden). | 1A.1 kept (the guard is the AGENTS.md rule) and extended: show desktop skips hidden windows, restore never reveals a swallowed parent. |
  | HY-M9 keys after keyboard focus changes | **Confirmed.** After a desktop click, SUPER+arrow, ALT+Tab, SUPER+2 and a focus dispatch change the active window but typed keys don't reach it. | 1A.8 is now a confirmed bug fix. |
  | ST-C2 channel after reload | **Confirmed.** Unsaved `keys` lines left the state at seq 92 with the channel at 94; after the reload Lua reused 93-94 and the shell skipped the next minimize's `leave` and `drop`. | 1A.3 as planned. |
  | ST-M13 menu keys | **A Lua bind can trigger a Quickshell GlobalShortcut** (`hl.dsp.global("quickshell:NAME")`, press and release from a bind). | 2.3: menu keys use GlobalShortcut instead of new channel verbs; no process, no channel change. |
  | ST-M6 status queries | **Feasible:** Quickshell.Io `Socket` on `Hyprland.requestSocketPath`, one connection per request (about 5 ms). | 2.2: `Hypr.request()` over Socket; also reads dispatch replies, so Lua errors surface. |
  | ST-M11, BAR-M11 geometry event | **None** in Hyprland 0.57 Lua or its event bus. A plugin can add a Lua event. | Open: keep Space's polling scoped (only while a smart panel is shown) in 5.1, or have oblio-glass emit a narrow geometry event; decide in Phase 4 (GL-M2 deletes today's always-on version either way). |
  | IO-M2 backlight events | **Confirmed.** Each change gives a kernel `change` uevent and wakes `poll(POLLPRI)` on `actual_brightness`. | 3.4 can be fully event-driven. |
  | IO-m19 disabled monitor mode | **Not reproduced** on a headless output (keeps 1280x720@60). Real outputs untested. | 2.3 keeps a guard for 0x0. |
  | DK-m10 toasts follow focus | **Confirmed:** a visible toast moved monitors within 1 s. | 5.3 as planned. |
  | GL-C4 version check | **Confirmed.** Hyprland only checks the API version string ("0.2"); the commit hash is the plugin's job; symbols are resolved lazily, so a mismatch can crash on first call. | 1F.4 as planned, now critical. |
  | GL-C3 framebuffer redirect | **Not reachable** through pass simplification (both elements share one box; the later one is dropped first). Remaining risk is an exception between them. | 1F.3 reduced to a cheap restore check; 1F.1 covers the real risk. |
  | GL-M14 errors and the banner | **No banner** from live calls: errors from a dispatch come back as the reply text; from timers or events a 5 s notification. | 4.5: read replies through `Hypr.request()`. |
  | DK-M3 preview re-attach loop | **Not reproduced** (nested): each tile re-attaches once, picture about 25 ms later. A slow dGPU first frame can't be made nested. | 5.2 keeps a re-attach backoff, low priority. |
  | DK-m16 wallpaper double draw | **Confirmed:** after a fade both Images stay at opacity 1 with the same source (2 textures held, 2 nodes drawn). | 5.4 as planned. |
  | DK-M2 previews off-screen | **Confirmed:** at 8 tiles tile 7 is cut and tile 8 is off-screen. | 5.2 as planned. |
  | DK-M6 toast countdown | **Confirmed:** 3 toasts take qs from 0 to 14 % and Hyprland from 0 to 7 % (nested), 60 fps for the whole timeout. | 5.3; a candidate to pull into Phase 1 if cheap. |
  | DK-M15 previews | **Confirmed:** the open card redraws at 60 fps with nothing changing; qs about 15 % at any tile count. | 5.2 as planned. |
  | DT-M1 at scale | **Confirmed:** a 20 s download on a 300-item Desktop: 26 full re-listings, 172 child processes per minute, qs 5.3 %. | 3.1 as planned. |
  | SET-16 Settings window | First open +34 MiB, about 22 MiB kept after closing; later opens +12-15 MiB and given back. First open 74 ms. | 5.5 lazy-loading: measure RSS after. |
  | ST-M9, SET-2 real drag | **Not reproduced** with a 125 Hz pointer drag: shown value = saved value. The source-level race (above) still stands. | No change. |
  | HY-M5 env.lua | **Confirmed:** the 3 `io.popen` calls block the compositor about 8 ms per config load (80 ms cold). | 2.7 as planned. |
  | Network polling (IO-M1) | 3 commands per 6 s closed (30/min), 72/min with the popup open; qs 0.1-0.2 %. | 3.2 as planned. |

  Headline numbers (full tables in docs/MEASUREMENTS.md; nested numbers are relative): live idle qs 0.14 % CPU,
  Hyprland 0.23 %; startup to first frame about 440 ms; select-all on 302 icons 27-31 ms of main-thread work; slider
  drag about 61 fps with qs at 25 %; Settings scroll 60 fps with qs at 15 %; minimize motion starts after 62-92 ms
  and is done at about 290 ms; Search typing about 8 % qs.

  New findings from Phase 0:
  - **Q-1** Quickshell leaks one file descriptor per shell reload (`/run/user/$UID/quickshell/vfs/<id>/tooling.lock`) and about
    1 MB of RSS. A nested shell with the same shell id shares the host's vfs folder. Upstream bug; note it and test
    whether a different `ShellId` for test copies avoids the sharing.
  - **Q-2** Most of qs's memory sits in zram swap (226 MiB swapped against 70 MiB resident at idle): RSS alone is
    misleading. Measurements report RSS, PSS and swap.
  - **Q-4** Styles' 40 ms apply timer is restarted by every change: a fast slider drag sends ONE Hyprland dispatch,
    after the pointer stops (a slow drag sends 15), so window rules don't follow the drag. Same starvation as the
    old Glass `Timer.restart()` lag. Fix with once-per-frame coalescing (`Qt.callLater`) or a max-wait: 1B.9.
  - **Q-5** With 302 Desktop items the desktop freezes about 423 ms while it builds the icons after the listing
    arrives (startup and folder changes). 3.1 + 5.6 (incremental rows, minimal delegates); measure after.
  - **Q-3** `hyprctl configerrors` is emptied by every Lua dispatch (an eval clears the error list), and the shell
    dispatches constantly, so an empty result proves nothing. The screenshot is the real check (AGENTS.md updated).

### Phase 1: safety pass (small, targeted fixes; no restructure)

Six lanes, disjoint files. Phase 1 fixes behaviour only; structure waits for Phase 2.

**1A · Hyprland Lua** (owns `desktop/config/hypr/**` and `services/Windows.qml`)
- [x] 1A.1 Guarded geometry: one helper refusing hidden/unmapped windows (leaves the work pending), used by
  `float_window`, `tile_window` and `restore`; `toggle_desktop` skips hidden windows; restore never reveals a swallowed (hidden)
  parent. Test: `.local-dev/swallow-crash/desktop.sh` tiled/floating/floatws, restore/childquits. (HY-C1 + 0.4 new bug)
- [x] 1A.2 Remove SUPER+M (D2). (HY-C2)
- [x] 1A.3 Channel epoch: each Lua state writes an epoch header (random per state) and every line carries it; seq is
  persisted inside `shell()`; Windows.qml resets `last` when the epoch changes or the file shrinks. Test: open N
  windows, `hyprctl reload`, minimize: the genie runs and the keys come back. (ST-C2, DT-C4, HY-M1)
- [x] 1A.4 State file: write temp + `os.rename`; load with `loadfile(STATE, "t", {})`; no `/tmp` fallback (feature
  off + log without `XDG_RUNTIME_DIR`); store `HYPRLAND_INSTANCE_SIGNATURE` and drop state from another instance;
  prune to existing windows on `hyprland.start`. (HY-M3, HY-M4)
- [x] 1A.5 settings.lua failure is reported (`hl.notification` + log) instead of swallowed. (HY-M6)
- [x] 1A.6 `quietly()` and `toggle_desktop`'s `together` restore their globals on error (pcall); `get_config` results
  checked; same in `zoom()`. (HY-M17)
- [x] 1A.7 Window rules: anchored class lists for calculators and dialogs. Test: LibreOffice Calc opens tiled.
  (HY-M10)
- [x] 1A.8 (confirmed in 0.4) Send `keys` from the `window.active` handler while the desktop holds them; merge
  the two `window.active` handlers. (HY-M9)
- [x] 1A.9 `desktop_keys` out of the save wrapper. (DT-M22)
- [x] 1A.10 D5: a bind that restarts the shell by hand, and an always-available way out of the `oblio-menu` submap
  when the shell is gone. (HY-M15)

**1B · Shell state, controls, text** (owns `services/{Settings,Styles,BarWidgets,SystemTheme}.qml`, `scripts/apply-theme`,
`controls/**`, `bar/**`, `edges/**`, `dock/**`, `notifications/NotificationCard.qml`, `search/**`)
- [x] 1B.1 settings.lua as one binding: the live apply and the file writer read the same text; written when the text
  changes; re-applied on `configreloaded`. Test: Default = glass, `hyprctl reload`, no `blur = true` for shell layers
  in the file, no Hyprland blur under glass. (ST-C1)
- [x] 1B.2 Settings store without JsonAdapter (0.4): Settings keeps a plain property, parses the file text itself and
  writes with `FileView.setText`; no reload on its own writes. Corrupt settings: a file that exists but does not parse is copied to `settings.json.bad-DATE`, the shell runs
  on defaults without writing, the log says so. Pending save flushed in `Component.onDestruction`. Test: corrupt copy
  in the nested harness; change + immediate reload keeps the change. (ST-C3, ST-C4)
- [x] 1B.3 apply-theme: `gs_get` cannot abort the script; compare before every `gsettings set`. (ST-M4, part of ST-M3)
- [x] 1B.4 `removeIsland` with an unknown uid does nothing; removing an island clears the editor's selection. (ST-m4, SET-31)
- [x] 1B.5 "Desktop has the keys": Windows.qml owns it (sent false on start); Desktop only reports. Coordinate with 1A
  (Windows.qml) and 1C (Desktop.qml). (ST-M14, DT-M6)
- [x] 1B.6 TextBox keeps its binding after Esc; Glyph `scale` renamed `inkScale`; PartPage page binding guarded;
  hidden Swatches don't get "theme" as a colour (cheap guards; SET-4/5 not reproduced). (SET-1, SET-3, SET-4, SET-5)
- [x] 1B.7 Bar widgets are created with `bar`, `entry` and `inScattered` set (`setSource(url, props)` or
  `createObject`), declared `required`. Test: Media with hideIdle + a paused player stays hidden at start. (BAR-C1)
- [x] 1B.8 Plain text for every outside string (`textFormat: Text.PlainText`): IconValue, PopupSlider, ListRow,
  PopupHeader, MenuEntry, bar widgets, DockPreviews, DockItem label, NotificationCard summary. Notification body:
  StyledText kept, `<img>` stripped, links limited to http(s)/mailto. Test: the 0.1 title probe makes no connection.
  (BAR-C3, DK-M1, IO-m8)
- [x] 1B.9 Style and bar sliders commit on release (preview locally while dragging) so one drag is one save; live
  Hyprland apply coalesced once per frame instead of a restarted timer. (ST-M2 short term, SET-2 short term, SET-8
  short term, Q-4)
- [x] 1B.10 Dock stays shown while a flight runs, so windows fly into the icon, not off-screen. (DK-m1)

**1C · Desktop icons** (owns `services/Desktop.qml`, `desktop/**`)
- [x] 1C.1 Listing: `#listed` printed after gio, gio's status checked; prune only after a complete, successful
  listing. (DT-C2)
- [x] 1C.2 Entries whose decoded parent is not the folder are dropped; `trash` and `transfer` sources get the folder
  check `erase` has. (DT-C1)
- [x] 1C.3 A generation number checked in every completion; `restart()` stops `look`; nothing is read or erased while
  the folder is empty. (DT-C3)
- [x] 1C.4 Launcher trust per D1 (exec + `metadata::trusted`, set by "Allow Launching"); untrusted
  launchers show the real file name and a generic icon; `launch()` checks trust too. (DT-C5)
- [x] 1C.5 Launcher name written to a temp file and renamed over, mode kept. (DT-C7)
- [x] 1C.6 Corrupt `desktop.json`: `.bak` + log, no save until the user changes something; positions keyed per folder,
  only the current folder's entries pruned. (DT-C8, DT-M10)
- [x] 1C.7 Carry onto a vanished folder cleans up (`info[over]?.isDir`). (DT-C10)
- [x] 1C.8 "Open with": request token, stale results ignored. (DT-C11)
- [x] 1C.9 One guarded URI decoder; the cut clipboard is cleared only after the move succeeded; `clip.at` not
  overwritten mid-paste. (DT-C12)
- [x] 1C.10 Long-running children wrapped with `setpriv --pdeathsig` (reader, thumbnailer, mover) until FileOps
  replaces them. (DT-M12, interim for DT-C6)
- [x] 1C.11 Names layer `layer.enabled` only when the screen has icons. (DT-M21)

**1D · I/O services** (owns `services/{Network,Notifications,Battery,Brightness,User,Displays}.qml`)
- [x] 1D.1 Wi-Fi passphrase: clear `action.command` as soon as the process exits (the real fix is the iwd agent,
  3.2, first in Phase 3). Note: `hidepid` on `/proc` is not a fix (it breaks logind/polkit setups). (IO-C1 interim)
- [x] 1D.2 Notification release: expire entries that are never shown (DND, transient) and dismiss what falls off the
  history cap; `expire()` on timeout, `dismiss()` only on a user close. (IO-C2, IO-M8)
- [x] 1D.3 History without JsonAdapter (0.4): a plain property written with `FileView.setText`, no `watchChanges`.
  Test: 20 notify-send at once keep 20 entries. (IO-C3)
- [x] 1D.4 `keepOnReload: true`; re-emitted ones (`lastGeneration`) are re-tracked and re-linked to their history entry,
  never added again. (IO-M11)
- [x] 1D.5 Replaced notifications: follow the tracked object's change signals, update the entry, restart the
  countdown. Test: `notify-send -p` then `-r ID`. (IO-M10, DK-M17; IO-M9/DK-M18 not a bug)
- [x] 1D.6 Battery alerts: hysteresis (re-arm after 3 % past the threshold or a state change), "already alerted for
  this discharge" kept across reloads, thresholds read on release; duration rounding; FullyCharged per 0.1.
  (IO-M13, IO-m3, IO-m4)
- [x] 1D.7 Displays: select by monitor key; the draft is discarded when the selected key changes. (IO-M5)

**1E · Greeter** (owns `desktop/greeter/**`; installing needs the user's sudo)
- [x] 1E.1 Esc clears `ui.greeter.password`, never the field over its binding. Test: scratch copy with `timeout 7 qs -p`.
  (HY-M16)
- [x] 1E.2 Reboot/poweroff ask once more. (HY minor)

**1F · oblio-glass** (owns `desktop/glass/**`, the glass block of setup with 1G)
- [x] 1F.1 No exceptions in the render path: shader lookup returns optional, compile failure marks glass off. (GL-C1)
- [x] 1F.2 One `fbId()` helper returning optional, used everywhere. (GL-C2)
- [x] 1F.3 A cheap check restores any outstanding redirect at the end of the frame (simplification can't split the
  pair: 0.4). (GL-C3)
- [x] 1F.4 Stamp includes hyprland, aquamarine, hyprutils, hyprlang, hyprgraphics, hyprcursor; exact version match
  at load; setup live-loads only when `hyprctl version` equals the installed package. (GL-C4)
- [x] 1F.5 Geometry events off (one config line) until Phase 4 deletes the feature. (GL-M2 interim)

**1G · setup and dependencies** (owns `desktop/setup`, `base/packages/oblio-settings/oblio-*`)
- [x] 1G.1 One Hyprland reload per setup run: modules before `hyprland.lua`, autoreload off while copying, one
  `hyprctl reload` at the end. (HY-M11)
- [x] 1G.2 Declared dependencies: libnotify; btop or drop its bind; browser through the default handler. (HY-M14)

### Phase 2: foundations (structure and shared pieces; no C++ yet)

Lanes: **2A** Hyprland side (2.2 Lua half, 2.3 Lua half, 2.7, 2.8), **2B** shell services (2.2 QML half, 2.3 QML
half, 2.4, 2.6), **2C** views sweep (2.5), **2D** docs (2.1). 2.1 goes first; 2.2-2.4 agree on the channel and data
formats before splitting.

- [x] **2.1 docs/CONVENTIONS.md**: the rules every change follows, merged from the area reviews' section 5: file
  header contract; Bound/required/typed; no system I/O in views; Theme tokens only; plain text for outside strings;
  lazy popups; one service per external system with typed calls, enums and an error signal; polling only while shown
  through one demand mechanism; processes as argument lists with exit status checked; reload test. Checklists: add a bar
  widget, an edge panel, a settings page, an I/O service, a desktop feature, a Hyprland module, a keybind, a window
  rule, a setup step.
- [x] **2.2 Hypr adapter, data not code.**
  - Lua: `lib/oblio.lua` (paths once, `shq()`, constants: `special:minimized`, tags, channel), `apply.lua` with
    `oblio.apply_settings(t)`, `apply_styles(t)`, `apply_monitors(t)`; settings.lua becomes `return { ... }`, loaded
    with `loadfile(..., "t", {})`, errors reported.
  - QML: `services/Hypr.qml` is the only place Lua literals are encoded and dispatched; `services/HyprConfig.qml`
    composes settings/styles/monitors data, writes settings.lua, applies live, re-applies on `configreloaded`.
    Settings becomes a store only, which removes the 4 cycles. Menus, Displays, Glass, Workspaces, Styles use Hypr.
  - One owner of Hyprland defaults (the modules keep only what Settings doesn't manage); window border colours as
    Theme tokens used by Settings and Genie.
  - `Hypr.request(cmd)` over Quickshell.Io Socket on `Hyprland.requestSocketPath` (0.4): status queries without a
    process, and dispatch replies read so Lua errors surface.
  - (ST-M1, ST-M10, ST-m1, ST-m5, ST-m8, ST-m14, IO-M6, IO-m18, HY-M18, HY-M19, DK-M13, ST-M6)
- [x] **2.3 Channel v1 and Lua-owned deadlines.**
  - Spec in one place (the windows.lua header + Windows.qml header): `oblio1 EPOCH SEQ VERB args`, fixed arity,
    address pattern, unknown verbs logged; rotation writes a new epoch header; the shell reads from an offset.
  - Shell -> Lua: one `oblio.call(1, "verb", ...)` entry with validation, then save.
  - Menu keys use Quickshell GlobalShortcut triggered by `hl.dsp.global("quickshell:NAME")` binds (0.4) instead of
    `qs ipc` per keybind; one IPC surface in Menus (Search's own handler goes).
  - Genie: `ready` on the next `frameSwapped`; Lua sends the deadline with `leave`/`arrive`; Genie drops on its own past
    deadline + HOLD.
  - Display try/keep/revert moves into Lua (`oblio.display_try/keep/revert` with a deadline); the shell only shows the
    countdown; `reset()` goes through the same confirm; no implicit keep; `secondsLeft` int.
  - (ST-M5, ST-M13, ST-m10, HY-M2, HY-M8, DK-M4, DK-M5, DK-m15, IO-M4, IO-m14, IO-m15, IO-m17)
- [x] **2.4 Settings schema.** One schema (key -> type, default, range/step/unit or choices, label, about,
  visibleWhen/enabledWhen) used for defaults, validation on load and IPC, migrations (a `version` key) and generated
  rows. Typed groups (EdgeConfig x2, Input, Windows, Look, Battery); `focusMode` and `lockWallpaper` enums with
  migration; `Settings.loaded` gates every push to Hyprland and the system; IPC `set` lives in Settings and validates;
  nested sections (styles, barWidgets, parts, displays) stored through a plain property + `FileView.setText`; one
  set of defaults (accent, Default style). Parts and BarWidgets options use the same schema format.
  (ST-M8, ST-M9, ST-M12, ST-m2, SET-2, SET-11, SET-12, SET-32)
- [x] **2.5 Folder split and the typing sweep.**
  - `controls/` = primitives (Theme/Icons only); `surfaces/` = Overlay, Card, GlassShape, Popover, ColorPicker, Avatar;
    `settings/kit/` (SettingGroup, SettingRow, OptionRow, OptionList, SchemaPage, DraftBanner); page editors into
    `settings/bar/`, `settings/styles/`, `settings/edges/`. No import cycle (pages -> kit -> controls).
  - Every file: `pragma ComponentBehavior: Bound`, `required` typed properties, typed functions, no avoidable `var`.
    Done per folder, one lane per folder, lint count from 0.3 must drop.
  - Avatar/Swatches take their data as properties; keep-alive `var`s in shell.qml replaced by an explicit start order.
  - (SET-18, SET-19, SET-20, SET-21, ST-m9, DK-M19, DK-M20, BAR-M7 typing part, DT-M9, IO-m21)
- [x] **2.6 Shared helpers and domain services.**
  - Helpers: `Paths` (QtCore StandardPaths; toUrl/fromUrl/pretty; isImage by type), `Draft`, `Picker`,
    `Notifications.post()` (Battery, Desktop errors; windows.lua keeps notify-send), one demand pattern
    `hold(who)/release(who)`, `Format` (durations, ago with date), `ConfirmAction`, capped list view.
  - Theme tokens: spacing (`space(n)`, pagePadding, rowInset, groupSpacing), popup row geometry, popup widths,
    `edgeGap`, `danger`, `accentFg` use, window border colours, hover duration, `palette(mode)`; type scale used everywhere.
  - Controls: Label (roles), Chip/AddChip/AddRow, PreviewTile, ToggleRow, FieldRow, IconButton `danger`, MenuEntry that
    closes its Popover (removes both Entry copies).
  - Domain services: Audio, Media (polls position only while held), Session (logind; logout via Hyprland dispatch),
    Workspaces, a Bluetooth wrapper (alias rename, ref-counted discovery), Battery power profile, `Notifications.setDnd`;
    `Apps.launch()` the only launcher; `Apps.key()` the one app-id rule; `Windows.toplevel()`, `Windows.appId()`,
    `Windows.active`; `DockApps` (pins, order, stable app objects; replaces DockState).
  - One configured terminal and file manager, shared with binds.lua (via settings data).
  - Business rules out of views: `BarWidgets.locked/split/sections` (keepOne enforced in setOption),
    `Displays.setResolution/canDisable/reset`, `Wallpaper.pendingFor/used`, `Battery.estimateText`, Styles palettes.
  - Exit status checked and errors exposed where processes remain (User face copy); log categories per service.
  - (IO-M12, IO-M15, IO-M17, IO-M18, IO-M19, IO-m1, IO-m2, ST-m3, ST-m7, ST-m11, DT-M13, DT-M18, BAR-M2, BAR-M8,
    BAR-M9, BAR-M13, DK-M9, DK-M10, DK-M11, DK-M12, SET-13, SET-14, SET-24, SET-26)
- [x] **2.6b Hand-offs left from 2.6** (they touch files 2C didn't own): `Windows.toplevel(address)`, `Windows.appId(t)`
  (move DockApps.idOf there), `Windows.active` (WindowTitle, DockItem); Dock.iconRect and Genie use them; Genie and
  Styles' `app:CLASS` match through `Apps.key(Windows.appId(t))`; Displays uses `Draft`; Session.exitHyprland through
  Hypr; spacing / popup-row / popup-width Theme tokens; one configured terminal and file manager as settings data shared
  with binds.lua (DT-M13); replace the remaining plain Text with Label in 2.5.
- [x] **2.7 Hyprland config split.** `lib/channel.lua`, `lib/state.lua`, `windows/{fx,mode,focus,api}.lua`, contract
  rules next to fx; env.lua with no `io.popen` (sysfs and cpuinfo reads), machine facts shared with the greeter;
  binds as one table of `{keys, action, desc}` with no duplicates; `shq()` for every value in `exec_cmd`;
  `hl.dsp.exit()` directly; autostart with an explicit variable list; XDG Pictures for screenshots; magic numbers named.
  (HY-M5, HY-M7, HY minor: windows.lua structure, magic numbers, binds duplicates, autostart, screenshots,
  persistent_size owner, 3-finger close)
- [x] **2.10 Leftovers from 2.3/2.4/2.6b/2.7**: binds.lua reads the terminal (and file manager) from settings data
  (HyprConfig adds `apps = { terminal, fileManager }` commands; binds read `oblio.settings.apps` at key press, fallback
  alacritty); HyprConfig reads `focusMode` directly and Wallpaper reads `lockWallpaper`, then the compatibility keys
  focusKeyboard/focusScroll/wallpaperLockSame go; Styles falls back to `Settings.defaultOf("styles")[0]`; Menus
  openSettings comment says id; DisplayPage `Theme.groupSpacing` + DraftBanner; bar popup widths on tokens (Power 230
  and the bar menu 220 keep their widths through their own tokens); DesktopWindow comments still name windows.lua; Fonts service
  (fc-list in AppearancePage) goes with 2.5.
- [x] **2.8 setup and updates.**
  - `build_component NAME SRC STAMP_PKGS DEST`: build in mktemp, install with `mv --exchange`; glass and (later) core.
  - Idempotent: `cmp -s` before every sudo; restart qs only when shell files or fonts changed; atomic manifest and
    version files; files dropped from the repo and unedited are removed (config and greeter).
  - `oblio-desktop` keeps the installed commit's source in `~/.local/share/oblio-desktop/src`; `--rebuild` runs only
    stamp-checked builds; `oblio-update` always runs it after pacman. Required before Phase 3 (D3).
  - D4: CI publishes a signed desktop tarball (detached signature, existing key); `oblio-desktop` verifies with the
    keyring before extracting; JSON read with a real parser instead of sed.
  - (HY-M12, HY-M13, HY-M22, HY minor: setup glass live-load, pkill/exec wait, `-Syu` under a session,
    oblio-update parsing)
- [x] **2.9 Service API cleanup** (with 2.6): enums instead of strings (Battery state, Network status/security),
  wording in views, magic numbers named or commented with their measurement, `Apps` dependency statement kept but
  commented for qmllint. (IO-m5, IO-m20, IO-m22, BAR-M3 part)

### Phase 3: oblio-core (C++ module `Oblio.Core`)

**Phase 3 closed 2026-12-09.** Lanes after 3.0: **3A** files (3.1), **3B** network (3.2), **3C** notifications +
backlight (3.3, 3.4), **3D** style slider + wallpaper page (3.5, 3.8 done in QML), plus **QS** (the Quickshell guard,
added at the user's request). 3.6 and 3.7 dropped with the user (no measured cost). Results: the Log at the end.

- [x] **3.0 Skeleton.** `desktop/core/` with CMake, `qt_add_qml_module(URI Oblio.Core)`, QML_ELEMENT/QML_SINGLETON,
  public Qt API only; built by `build_component` (stamp: sources + `pacman -Q qt6-base qt6-declarative quickshell`);
  loaded through QML_IMPORT_PATH in the launch line (oblio.qs: the pragma takes no $HOME or ~, tested); D3: no QML fallback, a failed build keeps the last
  good one and stops setup with an error. Tests folder (QtTest, QAbstractItemModelTester), ASan/UBSan debug build,
  clang-tidy + clazy in the lint script; qmllint now resolves Oblio.Core.
- [x] **3.1 Files**: `DesktopFolder` (GIO enumerate + monitor with WATCH_MOVES, rows published only after a complete
  listing, rename keeps the row, launcher info via GDesktopAppInfo, `Gone` role for fades, parent monitor filtered),
  `Thumbnails` (ffmpegthumbnailer queue with PDEATHSIG, `.part` + rename, usec mtime), `FileOps` (job queue, temp +
  rename, cancel/cleanup on shutdown, the one `freeName`, `placed` signal, progress), `Launch` (open, launch with the
  trust check, openWith, appsFor, showInFiles over QtDBus, terminalAt), `FileClipboard` (gnome-copied-files +
  uri-list + text), `UserDirs/Paths`. services/Desktop.qml becomes a facade of about 250 lines; errors to
  `Notifications.post`. Tests: crafted names (newline, %2F, invalid UTF-8), bursts, renames, 5k files, kill mid-copy.
  (DT-C1, DT-C2, DT-C6, DT-C7, DT-C9, DT-M1, DT-M3, DT-M4, DT-M5, DT-M7, DT-M11, DT-M12, DT-M14, DT-M19, DT-M20,
  DT minor: usec cache key, launcher parser, canPaste)
- [x] **3.2 Network**: iwd over QtDBus (ObjectManager + PropertiesChanged, SignalLevelAgent, GetOrderedNetworks after
  a scan), networkd Link properties, an iwd **agent** answering RequestPassphrase from memory, `NetworkModel` keyed by
  object path, `WifiState`/`Security` enums, busy phase + `actionFailed(code)`, no password row for enterprise,
  `available`. No timers, no processes. (IO-C1, IO-M1, IO-M16, IO-M17 network part, IO-m9, IO-m10, IO-m11, BAR-M3)
- [x] **3.3 Notifications**: `NotificationModel` + store (QSaveFile, debounced, versioned, corrupt -> .bak, no self
  watch); the QML wrapper keeps the server, toasts and release policy. (IO-C2 final, IO-C3 final, IO-M7)
  Done: the store only (NotificationStore); no model by decision (100 entries, nothing measurable to gain).
- [x] **3.4 Backlight**: device chosen by sysfs `type`, changes from udev/POLLPRI, writes through logind
  `SetBrightness` coalesced per frame, `setPercent/step`, the curve in one place; binds.lua goes through it
  (`brightness step`), no brightnessctl. (IO-M2, IO-M3, IO-M14, IO-m12, IO-m13)
  Done: Backlight; the keys are global shortcuts oblio-brightness-up/-down (nothing while the shell is down).
- [x] **3.5 SettingsStore, StyleModel, BarLayoutModel** (if 0.2/2.4 show the QML store is the cost): typed groups,
  per-row/role `dataChanged`, the legacy bar migration once. (ST-M2 final, SET-8 final)
  Done IN QML: the cost was the settings.lua text binding (now built only when written); no C++ store needed for
  speed. ST-M2 / SET-8 "final" stay open only if a typed store is wanted for structure (the user's call).
- [-] **3.6 ThemeExporter + GreeterSync**: GIO GSettings, compare before write, QSaveFile; greeter sync separate from
  the theme. (ST-M3 final, ST-m12)
- [-] **3.7 WindowFx reader and GlassShape item**: tail from an offset with typed signals; a C++ GlassShape computing
  scene rect and effective opacity natively, grouped per namespace/screen, one batched call per frame. (ST-M7, SET-23,
  DK-M22)
- [x] **3.8 Small ones**: `FontList` (QFontDatabase; Theme and AppearancePage use it), `ImageFolderModel` for the
  wallpaper gallery, `UserInfo` (done in 3.0), a Hyprland request client (socket, replies read) for plugin status and monitors.
  (SET-9, IO-M15 final, ST-M6, IO-m16)
  Done: the wallpaper gallery in QML (GridView, folder model only while shown); FontList dropped; the Hyprland
  request client is Hypr.request (2.x); UserInfo in 3.0.

### Phase 4: slim oblio-glass

- [x] 4.1 Cut what Oblio does not use (GL section 3 table): item protocol + helper, subsurface glass, layer popup glass,
  contour, mask modes, x-ray, frost, focus light, lens edge, self sample, geometry events, theme overrides, extra presets,
  `og.preset`/`og.layer`, variant system, dead diagnostics, BuildChannel. Hook on `CRenderPass::add` removed.
  (GL-C5, GL-M1, GL-M2, GL-M15, GL-M21)
- [x] 4.2 One flat `SStyle` with every field, a constexpr default (today's pomme), no sentinels, no inheritance;
  uniforms from it; style handles per layer; no per-frame allocations. (GL-M3, GL-M4, GL-M16, GL-M17)
- [x] 4.3 Render costs: sample and draw over the shapes' bounding box; one temp framebuffer per monitor; decoration
  only on tagged windows (no damage before the check); pointer glow only near glass that uses it; duplicate removal only
  for glassed windows; observer boxes precomputed; shaders compiled up front; restyle invalidates only on change.
  (GL-M5, GL-M6, GL-M7, GL-M8, GL-M9, GL-M18, GL-M19, GL-M20)
- [x] 4.4 Hygiene: no try/catch, globals into one state struct, RAII hooks and listeners, `.lock()` and base accessors,
  diagnostics behind debug, stale shapes/presets pruned, plugin never writes Settings-owned values (shadow), build
  flags `-Wall -Wextra -Wpedantic -Wshadow` + a sanitizer build, dead build files removed, unit tests for pure logic.
  (GL-M10, GL-M11, GL-M12, GL-M13, GL-M22, GL-M23, GL-M24, GL minor)
- [x] 4.5 New Lua API: `og.style(id, complete style)`, `og.unstyle(id)`, `og.shapes(ns, monitor, shapes, styleId)`,
  results returned to the caller (never configerrors), one window tag `oblio_glass:<styleId>`,
  `hyprctl -j oblio_glass status` as the probe; Glass.qml and Styles.qml updated. (GL-M14, GL section 4, ST-m6)
- [x] 4.6 Measure before/after (0.2 scenarios + Hyprland CPU with glass) and record the line count.

### Phase 5: view refactors per area (follow the CONVENTIONS checklists)

Lanes: one per area; they touch disjoint folders. The waves, who owns which files and the decisions to ask for:
docs/RESTRUCTURE.md section 7.

**Checked against the code on 2026-12-09** (the findings' line numbers are from 2026-12-03, before Phases 2-4: find the
code by name). Already done: 5.5's page registry with ids, schema-made pages, generic draft banner, GridView gallery;
5.1's popup content (a Loader, only while shown); 5.3's restarted countdown when a notification is replaced (DK-M17);
every file Bound and typed (2.5). Not reproduced: DK-M3 (previews re-attach once, 0.4), so only look at it again if
seen. Smaller than it reads: 5.7's idle drift runs only without a lock picture. Everything else is still open.

- [x] **5.1 Bar and edges**: BarLane/BarSlot files, lazy islands and surfaces, `visible` false when hidden (explicit
  animation), placement from the target length, typed EdgeConfig, BarMetrics with `text(percent)`, popups in
  `bar/popups/` with required data, popover closed when its slot dies, capped lists, shared BarFlow/BarCell/BarLabel,
  Workspaces keyed model, one `covered` computation per screen and edge (or a Lua event per 0.1), empty bar handled,
  generic edge-conflict rule. (BAR-M1, BAR-M4, BAR-M5, BAR-M6, BAR-M7, BAR-M10, BAR-M11, BAR-M12, BAR minor, ST-M11)
  Done 2026-12-10, except, each because the user would see it (asked): BAR-M1's keyed workspace pills (they change the
  motion when a far workspace closes), the empty bar, clicks through a split bar's gaps. BAR-M6: placement still follows
  the animated length (the islands move with the bar); no speed gained.
- [ ] **5.2 Dock**: DockItem with required props and signals, PreviewController with a phase enum, previews capped and
  scrollable, capture only visible tiles and minimized ones once, re-attach only after content was lost, Genie per-frame
  JS hoisted into animations, ClippingRectangle replaced where measured, one shared name label, divider without a Loader
  per slot. (DK-M2, DK-M3, DK-M7, DK-M8, DK-M14, DK-M15, DK-M21, DK-m2..m9, DK-m17..m19)
- [x] **5.3 Notifications views**: Toasts as a ListView with one fold for every removal; expiry owned by the service
  (`expiresAt`, hold); countdown line on a render-thread animator; required entry + width; `ago()` with dates; the 30 s
  timer only while something is shown. (DK-M6, DK-M16, DK-M17, DK-m10..m13, IO-m6, IO-m7)
  Done 2026-12-10, differently where measured: a Column, not a ListView (delayRemove froze the place of cards folding at
  once); no animator (an XAnimator saved nothing): 16 ms steps. One fold for every removal waits for the user
  (Notifications.foldAll). DK-m11 left (the folding card's glass: changing it changes the motion).
- [x] **5.4 Search and wallpaper window**: `query` as an alias; one control entry; row height once; A/B wallpaper roles
  with a null-safe screen. (DK-m14, DK-m15, DK-m16)
- [ ] **5.5 Settings UI**: page registry with stable ids (`SettingsPages`), generic draft banner, schema-generated
  pages, the window lazy-loaded on first open, one shared ColorPicker, TargetPicker model only while open, hidden
  sections lazy, wallpaper gallery: pass its Flickable in (GridView done in 3.8), Drag/DropArea
  for the bar editor, Item-based popup instead of QtQuick.Controls if measured, hover duration token, ids not shadowed,
  slider rounding in one place, shared edge options, OptionRow unknown kind is an error, no sizing by parent.
  (SET-6, SET-7, SET-10, SET-15, SET-16, SET-17, SET-22, SET-25, SET-27, SET-28, SET-29, SET-30, SET-33, SET-9 view part,
  SET-13/14 view part)
- [ ] **5.6 Desktop views**: DesktopLayout and DesktopSelection objects, `Grid.js` pure geometry with tests, DesktopKeys,
  DesktopPrompt, delegates from model roles (Bound, required, typed window), typed intents instead of the service as an
  event bus, transition state from the model, structured copies instead of JSON clones, shared occupancy and screen
  lookups, Parts labels reused. Later, only if measured: layout and selection in C++. (DT-M2, DT-M8, DT-M15, DT-M16,
  DT-M17, DT-M20 view part, DT minor)
- [ ] **5.7 Greeter**: idle drift + blur measured, then a static blurred snapshot or no drift; fallback login after N
  quick failures (per 0.1); palette and icons shared with the shell; 12/24 h clock from the locale; per-user files
  checked against symlinks. (HY-M20, HY-M21, HY minor: greeter)
- [ ] **5.8 Hyprland leftovers**: `toggle_desktop` with new windows, `toggle_mode` during an fx phase, window.open
  float timing made consistent with move_to_workspace, `pending` persisted, `s.floating` pruned, channel and layer
  namespace renamed apart, Genie timings from Lua only. (HY minor: behaviour edge cases, naming)

### Phase 6: close-out

- [ ] 6.1 Every 0.2 scenario measured again; results next to the baseline in docs/MEASUREMENTS.md.
- [ ] 6.2 N-reload and setup-twice tests pass (second setup run: no sudo, no shell restart, no changes).
- [ ] 6.3 docs/AGENTS.md layout and facts updated to the new structure; OBLIO-CORE.md and DESKTOP.md updated;
  every finding in the coverage index ticked or explicitly dropped with a reason.

---

## 4. Coverage index

Every finding and the task that fixes it. "0.1 ->" means: verify first, then the named task.

**ST**: C1 1B.1 · C2 1A.3 · C3 0.1 -> 1B.2 · C4 1B.2 · M1 2.2 · M2 1B.9, 3.5 · M3 1B.3, 3.6 · M4 1B.3 · M5 2.3 ·
M6 2.2 · M7 3.7 · M8 2.4 · M9 0.1 -> 2.4 · M10 2.2 · M11 0.1 -> 5.1 · M12 0.1 -> 2.4 · M13 0.1 -> 2.3 · M14 1B.5 ·
m1 2.2 · m2 2.4 · m3 2.6 · m4 1B.4 · m5 2.2 · m6 4.5 · m7 2.6 · m8 2.2 · m9 2.5 · m10 2.3 · m11 2.6 · m12 3.6 ·
m13 0.3 · m14 2.2

**IO**: C1 1D.1, 3.2 · C2 1D.2, 3.3 · C3 0.1 -> 1D.3, 3.3 · M1 3.2 · M2 0.1 -> 3.4 · M3 3.4 · M4 2.3 · M5 1D.7 ·
M6 2.2 · M7 3.3 · M8 1D.2 · M9 not a bug · M10 1D.5 · M11 1D.4 · M12 2.6 · M13 1D.6 · M14 3.4 ·
M15 2.6, 3.8 · M16 3.2 · M17 2.6, 3.2 · M18 2.6 · M19 2.6 · m1 2.6 · m2 2.6 · m3 1D.6 · m4 0.1 -> 1D.6 · m5 2.9 ·
m6 5.3 · m7 5.3 · m8 1B.8 · m9 3.2 · m10 3.2 · m11 3.2 · m12 3.4 · m13 3.4 · m14 2.3 · m15 2.3 · m16 3.8 · m17 2.3 ·
m18 2.2 · m19 0.1 -> 2.3 · m20 2.9 · m21 2.5 · m22 2.9 · m23 0.3

**DT**: C1 0.1 -> 1C.2, 3.1 · C2 1C.1, 3.1 · C3 0.1 -> 1C.3 · C4 1A.3 · C5 1C.4 (D1) · C6 0.1 -> 1C.10, 3.1 ·
C7 1C.5, 3.1 · C8 1C.6 · C9 3.1 · C10 1C.7 · C11 1C.8 · C12 1C.9 · M1 3.1 · M2 5.6 · M3 3.1 · M4 3.1 · M5 3.1 ·
M6 1B.5 · M7 3.1 · M8 5.6 · M9 2.5 · M10 1C.6 · M11 3.1 · M12 1C.10, 3.1 · M13 2.6 · M14 3.1 · M15 5.6 · M16 5.6 ·
M17 5.6 · M18 2.6 · M19 3.1 · M20 3.1, 5.6 · M21 1C.11 · M22 1A.9 · minor: usec key, launcher parser, canPaste 3.1;
the rest 5.6

**BAR**: C1 1B.7 · C2 (= IO-C1) 1D.1, 3.2 · C3 0.1 -> 1B.8 · M1 5.1 · M2 2.6 · M3 2.9, 3.2 · M4 5.1 · M5 5.1 ·
M6 5.1 · M7 2.5, 5.1 · M8 2.6 · M9 2.6 · M10 5.1 · M11 0.1 -> 5.1 · M12 5.1 · M13 2.6 · minor 5.1

**DK**: M1 0.1 -> 1B.8 · M2 5.2 · M3 0.1 -> 5.2 · M4 2.3 · M5 2.3 · M6 5.3 · M7 5.2 · M8 5.2 · M9 2.6 · M10 2.6 ·
M11 2.6 · M12 2.6 · M13 2.2 · M14 5.2 · M15 5.2 · M16 5.3 · M17 0.1 -> 5.3 · M18 (= IO-M9) not a bug · M19 2.5 · M20 2.5 ·
M21 5.2 · M22 3.7 · m1 1B.10 · m2-m9 5.2 · m10-m13 5.3 · m14-m16 5.4 · m17-m19 5.2 · m20 0.3

**SET**: 1 1B.6 · 2 0.1 -> 1B.9, 2.4 · 3 1B.6 · 4 1B.6 · 5 1B.6 · 6 5.5 · 7 5.5 · 8 1B.9, 3.5 · 9 3.8, 5.5 · 10 5.5 ·
11 2.4 · 12 2.4 · 13 2.6 · 14 2.6, 5.5 · 15 5.5 · 16 5.5 · 17 0.1 -> 5.5 · 18 2.5 · 19 2.5 · 20 2.5 · 21 2.5 · 22 5.5 ·
23 3.7 · 24 2.6 · 25 0.1 -> 5.5 · 26 2.6 · 27 5.5 · 28 5.5 · 29 5.5 · 30 5.5 · 31 1B.4 · 32 2.4 · 33 5.5

**HY**: C1 0.1 -> 1A.1 · C2 1A.2 (D2) · M1 1A.3 · M2 2.3 · M3 1A.4 · M4 1A.4 · M5 2.7 · M6 1A.5, 2.2 · M7 2.7 · M8 2.3 ·
M9 0.1 -> 1A.8 · M10 1A.7 · M11 1G.1 · M12 2.8 · M13 2.8 · M14 1G.2 · M15 1A.10 (D5) · M16 1E.1 · M17 1A.6 ·
M18 2.2 · M19 2.2 · M20 5.7 · M21 0.1 -> 5.7 · M22 2.8 (D4) · minor: windows.lua structure, magic numbers, binds,
autostart, screenshots, rules 2.7; behaviour edge cases, naming 5.8; setup and oblio-update 2.8; greeter 1E.2, 5.7

**Phase 0 (Q)**: Q-1 upstream report + test-copy ShellId (2.1 notes) · Q-2 measurement method (0.2) · Q-3 AGENTS.md
(done) · Q-4 1B.9 · Q-5 3.1, 5.6 · HY-C1 follow-up (floating swallowed parent revealed) 1A.1

**GL**: C1 1F.1 · C2 1F.2 · C3 0.1 -> 1F.3 · C4 1F.4 · C5 4.1 · M1 4.1 · M2 1F.5, 4.1 · M3 4.2 · M4 4.2 · M5 4.3 ·
M6 4.3 · M7 4.3 · M8 4.3 · M9 4.3 · M10 4.4 · M11 4.4 · M12 4.4 · M13 4.4 · M14 0.1 -> 4.5 · M15 4.1 · M16 4.2 ·
M17 4.2 · M18 4.3 · M19 4.3 · M20 4.3 · M21 4.1 · M22 4.4 · M23 4.4 · M24 4.4 · minor 4.4 (shell side 4.5)

---

## Log

- 2026-12-03: audit done, plan written. Decisions D1-D5 taken (D1: option A).
- 2026-12-03: Phase 0: 0.1 and 0.3 done (results in 0.4; new Q-1..Q-3), all 0.2 scenarios measured
  (docs/MEASUREMENTS.md); new Q-4, Q-5. Phase 0 closed.
- Later entries: at the END of this file (after section 5).

---

## 5. Findings by area

The eight area reviews in full. Each has: structure, findings, duplication, backend split, target structure and conventions, numbers.

---

## ST · Shell entry point and state services

Finding IDs in this section are local: `C1` here is `ST-C1` everywhere else in this file.

Scope: `desktop/oblio-shell/shell.qml`, `services/{Settings,Theme,Styles,Parts,BarWidgets,Menus,Windows,Space,DockState,Icons,Glass,SystemTheme}.qml`, `scripts/apply-theme`. Everything was read in full. I also read callers and windows.lua where needed. The only live state I looked at was through read-only commands: `~/.config/hypr/settings.lua`, `settings.json` and `hyprctl -j plugin list`.

**Three findings matter most:**
- **C1:** the live `settings.lua` holds stale Hyprland blur rules.
- **C2:** after a `hyprctl reload`, the shell drops windows.lua messages (genie animations and focus keys).
- **C3:** a corrupt `settings.json` gets overwritten with defaults.

### 1. Structure

| File | Lines | One line |
|---|---|---|
| shell.qml | 75 | ShellRoot. It starts 4 singletons by holding them in `readonly property var` (SystemTheme, Menus, Notifications, Battery), adds 4 Variants (wallpaper, desktop, bar, dock) and SettingsPanel/Search/DesktopMenu/Toasts. |
| Settings.qml | 239 | The JsonAdapter over settings.json (55 keys, 6 of them `var`). `set()` enforces the edge rule. It debounces the save (400 ms), writes settings.lua (its own hl.config + Displays rules + Styles.hyprRules) and dispatches `hl.config` live (40 ms). |
| Theme.qml | 95 | Palette, accent derivations, type scale, `ms()`/motion, radii, font fallbacks, icon font. |
| Styles.qml | 260 | The style list derived from `Settings.opts.styles`. It contains look/paint math, CRUD on a deep copy, generation of Hyprland layer/window rules, oblio-glass presets and Hyprland blur, and live apply (40 ms) that remembers what was sent in `applied`. |
| Parts.qml | 71 | Static registry of shell parts (id, name, icon, namespaces, floor, options schema), `option()`/`set()` into `Settings.opts.parts`. |
| BarWidgets.qml | 220 | Widget catalog + options schema, locale list, `metrics()`, islands view of `Settings.opts.barWidgets` (with the legacy migration), and 10 mutators that deep-copy everything. |
| Menus.qml | 42 | Registry of open overlays, submap dispatch, a string bus `request(part, action, arg)`, IPC `menus`. |
| Windows.qml | 90 | Adapter to windows.lua. Shell to Lua: `Hyprland.dispatch("function() oblio.X(...) end")`. Lua to shell: the `oblio-fx` FileView, re-parsed whole on every change, with 5 typed signals. |
| Space.qml | 46 | Registry of EdgePanels, `occupied()` insets, and `refreshToplevels` polling (500 ms + 60 ms after every raw event) while any panel hides smartly. |
| DockState.qml | 10 | One untyped `otherOrder` var, written by every per-screen Dock. |
| Icons.qml | 92 | Glyph constants + `device(kind)`. |
| Glass.qml | 93 | Probe (`hyprctl -j plugin list` process at start and on every configreloaded), GlassShape registry, once-per-frame flush of `og.shapes(...)` Lua strings, deduped against `sent`. |
| SystemTheme.qml | 67 | Builds the `OBLIO_*` env from Theme/Wallpaper/User and runs `bash apply-theme` (250 ms debounce) at start and on any change. |
| scripts/apply-theme | 131 | GTK3/4 theme flip-flop, 7 gsettings writes, gtk-4.0 css, fontconfig, Alacritty colours, greeter share (wallpaper, avatar, look.json). |

**Dependencies (code only, comments excluded):**
- Settings → Theme, Styles, Displays, Hyprland
- Theme → Settings
- Styles → Settings (read + write), Parts, Theme, Glass, Apps, Icons, Hyprland
- Parts → Settings, Icons
- BarWidgets → Settings
- SystemTheme → Theme, Wallpaper, User
- Menus, Windows, Glass, Space → Hyprland
- Icons, DockState → nothing

**Cycles:**
- Settings ↔ Theme (`hyprLua` reads `Theme.accentHex`/`dark`).
- Settings ↔ Styles (`writeHypr` reads `Styles.hyprRules`; Styles calls `Settings.set`).
- Settings ↔ Displays (`displaysLua` calls `Displays.rule`).
- Settings → Styles → Parts → Settings.

The root cause is that Settings does two jobs: it is the settings store and it is the Hyprland config writer. The cycles also make Settings instantiate Displays, and with it a `hyprctl monitors` process, at every shell start.

**Main callers:**
- **Settings:** about 25 files.
- **Theme:** about 70 files.
- **Styles:** Card, EdgePanel, Surface, GlassShape, Genie, StyleCard, TargetPicker, AppearancePage, EdgeSettings.
- **Windows:** Dock, DockItem, DockMenu, DockPreviews, Genie, Desktop, DesktopWindow.
- **Menus:** Overlay, Popover, Bar, SettingsButton, Search widget, DesktopMenu, Search, SettingsPanel (`onRequested`).
- **Glass:** GlassShape, Styles, StyleCard.
- **Space:** EdgePanel only.
- **DockState:** Dock only.

**Who owns what:**

| State | Owner (actual) |
|---|---|
| All persisted settings, styles, bar layout, part options, displays, pins | Settings (`adapter`) |
| settings.lua contents | Settings (writer), but its content comes from Settings, Styles, Displays and Glass.available |
| Live Hyprland rules | Styles (`applied`) + Settings (hl.config) + Displays + Glass (shapes), each dispatching on its own |
| Open menus + submap | Menus |
| Window phases | windows.lua; channel cursor `last` = Windows |
| "Desktop has the keys" | **two owners:** `Windows.desktopHasKeys` and `Desktop.hasKeys`/`told` (Desktop.qml:410-424) |
| Plugin availability, shapes sent | Glass |
| Order of unpinned dock apps | DockState, written by N Dock instances, not persisted |
| Panel extents | Space (a projection of the EdgePanels) |

### 2. Findings

#### Critical

**C1. settings.lua is written with stale glass state, and a Hyprland reload brings back Hyprland blur under every shell layer.** Styles.qml:73-75 + Settings.qml:96-99,125-126 + Glass.qml:17-18,36.
- `Glass.available` starts `false` and turns true only after the async `hyprctl` probe. Settings writes settings.lua only `onLoaded` and after a save, which is in practice before the probe returns.
- When `available` flips to true, `Styles.hyprRules` changes. That is applied live (applyTimer) but never written to disk.
- I confirmed this on the live machine. The plugin is loaded and Default is `glass`, yet `~/.config/hypr/settings.lua` lines 40-45 hold `blur = true` for all six part layers (`oblio-style-bar/dock/desktop/menus/settings/search`).
- After any `hyprctl reload` (setup does one, and so does saving a module file), those rules come back. Glass re-probes, but `available` stays true, so `hyprRules` doesn't change and nothing re-applies.
- The result is Hyprland's 3-pass blur under every shell layer on top of oblio-glass, until some unrelated `Settings.set`. The extra GPU work follows from that; whether it is visible is untested.
- Breaks PRACTICES-C §2 (one owner: the file is a projection updated by a different trigger than its inputs) and §8 (survive reloads).
- **Fix:** make the file a binding. Use `readonly property string hyprText: header + hyprLua() + displaysLua() + Styles.hyprRules` with `onHyprTextChanged: writeTimer.restart()`. The live apply and the file writer must read the same string. Re-apply live on `configreloaded` as well.

**C2. The oblio-fx sequence number goes backwards after a Hyprland reload, and the shell then silently drops messages.**
- windows.lua:66-72 `shell()` increments `s.seq`. That is persisted only by `save()`, which only the `oblio.*` wrappers and a few timers call (windows.lua:551-559).
- Two callers emit messages without saving afterwards:
  - `focus_quietly` → `shell("keys")` (windows.lua:94-97), called from the `window.open` timer (about :505-509) and the `mouse:272` bind (about :539-546).
  - The deadline `drop` paths.
- After a `hyprctl reload`, `s` is reloaded with an older seq. Windows.qml:70-72 (`if (!(seq > last)) continue`) then ignores every new message until seq passes the old maximum.
- Example: open N windows, then reload. The next N messages are dropped. A minimize's `leave` and a `keys` are among them, so the genie never runs (Lua ends the phase by deadline) and the desktop keeps the keyboard.
- The same happens if `pcall(dofile, STATE)` fails, because seq restarts at 1 and the shell ignores everything until qs restarts.
- Breaks PRACTICES-C §8 (duplicate and out-of-order events harmless, reconnects handled) and §7 (the adapter handles disconnects).
- **Fix:** either save `s.seq` inside `shell()`, or put an epoch in each line (`EPOCH SEQ ...`, a new epoch per Lua state) and have Windows reset `last` when the epoch changes. Also reset when the highest seq in the file drops below `last`.

**C3. A corrupt settings.json is replaced by defaults, with no backup.** Settings.qml:122-126.
- `onLoaded` and `onLoadFailed` both call `writeHypr()` and `liveTimer`.
- If the JSON fails to parse, the adapter keeps its defaults, so:
  - settings.lua is overwritten with default gaps, input and styles, and they are dispatched live;
  - the next `set()` writes the defaults over the user's file.
- There is no validation of what was read (types, ranges, enums), no schema version and no `saveFailed` handler.
- What I'm not sure of is whether Quickshell's JsonAdapter takes the loaded or the loadFailed path on a parse error; both paths end the same way.
- Breaks PRACTICES-C §7 (Settings: validation, explicit behaviour when corrupt, migrations).
- **Fix:** when a file exists but doesn't parse, copy it to `settings.json.bad-DATE`, keep the shell running on defaults without writing anything, and say so in the log. Validate every key on load and clamp it, as Theme already does for accent. Add a `version` key.

**C4. A pending save is lost on reload or quit.** Settings.qml:101-108.
- A change made less than 400 ms before a Quickshell reload or a qs restart (setup, live reload) is never written. There is no `Component.onDestruction` flush.
- Breaks PRACTICES-C §8 (shutdown: nothing lost).
- **Fix:** `Component.onDestruction: if (saveTimer.running) { settingsFile.writeAdapter(); writeHypr() }`.

#### Major

**M1. Six files build Hyprland Lua strings, with four escaping schemes.**
- In scope:
  - Settings.qml:42-79 (raw `"${o.layout}"`, no escaping);
  - Styles.qml:159-243 (`str` = JSON.stringify, `esc` = regex escape);
  - Glass.qml:55-91 (JSON.stringify, and it detects removal with `.includes(", nil, nil")`);
  - Windows.qml:38-39 (raw);
  - Menus.qml:29 (raw).
- Outside scope: Displays.qml:124-135 (`luaString`) and bar/widgets/Workspaces.qml:22.
- JSON escapes aren't Lua escapes: `\uXXXX` is invalid in Lua 5.4.
- Every dispatch is fire-and-forget, so a Lua error in generated code fails silently.
- Breaks §7 ("protocol strings are built in exactly one place") and §3 (no silent failures).
- **Fix:** one `Hypr` adapter, now in QML and later in core. It should offer `luaString()`/`luaTable()` and typed calls (`config(obj)`, `layerRule(name, …)`, `windowCall(fn, args)`). In core, send through `Hyprland.requestSocketPath` and read the reply, so errors surface.

**M2. Each slider tick re-derives the whole style or bar state.**
- `StyleCard.qml:41,257` `onMoved` → `Styles.set` → `change()` runs `JSON.parse(JSON.stringify(list))` (Styles.qml:121-126) → `Settings.set("styles")`.
- That rebuilds `list` (Object.assign for every style), `uids`, `defaultParts`, `rules`, `hyprBlur`, `glassPresets`, `glassLua`, `hyprRules`, then every `Styles.look()` binding (Card.qml:14, EdgePanel.qml:45: a new object each time, so every fill/line binding re-evaluates). After 40 ms a full rule dispatch follows.
- `BarLayout.qml:398` `setSpacing` on `onMoved` goes the same way through `BarWidgets.change` (BarWidgets.qml:161-166).
- Breaks §6 (bindings rather than rebuilds), §5 (models with exact changes) and §9.
- **Fix now:** commit on release, preview locally while dragging.
- **Fix in core:** a `StyleModel` (QAbstractListModel) whose `setField(uid, field, value)` emits `dataChanged` for one row and one role, and a look that is cached per style.

**M3. `apply-theme` costs about 50 processes per run, and runs on every qs start, every reload and every look, lock-wallpaper or avatar change.** My count is static; I did not run it.
- `gsettings` ×8 (7 `set` with no compare, so dconf writes and change notifications even when nothing changed: possible restyles of GTK apps, uncertain).
- `put()` = mkdir, mktemp, cat, cmp, cat, rm (5–7 calls).
- `sed` ×4 in `$(...)`, `id -un`, `dirname`, `cmp` over the whole wallpaper file (megabytes) on every run.
- SystemTheme.qml:30-42 ties the greeter sync (wallpaper, avatar) to the theme env, so changing the lock wallpaper re-runs all the GTK, font and terminal work.
- The exit status is never checked (SystemTheme.qml:59-62 has no `onExited`, stderr not collected).
- Breaks §9 (no helper process per action), §7 (check exit status) and §1 (one reason to change).
- **Fix:** split it into ThemeExport and GreeterSync. Compare before `gsettings set`, and use `cmp` on size/mtime first. In core, use GIO GSettings plus QSaveFile on a worker thread.

**M4. One unchecked `gsettings get` kills the whole script.** apply-theme:16,57.
- `gs_get` is a pipeline under `set -euo pipefail`. If `gsettings get` fails (for example the schema is missing on a non-GNOME Arch install), `current="$(gs_get …)"` aborts the script.
- Then no gtk.css, no fontconfig, no Alacritty theme and no greeter sync. Whether such a system exists in practice is uncertain.
- **Fix:** `gs_get() { gsettings get … 2>/dev/null | tr -d "'" || true; }`.

**M5. The oblio-fx channel is parsed whole on every message, on the GUI thread, at the start of every genie flight.**
- Windows.qml:64-81 splits the whole file each time. The file reaches 32 KB before windows.lua truncates it (windows.lua:69), which is about 700 lines at about 45 bytes each.
- This happens on `leave`/`arrive`/`go`, which are the frames that matter.
- Breaks §6 (JS out of hot paths) and §7 (re-read only what changed).
- **Fix:** truncate at about 2 KB, or keep a byte offset. In core: inotify + `pread` from the offset.

**M6. Hyprland's reply to a status query costs one process each time.**
- Glass.qml:20-36 runs `hyprctl -j plugin list` at start and on every `configreloaded`. The Displays one is forced at start by Settings.
- If a probe is still running when the next reload comes, `probe.running = true` is a no-op, so that reload is missed.
- Breaks §9 and §7.
- **Fix:** Quickshell.Io `Socket` on `Hyprland.requestSocketPath` (`j/plugin list`), or a core Hyprland request client.

**M7. Per-frame JS for glass.**
- GlassShape.qml:34-42 runs `JSON.stringify(shape())` on every `frameSwapped` of every shape: a parent-chain opacity walk and two `mapToItem`.
- Glass.qml:63-91 `flush()` then calls `shape()` again for every registered item and builds and compares strings.
- Breaks §6 (keep JS out of per-frame paths).
- **Fix in core:** a C++ `GlassShape` QQuickItem that hooks `afterFrameEnd`, computes the scene rect and effective opacity natively, and lets a `GlassService` group and dedupe them per namespace/screen.

**M8. Settings is a flat stringly bag.**
- `Settings.set(key, value)` (Settings.qml:24-30) accepts any key and any value type.
- Edge settings are reached by building key names: `prefix + "Edge"` (EdgeSettings.qml:21, EdgePanel).
- The IPC `set` (SettingsPanel.qml:143) calls `JSON.parse` with no try.
- The 3-state focus mode is two bools (`focusKeyboard`/`focusScroll`, Settings.qml:190-191, :66). The lock wallpaper is `wallpaperLock` + `wallpaperLockSame`.
- Breaks §3/§6 (typed, enums not boolean piles) and §2.
- **Fix:** typed groups (EdgeConfig ×2, Input, Windows, Look, Battery), enums `focusMode: keyboard|scroll|click` and `lockWallpaper: same|path`, and a key whitelist with validation in `set`.

**M9. Nested maps live as JsonAdapter `var` properties, against a documented fact.**
- `styles`, `barWidgets`, `parts` and `displays` are nested var maps replaced whole each time (Styles.qml:124, BarWidgets.qml:164, Parts.qml:69).
- docs/AGENTS.md says: "JsonAdapter `property var` holding a nested map: a second assignment right after the first was silently ignored… keep a plain property + FileView.setText".
- Two quick mutations can therefore lose the second one. I didn't reproduce this.
- **Fix:** store these sections through plain properties + `setText`, or a core store.

**M10. Settings has two jobs, which causes the four cycles.** Settings.qml:42-99.
- The Hyprland config writer lives in the settings store, and it pulls Theme, Styles and Displays in.
- Breaks §1 (no cycles, one reason to exist).
- **Fix:** keep Settings as a store only. Add a `HyprConfig` service that composes hl.config, monitors, style rules and presets, writes settings.lua, applies live and re-applies on `configreloaded`.

**M11. Polling in Space.qml:24-41.**
- A 500 ms repeating `refreshToplevels` runs while any panel is smart-hiding, plus a refresh 60 ms after *every* raw Hyprland event.
- It is allowed under §7 only as "while shown". It is not tied to visibility, and it runs all the time with smart mode.
- **Fix:** have windows.lua report geometry changes over oblio-fx, if Hyprland Lua has a usable event (uncertain), or poll only while the panel is shown.

**M12. Startup has no "loaded" state.**
- Settings exposes no `ready`. Styles' `Component.onCompleted: applyTimer.restart()` (Styles.qml:248) and SystemTheme (250 ms) can push *default* styles or theme before settings.json is read, then correct them.
- Whether that window actually occurs depends on async load timing (uncertain).
- Breaks §8 (services start in a known order).
- **Fix:** add `Settings.loaded` and gate the Hyprland and system pushes on it.

**M13. Each keybind starts a `qs ipc call` process.**
- binds.lua:9-10,117 start a process for SUPER+R, SUPER+I and SUPER+Q, at about 50 ms per call according to docs/AGENTS.md.
- Two IPC routes exist for one action: the IpcHandler `search` (Search.qml:48) and `menus request search toggle`. The settings IPC lives in a view (SettingsPanel.qml:135).
- Breaks §9 (no helper process per action) and §1 (one entry point per operation).
- **Fix:** Quickshell.Hyprland `GlobalShortcut` (the module is installed; I haven't checked how a Lua bind triggers it) and one IPC surface in Menus.

**M14. Two owners of "desktop has the keys".**
- `Windows.desktopHasKeys` (Windows.qml:48-52) and `Desktop.hasKeys`/`told` (Desktop.qml:410-424).
- After a qs restart, Lua may still have `desktop_keys = true` until the next call, and each click then fires `focus_quietly`, which feeds C2.
- **Fix:** Windows owns the state and sends `desktop_keys(false)` in `Component.onCompleted`.

#### Minor

- **m1.** Two speed formulas: Theme.qml:36 clamps `animationSpeed` at 10, while Settings.qml:77 does `100 / o.animationSpeed` unclamped (0 gives `Infinity`, which is invalid Lua). Use one `Theme.motion`-style factor.
- **m2.** Defaults are duplicated:
  - accent `#e6c784` in Settings.qml:195 and Theme.qml:12;
  - Default style: Settings.qml:213-216 (blur, opacity 30, blur 6, contrast 89…) against `Styles.fresh` (opacity 70, blur 4, 100/100) used when "default" is missing (Styles.qml:48).
- **m3.** Magic colours bypass Theme: `inactive_border` `595959aa`/`b4b4bcaa` (Settings.qml:52), outline `#ffffff`/`#000000` (Styles.qml:92), ANSI palettes and `#1a1a1d` (apply-theme:99-103, Theme.qml:17).
- **m4.** `BarWidgets.removeIsland` with an unknown uid: `findIndex` returns -1 and `splice(-1, 1)` deletes the **last** island (BarWidgets.qml:203-205). It is latent, since callers pass valid uids.
- **m5.** `Styles.applied` resets on qs reload (Styles.qml:246), so a rule removed while it is stale is never disabled. `Glass.sent` resets too, so stale `og.shapes` for namespaces gone at reload stay in the plugin until that namespace is drawn again (uncertain).
- **m6.** `Glass.flush` uses the first item's `style` for a whole ns@screen group (Glass.qml:73). Shapes of mixed styles on one layer would be drawn in one style (uncertain whether that ever happens).
- **m7.** `Settings.onCompleted` runs `execDetached(["mkdir","-p",stateDir])`, a helper process.
- **m8.** settings.lua is rewritten on every save, including keys that don't touch Hyprland (dockPinned…).
- **m9.** shell.qml:20-26 keeps singletons alive with untyped `var` references, so the start order is implicit.
- **m10.** `Menus.request(part, action, arg)` is a string bus with a string switch in each listener (Search.qml:56, SettingsPanel.qml:44). The IPC `request` can't pass `arg`.
- **m11.** `DockState.otherOrder` is a `var` written by every Dock instance (Dock.qml:190). It could be `list<string>`, and it belongs in a Dock model.
- **m12.** `apply-theme`'s `put()` writes in place with `cat > file` (needed for Alacritty). A run killed during a qs reload can leave a truncated file.
- **m13.** Tooling: the services/ folder has no qmldir/qmltypes, so qmllint reports `Member "accentHex" not found on type "Theme"` and so on, and can't check singletons (§11).
- **m14.** Each of the 3 `configreloaded` listeners (Windows, Glass, Displays) parses the event itself.

### 3. Duplication and inconsistency

| Same thing | Where |
|---|---|
| `/^#[0-9a-fA-F]{6}$/` hex validation | Theme:14, Styles:87,92,194 |
| Alpha → 2-hex byte | Settings:62, Styles:198, SystemTheme:26 |
| uid generator | Styles:129, BarWidgets:160 |
| `change(fn)` = JSON deep copy + whole set | Styles:121, BarWidgets:161, Parts:67 |
| Schema option lookup | Parts.option:60, BarWidgets.option:152 (same schema shape, two readers) |
| `part(id)` | Parts:55, Styles:32 |
| Glyph literals | BarWidgets.catalog: all 16 icons duplicate `Icons.*` (workspaces f0570 … separator f01d9), while Parts uses `Icons.*` |
| register/unregister via concat/filter | Glass.items, Menus.open, Space.panels |
| Debounce | Timer.restart (Settings 40/400, Styles 40, SystemTheme 250, Space 60) vs `Qt.callLater` (Glass) |
| Lua escaping | none / JSON.stringify / `esc` / `Displays.luaString` |
| Hyprland dispatchers | Settings, Styles, Glass, Windows, Menus (+ Displays, Workspaces); no single adapter |
| configreloaded handling | Windows, Glass, Displays; Settings and Styles have none (which causes C1) |
| Default accent / Default style | see m2 |
| Animation factor | Theme.motion vs Settings.hyprLua (m1) |
| Palette | Theme.qml for the shell, apply-theme for ANSI + bg/fg export |
| IPC | menus (service), settings (view), search (view) + `Menus.request` |
| "desktop has keys" | Windows + Desktop |

### 4. Backend split

| Logic | Destination | API |
|---|---|---|
| Settings storage, validation, migration, corrupt backup, save | **core `SettingsStore`** (singleton) | Typed grouped Q_PROPERTYs or Q_GADGET groups (`bar: EdgeConfig`, `dock: EdgeConfig`, `input`, `windows`, `look`, `battery`…); `Q_INVOKABLE bool set(QString key, QVariant)` kept only for IPC; signals `loaded()`, `loadFailed(QString reason)`, `saveFailed(QString)`; `bool ready`. QSaveFile off-thread, flush in the destructor. The QML `Settings` becomes a thin wrapper. |
| Hyprland config composition + settings.lua + live apply (Settings.hyprLua, displaysLua, Styles.rules/presets/blurLua, apply/gone diffing) | **core `HyprConfig`** adapter | Inputs: SettingsStore, StyleModel, glass availability, monitors. `Q_PROPERTY QString luaText`; writes the file when the text changes; applies live through the request socket, reads the reply; signal `applyFailed(QString)`; re-applies on `configreloaded`. The only place Lua is built (with `HyprLua::string/table`). |
| Styles list + CRUD | **core `StyleModel`** (QAbstractListModel) | Roles uid, name, material(enum), opacity, tint, tintLight, outline*, blur*, glass*, targets; invokables `add()`, `remove(uid)`, `setField(uid, Field, QVariant)`, `assign(uid, target)`, `styleOf(target)`, `appOpacity(cls)`; `dataChanged` per role. |
| Look/paint (tint, fill, line) | stays a **thin QML wrapper** (Styles.look) reading StyleModel rows | Colours are presentation. |
| Parts registry, BarWidgets catalog, Icons, Theme palette/metrics/ms | **stay QML** (static data and presentation) | Use `Icons.*` in the catalog; one `OptionSpec` schema shape. |
| Bar layout mutations | **core `BarLayoutModel`** (islands model + per-island widgets model, persisted in SettingsStore) | `addIsland()`, `removeIsland(uid)`, `placeIsland(uid, idx)`, `addWidget(island, type)`, `moveWidget(uid, island, idx)`, `setOption(uid, key, v)`; exact insert/move/remove rows. The legacy migration lives here, once. |
| Part options | core `SettingsStore` section; QML Parts keeps the schema | `option(part, key)`, `setOption(part, key, v)` |
| windows.lua channel | **thin QML wrapper now** (fix C2/M5); core `WindowsChannel` only if measurements ask for it | Signals `leaving(QString, QRect, bool)`, `arriving(QString, QRect)`, `going(QString, int)`, `dropped(QString)`, `keysTaken()`; invokables `toggleApp(QStringList)`, `focus/restore(QString)`, `close(QStringList)`, `ready/done(QString, Way)`, `setDesktopKeys(bool)`; epoch + offset tail. |
| Glass shapes + probe | **core `GlassShape` (QQuickItem, QML_ELEMENT) + `GlassService`** | `GlassShape { namespace; style; radius }`; service `bool available`, `QString status`; per-frame native geometry; probe over the socket. |
| SystemTheme / apply-theme | **core `ThemeExporter`** + **`GreeterSync`** (worker thread, GIO) | ThemeExporter: properties mode (enum), accent, accentFg, accentNamed, bg, fg, fontUi, fontMono, fontSize; `applied()`/`failed(QString)`; compares before every gsettings write. GreeterSync: `lockWallpaper`, `faceVersion`. `nearestNamed` stays in QML Theme. |
| Menus registry, submap, request routing | **stays QML** (UI coordination); submap call through HyprConfig/Hypr adapter | Typed functions per part, string bus only at the IpcHandler edge. |
| Space | **stays QML** | Replace the polling (M11). |
| DockState | merge into a future `DockModel` (pinned + others order) | |

### 5. Target structure and conventions

```
services/
  Settings.qml      store only (wrapper over core SettingsStore): typed groups, ready, set(), no Hyprland
  HyprConfig.qml    the only Hyprland writer: composes, writes settings.lua from one text binding, applies live, re-applies on configreloaded (core later)
  Hypr.qml          the only place Lua is built and dispatched (luaString/table, call()); Windows, Menus, Glass, Displays use it
  Windows.qml       windows.lua adapter (epoch+seq, incremental read), owns desktopKeys
  Styles.qml        look() over StyleModel; rules -> HyprConfig
  Parts.qml / BarWidgets.qml   static catalogs + schema (glyphs from Icons), mutations delegated to models
  Theme.qml, Icons.qml         presentation constants
  Glass.qml         status only; shapes in core GlassShape
  SystemTheme.qml   ThemeExporter + GreeterSync wrappers
  Menus.qml         overlay registry + typed open/toggle per part + the one IPC surface
```

**Conventions for a new feature in this area:**
1. State goes into a typed SettingsStore group with a default, a validator and a migration note. Never add a free key with `set(string)`.
2. Anything Hyprland-facing is a field that HyprConfig composes. Never call `Hyprland.dispatch` or build Lua outside Hypr/HyprConfig.
3. Lists people edit are models with typed invokables. Never JSON deep-copy and replace.
4. A new shell surface is registered once in Parts (namespace, floor) and gets its look from `Styles.look(part)`. Its glyph comes from Icons.
5. Reload-safe by construction: anything sent externally is derived from bindings and re-sent on `configreloaded` and on start. Pending writes are flushed in `onDestruction`.
6. No processes. If one is unavoidable: an argument list, exit status checked, `setpriv --pdeathsig`.
7. Typed function signatures, enums instead of boolean pairs, debounce intervals as named constants.

### 6. Numbers

| File | Lines | Process / execDetached | Timers (interval) | `var` props | functions (typed) | Hyprland.dispatch | FileView |
|---|---|---|---|---|---|---|---|
| shell.qml | 75 | 0/0 | 0 | 8 (4 keep-alive, 4 modelData) | 0 | 0 | 0 |
| Settings | 239 | 0/1 (mkdir) | 2 (40, 400) | 6 | 5 (0) | 1 | 2 |
| Theme | 95 | 0 | 0 | 1 | 7 (0) | 0 | 0 |
| Styles | 260 | 0 | 1 (40) | 8 | 29 (0) | 1 | 0 |
| Parts | 71 | 0 | 0 | 1 | 4 (0) | 0 | 0 |
| BarWidgets | 220 | 0 | 0 | 4 | 17 (0) | 0 | 0 |
| Menus | 42 | 0 | 0 | 1 | 9 (3, the IpcHandler ones) | 1 | 0 |
| Windows | 90 | 0 | 0 | 0 | 13 (0) | 1 | 1 |
| Space | 46 | 0 | 2 (500 repeating, 60) | 1 | 4 (0) | 0 | 0 |
| DockState | 10 | 0 | 0 | 1 | 0 | 0 | 0 |
| Icons | 92 | 0 | 0 | 4 | 1 (0) | 0 | 0 |
| Glass | 93 | 1 (hyprctl) | 0 (`callLater`) | 2 | 7 (0) | 1 | 0 |
| SystemTheme | 67 | 1 (bash) | 1 (250) | 2 | 2 (0) | 0 | 0 |
| apply-theme | 131 | about 50 child processes per run (about 70 when the GTK theme flips); 8 gsettings | | | | | |

- **Totals:** 1,400 QML lines + 131 bash. 39 `var` properties. 98 functions, 3 typed. 6 Timers, 1 repeating. 5 dispatch sites in scope (7 shell-wide).
- **Processes at shell start from this scope:** 4 (mkdir, hyprctl plugin list, hyprctl monitors via Settings→Displays, bash apply-theme plus its about 50 children).
- **Per `hyprctl reload`:** 2 hyprctl processes.
- **Repeater/ListView in scope:** none; 4 Variants in shell.qml.
- **JS state rebuilt per change:**
  - `Styles.list/uids/defaultParts/rules/hyprBlur/glassPresets/glassLua/hyprRules` on every styles change;
  - `BarWidgets.islands/islandUids` on every barWidgets change;
  - `Styles.look()` objects in every Card/EdgePanel;
  - `BarWidgets.metrics()` object per BarWidget instance;
  - Glass `groups/calls/sent` every frame while glass moves;
  - `Windows.read` splits the whole channel file per message;
  - 3 JSON deep copies per mutation (Styles, BarWidgets, Parts).
- **Lua string builders:** about 15 sites in 5 in-scope files, 4 escaping styles.

**Uncertain:**
- Whether C1 is visible on screen, beyond the extra GPU work.
- Whether JsonAdapter takes the loaded or the loadFailed path on a parse error (C3 holds either way).
- Whether Quickshell's FileView fires `fileChanged` for its own writes. If it does, each save also reloads the file and dispatches the full hl.config again.
- Whether gsettings writes of unchanged values restyle GTK apps.
- How a Hyprland bind would trigger a GlobalShortcut.
- The M9 lost second assignment (not reproduced).
- Startup flashes of default styles or theme (M12).

None of the findings were tested live; everything above comes from reading code, plus the live settings.lua, settings.json and plugin list.


---

## IO · Shell I/O services

Finding IDs in this section are local: `C1` here is `IO-C1` everywhere else in this file.

I read all 8 files in full, plus their callers: bar/widgets/{Network,Brightness,Battery,Notifications}.qml, notifications/{Toasts,NotificationCard}.qml, settings/pages/{DisplayPage,BatteryPage}.qml, the relevant parts of settings/SettingsPanel.qml and services/Settings.qml, plus SystemTheme.qml, Avatar.qml, shell.qml, modules/monitors.lua, binds.lua and the Quickshell qmltypes. I changed nothing. The only commands I ran were read-only: qmllint, a timing of the read-only `busctl GetManagedObjects` and `networkctl list` queries, `/proc/mounts`, and the sysfs backlight type.

### 1. Structure

| File | Lines | One line |
|---|---|---|
| services/Network.qml | 163 | iwd and networkd state, read by polling busctl and networkctl. Actions run through iwctl. Hold/release ref-count keeps polling alive. |
| services/Notifications.qml | 128 | Quickshell NotificationServer, plus a `live` map from key to server object, a `toasts` array, and history in notifications.json (FileView + JsonAdapter). |
| services/Battery.qml | 57 | Projection of UPower.displayDevice, English state strings, low/high alerts sent with `notify-send`. |
| services/Brightness.qml | 47 | First /sys/class/backlight device, found with `sh -c ls\|head`. Polls sysfs every 1 s while `users>0`. Writes through brightnessctl, throttled to one call per 60 ms. |
| services/User.qml | 52 | `$USER`, full name from `getent`, ~/.face copied with `sh -c cp/chmod/mv` from a FileDialog, a version counter for reloading. |
| services/Apps.qml | 80 | Desktop entry lookup, icon resolution, app search ranking, list of "installed" apps and window classes. No I/O of its own (Quickshell DesktopEntries). |
| services/Wallpaper.qml | 87 | Desktop and lock wallpaper as a projection of Settings, a draft/apply flow, File and Folder dialogs, URL helpers, `xdg-user-dir PICTURES`. |
| services/Displays.qml | 226 | `hyprctl monitors all -j`, mode and scale math, draft/apply, a 15 s confirm-or-revert, and the Lua `hl.monitor` rule builder (also used by Settings). |

**Dependencies (who calls whom)**
- **Network** depends on nothing in the shell. Its only caller is bar/widgets/Network.qml (hold, release, listing, connect, disconnect, forget, setPowered).
- **Notifications** depends on Settings (notifyDnd) and Apps (icon). It is created eagerly in shell.qml. Callers: Toasts.qml (toasts, timeout, hideToast), NotificationCard.qml (live, actions, invoke, ago, icon), and the bell widget (history, unread, markRead, remove, clear).
- **Battery** depends on Settings (batteryLow/High/Alert*). It is created eagerly in shell.qml. Callers: the bar Battery widget and BatteryPage.
- **Brightness** is used only by the bar Brightness widget (`users++/--`, set, percent, present).
- **User** is used by SettingsPanel (pick, picking, display, name), Avatar (faceUrl, display) and SystemTheme (version).
- **Apps** is used by Notifications, Desktop (themed), Styles (entry, appIcon), TargetPicker (installed, appIcon), Search/SearchRow, Dock/DockItem/DockPreviews, DesktopMenu, DesktopIcon, and the WindowTitle and Volume widgets.
- **Wallpaper** depends on Settings. It is used by WallpaperWindow, WallpaperPage, SettingsPanel (dirty, apply, discard, picking), SystemTheme (lock), and Desktop.qml. Desktop borrows `Wallpaper.url` and `Wallpaper.isImage` as general helpers (Desktop.qml:758-760).
- **Displays** depends on Settings (displays map, set) and Hyprland (dispatch, rawEvent). It is used by DisplayPage, SettingsPanel (refresh on open; revert and discard on close; the apply and keep banners), and **Settings.qml:91 (`Displays.rule`)**. That last use makes a **Settings ↔ Displays cycle**.

**Who owns which state**

| State | Owner today | Remark |
|---|---|---|
| Wi-Fi and cable state, network list | Network (snapshot copies from polling) | The real owner is iwd/networkd. The shell's copy is up to 6 s stale. |
| Network "busy" and error | Network | `busy` is cleared when iwctl exits, not when iwd says so. |
| Notification history and readAt | Notifications, through the `store` JsonAdapter | Matches the PRACTICES-C §2 table. |
| Live server objects | Quickshell server (trackedNotifications), mirrored in `live` | Two structures for one thing. |
| Shown toasts | Notifications.toasts | UI state that lives in the service. |
| Battery alert thresholds | Settings | |
| "Already alerted" state | Implicit (the `low` and `high` bindings) | Lost on every reload, so the alert fires again. |
| Backlight value | Kernel sysfs, polled into a FileView | Changed both by brightnessctl from binds.lua and by Brightness.set. **Two writers, and possibly two different devices.** |
| ~/.face | User (version counter) | |
| Wallpaper draft | Wallpaper.draft | Wallpaper folder: written to Settings at once, outside the draft. |
| Display draft and pending confirm | Displays (draft, pending, countdown) | **Dies with the qs engine.** |
| Saved display rules | Settings.opts.displays, turned into settings.lua by Settings using Displays.rule | |

### 2. Findings

#### Critical

**C1. Wi-Fi passphrase in argv, readable by every local user.**
- Where: Network.qml:59-61 runs `["iwctl","--passphrase",passphrase,"station",device,"connect",name]`. Severity: critical (security). Breaks §7 "never secrets in arguments".
- `/proc` on this machine is mounted without `hidepid` (I checked `/proc/mounts`). So any user, including system users such as `greeter`, can read the passphrase from `/proc/<pid>/cmdline` for the whole connect, which takes seconds.
- TODO.md says "visible to the user's own processes"; it is visible to *all* processes.
- The secret also stays in `action.command`, a QML property that keeps it until the next action (Network.qml:55).
- Fix: an iwd agent over D-Bus.
  - Register a `net.connman.iwd.Agent` object with `AgentManager.RegisterAgent`.
  - Call `Network.Connect()` on the network's object path.
  - Answer `RequestPassphrase` with the secret held in memory for that one request, then wipe it.
  - Never put the secret in a QML property. In the short term at minimum, clear `action.command` after it exits.
  - This belongs in oblio-core: QtDBus can export the agent object, QML cannot.

**C2. Tracked notifications leak.**
- Where: Notifications.qml:79 (`n.tracked = true` for every notification), :38-42 (the only release path is hideToast), :96 (`slice(0, keep)`), :98 (DND skips the toast). Severity: critical (leak). Breaks §8 "stale entries are removed".
- With Do Not Disturb on, a non-critical notification never becomes a toast, so `hideToast` never runs. The server object, including its image data, stays tracked until the app closes it, which most apps never do, or until a reload.
  - Transient ones are not even stored, so nothing can ever release them.
- Entries pushed out of the 100-entry history by `slice(0, keep)` are never dismissed either. Their `live[key]` and server objects stay forever.
- Fix:
  - Release (`expire()`) when an entry is not shown and is transient.
  - In the history store, dismiss whatever falls off the cap.
  - In C++, the store's remove path owns the release.

**C3. Possible history loss: own writes plus `watchChanges` plus `reload()` (uncertain).**
- Where: Notifications.qml:116-121. Severity: critical *if confirmed*. Breaks §2 and §7 (re-read only what changed; no lost state).
- Each `store.items =` triggers `adapterUpdated`, then `writeAdapter()`. With `watchChanges: true` and `onFileChanged: reload()`, the shell's own write can come back as a file-change event.
- If two notifications arrive close together, `reload()` from write #1 can land after `items` was set for #2 but before write #2 finishes. That puts the older array back into `store.items`.
  - Load from file does not emit `adapterUpdated`, so #2 is never written again.
- I could not verify whether Quickshell suppresses watch events for its own writes; the source is not on the machine. Test: send a burst of 20 `notify-send` and count the entries.
- Fix: one owner with no self-watch. A C++ `NotificationStore` writes with QSaveFile, debounced, and does not watch its own file. In QML, drop `watchChanges` and `onFileChanged` (nobody else writes this file).

#### Major

**M1. Network polls forever.**
- Where: Network.qml:68-74. Breaks §7 "event-driven first" and §9 lightness budget.
- The network widget is in the default bar (Settings.qml:158), so `holders.length > 0` is always true.
- Result: 3 processes every 6 s (networkctl, busctl GetManagedObjects, busctl GetOrderedNetworks), every 2.5 s while the popup is open. That is about 43,000 fork/execs a day when idle. Each query is cheap (about 3 ms; the iwd JSON is 4.5 KB), but every run is a fork, a wakeup and a JSON parse on the GUI thread.
- State lags up to 6 s, for example the bar icon after a disconnect.
- Fix: QtDBus in oblio-core.
  - iwd: ObjectManager `InterfacesAdded`/`Removed` plus `PropertiesChanged` on Station, Device and Network.
  - Connected network's strength: `Station.RegisterSignalLevelAgent` with the 4 thresholds already used in `bars()`.
  - Network list: `GetOrderedNetworks` only when `Scanning` goes false.
  - Cable: networkd `org.freedesktop.network1` Link `PropertiesChanged` (OperationalState, CarrierState).
  - No timers left.

**M2. Brightness polls sysfs at 1 Hz forever.**
- Where: Brightness.qml:36. The widget is in the default bar, so `users > 0` always.
- The header says "sysfs doesn't announce changes". That is likely wrong: the backlight class emits a `change` uevent and `sysfs_notify` on `actual_brightness` when brightness is set (from my kernel knowledge; I did not test it here).
- Fix: a C++ `Backlight` watching the udev netlink monitor (subsystem backlight) or `poll(POLLPRI)` on `actual_brightness` via QSocketNotifier. That would also feed the planned brightness OSD.

**M3. Brightness: two writers that may control different devices.**
- Where: Brightness.qml:31 (`ls /sys/class/backlight | head -n1`, alphabetical) versus binds.lua:104-105 (`brightnessctl -e4 -n2 set 5%+` with no `-d`, so brightnessctl's own default). Breaks §2 (one owner) and §2/§13 (no rule in two places).
- The `-e4 -n2` curve is also written in two places (the 0.25 exponent at Brightness.qml:20 and binds.lua).
- On laptops with `acpi_video0` plus `amdgpu_bl0`/`nvidia_0`, the bar can show one device while the keys change another, and alphabetical order picks `acpi_video0`, which is often the dead one. This machine has only `amdgpu_bl1` (type raw), so the bug is untested here. It conflicts with "works on any hardware".
- Fix:
  - Pick the device by sysfs `type`, preferring firmware, then platform, then raw, as the kernel's ABI doc says.
  - Have both the keys and the bar go through one owner: the keys call `qs ipc call brightness step 5`, or the core's invokable.
  - Write through logind `org.freedesktop.login1.Session.SetBrightness("backlight", dev, raw)`: async QtDBus, no root, no process.

**M4. Display confirm/revert does not survive a reload or crash.**
- Where: Displays.qml:139-170 and 186-197. Breaks §2 (optimistic UI needs reconciliation and a deadline that holds) and §8 (reload).
- `pending` and `countdown` live in the qs engine. If qs reloads (setup, a file save) or crashes during the 15 s, the new mode stays live, never confirmed and never reverted. The case that needs the revert most, a bad mode that makes the screen unusable, is exactly the one where the shell may be gone.
- A Hyprland reload during the 15 s silently restores the kept state while `pending` still counts down. "Keep" then saves a config that is no longer live.
- Fix: move the try/keep/revert into Hyprland Lua, the same deadline pattern windows.lua uses.
  - `oblio.display_try(key, rule, previous_rule, seconds)` arms an `hl` timer.
  - `oblio.display_keep(key)` cancels it.
  - The shell only shows the countdown, reading it from the oblio-fx channel or from its own timer as a display.
  - Lua state dies with a Hyprland reload, which re-reads settings.lua: the right result.

**M5. Display draft can be applied to the wrong monitor after a hotplug.**
- Where: Displays.qml:21-22 and :30. `selected` is an index; `current = monitors[min(selected, len-1)]`. `discard()` only runs on `selectedChanged`, not when `monitors` changes.
- If the selected external monitor is unplugged while a draft exists, `current` becomes another monitor. `edited = base(new) + draft(old)`, and the Apply banner applies the old monitor's resolution, scale and rate to the new one.
- Fix: select by `key(m)`, and discard the draft whenever the key of `current` changes.

**M6. Settings ↔ Displays cycle; Lua built in several places.**
- Where: Settings.qml:91 calls `Displays.rule`, while Displays.qml:112, 158-160 and 176-178 read and write `Settings.opts.displays`. Breaks §1 "no circular service dependencies".
- Fix: the monitor-rule builder (and `luaString`) moves to a leaf module that both import (a `HyprLua` helper singleton), or Displays writes its own section of settings.lua.

**M7. Notification history is a JS array copied and rebuilt on every change.**
- Where: Notifications.qml:23-26 and :96. Breaks §5 (models for system-backed lists) and §4 (no QVariantList-style properties).
- `history = Array.from(store.items)`; `unread` is a full `filter`; every new notification rebuilds the array, re-serialises the whole file, and the bell's ScriptModel diffs it.
- `live` is a JS map rebuilt with `Object.assign` per notification (:91) and on every tracked change (:106-112, O(n·m) with `includes`).
- Fix: a C++ `NotificationModel` (QAbstractListModel, key role), described in section 4.

**M8. Expired toasts are reported to apps as "dismissed by the user".**
- Where: Notifications.qml:41 (`n.dismiss()` in hideToast). Toasts.qml:65-73 calls `leave()` both on timeout and on ×.
- The spec has separate reasons: expired = 1, dismissed = 2. Quickshell has `expire()` (qmltypes line 215). Some apps treat "dismissed" as "the user saw it".
- Fix: `hideToast(key, reason)` with an enum; on timeout call `expire()`.

**M9. Unit of `expireTimeout` (uncertain).**
- Where: Notifications.qml:33-36 does `Math.max(t, shortestTimeout /*3000 ms*/)`.
- As I recall, Quickshell documents `expireTimeout` in **seconds**. If so, every app timeout becomes 3 s (5 s → `max(5, 3000)` → 3000 ms), and long timeouts are ignored.
- Verify: log `expireTimeout` for `notify-send -t 10000`.
- Also, spec value 0 ("never expires") is treated as the 7 s default. That may be intended; it is not documented.

**M10. Updated notifications may keep stale text (uncertain).**
- Where: Notifications.qml:81 relies on `notification` being emitted again with the *same object* when an app replaces a notification (`replaces_id`).
- If Quickshell instead updates the object in place without re-emitting, the entry (a plain copy) and the toast keep the first summary and body, for example progress notifications.
- Verify: `notify-send -p`, then `notify-send -r ID`.
- Fix: bind the toast to the live object while it exists, or update the entry on the object's property-changed signals.

**M11. Notifications are lost on every reload.**
- Where: Notifications.qml:70 (`keepOnReload: false`). Breaks §8.
- Every setup run or file save drops all toasts and all actions of live notifications. The history keeps the entries, but they can no longer be acted on.
- Fix: `keepOnReload: true`, and rebuild `live` at start from `server.trackedNotifications` (the key already ends in `-<n.id>`).

**M12. Battery alerts go through a helper process back into the shell itself.**
- Where: Battery.qml:37-39. Breaks §9 (no helper process per action) and §7 (exit status ignored).
- `notify-send` is spawned to deliver a D-Bus Notify to the same qs process. At startup it can race the server's name registration (uncertain), and then it may D-Bus-activate another daemon or fail silently.
- Desktop.qml:432 and :436 do the same.
- Fix: an internal `Notifications.post({app, summary, body, urgency, icon, transient})` that creates the entry directly. windows.lua keeps notify-send, since it has no other channel.

**M13. Battery alerts repeat when they shouldn't.**
- Where: Battery.qml:43-56. Breaks §8 (idempotent and duplicate-safe).
- There is no hysteresis: a percentage jittering 20↔21 fires a new critical alert at every crossing.
- `Component.onCompleted` runs on every qs *reload*, not only at start, so each setup or file save while the battery is low adds another critical alert.
- Dragging the Low level slider in BatteryPage flips `low` back and forth and fires alerts while dragging.
- Fix:
  - Hysteresis: re-arm only after the level moves 3 % past the threshold, or after the state changes.
  - Keep "already alerted for this discharge" in a small state file or in core.
  - Read the thresholds only on release.

**M14. Brightness has a stringly, process-per-step API.**
- Where: Brightness.qml:22-27 and 38-45. Breaks §3/§7 (typed API, check exit status) and §9.
- `set("40%" | "5%+" | "5%-")` passes brightnessctl syntax up into the widgets.
- A slider drag spawns about 16 `brightnessctl` processes a second; exit status is never read.
- `reread` 120 ms later is a guessed wait, not an observation.
- `users` is a public mutable int that widgets change with `++` and `--`.
- Fix: `setPercent(int)` and `step(int)`; the write goes through logind (M3); the change is observed by event (M2); activity via hold/release or none at all (events cost nothing).

**M15. User picture copy fails silently; Pictures path is hard-coded.**
- Where: User.qml:33-45. Breaks §7 (check exit status, no shell strings) and §6 (typed).
- `onExited: root.version++` runs whether `cp` succeeded or not, and no error is ever shown.
- The `sh -c` arguments are passed as positional `$1`/`$2`, so it is injection-safe, but it is still a shell plus 3 processes for one file copy.
- `currentFolder` hard-codes `$HOME/Pictures` (:31), ignoring XDG.
- Fix:
  - Check `exitCode`; expose `error`.
  - In core: `QFile::copy` to a temp file, then rename (or QSaveFile), on QtConcurrent.
  - Use `StandardPaths.writableLocation(StandardPaths.PicturesLocation)` from `import QtCore`. That is plain QML, no process.

**M16. Network errors and duplicates.**
- Where: Network.qml:52-58, :62, :136-147; widget Network.qml:95-100 and 162.
- `run()` returns `false` silently while another action runs. The widget ignores the return value and closes the password row (`list.asking = ""`), so the typed password is dropped and nothing happens.
- Errors are iwctl's raw stderr text.
- Networks are keyed by **name** in ScriptModel. Two networks with the same SSID but different security collapse into one row, and `find()` returns the first.
- `8021x` networks get a password prompt that `--passphrase` cannot satisfy; enterprise needs a provisioning file.
- Fix: in the core model, use the iwd object path as the key; give actions a busy *phase* (enum) and a `failed(code)` signal; offer no password row for enterprise networks.

**M17. Parse failures are swallowed silently.**
- Where: Network.qml:85 (`catch (e) {}`), :133, Displays.qml:213. Breaks §3/§8 (never swallow a failure).
- networkd or hyprctl output that does not parse leaves stale state with no log line.
- Fix: a logging category (`oblio.network` / `oblio.displays`) and an `available` property per backend.

**M18. Two hand-written copies of the draft/edited/dirty pattern.**
- Where: Displays.qml:24-31 and Wallpaper.qml:23-29. Breaks §2 (no rule in two places).
- Each has its own `JSON.stringify` deep comparison, run on every binding pass.
- Wallpaper's folder (Wallpaper.qml:76) bypasses the draft and saves at once, unlike the pictures.
- Fix: one `controls/Draft.qml` (or a QML component in services) with `applied`, `draft`, `edited`, `dirty`, `edit()`, `discard()`, comparing keys shallowly.

**M19. Picker state per service, hard-wired into SettingsPanel.**
- Where: User.qml:22-40, Wallpaper.qml:47-80, SettingsPanel.qml:152 (`hidden: Wallpaper.picking || User.picking`).
- Every new file picker has to edit SettingsPanel.
- `picking` stays `true` if the dialog dies without `accepted`/`rejected` (uncertain).
- Fix: one `Picker` service, `pick({title, filters, folder, kind}) → signal picked(path)`, holding the single `picking` state.

#### Minor

**m1. `xdg-user-dir` process at start.**
- Wallpaper.qml:82-86 runs `xdg-user-dir PICTURES`; Desktop.qml:956 runs `xdg-user-dir DESKTOP`.
- `folder` changes shortly after start: `~/Pictures/Wallpapers`, then the XDG path. That makes an open folder grid reload twice.
- Fix: QtCore `StandardPaths`, which reads user-dirs.dirs itself.

**m2. Inconsistent file URL building.**
- `Apps.icon` (Apps.qml:21) and `User.faceUrl` (User.qml:20) build `"file://" + path` without encoding, so paths containing `#`, `?` or `%` break.
- `Wallpaper.url` (Wallpaper.qml:40) encodes correctly.
- Desktop.qml uses `Wallpaper.url` and `isImage` as general helpers, which is a layering smell.
- Fix: one `Paths` helper: `toUrl`, `fromUrl`, `pretty`, and `isImage` via QMimeDatabase in core.

**m3. Battery duration rounding.**
- Battery.qml:23-31: `duration(7170)` gives "1 h 60 min" and `short(7170)` gives "1:60".
- Fix: round the total minutes first, then split into hours and minutes.

**m4. Battery "Charged" alert may never fire at 100 %.**
- Battery.qml:44: at 100 % UPower usually reports FullyCharged, which is not counted as `charging`. Slightly uncertain.

**m5. Untyped Battery device; UI strings in the service.**
- Battery.qml:14 `property var device` should be a typed UPowerDevice.
- Battery.qml:32-35: UI strings live in the service (`state` "Fully charged" and so on) while widgets also capitalise them (BatteryPage.qml:15). The service should expose an enum and leave wording to the view.

**m6. `ago()` shows only the time for older notifications.**
- Notifications.qml:61-64: anything older than an hour shows just "HH:mm", with no date. A notification from yesterday reads like one from today.

**m7. Notifications timer runs while nothing is shown.**
- Notifications.qml:30: the 30 s `now` timer runs whenever the history is non-empty (in practice always), even with no card and no bell popup open.
- Fix: run it only while the bell popup or a toast is visible.

**m8. Notification bodies render with StyledText.**
- NotificationCard.qml:105 and :114: any app's body is rendered as StyledText, and links of any scheme open on one click. `<img>` in StyledText may load remote images (uncertain).
- History also keeps bodies (OTP codes, messages) in plain JSON. Mode 644, but ~ is 700.
- Fix: limit link schemes to http(s) and mailto, and strip `<img>`.

**m9. Network state oddities.**
- Network.qml:125: `pending` (a var holding the iwd network map) is declared after use, and its name collides with Displays' `pending`, which means something else.
- `networks` and `pending` are `var`, so they emit a change on every poll even when nothing changed. Every delegate then re-runs `find` (widget :100), O(n²) per poll.

**m10. One Wi-Fi device; no real "online" check.**
- Network.qml:102 uses only the first Wi-Fi device.
- `online` (:42) means "Wi-Fi associated or cable routable", not routable over Wi-Fi.

**m11. Fire-and-forget scan.**
- Network.qml:66: `scan()` uses execDetached with no result. Scanning only shows through polling.

**m12. Synchronous sysfs reads.**
- Brightness.qml:34-35: `blockLoading: true` makes sysfs reads synchronous on the GUI thread. They are tiny, but some backlight drivers are slow.

**m13. Shell plus pipe to list a directory.**
- Brightness.qml:31: `sh -c "ls | head -n1"` is a shell and a pipe to list one directory.

**m14. Dead implicit-keep branch.**
- Displays.qml:145-146: `apply()` silently `keep()`s another monitor's pending change. The UI cannot reach this today (the banners hide), but it is an unconfirmed keep path.
- Displays.qml:173-184: `reset()` applies with no confirm and revert at all.

**m15. Countdown rebuilds the whole pending object every second.**
- Displays.qml:186-197: `pending` is replaced every second (`Object.assign`) just to decrement `left`, which re-evaluates every binding on `pending`.
- Fix: a separate `int secondsLeft`.

**m16. Displays reacts to every Hyprland event.**
- Displays.qml:218-223: a JS regex runs on *every* Hyprland raw event for the shell's whole life (Displays is created by Settings at start).
- It refreshes on `monitoradded` and `monitoraddedv2` both; the 150 ms timer happens to coalesce them.
- After a dispatch, the 150 ms wait (:199-206) is a guess, not an observed event.

**m17. Stale comment.**
- Displays.qml:35: "same as oblio.display_key in monitors.lua". No such function exists (I grepped). The key logic exists only here.

**m18. Lua string quoting misses newlines.**
- Displays.qml:125: `luaString` escapes `\` and `"` but not newlines.

**m19. Disabled monitors may have no valid mode (uncertain).**
- `config()` (Displays.qml:111-123) on a monitor reported as disabled: if hyprctl gives it 0×0, re-enabling it writes `mode = "0x0@60"`. Needs a test with a headless output.

**m20. Magic numbers.**
- Displays: 115 ppi; the scale list `[1..3]`; 120..360; 0.005; 150 ms.
- Network: `bars` thresholds -6000/-6700/-7500; 2500/6000 ms.
- Brightness: 60/120/1000 ms; 0.25.
- Notifications: 30000.
- Breaks §3 "No magic numbers". Name them, or comment them where a measurement backs them.

**m21. All 68 functions are untyped; 20 `var` properties.**
- Breaks §6. Details in section 6.

**m22. Apps dependency hack and search.**
- Apps.qml:13: `DesktopEntries.applications.values` as a bare statement is the documented dependency hack; qmllint flags it as `confusing-expression-statement`.
- Apps.qml:46-65: `search()` lowercases, splits and sorts every entry on every keystroke in JS. Fine at about 200 entries; a candidate for a C++ filter model only if measured.
- Apps.qml:69-79: `installed` re-runs on every toplevel change while bound (it is only bound by TargetPicker, so it is cheap).

**m23. Tooling cannot resolve the singletons.**
- qmllint reports "Type X not declared as singleton in qmldir" for every service and cannot resolve `Settings.opts`, because Quickshell generates the qmldir at runtime.
- So §11's lint gate cannot work on services/ until oblio-core's real module (or a generated qmldir) exists.

### 3. Duplication and inconsistency across files

- **"Active while shown"** is done three ways:
  - Network: `holders`/`listers` object arrays with `hold`/`release`/`listing`.
  - Brightness: a public `int users` with `++`/`--` from the widget.
  - Notifications: a 30 s timer gated on `history.length` (no hold at all).
  - Pick one; with events it mostly disappears.
- **Draft/edited/dirty/apply/discard:** Displays and Wallpaper, each with JSON.stringify comparison (M18).
- **Picker plus `picking` flag:** User and Wallpaper, OR'd together in SettingsPanel (M19).
- **file:// ↔ path:**
  - Wallpaper.url/path encode properly.
  - User builds the URL inline and decodes inline (:20, :35).
  - Apps.icon does not encode (:21).
  - Desktop.qml has 5 more inline copies (:462, :563, :579, :602, :856).
- **XDG directories:**
  - Wallpaper: `xdg-user-dir PICTURES` process.
  - User: hard-coded `$HOME/Pictures`.
  - Desktop: `xdg-user-dir DESKTOP` process.
  - Settings: its own `XDG_CONFIG_HOME` fallback.
- **Self-notification through notify-send:** Battery, Desktop ×2 (and windows.lua, where it is justified). No internal post API.
- **Brightness curve and device:** Brightness.qml (-e4/-n2, first device alphabetically) versus binds.lua (-e4/-n2, brightnessctl's default device).
- **Error reporting:**
  - Network: `error` string from raw stderr.
  - Displays: swallowed.
  - User: ignored exit code.
  - Brightness: ignored exit.
  - Battery: ignored exit.
  - Notifications: no `loadFailed`/`saveFailed` handling, so a corrupt notifications.json is silently overwritten by the next write.
- **One action at a time:**
  - Network: `run()` returns false silently.
  - Displays: `refreshTimer` restarts while the query runs.
  - SystemTheme: debounce restart.
- **Time formatting:** Battery.duration/short versus Notifications.ago, each with its own rounding.
- **Name sorting:** Apps uses `localeCompare` (no numeric order); Desktop has `compareNames` for numeric order.
- **"pending"** means a network map in Network and an unconfirmed change in Displays.
- **Hyprland Lua built as strings in several services:** Displays.rule, Settings.hyprLua, Styles.hyprRules. Displays.rule is at least the single place for monitor rules.

### 4. Backend split

| Logic | Target | API |
|---|---|---|
| iwd + networkd state, actions, passphrase | **oblio-core adapter + model** (`Oblio.Core`), with a thin services/Network.qml wrapper | See *NetworkService* below. |
| Network popup UI state (asking, armed, two-click confirm) | stays in the QML view | |
| Notification server (D-Bus) | stays in Quickshell's NotificationServer, inside a thin services/Notifications.qml | Wrapper forwards to the store; `keepOnReload: true`; release policy (expire vs dismiss). |
| Notification history and unread | **oblio-core model + store** | See *NotificationModel* below. |
| Toasts list, countdown | stays in QML (UI state): a small ListModel in the wrapper; the countdown stays in Toasts.qml | |
| Internal "post a notification" | thin QML service function | `Notifications.post(app, summary, body, urgency, icon, transient)` |
| Battery state | stays a thin QML wrapper (Quickshell UPower is native) | Expose `enum BatteryState` instead of strings; alerts with hysteresis using `post()`. |
| Backlight | **oblio-core singleton service** | See *Backlight* below. |
| Brightness keys | binds.lua → `qs ipc call brightness step ±5`, or core | One writer. |
| Monitors query | core adapter later (raw Hyprland socket `j/monitors all`, no process), or `Hyprland.refreshMonitors()` plus `lastIpcObject` if that includes disabled monitors (uncertain) | `MonitorModel` (roles: key, name, label, builtin, inches, width, height, rate, scale, transform, mirrorOf, disabled, modes). |
| Mode and scale math | can stay in QML; move into MonitorModel only if it shows up in measurements | `Q_INVOKABLE QList<qreal> scales(QSize)`, `rates(key, QSize)`, `recommendedScale(key, QSize)` |
| Display try/keep/revert | **Hyprland Lua** (monitors module), not QML and not C++ | `oblio.display_try(key, rule, previous, secs)`, `oblio.display_keep(key)`, `oblio.display_revert(key)`; countdown reported over the oblio-fx channel. |
| Display draft | stays in QML (shared Draft component) | |
| User full name, face copy | core, small; low priority | `UserInfo { QString name CONSTANT; QString fullName CONSTANT; QUrl faceUrl NOTIFY; Q_INVOKABLE void setFace(QUrl); signal faceFailed(QString) }` (getpwuid_r once; copy on QtConcurrent, temp + rename) |
| XDG paths, URL helpers, image check | QML `import QtCore` StandardPaths now; later core `Paths` | `Paths { QString pictures, desktop, home CONSTANT; Q_INVOKABLE QUrl toUrl(QString); QString fromUrl(QUrl); QString pretty(QString); bool isImage(QString) /* QMimeDatabase */ }` |
| Wallpaper draft, pickers | stays in QML; shared Picker service | `Picker.pick(kind, title, filters, folder)`, `signal picked(path)`, `bool picking` |
| App lookup, icons | stays QML (Quickshell DesktopEntries) | |
| App search | core `AppSearchModel` only if measured (QSortFilterProxyModel with a rank role over the entries) | |

**NetworkService (oblio-core)**
- Properties:
  - `bool available` (iwd present)
  - `bool cablePlugged`, `bool wired`
  - `bool wifiPresent`, `bool wifiPowered`
  - `WifiState state` (enum: Off, Disconnected, Connecting, Connected, Disconnecting, Roaming)
  - `QString ssid`, `int strength` (0..4, via SignalLevelAgent)
  - `bool scanning`
  - `QString busyNetwork`
  - `NetworkModel* networks` (CONSTANT)
- Invokables (async; results observed through state changes):
  - `connectTo(QString id)`
  - `connectWithPassphrase(QString id, QString passphrase)`: the passphrase is handed to the agent for that single request, then cleared.
  - `disconnect()`, `forget(QString id)`, `setWifiPowered(bool)`, `scan()`
- Signal: `actionFailed(QString id, Error code, QString message)`
- NetworkModel roles (key = iwd object path, the `id`): `id`, `name`, `security` (enum Open/Psk/Enterprise), `known`, `connected`, `strength`, `hidden`.
- Uses `beginInsertRows`/`beginRemoveRows` and `dataChanged` limited to the changed roles.

**NotificationModel (oblio-core)**
- QAbstractListModel, newest first.
- Roles: `key`, `app`, `icon`, `summary`, `body`, `image`, `time` (QDateTime), `critical`, `transient`, `unread`.
- Properties: `int count`, `int unread`, `QDateTime readAt`, `int capacity`.
- Invokables: `add(Entry)` returns the dropped keys (so the wrapper releases their live objects), `update(key, Entry)`, `remove(key)`, `clear()`, `markRead()`.
- Storage: loaded and saved off the GUI thread; QSaveFile; debounced; versioned schema; corrupt file → `.bak` plus a log line; no self-watch.

**Backlight (oblio-core)**
- Properties: `bool present`, `QString device`, `int percent` (perceptual, exponent 4 in one place), `int raw`, `int max`.
- Invokables: `setPercent(int)`, `step(int)`. Writes coalesced to one per frame through logind `SetBrightness`, async.
- Change signal driven by the udev or POLLPRI watch; no timer.

Not moving: Battery (UPower is native), Apps lookup (DesktopEntries is native), the Wallpaper and Display drafts (UI state).

### 5. Target structure and conventions

```
desktop/core/src/
  network/   IwdAdapter (ObjectManager+signals), IwdAgent (passphrase), NetworkdAdapter (Link props),
             NetworkModel, NetworkService (QML_SINGLETON)
  notify/    NotificationModel + NotificationStore (QSaveFile, worker)
  backlight/ Backlight (udev/POLLPRI watch, logind SetBrightness)
  common/    Paths (XDG, url<->path, mime), Log categories
desktop/oblio-shell/services/   thin wrappers, unchanged public names:
  Network.qml        -> NetworkService passthrough (+ nothing else)
  Notifications.qml  -> NotificationServer + toasts + post() + release policy; history = core model
  Battery.qml        -> UPower projection, enum state, alert hysteresis via Notifications.post
  Brightness.qml     -> Backlight passthrough; ipc handler "brightness step N" for binds.lua
  Displays.qml       -> monitors (core model or Hyprland IPC), Draft, try/keep via oblio.display_* Lua
  Wallpaper.qml      -> Draft + Picker + Paths
  User.qml           -> UserInfo (or getent once) + Picker
  Apps.qml           -> unchanged
  Picker.qml, (controls/)Draft.qml   shared
desktop/config/hypr/modules/monitors.lua   display_try / display_keep / display_revert with a deadline
```

Conventions for a new I/O feature in this area:
1. A header contract in the service file: what it owns, what it exposes, how it fails (`available`, error signal), what it does on reload.
2. State comes from events: D-Bus signals, udev, inotify, Hyprland events. Never a timer and a process. If polling is truly unavoidable, it runs only while shown, through one shared hold/release mechanism, with a coarse interval named as a constant.
3. No helper process for reading state, and no process per user action when a D-Bus or library call exists. Any process left is an argument list (no `sh -c`), has its exit code checked, carries no secrets in argv, and is wrapped with `setpriv --pdeathsig` if long-lived.
4. Typed API: enums for states and phases, typed invokables (`setPercent(int)`, not `set("5%+")`), lists as models keyed by a stable platform id (an object path, not a display name).
5. Actions are intent → request → observe. "Busy" is a phase that the platform's answer ends, with a deadline. Failures arrive as a signal with a code; the view decides the wording.
6. Anything with a safety deadline that must outlive a shell reload or crash (display revert) lives below the shell: Hyprland Lua or core.
7. Persistence: one file per owner, written through one store (QSaveFile, debounced, schema version, corrupt-file policy). No own-file watching.
8. Shared helpers are used, not re-implemented: Paths (URLs, XDG), Draft, Picker, `Notifications.post`, the monitor-rule builder.
9. Reload test: N reloads with the fd, thread and process count and RSS flat, and no duplicate alerts or notifications.

### 6. Numbers

| File | Lines | Process | execDetached | Timers | `var` props | Functions (typed) | JSON on GUI thread |
|---|---|---|---|---|---|---|---|
| Network | 163 | 4 (links, objects, ordered, action) | 1 (iwctl scan) | 1 | 4 (holders, listers, networks, pending) | 12 (0) | 3 parse per poll cycle |
| Notifications | 128 | 0 | 0 | 1 | 4 (history, toasts, live, store.items) | 10 (0) | JsonAdapter whole-file serialise on every change, re-parse on every file change |
| Battery | 57 | 0 | 1 (notify-send) | 0 | 1 (device) | 5 (0) | 0 |
| Brightness | 47 | 1 (sh -c ls\|head) | 1 (brightnessctl) | 3 | 0 | 1 (0) | 0 |
| User | 52 | 2 (sh cp/chmod/mv, getent) | 0 | 0 | 0 | 1 (0) | 0 |
| Apps | 80 | 0 | 0 | 0 | 1 (installed) | 5 (0) | 0 |
| Wallpaper | 87 | 1 (xdg-user-dir) | 0 | 0 | 4 (applied, draft, edited, extensions) | 9 (0) | 2 stringify per `dirty` evaluation |
| Displays | 226 | 1 (hyprctl monitors all -j) | 0 | 2 | 6 (monitors, pending, current, base, draft, edited) | 25 (0) | 1 parse per refresh; 2 stringify per `dirty` evaluation |
| **Total** | **840** | **9** | **3** | **7** | **20** | **68 (0 typed)** | |

**Processes and what they run**

| Command | When | Rate |
|---|---|---|
| `networkctl list --json=short` | poll | every 6 s (2.5 s while the popup is open), **always on with the default bar** |
| `busctl … GetManagedObjects` | poll | same |
| `busctl … GetOrderedNetworks` | poll | same |
| `iwctl … connect/disconnect/forget/set-property` | per action | |
| `iwctl station … scan` | each time the popup opens | |
| `sh -c "ls /sys/class/backlight \| head -n1"` | once at start | 2 processes |
| `brightnessctl -e4 -n2 -d DEV set ARG` | per step | up to ~16/s while dragging |
| `getent passwd $USER` | once at start | |
| `sh -c 'cp; chmod; mv'` | per picture change | |
| `xdg-user-dir PICTURES` | once at start | |
| `hyprctl monitors all -j` | at start, on monitor and configreloaded events, on each settings-panel open, 150 ms after each display dispatch | |
| `notify-send` | per battery alert | |

**Timers and their intervals**

| Timer | Interval | Runs |
|---|---|---|
| Network poll | 6000 / 2500 ms, repeat | permanently with the default bar |
| Notifications `now` | 30000 ms, repeat | permanently once any history exists |
| Brightness poll | 1000 ms, repeat | permanently with the default bar |
| Brightness throttle | 60 ms, one-shot | |
| Brightness reread | 120 ms, one-shot | |
| Displays countdown | 1000 ms, repeat | only while a change is pending |
| Displays refreshTimer | 150 ms, one-shot | |

Steady-state idle cost with the default bar is about 0.5 process spawns/s (network) plus 1 sysfs read/s (brightness) plus a wakeup every 30 s. Every one of these can be event-driven.

**Long-running processes:** none in this scope, so no orphans on qs exit. Whether Quickshell kills an iwctl `connect` that is still running when a reload destroys its Process object is uncertain.

**qmllint:** no real errors. Only the missing-qmldir singleton warnings, unresolved `Settings.opts`, `UntypedObjectModel.values`, and the Apps.qml:13 expression statement.


---

## DT · Desktop icons

Finding IDs in this section are local: `C1` here is `DT-C1` everywhere else in this file.

I read every file in scope in full, along with PRACTICES-C, AGENTS, DESKTOP and OBLIO-CORE. Outside the scope I also read the callers and dependencies: Windows.qml, shell.qml, Apps.qml, Wallpaper.qml, Menus.qml, DockMenu.qml, TextBox.qml and Popover.qml.

Nothing was run against the session and no file was changed. Findings marked **(uncertain)** come from reading the code only and were not tested.

---

### 1. Structure

#### Files
| File | Lines | Role |
|---|---|---|
| `desktop/oblio-shell/services/Desktop.qml` | 964 | One singleton holding everything: folder discovery, watching, listing and parsing, thumbnails, launchers, layout and positions, selection, keyboard ownership, file operations, clipboard, drag/drop, carry, persistence, IPC |
| `desktop/oblio-shell/desktop/DesktopWindow.qml` | 217 | One Bottom-layer PanelWindow per screen. Reports its area, maps keys (`key()`), draws the rubber band, takes drops, shows the grid landing outline, holds the names layer (one MultiEffect), Repeater over `ScriptModel{Desktop.onScreen[name]}` |
| `desktop/oblio-shell/desktop/DesktopIcon.qml` | 367 | Delegate: picture or icon, label reparented into the names layer, selection card, tooltip, rename field, carry/lift/glide motion, fade in/out, a Wayland drag source, a DropArea on folders. It also loads launcher files (FileView) and writes the result into the service |
| `desktop/oblio-shell/desktop/DesktopMenu.qml` | 253 | File menu, desktop menu and the three prompts (open many / erase / untrusted launch). Runs its own `gio mime` Process |
| `desktop/config/hypr/modules/windows.lua` 532-546 (+ `focus_quietly` 91-97, `shell()` 61-73, the save wrapper 555-564) | ~25 | `oblio.desktop_keys(on)` and a non-consuming `mouse:272` bind that refocuses the active window while the desktop holds the keys |
| `desktop/oblio-shell/services/Parts.qml` 23-39 | 17 | The `desktop` part: namespace and options (enabled, placement, arrange, iconSize, spacing, labelLines, hidden) |

#### Map of services/Desktop.qml
| Lines | Part | Contents |
|---|---|---|
| 1-13 | header | |
| 24-39 | lifecycle | `home`, `folder`, `enabled`, `restart()`, `option()` |
| 41-54 | cell metrics | iconSize, spacing, labelLines, `labelGap 4`, cellWidth (×1.5), cellHeight, FontMetrics, `labelFont` |
| 56-87 | entries + sorting | `info` (JS map, path → entry), `paths` binding (filter hidden + sort), `sorted()`, `compareNames()` |
| 89-107 | screens | `areas`, `setArea`, `removeArea`, `primary` |
| 109-163 | grid geometry | pitch, columns/rows, cellX/Y, `fit`, `occupancy()` (closure with Sets), `firstFree`, `nearestFree` |
| 165-262 | layout | placed, onScreen, borrowed, started, leaving, quiet, `leave` timer, `waited` timer, `relayout`, `layout()` (98 lines: positions deep clone, keep-arranged, new files, borrowing, pruning expected and positions, onScreen, quiet, save) |
| 264-293 | position edits | `spot`, `place`, `keepPlaces`, `arrange` |
| 295-310 | housekeeping on change | `onPathsChanged`: prunes selection and launchers, starts renameNext |
| 312-328 | expected spots | `expected`, `expect` (30 s), `spotsNear` |
| 330-406 | selection + keyboard navigation | selection/anchor/cursor/selected, `order`, `select(how)`, selectAll, clear, `selectArea`, `neighbour`, typeAhead + `typing` timer |
| 408-424 | keyboard ownership | keyed/hasKeys/told, `keys()` → `Windows.desktopKeys` |
| 426-437 | menus and errors | `menuAsked`, `asked` signals, `tell` (notify-send), `act` (sh wrapper) |
| 439-471 | launching | open, launch, trust, openWith (sh), showInFiles (gdbus), terminalHere (alacritty), trash, erase |
| 473-509 | names | freeName, names, renaming, renameNext, rename, newFolder |
| 511-558 | transfers | `transfer`, `jobs` queue, `mover` Process (sh copy/move script) |
| 560-595 | clipboard | copy (sh + wl-copy), paste + `clip` Process (sh + wl-paste), canPaste + `pasteCheck` Process |
| 597-644 | Wayland drag/drop | dragKey, dragging, dropPaths, own, dropped, landing, droppedOn, moveIcons, `land` |
| 646-706 | carry | carry state, carryStart/Move/End/Cancel/Stop, `iconAt` |
| 707-721 | reactions to options | placement, keepArranged/lastArranged, pitch changes → `resized` |
| 723-743 | persistence | positions, loaded, `save`, `store` FileView (desktop.json) |
| 745-749 | IPC | `arrange(key: string)` (the only typed function) |
| 751-796 | pictures, icons, launchers | made, `picture`, `icon`, isLauncher, `launchers` map, setLauncher, label, languages, the `launcher()` parser, `setName` (sh + awk) |
| 798-899 | watching, listing, parsing | `watch()`, `monitor`, `parentMonitor`, `rewatch`, `look` debounce, `reader` (sh + gio info over globs, parsed in JS) |
| 901-944 | thumbnails | thumbDir, making, `makeThumbnails`, `thumbnailer` Process (sh + ffmpegthumbnailer + prune) |
| 946-963 | folder discovery | user-dirs.dirs FileView, `xdg-user-dir DESKTOP` Process |

#### Dependencies
- Desktop.qml uses Parts (options), Theme (FontMetrics, ms), Apps.themed/Apps.icon, Wallpaper.url and Wallpaper.isImage (as path helpers), Windows.desktopKeys, Hyprland.focusedMonitor and Quickshell.screens.
- DesktopWindow uses Desktop, Windows.keysTaken, Hyprland (monitorFor().lastIpcObject.reserved, refreshMonitors, toplevels), Theme and Anim.
- DesktopIcon uses Desktop, Apps, Theme, Hyprland.refreshToplevels, and the controls Card, TextBox, Tooltip, Anim and Spring. It also calls functions on `window` (takeKeys, menuAt, leavesDesktop, name, width).
- DesktopMenu uses Desktop, Parts, Apps.entry, Menus.openSettings, Popover, MenuEntry, Button and Divider.
- shell.qml creates `Variants { model: Parts.option("desktop","enabled") ? screens : [] }` and one `DesktopMenu {}`.

#### Who owns which state today
| State | Owner(s) | Problem |
|---|---|---|
| Folder path | Desktop.folder (xdg-user-dir) | |
| Entries | Desktop.info, rebuilt whole from `gio info` output | JS map, not a model |
| Launcher name, icon, takesFiles | Desktop.launchers, **filled by DesktopIcon delegates** (FileView → setLauncher) | data loaded by delegates |
| Video thumbnails | Desktop.made / making | |
| Positions | Desktop.positions ↔ desktop.json | |
| Placement result | Desktop.placed / onScreen / borrowed (derived) | |
| Transition state | Desktop.leaving / quiet / expected / started | animation state kept in a service |
| Selection | Desktop.selection / anchor / cursor / typed | |
| Renaming | Desktop.renaming / renameNext, **written by 5 sites in 4 files** | no single entry point |
| Drag in progress | Desktop.dragging, **written by the DesktopIcon delegate** | |
| Carry | Desktop.carry* | |
| Desktop has the keyboard | Desktop.keyed/hasKeys/told + Windows.desktopHasKeys + Lua `desktop_keys` | three copies |
| Screen areas | Desktop.areas, reported by DesktopWindow | |
| canPaste | Desktop | |
| "Open with" apps | DesktopMenu `apps.list` | |
| Options | Settings.opts.parts.desktop (Parts) | arrange labels repeated in DesktopMenu |

---

### 2. Findings

Severity: critical = bug / crash / data loss / leak / orphan / unsafe; major = breaks a PRACTICES-C rule at real cost; minor = style. The section of PRACTICES-C that each finding breaks is in square brackets.

#### Critical

**C1. A crafted file name may inject entries into the model, including paths outside Desktop.**
- Where: Desktop.qml:845-870, 466.
- Severity: critical if confirmed **(uncertain)**. [§7 parsers and adapters, §2]
- The `reader` parses `gio info` text line by line. `uri:` starts a new entry, and its value is URL-decoded without requiring `file://`: `decodeURIComponent(line.slice(5).replace(/^file:\/\//,""))`.
- `standard::display-name` is a STRING attribute. As far as I know it is printed raw, unlike `standard::name`, which is a byte-string and gets `\x` escapes. If so, a file whose name contains a newline followed by `uri: %2Fhome%2Ftudor%2FDocuments` produces a fake entry with path `/home/tudor/Documents` and any display name the attacker wants. Linux allows newlines in file names, and archives can carry them.
- `trash()` (466) has no folder check, so selecting that icon (or select-all) and pressing Delete would trash a path outside the Desktop folder.
- Verify in the nested HOME by creating such a name and checking what `gio info` prints.
- Fix now: drop any parsed entry whose decoded parent is not `folder`; ignore display-name lines that contain anything unexpected; apply the folder check to `trash` and `transfer` sources the way `erase` does.
- Real fix: GIO in C++ (C1 cannot happen without text parsing).

**C2. An incomplete listing deletes every saved position.**
- Where: Desktop.qml:845, 894, 244-247, 260. [§7 files, §8]
- The listing is `sh -c 'cd; echo "#listed"; gio info ... -- * .[!.]* ..?* 2>/dev/null; exit 0'`. `#listed` is printed **before** gio runs and the script always exits 0.
- Three ways this goes wrong:
  - A glob past ARG_MAX ("Argument list too long") produces no entries.
  - gio crashing or being killed mid-stream produces some of them.
  - Per-file errors drop single files silently.
- In each case `listed = true` with a partial `found`, so `layout()` deletes the positions of every missing name and `save()` writes that. The arranged desktop is lost.
- Fix: only prune after a listing that is known to be complete and successful. In C++ that is `g_file_enumerate_children`; until then, print `#listed` after gio and check gio's status.

**C3. `restart()` does not cancel work already in flight.**
- Where: Desktop.qml:31-37, 829-836, 837-899, 468-470. Bug **(uncertain reachability)**. [§8 runtime]
- `restart()` stops the monitors but not the `look` timer or a running `reader`/`thumbnailer`. Old output then overwrites `info = {}`: the old folder's icons come back, or icons reappear after the user turns them off, and thumbnailing carries on while disabled.
- Worse: a pending `look` firing after the folder became `""` runs `cd ""`. In bash that is a no-op, so the shell's working directory gets listed as desktop icons.
- With `folder === ""`, erase's guard `p.startsWith(folder + "/")` becomes `"/"` and accepts any path.
- Fix: a generation number checked in every completion; stop `look`; refuse to read or erase when `folder` is empty.

**C4. After a Hyprland reload the shell drops windows.lua messages.**
- Where: windows.lua:66-73, 94-97, 539-546, 503-508 together with Windows.qml:65-71. Bug, verified by reading the code; impact not measured. [§8 duplicate/out-of-order events]
- `shell()` increments `s.seq` in memory. Only `oblio.*` wrappers and some handlers call `save()`. "keys" messages sent from the mouse:272 hook and from the window.open focus timer are never saved.
- After `hyprctl reload`, `load()` brings back an older `seq`. Windows.qml keeps `last` and ignores `seq <= last`.
- So following `keys`, `leave`, `go` and `drop` messages are dropped until seq catches up: animations get skipped by deadlines, and the desktop keeps the keyboard.
- Fix: persist seq inside `shell()`, or have Windows.qml reset `last` on `configreloaded`, or use a seq that cannot go backwards (time-based).

**C5. A launcher runs on double-click if its executable bit is set.**
- Where: Desktop.qml:441-454, 668; DesktopMenu.qml:121-126. Unsafe; decided: see Decisions. [§7]
- "Trusted" means only the exec bit. tar and file-roller keep +x, so a `.desktop` file extracted onto the Desktop runs on double-click, showing its own Name and Icon (for example "Invoice.pdf" with a PDF icon).
- The comment "as in Files" is not accurate: Nautilus does not launch `.desktop` files, and GNOME's desktop (DING) needs exec **and** `metadata::trusted`.
- `launch()` itself never checks trust either: `gio launch` ignores the mode.
- Fix: trusted = exec + `metadata::trusted`, set by "Allow Launching". While untrusted, show the real file name and a generic launcher icon.

**C6. Transfers can be interrupted half-way and leave a partial copy under the final name.**
- Where: Desktop.qml:511-558. **(uncertain how Quickshell's Process behaves when destroyed)** [§8 shutdown, "nothing half-written"]
- The `mover` (sh + `cp -a`/`mv`) is not tied to the shell's life and has no cleanup on reload. A reload destroys the singleton, which either kills `cp -a` mid-copy or leaves it running as an orphan. The partial copy sits under its final name, and queued `jobs` are lost silently.
- Fix: FileOps in C++. Copy to a temporary name and rename at the end; on shutdown, cancel and remove the partial file.

**C7. The launcher name is written in place, non-atomically.**
- Where: Desktop.qml:794-796, plus DesktopIcon.qml:104-109. Half-written file. [§7 QSaveFile]
- `setName` does `cat "$t" > "$1"`: truncate, then write. An interruption leaves an empty or truncated launcher.
- The delegate's watching FileView can read the file mid-write: the name flashes to the file name.
- Fix: GKeyFile and QSaveFile, keeping the file's mode.

**C8. A corrupt desktop.json is silently replaced.**
- Where: Desktop.qml:735. Silent data loss. [§7 settings corrupt, §3 errors]
- The parse error is swallowed (`catch (e) {}`) and positions become `{}`. The next `layout()` gives every icon a first free cell and `save()` overwrites the file, with nothing in the log.
- Fix: on a parse error keep a `.bak`, log a warning, and do not save until the user changes something.

**C9. A rename made outside the shell moves the icon.**
- Where: Desktop.qml:244-247, 211-236, 878-893, 810. Bug, verified by reading.
- A rename in Files, or `mv` in a terminal, is seen as one file gone and one new. The old name's position is pruned, the new name gets `firstFree` on the primary screen, and the icon fades out and in at a different spot.
- `gio monitor` already reports renamed events (moves are watched by default unless `--no-moves`), but the output line is thrown away (`onRead: look.restart()`).
- The `quiet`/`expected` heuristics (497-501, 316) only cover renames made through the shell.
- Fix: in C++, `G_FILE_MONITOR_WATCH_MOVES` → `renamed(from, to)`: row identity and position move together.

**C10. A disappearing target folder leaves a carry stuck.**
- Where: Desktop.qml:678-680. Bug (rare).
- `landedInto = over !== "" && info[over].isDir` throws a TypeError if the target folder disappeared during the carry. `carryStop()` is never reached, so the icons stay translated and `carry` stays set.
- Fix: `info[over]?.isDir`; clean up first.

**C11. "Open with" can list the previous menu's apps.**
- Where: DesktopMenu.qml:33-40, 53-62. Bug.
- `apps.command` and `running = true` while an earlier `gio mime` is still running are ignored. The old result then lands in the new menu, so "Open with X" can show apps for another file type.
- Fix: a request token; ignore stale results (in C++, a synchronous or async `appsFor(type)`).

**C12. Bad URIs abort a paste or drop.**
- Where: Desktop.qml:579, 602. Bug.
- `decodeURIComponent` throws `URIError` on a malformed `%` from another app's uri-list or clipboard. Only line 856 guards against it.
- Also `clip.at` (568) is overwritten while a paste is running, and `wl-copy --clear` (582) runs before the move succeeds.
- Fix: decode in one guarded helper (C++ `QUrl::toLocalFile`); clear the cut clipboard only when the job finishes.

#### Major

**M1. Every change re-reads the whole folder.**
- Where: Desktop.qml:798-944. [§7 re-read only what changed, §5, §9]
- What one change costs:
  - Any monitor line → 100 ms debounce → `sh` + `gio info` over every file → JS parse of the whole text on the GUI thread → a brand-new `info` object.
  - `paths` re-sort: O(n log n) with two regex `match()` calls and `toLowerCase()` per comparison.
  - `layout()`: a JSON deep clone, occupancy, new `placed` and `onScreen`.
  - Every DesktopIcon re-runs `file`, `at` (always a new object, so `onAtChanged`/`follow()` runs for every icon), `selected`, `entry`, `leaving` and `label`.
  - `makeThumbnails()` starts `sh` + `mkdir` even when there are no videos.
- That is at least 4 processes per change. During a download, which emits changed events continually (rate-limited by GLib), this repeats about every second **(uncertain rate)**.
- Fix: DesktopFolder (§4).

**M2. JS maps are used where a model belongs.**
- Where: Desktop.qml:58, 90, 167-175, 314, 332, 410, 650-656, 752, 768, 904. [§5, §6]
- There are 13 map-valued state properties. Each change replaces the whole map (`Object.assign` ×11). Every delegate binds `Desktop.X[path]`, so any change re-evaluates N bindings.
- DESKTOP.md measured it: select-all = one 26-31 ms frame. The rubber band calls `selectArea` on every mouse move (DesktopWindow.qml:141).
- Fix: model roles with `dataChanged` limited to the rows and roles that changed.

**M3. A process per action.**
- Where: Desktop.qml:432, 436, 446, 449, 452, 457, 460, 464, 564, 582, 683, 571-595; DesktopMenu.qml:53. [§9 "no helper process per action"]
- There are 11 `execDetached` calls and 8 Process objects:
  - every trash, rename, mkdir and chmod is `sh` + the tool, plus notify-send when it fails;
  - every desktop right-click starts `wl-paste --list-types`;
  - every file right-click starts `gio mime`;
  - every error message starts `notify-send`, although the shell runs its own notification server.
- Fix: FileOps, Launch, FileClipboard; route errors to Notifications.

**M4. Shell scripts built as strings.**
- Where: Desktop.qml:436, 457, 544-552, 564, 574, 795, 845, 925-931 (8 × `sh -c`). [§7 argument lists]
- I checked every one: values are passed as positional arguments, never interpolated, so there is **no injection**.
- Still: the logic is untestable, the exit status is ignored (845 `exit 0`; execDetached), and one of them is an awk program.
- Fix: C++ (§4).

**M5. The "free name" rule exists twice.**
- Where: Desktop.qml:474-479 (JS) and 547-550 (sh); also 496. [§2 no rule in two places]
- JS picks a name from `names()`; sh checks the disk again and may pick a different one. That is a check-then-act race, and `expect(name)` can point at a name the file never gets.
- Fix: one `FileOps::freeName` applied at operation time, with `placed(job, src, target)` reporting the final name.

**M6. Three owners of "the desktop has the keyboard".**
- Where: Desktop.qml:410-424, Windows.qml:48-52, windows.lua:537-538. [§2 one owner]
- Fix: Windows.qml owns the boolean (it already re-sends it on reload). Desktop only reports `focused(screen, bool)`, and Windows derives "any".

**M7. Delegates load data and write service state.**
- Where: DesktopIcon.qml:104-109, 279-283, 255. [§2 delegates hold no durable state]
- Launcher Name/Icon are read by the delegate's FileView and pushed through `setLauncher`. A launcher with no live delegate (hidden, or its screen's window not built yet) has no name, so `label()`, `typeAhead`, `rename()` and the prompt text all disagree.
- `rename()` (490) renames the **file** when the entry is not loaded yet.
- Each `setLauncher` replaces the map, so loading L launchers at start costs L×N re-evaluations.
- Fix: launcher roles in DesktopFolder.

**M8. No single entry point; the service is used as an event bus.**
- Where: Desktop.renaming is written at DesktopWindow.qml:64, 93; DesktopIcon.qml:255; DesktopMenu.qml:100; Desktop.qml:308, 486. Desktop.dragging is written at DesktopIcon.qml:279, 282. Views emit the service's signals: DesktopWindow.qml:57 `Desktop.menuAsked(...)` and :94 `Desktop.asked("erase")`. [§1 one entry point, §2]
- Fix: typed functions (`beginRename(path)`, `cancelRename()`, `requestMenu(...)`). Use the existing `Menus.request` pattern for opening menus.

**M9. Untyped API.**
- Where: all files. [§6 typed everything, §3 enums]
- 75 of 76 functions in Desktop.qml have no type annotations (only the IpcHandler's `arrange(key: string)` does).
- String enums instead of enums: `"only|add|toggle|range"`, `"launch|erase|open"`, sort keys.
- `required property var window` (DesktopIcon:21) has no type, and the delegate calls 5 members on it.
- `signal menuAsked(var where)` and `asked(string, var)` take untyped payloads.

**M10. Positions are keyed by name only, without the folder.**
- Where: Desktop.qml:240-247, 958-961.
- When the folder changes (user-dirs), the new listing has `listed = true`, so the old folder's positions are pruned and saved: lost.
- Fix: key the store by folder, and only prune entries of the current folder.

**M11. A second watcher process on $HOME.**
- Where: Desktop.qml:805, 813-820. [§7 events, §9 wakeups]
- `gio monitor -d $HOME` reports every direct change in home (shell history, `.lesshst`...), and each line runs a JS callback that string-matches gio's output format.
- Fix: in C++, a parent monitor filtered by the child name, or handle the monitor's own DELETED/UNMOUNTED event.

**M12. Processes not tied to the shell's life.**
- Where: Desktop.qml:837 (reader), 921 (thumbnailer: a loop of ffmpegthumbnailer runs), 539 (mover), 571, 589. [§7 pdeathsig, §8]
- Only the two monitors use setpriv. A killed qs leaves the thumbnail loop and transfers orphaned.
- Fix: C++ QProcess with `setChildProcessModifier(prctl(PR_SET_PDEATHSIG))` for ffmpegthumbnailer; GIO for everything else.

**M13. Hard-coded apps.**
- Where: Desktop.qml:446 (`nautilus --new-window`), 464 (`alacritty`); also binds.lua:6-7. [§7 no hard-coded paths, §1]
- Opening folders ignores the default handler for `inode/directory`, while "Show in Files" uses FileManager1.
- Fix: one place for "file manager" and "terminal" (Settings or a core `Launch`), shared with binds.lua. This is DESKTOP.md's open question 8.

**M14. Silent failures.**
- Where: Desktop.qml:446-464, 564, 683; DesktopMenu.qml:53. [§3 never swallow]
- `gio open`, `gio launch`, openWith (no matching app → nothing), showInFiles, terminal and wl-copy failures are never reported. `act()` reports, but always with one generic body.
- Fix: error signals with the reason (GError message).

**M15. JSON work on the GUI thread for every layout.**
- Where: Desktop.qml:200, 237 (×2), 275, 729. [§7]
- Each layout does `JSON.parse(JSON.stringify(positions))`; `borrowed` is compared through stringify; every change saves a pretty-printed stringify.
- Fix: structured copy only of what changes; save debounced (it is small, but runs on every move).

**M16. Occupancy, landing and screen lookups are duplicated.**
- Where: Desktop.qml:613-618 vs 671-674 vs 320-321 vs 634-636; screen lookup at DesktopMenu.qml:16, Desktop.qml:338, 376. [§2]
- Fix: `occupiedExcept(paths)` and `screenByName` in one pure geometry module.

**M17. Desktop.qml is a god object.**
- Where: Desktop.qml (964 lines, ~16 responsibilities in the map above). [§1 no god objects, §6 no 1000-line files]
- Fix: the split in §5.

**M18. Path and URI helpers live in Wallpaper, and decoding is repeated.**
- Where: Desktop.qml:758-760, 579, 602, 856; Wallpaper.qml:39-41; User.qml:35. [§1 no reaching into unrelated components]
- `Wallpaper.url/isImage/path` are used as generic file helpers, and decoding is copied in 4 places.
- `isImage` goes by file extension even though `type` (the content type) is known.
- Fix: one `Files`/core helper, `QUrl::fromLocalFile`/`toLocalFile`; images by `image/*` type.

**M19. "Copy" from the desktop only offers Nautilus's format.**
- Where: Desktop.qml:561-565.
- Only `x-special/gnome-copied-files` is offered, so Copy from the desktop cannot be pasted into apps that want `text/uri-list` (browsers, Qt apps, terminals). This is known in DESKTOP.md.
- Fix: FileClipboard offering both types.

**M20. Transition state lives in the service.**
- Where: Desktop.qml:172-184, 254-259, 878-893, 314-317. [§2 animation state belongs to QML; §8 deadlines]
- `leaving`, `quiet`, `started` and `expected` are timed guesses (300 ms, 10 s, 30 s), with no reconciliation beyond the timeouts.
- Fix: model-level delayed removal (a `gone` role for N ms) plus real rename events. `expected` should come from FileOps' `placed` signal instead of name guessing.

**M21. A full-screen effect layer per screen, even with no icons.**
- Where: DesktopWindow.qml:197-210, 213. [§10]
- The names layer has `layer.enabled` + MultiEffect over the whole screen, even with 0 icons (about 8 MB of textures per 1080p screen **(uncertain exact size)**).
- Fix: `layer.enabled: count > 0`. The Repeater has no virtualisation, which is acceptable at this scale.

**M22. The desktop-keys hook and focus messages have side effects worth checking.**
- Where: windows.lua:537-546, 556-564.
- The comment says "Not saved", yet every `desktop_keys` call goes through the save wrapper and rewrites `$XDG_RUNTIME_DIR/oblio-windows.lua`.
- The hook runs `quietly()`, which writes `cursor:no_warps` twice, on every click while the desktop has the keys.
- The hook does not check for a layer (bar or dock) drawn over the active window inside its rectangle, so a click on the dock over a maximized window refocuses that window and sends "keys" **(uncertain; harmless in effect)**.
- Fix: keep `desktop_keys` out of the wrapper; leave the rest as is.

#### Minor
- **Magic numbers** [§3 no magic numbers]: labelGap 4, cell width ×1.5, `waited` 1000, debounce 100/200, `expect` 30000, quiet 10000, open > 10, thumbnail size 256, neighbour weight `2*across`, `letGo` 100, settle 1500/40, DesktopMenu cardWidth 240/340, padding 6/18, spacing 14, apps `.slice(0,4)`.
- `time::modified` in seconds is the cache key `?v=` (Desktop.qml:757): two changes within the same second show a stale picture. Use `time::modified-usec`.
- The launcher parser (779-792) does not unescape values (`\s \n \\`), drops `@modifier` and `LANGUAGE`, and ignores `Type=Link`, `Hidden` and `NoDisplay`. `setName` silently does nothing when the key is missing (795).
- `onKeepArrangedChanged`/`lastArranged` (710-716) depends on Settings having loaded before Desktop **(uncertain at start)**.
- `canPaste` is stale when the menu opens (588; DesktopMenu.qml:143).
- Trust then launch race (DesktopMenu.qml:245-246): harmless, because `gio launch` ignores the mode, which is C5 again.
- A failed rename leaves the selection on a path that does not exist (Desktop.qml:500).
- Inconsistent drop rules: files from another app dropped on a launcher are copied to the desktop, while an own carry onto a launcher opens the files with it (DesktopIcon.qml:356-366 vs Desktop.qml:668).
- `mipmap: true` on 300 thumbnails costs about 33 % extra texture memory (DesktopIcon.qml:158).
- The label sits outside the icon's Translate and scale (DesktopIcon.qml:171-189). It only works because carried icons are always selected, which hides the label; fragile.
- `Hyprland.refreshMonitors()` runs on every width or height change (DesktopWindow.qml:38). `leavesDesktop` reads stale `lastIpcObject` until `refreshToplevels()` (async) returns (DesktopIcon.qml:329).
- No `pragma ComponentBehavior: Bound` in DesktopWindow, DesktopIcon or DesktopMenu [§6].
- Parts options are not validated (a string iconSize → NaN geometry); the IPC `arrange(key)` is not validated either.
- DesktopMenu `component Entry` is an exact copy of DockMenu.qml:26-33.
- The arrange labels (Name / Kind / Date modified / Size) are repeated in DesktopMenu.qml:153-154 instead of read from Parts.qml:32-33.
- Each icon carries 6 animation objects + 1 Timer + 4 Loaders + MouseArea + DropArea + a Drag item; acceptable, but heavy for a delegate.

---

### 3. Duplication and inconsistency

| What | Where | Versus |
|---|---|---|
| Free-name rule | Desktop.qml:474-479 (JS) | 547-550 (sh) |
| Occupancy minus moving icons → nearestFree | 613-618, 671-674, 320-321, 634-636 | each other |
| URI → path decoding | Desktop.qml:579, 602, 856 | Wallpaper.path, User.qml:35 |
| path → URL, isImage | Wallpaper.url/isImage used by Desktop | belongs in a files helper; Desktop already has the content type |
| Folder listing | Desktop: gio monitor + gio info | WallpaperPage: FolderListModel. Two approaches; DesktopFolder should serve both |
| Errors to the user | `tell` / `act` → notify-send process | Battery and windows.lua also use notify-send, while the shell is the notification server. One `Notifications.post(...)` |
| Desktop-keys state | Desktop.keyed/hasKeys | Windows.desktopHasKeys, Lua `desktop_keys` |
| Menu row that closes the menu | DesktopMenu Entry | DockMenu Entry (identical) |
| Arrange keys and labels | Parts choices | DesktopMenu Repeater model, `Desktop.sorted` keys |
| "Arrange" option read | Desktop.keepArranged | DesktopMenu.keep |
| "enabled" option read | Desktop.enabled | shell.qml Variants model (fine, but two readers) |
| Screen by name | DesktopMenu.screen, Desktop.order, Desktop.neighbour | |
| File manager / terminal | Desktop.qml:446, 464 | binds.lua:6-7 |
| Opening a menu | Desktop.menuAsked signal (an event bus) | the rest of the shell uses Menus.request |
| Accent marks | band 0.15/0.6, Mark 0.25/0.7, label card = accent | deliberate per DESKTOP, but three literal tints |
| Trust check | `open()` asks, carryEnd checks exec | `launch()` and the prompt's `launch` do not check, and `gio launch` ignores it |
| Launcher entries | own JS parser | Quickshell `DesktopEntries` / `Apps.entry` (cannot read arbitrary paths, hence the parser) |

---

### 4. Backend split: what goes where

Module `Oblio.Core` (`import Oblio.Core`). Logging category `oblio.core.desktop` / `oblio.core.files`. GIO in GLib's thread pool, with results applied on the GUI thread (§7: GLib async works in Qt's loop).

#### 4.1 Moves into oblio-core

**`DesktopFolder` : QAbstractListModel** (QML_ELEMENT; one instance, owned by services/Desktop.qml)

```cpp
Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged FINAL)      // empty = follow XDG Desktop
Q_PROPERTY(QString resolvedPath READ resolvedPath NOTIFY resolvedPathChanged FINAL) // "" when the XDG dir == $HOME
Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)  // watchers only while true
Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged FINAL)
Q_PROPERTY(Status status READ status NOTIFY statusChanged FINAL)               // Missing, Loading, Ready, Failed
Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)
enum class Status { Missing, Loading, Ready, Failed };  Q_ENUM
enum class SortKey { Name, Kind, Modified, Size };      Q_ENUM
enum Role { Path = Qt::UserRole + 1, Uri, Name, DisplayName, IsDir, IsHidden, IsLauncher,
            CanExecute, Trusted, Size, Modified /*msec*/, ContentType, IconNames /*QStringList*/,
            Thumbnail /*QUrl incl. ?v=usec, "" none*/, LauncherName, LauncherNameKey,
            LauncherIcon, LauncherTakesFiles, Gone /*true for N ms before removal*/ };
Q_INVOKABLE int indexOf(const QString &path) const;
Q_INVOKABLE DesktopItem item(const QString &path) const;   // Q_GADGET snapshot (same fields)
Q_INVOKABLE QStringList ordered(SortKey key) const;         // folders first, QCollator numeric+case-insensitive
Q_INVOKABLE bool hasName(const QString &name) const;
signals: void added(const QString &path); void removed(const QString &path);
         void renamed(const QString &from, const QString &to); void listed(); void failed(const QString &message);
```

- **Identity**: one row per path. A rename keeps the row and emits `dataChanged` on Path, Name and DisplayName plus `renamed`. This fixes C9 and removes `quiet`.
- **Watching**: `GFileMonitor` on the folder with `G_FILE_MONITOR_WATCH_MOVES`, plus one on the parent filtered to the folder's own name (fixes M11). The XDG Desktop path comes from `QStandardPaths::writableLocation(DesktopLocation)`, re-checked when user-dirs.dirs changes (QFileSystemWatcher on the file and its directory). That removes `xdg-user-dir` and the FileView. Keep the "equals $HOME = none" rule.
- **Listing**: `g_file_enumerate_children_async` with the needed attributes in batches. Rows are published only when the enumeration has finished: no partial listing ever prunes anything (fixes C1 and C2).
- **Single changes**: `g_file_query_info_async` for created, changed or attribute-changed entries; remove on deleted. Bursts are coalesced into one model update per event-loop tick (§5).
- **Launchers**: in the same query job on the worker, `g_desktop_app_info_new_from_filename` (localized name with GLib's locale rules, icon, `g_app_info_supports_files/uris` → takesFiles); also `metadata::trusted`. No delegate FileView (fixes M7).
- **Delayed removal**: a removed row first gets `Gone = true` (so the view fades it), then is removed after a fade time set from QML (`removeDelay` property, fed by Theme.ms). This replaces `leaving`.
- **Threading**: the model lives on the GUI thread; GIO async callbacks arrive there; launcher parsing runs inside the GIO task's thread. No QThread of its own.

**`Thumbnails`**: an internal class owned by DesktopFolder (`std::unique_ptr`, not exposed).
- Uses a valid shared thumbnail from `thumbnail::path`.
- Videos: a queue of `QProcess` ffmpegthumbnailer runs (argument list, one at a time, `setChildProcessModifier` → `PR_SET_PDEATHSIG`), writing `<cache>/<md5(uri)>-<mtime_usec>.png.part`, then renamed.
- Pruning runs on QThreadPool. Images stay drawn by QML `Image` (async, sourceSize).
- Result: the `Thumbnail` role changes on that row only.

**`FileOps`** (QML_SINGLETON, domain "files"; Search can use it later)

```cpp
Q_PROPERTY(FileJobs *jobs READ jobs CONSTANT FINAL)  // QAbstractListModel: id, kind, state, itemsDone/Total, bytesDone/Total, current
enum class Kind { Copy, Move, Trash, Delete, Rename, MakeFolder, SetTrusted, SetLauncherName }; Q_ENUM
Q_INVOKABLE int copy(const QStringList &sources, const QString &dir);
Q_INVOKABLE int move(const QStringList &sources, const QString &dir);
Q_INVOKABLE int trash(const QStringList &paths, const QString &within);
Q_INVOKABLE int erase(const QStringList &paths, const QString &within);   // refuses anything outside `within`
Q_INVOKABLE int rename(const QString &path, const QString &newName);
Q_INVOKABLE int makeFolder(const QString &dir, const QString &name);       // name made free
Q_INVOKABLE int setTrusted(const QString &launcher, bool on);             // +x and metadata::trusted
Q_INVOKABLE int setLauncherName(const QString &launcher, const QString &name); // GKeyFile + QSaveFile, mode kept
Q_INVOKABLE void cancel(int job);
Q_INVOKABLE QString freeName(const QString &dir, const QString &name, bool isDir) const;  // the ONE rule
signals: void placed(int job, const QString &source, const QString &target);  // final names → layout spots
         void progress(int job, qint64 done, qint64 total);                    // ≤10 Hz
         void finished(int job, bool ok, const QStringList &failed, const QString &message);
```

- **Threading**: one serial job queue on a worker (QThreadPool runnable using synchronous GIO with a GCancellable, needed for recursive copy and delete) or GIO async per file.
- Progress is posted queued to the GUI thread. The free name is picked at operation time, so there is no race (fixes M5).
- Copies are written to a temporary name and renamed when done; cancel and shutdown remove partial files and wait, with a bound (fixes C6).
- `setLauncherName` fixes C7.
- This is the "progress for big copies" TODO item.

**`Launch`** (QML_SINGLETON; it could also live inside the Apps domain)

```cpp
Q_INVOKABLE void open(const QStringList &paths);    // g_app_info_launch_default_for_uri_async; dirs → default for inode/directory
Q_INVOKABLE bool launch(const QString &launcher, const QStringList &files = {}); // refuses untrusted (false + failed)
Q_INVOKABLE void openWith(const QString &appId, const QStringList &paths);       // GDesktopAppInfo
Q_INVOKABLE QStringList appsFor(const QString &contentType) const;               // replaces `gio mime`
Q_INVOKABLE void showInFiles(const QStringList &paths);    // QtDBus FileManager1.ShowItems, typed
Q_INVOKABLE void terminalAt(const QString &dir);           // from one configured terminal (shared with binds.lua)
signals: void failed(const QString &what, const QString &message);
```

- `appsFor` is synchronous; it reads the mimeinfo cache **(measure; make it async if it shows up)**.
- Fixes M13, M14, C5 (the trust check lives in one place) and C11.

**`FileClipboard`** (QML_SINGLETON)

```cpp
Q_PROPERTY(bool hasFiles READ hasFiles NOTIFY hasFilesChanged FINAL)
enum class Mode { Copy, Cut }; Q_ENUM
Q_INVOKABLE void setFiles(const QStringList &paths, Mode mode); // offers x-special/gnome-copied-files + text/uri-list + text/plain
Q_INVOKABLE void requestFiles();                                 // async → filesReady
Q_INVOKABLE void clear();
signals: void filesReady(const QStringList &paths, Mode mode);
```

- Avoid naming any of its members `set` (AGENTS trap).
- **(uncertain)** Whether `QClipboard` works from a layer-shell surface that does not have keyboard focus. Wayland ties clipboard reads and writes to focus; it should work while the desktop has the keys. Fallback: `zwlr_data_control` or wl-copy/wl-paste with plain argument lists. **Test in the harness first.**
- Fixes M19 and C12, and removes `pasteCheck`.

#### 4.2 Stays as a thin services/Desktop.qml (target ~200-250 lines)
- Creates `DesktopFolder { active: enabled; showHidden: option("hidden"); removeDelay: Theme.ms(300) }`; options → typed properties; cell metrics + FontMetrics.
- Typed intent functions:

  | Function | Goes to |
  |---|---|
  | `open(paths: list<string>, sure: bool)` | Launch |
  | `trash(...)` | FileOps (with `within: folder`) |
  | `requestErase(...)` / `erase(...)` | FileOps |
  | `beginRename(path)`, `cancelRename()`, `rename(path, name)` | FileOps (launcher name for launchers) |
  | `newFolder(at)` | FileOps |
  | `transfer(paths, to, copy, at)` | FileOps, with spots booked through `placed` |
  | `copy` / `paste` | FileClipboard |
  | `requestMenu(screen, x, y, paths)` | Menus.request |

- Errors (`finished(ok=false)`, `failed`) → one `Notifications.post(...)` (no notify-send process).
- The keyboard flag is reported to Windows.qml, which owns it.

#### 4.3 Stays in QML (view and gesture logic, per OBLIO-CORE)
- **Layout**: grid math, fit, occupancy, firstFree/nearestFree, positions store, borrowing, keep-arranged, `land`. Pure functions go to `desktop/Grid.js` (`.pragma library`, testable with qmltestrunner). State goes in a `DesktopLayout` QtObject owned by the singleton. Positions are keyed per folder; a corrupt file is backed up.
- **Selection, carry, keyboard map, rubber band, menus, prompts**.
- **Later, only if measured** (the select-all 26-31 ms frame and an O(n) fan-out per change are already evidence): move layout and selection into C++ as `DesktopLayout` writing `screen/x/y/selected/carried` roles into a per-screen `QSortFilterProxyModel` (`DesktopScreenModel`). That removes `placed`, `onScreen` and `selection` maps and the ScriptModel diff.

#### 4.4 windows.lua
Stays in Lua. Fix the seq persistence (C4), keep `desktop_keys` out of the save wrapper, and leave the hook logic as is.

---

### 5. Proposed structure and conventions

```
desktop/core/                       oblio-core (CMake, qt_add_qml_module URI Oblio.Core, dirs match URI)
  src/desktop/DesktopFolder.{h,cpp}  DesktopItem.h  Thumbnails.{h,cpp}  LauncherInfo.{h,cpp}
  src/files/FileOps.{h,cpp}  FileJobs.{h,cpp}  FreeName.{h,cpp}  FileClipboard.{h,cpp}
  src/apps/Launch.{h,cpp}
  src/xdg/UserDirs.{h,cpp}
  tests/  tst_desktopfolder (QAbstractItemModelTester, temp dir, bursts, renames, crafted names:
          newline, %2F, invalid UTF-8, 5k files), tst_fileops (free names, cancel, kill mid-copy),
          tst_launcherinfo (locales, escapes, Type=Link)
desktop/oblio-shell/services/Desktop.qml      facade (typed API, options, errors → Notifications)
desktop/oblio-shell/desktop/
  DesktopWindow.qml    window + band + drop area; key map moved to DesktopKeys.qml
  DesktopIcon.qml      delegate: required properties from roles (path, name, isDir, thumbnail, gone, ...);
                       pragma ComponentBehavior: Bound; `required property DesktopWindow window`
  DesktopMenu.qml      menus only;  DesktopPrompt.qml  the three questions
  DesktopLayout.qml    QtObject: positions (per folder), placed, layout(), land()
  DesktopSelection.qml QtObject: selection/anchor/cursor/typeAhead
  Grid.js              pure geometry (cells, occupancy, firstFree, nearestFree, fit)
controls/MenuEntry     gains "closes its Popover" (removes both Entry copies)
```

Conventions for a new desktop feature (for example the special icons Home, Trash and drives from TODO):
1. Anything that touches the file system, D-Bus or processes goes into a core class with a typed API. For drives: a `DesktopPlaces` model over GVolumeMonitor (no `gio mount -l` process), with the same role names as DesktopFolder so DesktopIcon renders both.
2. The service exposes intent functions only. Views never assign service properties and never emit service signals.
3. Delegates get data from model roles through `required property`, and hold no state that must survive.
4. Options are declared once in the Parts schema; labels are read from there, never repeated.
5. Durations go through Theme.ms; all numbers are named constants.
6. Errors arrive as signals → Notifications. Nothing fails silently.
7. Tests: model tester, harness run with its own HOME, a burst, N reloads with flat fd/RSS counts, kill mid-operation.

---

### 6. Numbers

| | Desktop.qml | DesktopWindow | DesktopIcon | DesktopMenu | Total |
|---|---|---|---|---|---|
| Lines | 964 | 217 | 367 | 253 | 1801 (+ ~25 in windows.lua, 17 in Parts.qml) |
| Process objects | 8 | 0 | 0 | 1 | 9 |
| execDetached | 11 | 0 | 0 | 0 | 11 |
| `sh -c` scripts | 8 | | | | 8 |
| Timers | 5 | 1 | 1 per icon | 0 | 6 + N |
| FileView | 2 | | 1 per launcher | | 2 + L |
| JSON.parse / stringify | 3 / 6 | | | | 3 / 6 |
| Object.assign (whole-map copies) | 11 | | | | 11 |
| Qt.callLater | 5 | | 2 | | 7 |
| Functions / with type annotations | 76 / 1 | 7 / 0 | 1 / 0 | 3 / 0 | 87 / 1 |
| `var` properties | 23 | 4 | 5 | 7 | 39 |

Desktop.qml's Process objects: `mover` (sh: cp/mv), `clip` (sh: wl-paste ×2), `pasteCheck` (wl-paste --list-types), `monitor` and `parentMonitor` (setpriv gio monitor -d), `reader` (sh: gio info), `thumbnailer` (sh: mkdir, ffmpegthumbnailer, mv, rm), `desktopDir` (xdg-user-dir). DesktopMenu's: `apps` (gio mime).

Its execDetached calls: notify-send, the `act` sh wrapper (gio trash, gio rename, rm -rf, mkdir, chmod, awk launcher edit), nautilus, gio open, gio launch ×2, the openWith sh + gio launch, gdbus FileManager1, alacritty, sh + wl-copy, wl-copy --clear.

Its 5 timers: `leave` (Theme.ms 300), `waited` (1000), `typing` (1000), `rewatch` (200), `look` (100).

The 23 `var` properties in Desktop.qml: info, paths, areas, placed, onScreen, borrowed, leaving, quiet, expected, selection, selected, keyed, jobs, clip.at, dragging, carryPaths, carryLanding, carry, positions, made, launchers, languages, making.

Processes per event:

| Event | Processes |
|---|---|
| Start | xdg-user-dir, 2 × gio monitor (long-running), sh + gio info, sh + mkdir (+1 ffmpegthumbnailer per video): 7 or more |
| Any change in the folder | sh + gio info + sh + mkdir = 4 (+1 per new video), and the whole JS pipeline in M1 |
| Right-click on the desktop | 1 (wl-paste) |
| Right-click on files | 1 (gio mime) |
| Copy | sh + wl-copy (wl-copy stays running as the clipboard owner) |
| Paste | sh + 1-2 wl-paste + sh mover + cp/mv per file + wl-copy --clear |
| Trash, rename, mkdir, chmod | sh + the tool (+ notify-send on failure) |
| Open | 1 per file |

Per icon: ~14 QML objects (Image, Text, 4 Loaders, a hover Rectangle, MouseArea, DropArea, a Drag item, a Translate), 6 animation objects (2 Behaviors, glideX/Y, appear, fade), 1 Timer.

Cost per change: O(N) binding re-evaluations per map replaced (`info`, `placed`, `selection`, `launchers`, `carryPaths`, `leaving`) plus O(N log N) regex comparisons for `paths`.

**Not verified, worth testing first in the nested harness:**
- C1: whether `gio info` prints `display-name` raw.
- C3: whether the restart race is reachable.
- C6: what Quickshell's Process does to its child on destruction.
- The GLib rate of "changed" events during a download (M1).
- Whether QClipboard works from the layer surface (FileClipboard).


---

## BAR · Bar and edge panels

Finding IDs in this section are local: `C1` here is `BAR-C1` everywhere else in this file.

Everything here was read-only. I read all 22 files in scope in full, plus these dependencies: services/BarWidgets, Space, Brightness, Battery, Network, Menus, Theme, Styles (look/paint), Settings (edge keys), Icons, plus controls/Popover, Overlay, Glyph, GlassShape, Card, PopupHeader, ListRow, Anim, and dock/Dock.qml (head) and shell.qml.

I tried qmllint, but it can't resolve the `qs.*` imports without Quickshell's generated qmldirs, so it only produced import noise and I didn't use it. Nothing was run in the live session. Claims marked "(by reading)" come from tracing the code; I did not run them.

---

### 1. Structure

#### Files
| File | Lines | Role |
|---|---|---|
| edges/EdgePanel.qml | 232 | Scope per screen. Reads settings by `prefix` (`o[prefix+"Edge"]`…), computes length/start/insets via Space, decides shown (always/autohide/smart via `covered`), owns two PanelWindows (the panel with mask band/strip, and a 1×1 "oblio-space" that reserves space). Draws Surface + GlassShape and a `contentItem`. Also has `screenRect()` and the `Placed` helper. |
| edges/Surface.qml | 105 | Draws the shape only (floating / full / attached) for the bottom edge, then rotates it. Holds 3 Shapes + a Rectangle, one shown at a time; the attached outline has its own layer. |
| bar/Bar.qml | 243 | An EdgePanel with prefix "bar". Inline components `Island` (Surface + GlassShape), `Slot` (padding, island, hover, Loader of a widget file) and `Lane` (one Grid per island). Also `placement` (the one layout algorithm), one shared Popover + Loader, and the right-click bar menu. |
| bar/BarWidget.qml | 60 | Base type every widget extends: length/island/interactive/expand/reveal/popup/popupWidth, opt(), m, hover, clicks and wheel → activated/scrolled. |
| bar/IconValue.qml | 40 | Glyph + value in a Grid oriented by the widget; exposes `length`. |
| bar/PopupSlider.qml | 92 | Popup row: icon button (mute), title/detail, ValueSlider. A generic control that lives in bar/. |
| widgets/Spacer.qml | 11 | Fixed or expanding empty space. |
| widgets/Separator.qml | 20 | 1 px line; length 0 when scattered. |
| widgets/Search.qml | 12 | Button that calls Menus.request("search","toggle"). |
| widgets/SettingsButton.qml | 12 | Button that calls Menus.openSettings(). |
| widgets/Brightness.qml | 38 | Brightness service, scroll, PopupSlider popup. |
| widgets/Power.qml | 48 | Session actions run as processes, with a second-click confirm. |
| widgets/WindowTitle.qml | 54 | Active toplevel on this monitor: icon + elided title. |
| widgets/Tray.qml | 68 | SystemTray Repeater with its own hover cells and menu positioning. |
| widgets/Battery.qml | 87 | Battery service; popup with power profiles (writes UPower PowerProfiles directly). |
| widgets/Workspaces.qml | 89 | Pills or numbers, Repeater over an int, Hyprland.dispatch string built in the widget. |
| widgets/Volume.qml | 106 | Pipewire directly: sink/source/app streams, setVolume/mute; popup with PopupSliders. |
| widgets/Notifications.qml | 111 | Bell, unread count, DND (writes the Settings key), history ListView of NotificationCards. |
| widgets/Clock.qml | 131 | SystemClock + locale format; the popup is a 42-cell month calendar. |
| widgets/Bluetooth.qml | 168 | Quickshell.Bluetooth directly, plus a busctl process for the alias, discovery side effects; popup lists. |
| widgets/Network.qml | 176 | Network service (hold/release/listing); popup ListView with confirm-twice and password row. |
| widgets/Media.qml | 276 | MPRIS player choice, linger/kept-values, reveal animation; ~185-line popup (art, seek, controls, a position-polling Timer). |

#### Dependencies
- **Bar** depends on EdgePanel, Surface, GlassShape, Popover (→ Overlay → Menus), MenuEntry, BarWidgets (catalog, metrics, islands, entry, info, option), Icons, Menus, Theme.
- **EdgePanel** depends on Settings.opts (string-keyed), Styles.look, Space (add/remove/occupied/watchers), Theme.rounded/ms, Hyprland (monitorFor, toplevels, lastIpcObject), GlassShape, Surface.
- **Widgets** go through services: Brightness, Battery, Network, Notifications, Settings, Menus, Apps, Icons, Theme.
- **Widgets that bypass services and call the system directly:**
  - Pipewire (Volume)
  - Mpris (Media)
  - Quickshell.Bluetooth plus a `busctl` process (Bluetooth)
  - UPower PowerProfiles (Battery)
  - SystemTray (Tray)
  - Hyprland.dispatch strings (Workspaces)
  - `execDetached` systemctl / `sh -c` (Power)
- **Other users of these files:** Dock reuses EdgePanel (with its own inline metrics, not BarWidgets.metrics). settings/ShapePicker reuses Surface. Settings.keepEdgesApart hard-codes "bar"/"dock".

#### The widget contract today (implicit, not written in one place)
A widget must:
1. Be a file `bar/widgets/<File>.qml` whose root is `BarWidget`.
2. Have a catalog entry in services/BarWidgets.qml: `{type, file, name, icon, about, options[]}`. Options drive the editor (OptionRow) automatically.
3. Set `length` along the bar (0 hides the Slot), usually `row.length` from IconValue.
4. Lay itself out for `vertical` (each widget does its own Grid rows/columns/flow flip).
5. Optionally set `island`, `interactive`, `expand`, `reveal`, `popup` (a Component declared inside the widget), `popupWidth`, `handlesRightClick` (no widget uses it), and handle `activated(button)` / `scrolled(steps)`.
6. Read `bar`, `entry`, `opt()`, `m`, `thickness`, `vertical`, `hovered`, `popupOpen`, `inScattered`.
7. Register service demand by hand (`Network.hold/release`, `Brightness.users++/--`).

`bar` and `entry` are **assigned after creation**: `onLoaded: item.bar = root` and two `Binding`s (Bar.qml:138-151). Nothing is `required`.

#### Data and sizing flow
- **Model:** Settings.opts.barWidgets → BarWidgets.islands (legacy {start,center,end} normalised) → islandUids → Bar `Repeater{ScriptModel}` → **Lane** per island → `BarWidgets.uids(island)` → `Repeater{ScriptModel}` → **Slot** per uid → `entry(uid)` → `info(type).file` → `Loader.source = "widgets/"+file+".qml"`.
- **Bottom-up sizes:**
  - widget.length → Slot.pad = (scattered ? m.padIsland : m.pad) × reveal, only if `item.island`
  - Slot.natural = length + 2·pad
  - Lane.natural = Σ natural + (c−1)·grid.spacing + 2·Lane.pad (Lane.pad = m.gap when boxed)
  - `lanes` = contentItem.children filtered by `isLane` and sorted by `order`; `lanesShown` = those with natural > 0
  - contentLength = Σ + (n−1)·laneGap
  - EdgePanel.fitLength = contentLength + 2·padding → `length` (fit / fixed % / full)
  - `body.len` is animated → contentItem size → `span`
- **Top-down placement:**
  - `placement` (Bar.qml:218-237): island i at S·i/(n−1) − len·i/(n−1), middle ones clamped by neighbours.
  - The first and last get `grows`/`room` when they hold an expanding spacer; a lone island is centred.
  - Lane.extra = (room − natural)/expanders → Slot.along = natural + extra → Grid → Lane width; Lane.x = `at` (or span − size for the last).

---

### 2. Findings

#### Critical

**C1. Widgets are built with `bar = null` and `entry = null` (Bar.qml:131-151, BarWidget.qml:14-15). [PRACTICES-C §6]**
- **What's wrong (by reading):** The Loader creates the widget synchronously, so all initial bindings and `Component.onCompleted` run before `onLoaded` and the `Binding`s apply. That means every `opt()` is `undefined` on first evaluation:
  - Spacer `length: opt("length")` and `expand: opt("expand")` assign undefined to real/bool (likely a QML "Unable to assign [undefined]" warning per spacer at every start).
  - Clock `font.pixelSize: Math.max(8, Math.round(w.thickness * undefined/100…))` is NaN.
  - **Visible bug in Media.qml:24:** `Component.onCompleted: shown = !hidden` runs with `hideIdle` still unknown. With hideIdle on and a paused player, the widget shows at start, then `hidden` flips, the linger timer runs 1.5 s and it slides shut.
- **Cost:** The late `bar` is also why null guards are scattered everywhere: BarWidget.qml:30 (`: 32` magic), Tray.qml:35/43, Workspaces.qml:12, WindowTitle.qml:15.
- **Fix:** `required property Bar bar` and `required property var entry` (later a typed entry object) on BarWidget. Create widgets with `loader.setSource(url, { bar: root, entry: slot.entry, inScattered: … })`, or use a Component map plus `createObject(parent, props)`. Keep one Binding for later changes of `entry`.

**C2 (outside scope, reached from widgets/Network.qml:162). The Wi-Fi passphrase goes into argv. [§7 "never secrets in arguments"]**
- services/Network.qml:60 runs `iwctl --passphrase <pw>`, so the password is readable by anyone in `/proc/*/cmdline` while it runs.
- **Fix:** an iwd agent in oblio-core (already in the OBLIO-CORE plan). Until then, at minimum feed iwctl over stdin if it accepts that (uncertain).

**C3 (unverified, so treat as critical only if confirmed). Untrusted strings are rendered as `Text.AutoText`. [§6 "text: PlainText"]**
- Affected:
  - window titles: WindowTitle.qml:42-51
  - track title/artist/identity: Media.qml:77-89, 143-171
  - SSID: Network.qml:32 via IconValue, ListRow titles
  - Bluetooth device names: Bluetooth.qml:39-40, 84
  - PipeWire app and media names: Volume.qml:91-96 via PopupSlider:61-77
  - IconValue.qml:31-39 itself
- There is no `textFormat` anywhere in scope.
- **Risk:** A page title like `<img src="http://…">` would be detected by `Qt::mightBeRichText`, rendered as rich text, and QQuickText fetches remote `<img>` resources. That is a privacy leak and a layout break. Not tested here.
- **Fix:** `textFormat: Text.PlainText` on every Text showing outside data, starting in IconValue, PopupSlider, ListRow, PopupHeader and the widgets.

#### Major

**M1. Workspaces rebuilds all pills when the count changes (Workspaces.qml:40). [§6, §13 "minimal delegates / Repeater for fixed lists"]**
- `Repeater { model: w.last }` uses an int model. When `last` changes (a 6th workspace is opened or closed), the Repeater regenerates every delegate (by reading Qt's Repeater). The current pill's width/colour Behaviors then don't animate: the new items are born at their final size.
- **Fix:** a ScriptModel of workspace ids (keyed), or a Workspaces service model.

**M2. Widgets talk to the system directly instead of through a service. [§1 dependencies point down; §7 one adapter per external system; protocol strings in one place]**
- **Power.qml:16-22, 42:**
  - `execDetached(["sh","-c","command -v hyprshutdown … || hyprctl dispatch 'hl.dsp.exit()'"])` is a shell string and a hyprctl *process*. AGENTS says everything goes over Hyprland.dispatch.
  - No exit-status check.
  - systemctl calls from the view.
- **Workspaces.qml:22:** builds the Lua `hl.dsp.focus({ workspace = … })` string in the widget.
- **Brightness.qml:18, 35:** the widget knows brightnessctl's syntax (`"5%+"`, `"40%"`).
- **Bluetooth.qml:**
  - line 22: `busctl set-property …` process, no exit check
  - lines 26-28: sets `adapter.discovering`
  - line 89: sets `adapter.enabled`
  - line 135: sets `adapter.discoverable`
  - lines 59-63: `d.trusted = true; d.pair()`, `connect/disconnect`, line 70 `forget`
- **Battery.qml:6, 75-83:** imports UPower and writes `PowerProfiles.profile`.
- **Volume.qml:14-27, 49:**
  - Pipewire sink/source/nodes, `PwObjectTracker`, writes `audio.volume`/`muted`
  - Parses `application.*` / `media.name` PipeWire properties in the view (lines 89-96)
- **Media.qml:14-15, 103-109, 224, 253-272:**
  - player selection policy
  - MPRIS position polling
  - `p.position = …`, `togglePlaying/next/previous` from the view
- **Notifications.qml:19, 75-76:** writes `Settings.set("notifyDnd", …)` directly in two places, while Notifications.qml (the service) already exposes `dnd`.
- **Fix:** one service per domain (Audio, Media, Session, Workspaces or Windows, a Bluetooth wrapper, Power profile in Battery, Notifications.setDnd). Widgets call typed intents. See §4.

**M3. Backend vocabulary leaks into the view instead of enums. [§2 "one enum, not booleans"; §1]**
- Network.qml:15-18, 52: the glyph and subtitle depend on iwd's `wifiState === "connected"`.
- Network.qml:124, 129: `security === "open"` (iwd type strings).
- Network.qml:43, 102: confirm state is encoded as the string `"disconnect:NAME"` and parsed back with `split(":")`.
- Bluetooth.qml:55-58: device-state cascade.
- **Fix:** `Network.status` enum (Wired, WifiConnected, Connecting, WifiOff, CableUnplugged, NoDevice, Disconnected), `Security` enum, and typed `{action, name}` for the armed state.

**M4. A hidden panel keeps rendering (EdgePanel.qml:172-213). [§10 "visible:false to hide; nothing invisible keeps animating"]**
- In autohide/smart, `body` slides to `depth −(thickness+4)`, outside the window, but stays `visible: true`.
- Every content change (Clock tick, Workspaces Behaviors, Media, Tray) still dirties the window: a frame is rendered and committed to Hyprland.
- GlassShape still runs `check()` with `JSON.stringify` on every `frameSwapped`.
- **Fix:** `visible: root.shown || depthAnim.running`, using an explicit `NumberAnimation` instead of a Behavior so its `running` can be read.

**M5. Invisible chrome is created eagerly. [§6 "Lazy: Loader for anything not always shown"]**
- Every Slot builds an `Island`: Surface (3 Shapes, 2 Rectangles, a layer-ready Shape) plus a GlassShape. This happens even when not scattered (Bar.qml:118-121).
- Every Lane builds one even when not boxed (Bar.qml:190-193).
- EdgePanel always builds Surface + GlassShape, even when `drawSurface: false`, i.e. a split bar (EdgePanel.qml:182-203).
- The default bar has 13 widgets, so about 17 Surfaces (~70 items with bindings) exist and are never shown.
- **Fix:** `Loader { active: slot.scattered && …; sourceComponent: island }` (same for Lane), and `active: root.drawSurface` in EdgePanel.

**M6. JS on per-frame paths. [§6 "Keep JS out of per-frame paths"]**
- `placement` (Bar.qml:218-237) reads `span = contentItem.width/height`, which follows `body.len`'s Behavior (EdgePanel.qml:180). It therefore re-runs every frame of every length animation and rebuilds a fresh object.
  - That new object makes every Lane's `placed/grows/room/extra/at` and every Slot's `along` re-evaluate.
  - `lanes`/`lanesShown`/`contentLength` (Bar.qml:45-47) re-filter and re-sort on every `natural` change, so every frame of Media's `reveal` animation (Media.qml:41-42).
- On a fit-length bar, `contentLength` changes every frame during `reveal`, so EdgePanel `length` changes every frame. The `Behavior on len` is then retargeted every frame (220 ms chase). Likely sluggish or laggy motion; not measured.
- **Fix:** compute placement from the target length (`root.length − 2·padding`), not the animated one. Keep numbers in typed properties per Lane instead of one var map. Animate Media's reveal with the Slot's own geometry, not via contentLength. Measure with `QSG_RENDER_TIMING` first (§9).

**M7. Untyped everything; no `Bound`; hidden dependencies. [§6 "Typed everything", "Bound + required", "no hidden dependencies"]**
- 44 `property var`, 0 of 20 functions typed, 0 files with `pragma ComponentBehavior: Bound`, although Bar, Power, Tray, Workspaces, Volume, Clock, Bluetooth, Network and Notifications all have delegates reaching outer ids.
- Bar.qml:101 `property var lane` (with a stale "set right after" comment at 102).
- Bar.qml:106-113: `item` is a `var`, and `item.island/reveal/expand/interactive/hovered` are duck-typed.
- Bar.qml:45: lanes found by scanning `contentItem.children` for `isLane === true`.
- Bar.qml:164-177: Lane sums walk `grid.children` (which also contains the Repeater item).
- IconValue.qml:11: `required property var widget`.
- EdgePanel.qml:27: `required property var screen`.
- EdgePanel.qml:38-42: `o[prefix + "Edge"]` string-keyed settings.
- Widgets: `var` for HyprlandMonitor/Toplevel, MprisPlayer, PwNode, BluetoothAdapter, where real types exist.
- **Fix:**
  - Type props with `BarWidget`, `Lane`, `ShellScreen`, `HyprlandMonitor`, `MprisPlayer`, etc.
  - Add the pragma to every file with delegates.
  - Lane registers itself with the bar (or Bar keeps a ScriptModel-ordered list), instead of a children scan.
  - Replace prefix lookup with a typed `EdgeConfig` object per panel.

**M8. Sizes that bypass BarWidgets.metrics and Theme. [§6 "every bar ratio through BarWidgets.metrics"; AGENTS "never thickness * N"]**
- Clock.qml:36: `w.thickness * w.opt("size") / 100 * (…)` with floor `8`. This is exactly the forbidden `thickness * N`.
- BarWidget.qml:30: fallback thickness `32` (Settings default is 35).
- Workspaces.qml:81: hit margin `-4`.
- Tray.qml:36-37: menu offset `6`.
- Media.qml:65-66: art `sourceSize 64`, fixed and unrelated to `m.picture` or DPR.
- EdgePanel.qml:48: gap `8`; line 170: strip `3`; line 175: `+4`; line 162: hide delay `400` (a timer; fine as a timer but undocumented).
- Popups use raw px throughout:
  - PopupSlider.qml:20-64 (6/10/12/30/15/18/36/40)
  - Battery.qml:32-50 (fonts 30 and 20, outside Theme's type scale)
  - Clock.qml:59, 89, 108-114 (38/24/32/30)
  - Media.qml:117-151, 185-229, 261 (84/12/168/32/98/15/16/4/14/10/46)
  - Notifications.qml:40, 62, 95 (40/36/460)
  - Network.qml:90, 134, 159 (340/12/24)
  - Bluetooth.qml:96-123 (10/20/16/28/26)
  - Popup widths 220/230/292/300/320/340/380
- **Fix:**
  - Add `m.text(percent)` to metrics for Clock.
  - Add Theme tokens for popup row geometry (`rowHeight`, `rowInset`, `iconBadge`, `popupMaxList`, `popupWidth.{s,m,l}`).
  - Add `Theme.edgeGap`.

**M9. Two incompatible "demand" mechanisms. [§2 one owner; §8 idempotent]**
- Brightness.qml:13-14 does `Brightness.users++/--`, a public mutable counter that is not idempotent.
- Network.qml:20-22 uses `hold(w)/release(w)/listing(w, open)`, which is idempotent.
- Bluetooth does discovery demand through a property side effect, and its `discovering = false` (Bluetooth.qml:26-28) stomps discovery started by anything else.
- **Fix:** one pattern for all services, `hold(who)/release(who)` (or a small `Demand { service: X; active: … }` element), and make `users` private.

**M10. Unbounded lists in Columns. [§6 "ListView for long lists"]**
- Bluetooth "Nearby" (Bluetooth.qml:152-156) and paired (140-143), and Volume apps (Volume.qml:84-103), are Repeaters in a Column with no maximum height.
- In a crowded place the Bluetooth popup grows past the screen. Popover only clamps `y`, so the card overflows. Network and Notifications already use a capped ListView.
- **Fix:** a capped ListView (shared `PopupListView` with a max height token).

**M11. Smart-hide polling (EdgePanel.qml:83-103 with Space.qml:29-45). [§7 "events over polling"]**
- While any panel is smart, `Hyprland.refreshToplevels()` runs at 2 Hz forever, plus 60 ms after every raw event.
- Each panel's `covered` iterates every toplevel's `lastIpcObject` on each refresh.
- It is documented as necessary (no move/resize event). It still needs a measured cost, and a check whether Hyprland 0.57 Lua has a geometry hook that windows.lua could report over oblio-fx (uncertain).
- **Fix:** move `covered` into Space or Windows as one computation per screen and edge, not per panel.

**M12. Popups live as inline Components inside widgets.**
- [§6 "small, cohesive components"]: Media.qml is 276 lines, ~185 of them popup; Clock, Network and Bluetooth are similar.
- [§8 lifecycle]: the popup closes over `w`. If the Slot is destroyed while its popup is open (widget removed in the editor, island deleted), the loaded popup references a dead context. Edge case, not tested.
- Popover.owner is untyped and mixes an Item with the string `"bar-menu"` (Bar.qml:59, 86).
- **Fix:** move popups to `bar/popups/<Type>Popup.qml` taking `required property` data. Close the popover in Slot's `Component.onDestruction` when `popupOwner === item`.

**M13. Hand-built popup rows duplicate controls.**
- Notifications.qml:38-58 rebuilds PopupHeader (height 40 against PopupHeader's 44).
- "Label + Toggle" rows are built three times: Notifications.qml:60-78 (h 36), Bluetooth.qml:121-137 (h 28), and the TextBox row at 101-120.
- **Fix:** use PopupHeader, and add `controls/ToggleRow.qml` and `FieldRow.qml`.

#### Minor
- **Dead or narrow API:** `handlesRightClick` is never set by any widget (BarWidget.qml:21, 49). `inScattered` is only used by Separator.
- **`this` inside arrow handlers:** Bar.qml:81 and BarWidget.qml:49. qmllint flags this; use ids. The handler parameter `m` also shadows the metrics `m` (Bar.qml:81, BarWidget.qml:47).
- **Clock:**
  - fallback `"HH:mm"` (Clock.qml:13) disagrees with the catalog default `"ddd d MMM   HH:mm"`
  - `/s/.test(format)` (24) treats any literal "s" as seconds precision, adding wakeups
  - with seconds, the calendar's 42 `isToday` bindings (107) re-run every second while open; `today`/`month` re-evaluate per tick (whether `month` notifies is uncertain)
- **Hand-rolled animations instead of `Anim`/motion tokens:** Workspaces.qml:54-55 (ms 200), 63 (ms 160); EdgePanel.qml:179-180 (240/220); Media.qml:211 (100). They go through Theme.ms but not the "one animation spec".
- **Media.qml:43:** `clip: true` always; it's needed only while `reveal < 1`. Two ClippingRectangles (54, 116) are acceptable.
- **PopupSlider.qml:35-43:** the Image is not `asynchronous`.
- **Duplicate monitor lookup:** WindowTitle.qml:15 and Workspaces.qml:12 recompute `Hyprland.monitorFor(bar.screen)` although EdgePanel already has `monitor` (81).
- **Active-window logic differs:** WindowTitle.qml:14 uses `t.wayland && t.wayland.activated`; dock/DockItem.qml:19 also falls back to `t.activated`.
- **Bar's Island hard-codes** `namespace: "oblio-bar"` / `part: "bar"` (Bar.qml:37-38) instead of the prefix. It also recomputes the radius that EdgePanel already has.
- **Glass and Surface shapes disagree:**
  - Surface clamps `r` to `min(radius, thick/2, along/2)` (Surface.qml:25), but GlassShape gets the raw radius.
  - For "attached", the glass ignores the fillet flares (EdgePanel.qml:56-61). Possible mismatch at short lengths or with fillets; not checked visually.
- **Split bar input:** the mask `band` covers the gaps between islands (EdgePanel.qml:148, 168). In autohide, clicks in those transparent gaps are eaten.
- **Empty bar:** Bar never sets `empty`, so a bar whose widgets are all hidden still draws a pill and reserves space.
- **Stale comments:** Surface.qml header ("Oblio's own glass goes here"; glass is added by callers); Bar.qml:102.
- **Naming:** Lane's id is `section` (Bar.qml:155). Island, Lane and section are three names for one concept.
- **Power:** `armed` never times out (Power.qml:30).
- **Tray.qml:14:** `SystemTray.items.values.length` copies an array per change; use `count` if exposed (uncertain).
- **Workspaces.qml:18-21:** `windows(id)` does a linear `find` plus a `toplevels.values` copy per delegate per change.
- **Out of scope but driven by the bell popup:** each NotificationCard delegate creates a Card + GlassShape + its own `Styles.look()`.
- **BarWidgets.metrics() returns a fresh untyped object per caller:** 1 per bar plus 1 per widget instance (Bar.qml:22, BarWidget.qml:31).

---

### 3. Duplication and inconsistency
1. **Orientation Grid (rows/columns/flow flipped by `vertical`) appears 4 times:** Bar Lane (199-201), IconValue (18-20), Tray (19-21), Workspaces (32-34). It should be one `BarFlow`.
2. **Inner hover cells appear 3 ways:** Slot highlight (Bar.qml:123-129, radius `root.rounded`), Tray cells (`bar.rounded`), Workspaces (radius `min/2`, its own tint alphas 0.2/0.4/0.55/0.75). They should be one `BarCell`, with one roundness rule.
3. **Level → glyph index, 4 ways:** Brightness `p<34/67`, Volume `v<0.34/0.67`, Battery `percent/10`, Network `strength`. Should be `Icons.level(set, fraction)`.
4. **Joined values:** `[…].filter(s=>s).join("  ")` in Battery.qml:24-25 and Bluetooth.qml:39-40.
5. **Measured elided label:** `TextMetrics` + `Math.ceil(advanceWidth)+1` + width clamp in WindowTitle.qml:25-29 and Media.qml:76-81. Should be a `BarLabel`.
6. **Confirm-twice:** Power (`armed` id) and Network (`armed` "action:name") implement it differently, and only Network resets. Should be one `ConfirmAction` helper.
7. **Duration formatting:** Media.clock(), Battery.short()/duration() (service). Should be one Format helper.
8. **Demand registration:** Brightness counter vs Network hold set vs Bluetooth side effect (M9).
9. **Icon-only launcher buttons:** Search.qml and SettingsButton.qml are identical apart from icon and action.
10. **Popup scaffolding:** PopupHeader vs hand-built headers; ListView (Network, Notifications) vs Repeater (Bluetooth, Volume); row heights 28/36/40/44.
11. **Surface + GlassShape pairing** is built twice (EdgePanel 182-203, Bar.Island 28-41), with different radius logic.
12. **Bar vs Dock as edge panels:**
    - The bar has central metrics (BarWidgets.metrics); the dock has inline ratios (`iconSize = thickness*0.6`, `pad`, `dot`, Dock.qml:19-24).
    - Both keep their own hover timers.
    - Edge rules are hard-coded for exactly two panels in Settings.keepEdgesApart (Settings.qml:27-40) and Parts.
    - A third edge panel needs edits in Settings, Parts and Styles: no generic registration.
13. **Monitor and active-window lookups** are duplicated across WindowTitle, Workspaces, EdgePanel and DockItem.

---

### 4. Backend split (service API each widget should consume)
"core" means oblio-core C++. OBLIO-CORE keeps Hyprland IPC, PipeWire, Bluetooth and MPRIS in Quickshell. For those the "service" is a QML adapter singleton, which is still required by §7 "one adapter".

| Widget | Move out of the widget | Stays in the view | Service API |
|---|---|---|---|
| Clock | nothing (SystemClock is native) | format, vertical split, calendar math | optionally `Time.now` (one SystemClock), `Time.todayKey` |
| Workspaces | list per monitor, occupancy, dispatch strings | pills, animation | `Workspaces.forScreen(screen)` → model {id, windows, active}; `Workspaces.focus(id)`, `Workspaces.cycle(dir)` (strings in Windows.qml, or windows.lua) |
| WindowTitle | active toplevel resolution | layout and elide | `Windows.active` {title, appId, icon, monitorName} (shared with DockItem) |
| Media | player choice, now-playing fields, position polling, controls, seek | linger/kept values, reveal, popup look | new `Media` service: `player`, `playing`, `title`, `artist`, `art`, `position`/`length` (polls only while `Media.hold(who)`), `toggle()/next()/previous()/seek(sec)`, `canSeek…` |
| Tray | (nothing big) | cells, menu placement | SystemTray is the adapter; maybe `Tray.activate(item, button)` |
| Volume | sink/source/streams, property parsing, set/mute/step, tracker | sliders | new `Audio`: `output{volume, muted, name}`, `input{…}`, `apps` model {id, name, icon, media, volume, muted}; `setVolume(target, v)`, `step(dir)`, `toggleMute(target)` (also feeds the planned OSD) |
| Brightness | protocol strings, demand counter | glyph, slider | `Brightness.percent`, `present`, `step(dir)`, `setPercent(p)`, `hold/release`. Core: sysfs read + logind `Session.SetBrightness` over QtDBus (no brightnessctl, no `sh` for discovery) |
| Battery | power profile access | glyph, popup look | `Battery.*` plus `profile` (enum), `profiles`, `setProfile(p)`, `hasPerformance` |
| Network | iwd/networkd strings, password handling, polling | rows, confirm UI | core `Network`: `status` enum, `ssid`, `strength`, `wifiPowered`, `networks` QAbstractListModel {name, security enum, known, connected, strength, busy}, `connect(name)` with agent-supplied secret, `disconnect()`, `forget(name)`, `setPowered(b)`, `hold/listing(who)` |
| Bluetooth | adapter writes, busctl alias, discovery demand, device-state text | rows | `Bt` adapter: `present`, `on`, `discoverable`, `alias`, `setOn`, `setDiscoverable`, `rename(name)` (QtDBus in core), `discover(who, on)` ref-counted, `paired`/`nearby` models (keyed by address), `connect/disconnect/pair/forget(address)`, `status(address)` enum |
| Notifications | DND via Settings key | list UI | `Notifications.dnd`, `setDnd(b)`, `unread`, `history` model (core later), `markRead/clear/remove` |
| Power | processes, `sh -c`, hyprctl | confirm UI | new `Session`: `suspend()`, `logout()`, `reboot()`, `poweroff()`. Core: logind Manager over D-Bus; logout via `Windows`/Hyprland.dispatch, never a process |
| Search, Settings | none | button | Menus (already) |
| Spacer, Separator | none | everything | none |
| EdgePanel | `covered` window scan, string-keyed settings | slide, mask, surfaces | `Space.covered(screenName, edge, rect)` computed once per screen; `Settings.edge(prefix)` → typed `EdgeConfig` {edge enum, shape enum, roundness, length mode, percent, mode enum, size}; `Space.register(panel config)` instead of passing whole panels |

---

### 5. Target structure and convention

```
edges/
  EdgePanel.qml        typed EdgeConfig in, contentLength in; surfaces lazy; body invisible when hidden
  EdgeSurface.qml      Surface + GlassShape with one radius rule (used by EdgePanel and bar islands)
  Surface.qml          shape only (ShapePicker keeps using it)
  EdgeMetrics.qml      optional: per-panel typed metrics (bar: BarMetrics; dock: its ratios moved here)
bar/
  Bar.qml              EdgePanel + Lane Repeater + Popover; placement from target length
  BarLane.qml          (from inline Lane), BarSlot.qml (from inline Slot, lazy island Loader)
  BarMetrics.qml       QtObject {thickness; readonly property int icon/text/…/textAt(pct)}; one per bar, widgets read bar.m
  BarWidget.qml        required bar, entry; typed props; popup as Component from bar/popups
  parts/  IconValue, BarFlow (oriented Grid), BarCell (hover cell), BarLabel (measured elided PlainText)
  widgets/<Type>.qml   view only, <100 lines each
  popups/<Type>Popup.qml
controls/  SliderRow (was PopupSlider), ToggleRow, FieldRow, ConfirmAction, capped PopupListView
services/  Audio, Media, Session, Workspaces (or Windows API), Bt; one demand pattern (hold/release)
```

#### Checklist: adding a bar widget
1. **Service first.** Anything that reads or writes the system goes in `services/<Domain>.qml` (or oblio-core): typed functions, enums for states, protocol strings only there, `hold(who)/release(who)` if it polls. The widget imports only `qs.services`, `qs.controls`, `qs.bar`.
2. **File.** `bar/widgets/<Type>.qml`, root `BarWidget`, `pragma ComponentBehavior: Bound`, no `property var` without reason, typed function signatures.
3. **Catalog.** Add `{type, file, name, icon, about, options[{key,label,kind,default,…}]}` to BarWidgets.catalog. Read options only via `opt(key)`; defaults always apply because `entry` is set before creation.
4. **Size.** `length` = content's implicit size along the bar; 0 hides it. Every size from `bar.m` (BarMetrics); never `thickness * N`. Use IconValue / BarFlow / BarCell / BarLabel instead of hand Grids and hover rectangles.
5. **Text.** Any outside string uses `textFormat: Text.PlainText` and elides.
6. **Interaction.** `popup: Component { <Type>Popup {} }` (file in bar/popups, `required` data, Theme tokens, capped ListView for lists); `onActivated` / `onScrolled` call service intents only; confirm-twice via ConfirmAction.
7. **Motion.** `Anim` / Theme.ms only; things that come and go animate `reveal` (the Slot hides at length 0); no permanent `clip`.
8. **Test.** All 4 edges; continuous, scattered and one-surface; fit, fixed and full; popup on every edge; N shell reloads (no orphaned processes, demand counts return to 0); nested harness.

#### Checklist: adding an edge panel
1. `Settings.<prefix>{Edge,Shape,Roundness,Length,LengthPercent,Mode,Size}`, read through `Settings.edge(prefix)`.
2. A Parts entry (namespace `oblio-<prefix>`, floor) so Styles and layer rules pick it up.
3. A generic edge-conflict rule. Replace the bar/dock-only keepEdgesApart with an order of panels.
4. Content via children + `contentLength`; set `empty` / `forceShown`; its own metrics object.
5. EdgeSettings page with the prefix.

---

### 6. Numbers

| File | Lines | var props | functions (typed) | Timers | execDetached / Process | Repeater (model) | ListView | clip | layer | effects (GlassShape / ClippingRect) | Behaviors | Loaders | required |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Bar | 243 | 10 | 3 (0) | 0 | 0 | 2 (ScriptModel, keyed) | 0 | 0 | 0 | 1 GlassShape per Island (in every Slot and Lane) | 0 | 2 | 2 |
| BarWidget | 60 | 3 | 2 (0) | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| IconValue | 40 | 1 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 1 |
| PopupSlider | 92 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Battery | 87 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Bluetooth | 168 | 5 | 2 (0) | 0 | 1 exec (busctl) | 2 (ScriptModel, keyed; unbounded) | 0 | 0 | 0 | 0 | 0 | 0 | 1 |
| Brightness | 38 | 0 | 1 (0) | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Clock | 131 | 2 | 0 | 0 | 0 | 2 (int 7, int 42, fixed) | 0 | 0 | 0 | 0 | 0 | 0 | 2 |
| Media | 276 | 3 | 2 (0) | 2 (linger 1500, position 500 ms) | 0 | 0 | 0 | 1 | 0 | 2 ClippingRect | 2 | 0 | 0 |
| Network | 176 | 1 | 1 (0) | 0 | 0 | 0 | 1 (ScriptModel, keyed) | 1 | 0 | 0 | 0 | 0 | 1 |
| Notifications | 111 | 1 | 0 | 0 | 0 | 0 | 1 (ScriptModel, objectProp) | 1 | 0 | 0 (a Card + GlassShape per delegate) | 0 | 0 | 1 |
| Power | 48 | 2 | 0 | 0 | 1 exec (systemctl / `sh -c`) | 1 (JS array, constant) | 0 | 0 | 0 | 0 | 0 | 0 | 1 |
| Search | 12 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| SettingsButton | 12 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Separator | 20 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Spacer | 11 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Tray | 68 | 1 | 1 (0) | 0 | 0 | 1 (ObjectModel) | 0 | 0 | 0 | 0 | 0 | 0 | 1 |
| Volume | 106 | 5 | 4 (0) | 0 | 0 | 1 (ScriptModel, keyed; unbounded) | 0 | 0 | 0 | 0 | 0 | 0 | 1 |
| WindowTitle | 54 | 2 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| Workspaces | 89 | 2 | 2 (0) | 0 | 0 | 1 (**int model, rebuilds**) | 0 | 0 | 0 | 0 | 3 | 0 | 1 |
| EdgePanel | 232 | 6 | 2 (0) | 1 (hide 400 ms) | 0 | 0 | 0 | 0 | 0 | 1 GlassShape | 2 | 0 | 1 |
| Surface | 105 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 1 (attached outline, only when visible) | 3 Shapes (CurveRenderer) per instance | 0 | 0 | 0 |
| **Total** | **2179** | **44** | **20 (0 typed)** | **3** | **2 exec, 0 Process** | **13 (1 rebuilding, 2 unbounded)** | **2** | **3** | **1** | — | **9** | **2** | **13** |

Other counts:
- `pragma ComponentBehavior: Bound`: 0 of 22 files.
- `textFormat`: 0 in scope.
- `Hyprland.dispatch` built in a widget: 1 (Workspaces).
- Widgets importing a system module directly: 6 (Pipewire, Mpris, Bluetooth, UPower, SystemTray, Hyprland).
- Polling caused by this scope: Media position at 2 Hz while its popup is open and playing; Space refreshToplevels at 2 Hz while any panel is in smart mode; Brightness sysfs reread at 1 Hz whenever the widget exists.


---

## DK · Dock, notification views, search, wallpaper window

Finding IDs in this section are local: `C1` here is `DK-C1` everywhere else in this file.

Base path: `/home/tudor/oblio/desktop/oblio-shell/`. All line numbers are from the files as they stand now.

**How this was checked:**
- I read every file in scope in full. Outside the scope I read `services/{Windows,DockState,Apps,Notifications,Wallpaper,Theme,Glass,Menus}.qml`, `controls/{Anim,Spring,Card,DragArea,Overlay,Popover,MenuEntry,GlassShape,IconButton,Tooltip}.qml`, `edges/EdgePanel.qml`, `shell.qml` and `desktop/config/hypr/modules/windows.lua` (the contract part, `shell()`, deadlines, `finish()`, `window.close`).
- I also read Quickshell's own `/usr/lib/qt6/qml/Quickshell/Widgets/ClippingRectangle.qml`.
- qmllint was run per file. It is noisy: there is no `.qmllint.ini` and qmllint can't resolve `qs.*`, so its counts are only a rough guide.
- Nothing was modified.

---

### 1. Structure

#### Files (1,586 lines in total)

| File | Lines | What it is |
|---|---|---|
| `dock/Dock.qml` | 291 | EdgePanel subclass, one per screen. It builds the app list from `Hyprland.toplevels` + pins, runs the hover/preview state machine, handles drag-to-reorder/pin, writes pins to Settings, and creates DockMenu, DockPreviews and Genie. |
| `dock/DockItem.qml` | 157 | One icon: magnify/press scale, window dots + plus, name label, DragArea. Gets the whole dock as `property var dock`. |
| `dock/DockMenu.qml` | 84 | Popover: window rows, New window, Pin/Unpin, Quit. |
| `dock/DockPreviews.qml` | 320 | A strip layer `oblio-previews` holding a Card and a ListView of tiles. Each tile has a title split (`describe`), a close button and a ScreencopyView refreshed by a 30 fps timer. |
| `dock/Genie.qml` | 178 | The drawing half of minimize/restore. A ListModel of flights, a 1x1 `oblio-fx` layer that is always mapped, and a live ScreencopyView per flight. Reports ready/done. |
| `notifications/Toasts.qml` | 80 | Overlay layer on the focused screen; a Column + Repeater of toasts. Each toast's countdown is a `NumberAnimation on timeLeft`, followed by a fold and then `hideToast`. |
| `notifications/NotificationCard.qml` | 167 | Card for one entry: header, summary, body (StyledText), picture, action buttons, countdown line. Also used as the delegate in the bar bell's ListView (`bar/widgets/Notifications.qml:100`). |
| `search/Search.qml` | 203 | Overlay: a pill TextInput + a results Card with a ListView over `ScriptModel{ Apps.search(query) }`. Has an IpcHandler and listens to Menus.requested. |
| `search/SearchRow.qml` | 60 | One result row; emits `hovered(globalPoint)` and `picked`. |
| `wallpaper/WallpaperWindow.qml` | 46 | Background layer per screen; crossfade between two Images. |

#### Dependencies
- **Dock** → EdgePanel, Settings, DockState, Windows, Apps, Theme, Hyprland.toplevels.
- **DockItem** → `dock.*` (about 15 members), Apps, Windows, Settings, Theme, controls (DragArea, PlusMark).
- **DockMenu** → Popover, MenuEntry, Divider, Windows, `dock.togglePin`/`dock.screenRect`.
- **DockPreviews** → `dock.{apps, previewKey, previewItem, screenRect, extent, edge, closeWindow, restoreWindow, previewHovered}`, Card (→ GlassShape → Glass), Apps, Windows, Settings, Icons.
- **Genie** → `dock.{screen, vertical, iconRect}`, Windows signals (leaving/arriving/going/dropped) and calls (ready/done), Hyprland.toplevels, Styles.appOpacity, Settings (borderSize, rounding), Theme.
- **Toasts** → Notifications (toasts, timeout, hideToast), Hyprland.focusedMonitor, Settings (bar edge).
- **NotificationCard** → Notifications (live, actions, invoke, icon, ago), Card, IconButton, Button.
- **Search** → Overlay, Card, Spring, Anim, Apps.search, Parts.option, Menus.
- **WallpaperWindow** → Wallpaper.url/desktop, Theme.

#### Who owns which state

| State | Owner today | Comment |
|---|---|---|
| Pinned apps | Settings `dockPinned` | Written from view code: `Dock.endDrag` (:188) and `Dock.togglePin` (:216); the pin rules live in the view. |
| Order of unpinned apps (session) | `DockState.otherOrder` (`var`) | Written by `Dock.endDrag` (:190). |
| App groups (windows grouped by app id) | Each Dock instance (`Dock.apps` :119) | Recomputed per screen; a projection that duplicates work across screens. |
| Window list per app | `Hyprland.toplevels` (truth), projected in `Dock.apps` | — |
| Hover / preview phase | Dock: 5 properties (`hoverKey`, `hoverItem`, `previewKey`, `previewItem`, `previewHovered`, `previewHeld`, `quietKey`) + 3 timers | View state, but a pile of booleans (see M8). |
| Preview card geometry, tile captions | DockPreviews (`shownApp`, `shownIcon`, `settled`, tile `info`) | Transient, fine. |
| Flights (minimize/restore pictures) | Genie ListModel; phases and timings owned by windows.lua | The shell side also has timings of its own (see M5). |
| Toasts list | `Notifications.toasts` | Fine. |
| Toast countdown, expiry, pause on hover | The view (Toasts delegate animation) | The view decides when a notification expires and calls `hideToast`, which dismisses the server object. |
| Search query / selection / pointer-vs-keys | Search (`query` duplicates `field.text`) | View state. |
| Search results | `Apps.search()` recomputed per keystroke into a ScriptModel | — |
| Wallpaper path | Settings via Wallpaper | — |
| Wallpaper crossfade | WallpaperWindow (`shown`/`next` + SequentialAnimation) | Fine. |

---

### 2. Findings

Severity: **C** = critical, **M** = major, **m** = minor. "§" is the PRACTICES-C section. I found no confirmed crash or memory leak (no C findings); the risky ones are marked.

#### Bugs and risks

**M1. Untrusted text is rendered as markup** (§6 "text: PlainText"; security/privacy). *Likely; verify.*
- Default `Text.AutoText` switches to StyledText when the string looks like a tag. Window titles are controlled by web pages, and StyledText supports `<img src=...>`, which QQuickPixmap can fetch over the network.
- Affected:
  - `dock/DockPreviews.qml:224` (`tile.info.title`) and `:234` (note);
  - `controls/MenuEntry.qml` text, used by `dock/DockMenu.qml:58` (window titles);
  - `notifications/NotificationCard.qml:172` (summary; the spec says plain text);
  - `notifications/NotificationCard.qml:185` body: StyledText on purpose, but `<img>` is not filtered even though the server does not advertise body-images;
  - DockItem label `:117`.
- Fix: `textFormat: Text.PlainText` everywhere except the body. Sanitize the body in Notifications (drop `<img>`), or use a whitelist.
- Test: give a page the title `<img src="http://127.0.0.1:9/x">` and watch for the connection.

**M2. The previews card runs off the screen when an app has many windows.**
- Code: `dock/DockPreviews.qml:43-51,117`. Length = n·232 + (n−1)·6 + 16. The start is clamped with `Math.max(8, …)`, but the length is never capped.
- From 8 windows on a 1920 px edge (6 on a vertical 1080 px edge) the tiles are past the screen edge. `interactive: false`, so they can't be reached.
- Every tile also captures at 30 fps.
- Fix: cap the length to `room - 16` and shrink `tileWidth` to fit, or make the list scrollable. Capture only the tiles in view.

**M3. The preview re-attach can loop.** *Uncertain; never observed.*
- Code: `dock/DockPreviews.qml:302-311`. Every 33 ms tick re-creates the capture whenever `!shot.hasContent`.
- That includes the start, before the first frame has arrived. If the first frame takes more than 33 ms (dGPU waking, an offscreen render of a minimized window), the capture is torn down every tick and the tile never gets a picture, while the compositor churns capture sessions.
- Fix: re-attach only after content was had and then lost (`hadContent` flag or a `sourceSize` change), with backoff.

**M4. Genie's "one frame later" is a 16 ms timer** (§8 reliability, AGENTS contract).
- Code: `dock/Genie.qml:104-113`. On outputs below 60 Hz (VRR at 48 Hz, 30 Hz projectors) `ready` can reach windows.lua before the picture is presented. Lua then conceals the window and there is a see-through flash.
- At 165 Hz the timer waits about 2.6 frames for nothing.
- Fix: report on the window's next `frameSwapped` after `shown` (`GlassShape` already uses `Window.window.frameSwapped`).

**M5. Shell-side timings break the "windows.lua owns ALL timings" contract.**
- Code: `dock/Genie.qml:107` (16) and `:127` (250 ms no-picture fallback, not scaled by motion, independent of Lua's 300 ms covering deadline).
- Also, a restore ("in") flight is removed only by Lua's `drop` (`:121`). If that line is lost or delayed, the full-screen fx layer stays mapped with a `live: true` ScreencopyView running at screen rate until the next oblio-fx message arrives. The FileView re-read only recovers when another message comes. Unlikely, but unbounded.
- Fix: Lua sends the fallback/deadline in `leave`/`arrive` (e.g. `arrive ADDR X Y W H DEADLINE`), and Genie drops on its own past `deadline + HOLD`. This is a reconciliation path, as §2 requires.

**M6. The toast countdown costs work every frame** (§6 "keep JS out of per-frame paths", §9, §10).
- Code: `notifications/Toasts.qml:68-74` drives `NotificationCard.qml:241`, a JS binding `width: parent.width * Math.max(0, card.remaining)`.
- Every toast repaints its layer at screen rate (165 Hz) for 7 s. Each `frameSwapped` also runs `GlassShape.check()` for every card (ancestor walk + 2 mapToItem + JSON.stringify, `controls/GlassShape.qml:253-271`), and Hyprland recomposites the glass under it.
- Fix:
  - a render-thread `ScaleAnimator` on the inner bar (`transformOrigin: Item.Left`) driven from start/pause, so no binding runs per frame;
  - measure before vs after with `pidstat` while 3 toasts count down;
  - consider skipping GlassShape checks when nothing moved (an item-level dirty flag instead of a check on every frame).

**M7. Genie runs JS every frame** (§6).
- Code: `dock/Genie.qml:86-101`. For each flight, every frame: 2 `ease()` calls, 4 `lerp()`, 4 `Math.round`, and `opacity` calls `Styles.appOpacity()`, which does `list.find` + `targets.some` + string building.
- Quickshell loads QML without AOT compilation, so this all runs in V4.
- Fix:
  - hoist `Styles.appOpacity` into `readonly property real alpha` (it doesn't depend on `p`);
  - drive `across`/`toward` with two NumberAnimations (`Easing.InOutCubic`, toward delayed by a PauseAnimation of 8 %, across ending at 85 %) so only arithmetic bindings remain;
  - measure frame time with `QSG_RENDER_TIMING` in the nested harness.

**M8. The preview hover logic is a pile of booleans** (§2 "one enum / one phase").
- Code: `dock/Dock.qml:49-110`. Seven properties, three timers and four change handlers feed `syncPreview()`. Valid states (closed / pending / open / grace / held / quiet) are implicit, and invalid combinations can be represented (e.g. `previewHeld` with `previewKey === ""`).
- Fix: a `PreviewController` (QtObject) with `enum Phase { Closed, Pending, Open, Grace, Held }`, one transition function, and named interval constants.

**M9. Pin and order rules live in the view** (§2 owner table, §1 "one entry point").
- Code: `Dock.endDrag` (:181-194), `Dock.togglePin` (:216-222). DockMenu reaches into it (`menu.dock.togglePin`, `DockMenu.qml:74`). DockState is written from a view (`Dock.qml:190`).
- Fix: a services singleton (see §4) with `pin`, `unpin`, `togglePin` and `commitOrder(keys)`.

**M10. App grouping is computed once per screen and allocates every time** (§2 projection, §5).
- Code: `Dock.apps` (:119-131) runs for each Dock instance on any `Hyprland.toplevels` change, and builds new objects and arrays each time.
- Downstream: every DockItem's `app` (`DockItem.qml:15`) is a new object, so `entry`, `running`, `active` and `allMinimized` all re-run. DockMenu's Repeater over `menu.app.windows` (`DockMenu.qml:54`) rebuilds all rows while the menu is open. DockPreviews' `app` changes too.
- Fix: one service-level projection (QML service now, oblio-core model only if measured), with stable per-app objects.

**M11. Toplevel lookup by address and app-id resolution are each written several times** (§1 "protocol strings built in one place", §2 "no business rule in two places").
- Address lookup: `Hyprland.toplevels.values.find(t => "0x" + t.address === address)` appears in `dock/Dock.qml:41` and `dock/Genie.qml:79`, while `Windows.address()` (`services/Windows.qml:35`) already owns the `0x` rule.
- App id:
  - `Dock.appIdOf` (:112) falls back to `lastIpcObject.class`;
  - `Genie.qml:101` uses only `wayland.appId`;
  - `Apps.installed` (`services/Apps.qml:76-77`) matches by `startupClass || id`, so Styles and the dock can disagree for apps whose desktop id differs from their class.
- Fix: `Windows.toplevel(address)`, `Windows.appId(t)`, and one key rule (`Apps.key(appId)`).

**M12. Launching an app happens in five places, two different ways** (§1 one entry point, §7 one adapter).
- `entry.execute()` in `Dock.qml:198`, `DockItem.qml:149`, `DockMenu.qml:69` and `Search.qml:44`.
- `gio launch` in `services/Desktop.qml:452,457,683`.
- Fix: `Apps.launch(entryOrId)` as the only path. That is the one place to add launch feedback, scopes (systemd-run/uwsm) or env cleanup later.

**M13. Window border colours are duplicated.**
- `dock/Genie.qml:159` hard-codes `#aa595959` / `#aab4b4bc` and uses `Theme.accent`.
- `services/Settings.qml:51-52` writes `rgba(595959aa)` / `rgba(b4b4bcaa)` and `accent + ee` alpha for Hyprland.
- So the genie's active border alpha differs from the real one (no `ee`).
- Fix: `Theme.windowBorderActive` / `windowBorderInactive`, used by both.

**M14. ClippingRectangle costs two offscreen layers plus a shader** (§10 effects per item).
- Verified in Quickshell's source: it is a `Rectangle{layer.enabled}` + a `ShaderEffectSource(hideSource)` + a `ShaderEffect`.
- Where it is used:
  - `dock/Genie.qml:162`: per flight, at window size (up to full screen), re-rendered every frame of a live capture;
  - `dock/DockPreviews.qml:272`: per tile, plus a MultiEffect layer per muted minimized tile (`:300-301`), so a layer inside a layer, in a delegate;
  - `notifications/NotificationCard.qml:197`: per card with an image, including bell-list delegates.
- Fix:
  - measure first (`QSG_VISUALIZE=overdraw`, frame time during a flight);
  - candidate: one ShaderEffect with a rounded-rect mask fed directly by the ScreencopyView as a texture provider (one pass, no ShaderEffectSource), and desaturation folded into the same shader;
  - for 48 px notification pictures, a plain Image with a radius-masking shader, or an unclipped square.

**M15. Previews capture minimized windows 30 times a second** (§7 events over polling, §9 lightness).
- Code: `dock/DockPreviews.qml:310`. A window on `special:minimized` never changes, yet each capture costs the same.
- Fix: capture minimized tiles once (re-attach on size change), and run the timer only for visible windows. Lower the rate as the tile count grows. AGENTS measured about 9 % CPU for 2 tiles; N tiles is unmeasured.

**M16. The toast lifecycle lives in the view, and only some removal paths fold** (§2 intent → request → observe; delegates hold no durable state).
- Expiry, the hover pause and the call to `hideToast` (which dismisses the server notification, `services/Notifications.qml:41`) all happen in a delegate's animation.
- `Notifications.invoke()` calls `hideToast` directly (`services/Notifications.qml:57`), and so does an app closing the notification (`:111-112`). In both cases the delegate is destroyed with no fold, while the timeout path folds (`Toasts.qml:44-58`).
- The fold timer is coupled by hand to Anim's duration (`interval: Theme.motionNormal`, `:56`).
- Fix:
  - Notifications owns `expiresAt`, `hold(key, on)` and one timer for the earliest expiry;
  - Toasts becomes a ListView whose `remove` transition (`ListView.delayRemove`) folds every removal the same way;
  - the countdown line just shows `(expiresAt - now)/timeout`.

**M17. A replaced notification may not restart its countdown.** *Uncertain.*
- When an app replaces a notification, it keeps its key (`services/Notifications.qml:81-82`). With `ScriptModel { objectProp: "key" }` (`Toasts.qml:37`) the delegate is reused, and `NumberAnimation on timeLeft` is already running, so the new content inherits the old remaining time. A `leaving` delegate also stays leaving.
- Fixed for free by M16 (the service resets `expiresAt` on replace).

**M18. Notification timeout unit.** *Uncertain, outside the scope but feeds Toasts.*
- `Notifications.timeout()` treats `expireTimeout` as ms (`Math.max(t, 3000)`). The qmltypes declare a `double`, and I believe Quickshell documents it in seconds.
- If it is seconds, every app-specified timeout collapses to 3 s.
- Verify with `notify-send -t 10000` and time the card.

**M19. No `pragma ComponentBehavior: Bound` anywhere** (§6), and few `required` properties.
- Bound is missing in all 10 files, and in the whole shell.
- Delegates reach outer ids unqualified or through ids: Genie `win`/`fx`/`flights`, DockPreviews `root`/`frames`, Search `root`/`results`, `index` in `Search.qml:197`.
- `DockItem.key`/`dock`, `DockMenu.dock`/`item` and `SearchRow.details` are plain properties instead of `required`.

**M20. Untyped interfaces everywhere** (§6 "typed everything").
- 32 `var` properties (§6 of this report). Notable:
  - `DockItem.dock`, `DockMenu.dock`, `Genie.dock`, `DockPreviews.dock` should be `Dock` (or, better, narrow required values);
  - `Genie.screen` should be `ShellScreen`;
  - `Search.rest` should be `point`;
  - `SearchRow.modelData` should be `DesktopEntry`.
- 35 named functions without parameter or return types. The only typed ones are the 3 IpcHandler functions, which Quickshell requires to be typed.

**M21. DockItem reaches into about 15 of its parent's members** (§1 "no component reaching into…", §4 reusable controls take required properties).
- It reads `dock.iconSize`, `pad`, `dot`, `dotGap`, `maxDots`, `edge`, `vertical`, `dragging`, `menuOpen`, `previewKey`, `listItem` and `apps`, and calls `hoverIcon`, `pressIcon`, `startDrag`, `moveDrag`, `endDrag`, `openMenu` and `click`.
- Fix: required typed properties (`app`, `iconSize`, `edge`, `labelAllowed`, `metrics`), and signals up (`hoverChanged`, `pressed`, `dragStarted(pos)`, `dragMoved`, `dropped(cancel)`, `menuRequested`, `activated`, `newWindowRequested`). Dock wires them in the delegate.

**M22. Glass is sent to Hyprland every frame while a card animates.** *Cross-cutting; GlassShape/Glass are outside the scope.*
- The Search pill/list Springs (`Search.qml:90-91,159-160`), the DockPreviews length/depth/middle animations (`:112-114`) and the toast fold each change the glass shape every frame.
- Each change goes through `Glass.flush`, which builds a Lua string and sends `Hyprland.dispatch` to the socket every frame.
- By design (Round 2 in AGENTS), but it is the largest per-frame cost in these parts. It is a candidate for oblio-core (a binary or batched shape channel) once measured.

#### Minor

- **m1** `dock/Dock.qml:30`: `forceShown` ignores flights. With autohide or smart mode hiding the dock, `iconRect` maps through the slid-out body (`EdgePanel.qml:175`), so windows fly off the screen edge instead of into an icon. Add `|| genie.flying`.
- **m2** `dock/DockPreviews.qml:101` and `DockMenu.qml:22`: `screenRect(item)` calls `mapToItem`, which is not reactive. The card and menu don't follow an icon that moves (another app opens, Grid move transition) while they are open.
- **m3** `dock/DockPreviews.qml:187-196`: clicking a non-minimized window's tile does nothing (a stated gap). The expected action is `Windows.focus(t)`.
- **m4** `dock/DockPreviews.qml:250,256`: hard-coded `#e5484d` / `"white"` (also in `settings/pages/WallpaperPage.qml:149`). Should be `Theme.danger` / `Theme.accentFg`. The close button reimplements `controls/IconButton` (which NotificationCard uses); add a `danger` mode to IconButton.
- **m5** `dock/DockItem.qml:95-122`: a name label instantiated per icon (Rectangle + Text + 3 Behaviors) duplicates `controls/Tooltip.qml` with a different border (`Theme.border` vs `hairline`). It has no max width or elide, and the window overflow is 200/48 (`Dock.qml:28`). Use one shared label in Dock, positioned at the hovered icon.
- **m6** `dock/Dock.qml:265-273`: a Loader per slot only to skip the divider. Use a DelegateChooser, or put the divider outside the list.
- **m7** `dock/Dock.qml:170-179`: `moveDrag` repeats the Grid's geometry (iconSize/divider width + spacing). It is correct today but is a second source of layout.
- **m8** Magic numbers (§3/§6 "no magic numbers"):
  - Dock: 0.6, 0.3, /9, 0.75, 200/48, 2, 6, 1.1, 0.7, 450/280/1500;
  - DockItem: 0.92/1.15/0.35/0.3, 12/6, 20/10, 8, 1.5;
  - DockPreviews: 232/140/44/8/6/10/24/18/36/40/80/0.6/24/14/0.92;
  - Genie: 0.85/0.08/0.7/0.3;
  - Toasts: 372, 8 px margins;
  - NotificationCard: 14/12/28/24/18/22/48/10/96/5/3/0.85;
  - Search: 56/50/0.6/18/22/12/20/8/56/4/48; SearchRow: 56/40/80/12/8/2.
  - The row height is defined twice (`Search.qml:147` and `SearchRow.qml:15`).
  - Timer intervals are allowed outside Theme.ms (AGENTS), but should be named constants.
- **m9** Durations: all go through `Theme.ms`/Anim (good, no bare `duration: N`). But there are 8 distinct paces and 4 easings that bypass `controls/Anim` and its "one spec": `Theme.ms(150/160/180/200/220/450)`, OutBack, InOutCubic, Linear (`DockItem.qml:41,66-68,79-80,109-111`, `Dock.qml:244`, `Toasts.qml:75`, `WallpaperWindow.qml:306`, `Search.qml:183`). Collapse them to motionQuick/motionNormal through Anim, plus named exceptions.
- **m10** `notifications/Toasts.qml:18`: the `screen` binding duplicates `Overlay.focusedScreen()` (`controls/Overlay.qml:31-34`). It also follows focus while toasts are visible, so cards may jump monitors (*uncertain*: Quickshell recreates the surface on a screen change).
- **m11** `notifications/Toasts.qml:47-48`: `clip: leaving` on a delegate. During the fold, the card's GlassShape keeps its full, unclipped size (GlassShape maps its own rect and ignores ancestor clip). The glass rect fades in place while neighbours slide (*uncertain visually*). Solved by M16's ListView fold, which shrinks the card itself.
- **m12** `notifications/NotificationCard.qml:22`: `buttons` returns a new array from `Notifications.actions()` whenever `live` is reassigned (any notification arriving), so every card's action Repeater rebuilds. `:190` uses `opacity: 0.85` on text where a colour should be used (`Theme.tint(Theme.text, .85)`).
- **m13** `NotificationCard.qml:107`: `width: parent ? parent.width : 360` (a parent dependency plus a magic number). Make it a required width.
- **m14** `search/Search.qml:16,119,35-36`: `query` is a second copy of `field.text`, kept in step by a handler and reset twice in `open()`. Make it `readonly property alias query: field.text`.
- **m15** `search/Search.qml:48-62`: two control entry points (an IpcHandler `search` plus `Menus.request("search", …)`) with duplicated dispatch. Keep the Menus one (`qs ipc call menus request search toggle` exists) or route the IPC through it.
- **m16** `wallpaper/WallpaperWindow.qml:281-286`: a change mid-fade does `fade.stop(); next.opacity = 0`, which snaps back to the older picture before the new one fades in. After a fade both Images hold the same picture permanently: double overdraw, one shared pixmap-cache entry (*uncertain*). `win.screen.width` throws a TypeError while a monitor goes away (EdgePanel's note: screen can be null). Alternate A/B roles (z swap) instead of copying source.
- **m17** `dock/DockItem.qml:132`: `Component.onDestruction` calls back into the dock (`syncPreview`, which restarts timers) during teardown on reload. Harmless today; with typed signals it goes away.
- **m18** `dock/Dock.qml:196-202`: a pinned app with no desktop entry fails silently on click. There is also no launch feedback.
- **m19** Style: `DockItem.qml:114` (`font.family` before `id`), duplicated comment at `Dock.qml:135-136`, `Item { id: nothing }` duplicated with `EdgePanel.qml:166` (a `Region {}` would do).
- **m20** Tooling: there is no `.qmllint.ini`, and qmllint can't map `qs.*`. Real warnings are buried in about 300 lines of import and unqualified noise. The genuine ones include DockMenu's inline `Entry` confusing `required` checks, and missing Bound.

---

### 3. Duplication and inconsistency

1. Toplevel by address: `Dock.qml:41` and `Genie.qml:79`, vs `Windows.address()`.
2. App id of a toplevel: three rules (Dock `appIdOf` with lastIpc fallback; Genie/Styles `wayland.appId` only; `Apps.installed` `startupClass || id`).
3. Launching: 4× `entry.execute()` in scope, plus `gio launch` in Desktop.qml.
4. Focused screen: `Toasts.qml:18` and `Overlay.focusedScreen()`.
5. Window border colours: `Genie.qml:159` and `Settings.qml:51-52`.
6. Hover labels: the DockItem label and `controls/Tooltip` (different border, no delay, no max width).
7. Close buttons: hand-made in DockPreviews and IconButton in NotificationCard; the red danger hex also appears in WallpaperPage.
8. "Freeze while fading out" is solved three ways: DockPreviews `shownApp`/`shownIcon`/`info`, Toasts `leaving` + timer, and Overlay `fading` item.
9. Fold/remove animation: DockPreviews uses ListView add/remove/displaced transitions (good); Toasts uses Column + Repeater + a manual height Behavior + a Timer; the bell's ListView has none.
10. Timing schemes: Anim (DockPreviews, Toasts, Search) vs hand-written NumberAnimation with `Theme.ms(N)` (DockItem, Dock, Toasts' fade-in, Wallpaper, Overlay, Popover) vs Spring (Search).
11. Screencopy: DockPreviews uses manual `captureFrame` at 30 fps; Genie uses `live: true` at screen rate. Two different cost models, neither documented in one place.
12. Card styling: NotificationCard overrides Card's radius, colour and border for compact mode, re-deciding what Card owns.
13. Popup positioning: DockPreviews computes its own clamped placement (`start`) and Popover has its own `x`/`y` clamps; same idea, two codes.
14. Search's "pointer must move before it picks" (`rest`/`pointing`) is unique to Search; PopupList/TargetPicker don't do it (inconsistent behaviour between lists).

---

### 4. Backend split

**Stays view (QML):**
- Every animation, the genie path math, the card layout (`layout()`), the drag carry (`shownList`/`dropIndex`), hover phases (as a PreviewController), the crossfade, search keyboard/pointer picking, `describe()` title splitting (presentation), and the screencopy scheduling (ScreencopyView is a Quickshell item).

**Becomes a QML service now** (no C++ needed; PRACTICES-C §14 says no C++ window model unless measured):
- `services/DockApps.qml`, replacing DockState and the grouping and pin logic in Dock.qml:
  - `readonly property list<string> keys`, `pinnedKeys`, `otherKeys`
  - `function app(key: string): var` (stable object per key: `{ id, key, pinned, windows }`)
  - `function pin(id: string)`, `unpin(id: string)`, `togglePin(id: string)`
  - `function commitOrder(keys: list<string>)` (pins before "|", session order after)
  - `function activate(key: string)` (→ `Windows.toggleApp`), `launch(key: string)` (→ `Apps.launch`)
- `services/Windows.qml` additions:
  - `toplevel(address: string): HyprlandToplevel`
  - `appId(t): string`
  - (later) carry deadlines from `leave`/`arrive`
- `services/Apps.qml`: `launch(entry)` as the one launcher; `key(appId: string): string` as the one matching rule (including startupClass).
- `services/Notifications.qml`:
  - toast expiry: `expiresAt` per entry, `hold(key: string, on: bool)`, one Timer for the earliest expiry, reset on replace;
  - `dismissToast(key)` vs `invoke` without view-side timing;
  - sanitized `bodyHtml` / plain `summary`.

**oblio-core candidates** (only after OBLIO-CORE step-0 measurements):
- `Oblio.Core.NotificationModel`: QAbstractListModel, roles `key, app, icon, summary, body, image, time, critical, transient, read`; `ToastModel` as a filtered model with `expiresAt`, `paused`; history load/save off the GUI thread (already item 3 in OBLIO-CORE.md).
- `Oblio.Core.AppIndex`: the desktop-entry reader planned in OBLIO-CORE (launcher reader), with `AppSearchModel { query: string }`. Roles `id, name, genericName, comment, icon, rank`; rank rules identical to `Apps.search` (prefix > word prefix > substring > other fields); `launch(row)` via GIO (`g_desktop_app_info_launch`), unifying with Desktop's `gio launch`.
  - Today JS search over about 200 entries per keystroke is cheap; measure before moving.
- `Oblio.Core.FxChannel`: reads only the bytes appended to `$XDG_RUNTIME_DIR/oblio-fx`. Today `Windows.read` re-splits up to 32 KB on every message, about 4 times per flight. Emits typed signals `leaving(address, rect, bool)` etc. Small; only if measured.
- `AppGroupsModel` (windows grouped by app, roles `key, appId, pinned, windowCount, active, allMinimized, iconUrl`): only if DockApps' JS projection shows up in measurements. PRACTICES-C §14 keeps window truth in Hyprland/windows.lua, so this would be a pure projection.
- **Not moving:** Genie, previews, the wallpaper crossfade (all view), windows.lua (contract).

---

### 5. Target structure and conventions

```
dock/
  Dock.qml            EdgePanel + Grid + drag carry; wires DockItem signals to DockApps/Windows
  DockItem.qml        required: app, iconSize, edge, metrics; signals only
  DockLabel.qml       one shared name label (or controls/Tooltip with an immediate mode)
  DockMenu.qml        required: app, entry; calls DockApps/Windows/Apps directly
  PreviewController.qml  QtObject: enum Phase, intervals as readonly ints, hover(key,on)/press/hold
  DockPreviews.qml    card + ListView (length capped, scroll or shrink)
  PreviewTile.qml     the delegate in its own file (Bound, required modelData: HyprlandToplevel)
  Genie.qml / Flight.qml  flight delegate in its own file; frameSwapped-based ready; Lua-supplied deadline
notifications/
  Toasts.qml          ListView with add/remove(delayRemove fold)/displaced transitions
  NotificationCard.qml  required entry + width; PlainText summary; sanitized body
  CountdownLine.qml   ScaleAnimator-driven, reads expiresAt/paused
search/
  Search.qml          query = alias of field.text; one control entry (Menus)
  SearchRow.qml       required modelData: DesktopEntry, index; height from Search
wallpaper/WallpaperWindow.qml  A/B images, z-swap, null-safe screen
services/ DockApps.qml (new, replaces DockState), Windows (+toplevel, appId), Apps (+launch, key)
```

**Conventions for a new feature here:**
- **Pragmas and types:** `pragma ComponentBehavior: Bound` in every file with a delegate. `required` typed properties; no `property var dock`. Typed function parameters and returns.
- **Children report, parents act:** children emit intent signals and the parent or a service acts.
- **One way to do things:**
  - window actions and toplevel lookups only through `Windows`; launching only through `Apps.launch`; pins and order only through `DockApps`;
  - surfaces through `Card`/`Overlay`/`Popover`; hover text through Tooltip/DockLabel;
  - icons through `Apps.appIcon`/`Apps.icon`;
  - colours from Theme only (no hex in views).
- **Timing and animation:**
  - every motion through `Anim` (or `Spring`) and `Theme.motionQuick/Normal`; any other pace is a named Theme constant;
  - timer intervals are named readonly ints;
  - anything about window phases or deadlines comes from windows.lua.
- **Rendering:**
  - no JS in bindings that change every frame: use Animators or easing curves, and hoist lookups out of animated bindings;
  - hide with `visible: false` (opacity only to keep a layout slot, with a comment);
  - no clip or effects in delegates; at most one effect per group;
  - ScreencopyView only while its window is visible, rate-limited, captured once for still (minimized) windows.
- **Text:** `textFormat: Text.PlainText` for anything from an app, window or notification. Markup only after sanitizing in the service.
- **Lists:** ListView with transitions for lists whose items come and go; Repeater only for short fixed sets.
- **Lint:** a `.qmllint.ini` plus an import map for `qs.*` before relying on qmllint.

---

### 6. Numbers

| File | Lines | Timers (interval) | `var` props | Untyped fns | Repeater / ListView | ScreencopyView | Layers / effects / clip | Behaviors | `required` |
|---|---|---|---|---|---|---|---|---|---|
| Dock | 291 | 3 (450, 280, 1500 one-shot) | 7 | 17 | 1 Repeater (ScriptModel of strings) | 0 | 0 | 0 (+1 Grid move transition) | 1 |
| DockItem | 157 | 0 | 3 | 2 (+1 handler) | 1 Repeater (int model, dots) | 0 | 0 | 8 (+1 `on scale`) | 0 |
| DockMenu | 84 | 0 | 5 | 1 | 1 Repeater (JS array, rebuilt on every toplevel change) | 0 | 0 | 0 | 1 |
| DockPreviews | 320 | 1 (33 ms repeating, only while visible) | 8 | 2 (+2 handlers) | 1 ListView | 1 per tile (manual 30 fps) | ClippingRectangle per tile (2 layers + shader), MultiEffect layer per muted tile, ListView clip | 8 | 2 |
| Genie | 178 | 2 per flight (16, 250) | 3 | 4 (+4 handlers) | 1 Repeater (ListModel) | 1 per flight (`live: true`, screen rate) | ClippingRectangle per flight at window size | 0 | 13 |
| Toasts | 80 | 1 per leaving toast (`Theme.motionNormal`) + NumberAnimation-as-timer per toast | 1 | 1 | 1 Repeater (ScriptModel, objectProp key) | 0 | clip per leaving delegate | 2 (+1 `on opacity`, +1 `on timeLeft`) | 1 |
| NotificationCard | 167 | 0 | 3 | 0 | 1 Repeater (actions) | 0 | ClippingRectangle per card with an image; GlassShape per card | 0 | 2 |
| Search | 203 | 0 | 1 | 8 (+1 handler; 3 typed IPC) | 1 ListView | 0 | 2 clip (TextInput, ListView); GlassShape ×2 (pill, list) | 7 | 0 |
| SearchRow | 60 | 0 | 1 | 0 | — | 0 | 0 | 0 | 2 |
| WallpaperWindow | 46 | 0 | 0 | 0 | — | 0 | 0 (2 full-screen Images, both drawn after a fade) | 0 | 0 |
| **Total** | **1,586** | 7 sites | **32** | **35** named untyped (+8 handlers) | 6 Repeaters, 2 ListViews | 2 sites | 3 ClippingRectangle sites, 1 MultiEffect, 4 clips, about 5 GlassShapes | 25 | 22 |

**Other counts:**
- `pragma ComponentBehavior: Bound`: 0 of 10 files (0 in the whole shell).
- Direct Hyprland dispatch from these parts: 0 (good; all through `Windows`). Direct Hyprland reads: `Dock.qml:41,123`, `Genie.qml:79`, `Toasts.qml:18`.
- `entry.execute()` call sites in scope: 4.

**Per-frame JS while animating:**
- Genie: about 13 bindings plus a `Styles.appOpacity` lookup per flight per frame at 165 Hz.
- Toasts: 1 binding plus a GlassShape check per toast per frame for the whole countdown.
- Previews: 1 handler per tile at 30 Hz plus a GlassShape check per swapped frame.
- Search Spring and preview card motion: a `Glass.flush`, i.e. one Hyprland dispatch per frame.

**Measured numbers available:** only AGENTS' preview figures (live capture about 15 % of a core, 30 fps with 2 tiles about 9 %, 0 when closed) and the genie timings (motion at 68 ms, minimize done at 328 ms). None for toasts, genie frame time, many preview tiles, or ClippingRectangle cost. Those are the step-0 measurements to take before the changes in M2, M6, M7, M14 and M15.


---

## SET · Settings UI and controls

Finding IDs in this section are local: `C1` here is `SET-C1` everywhere else in this file.

Everything here was read in full: all 44 files in scope, docs/PRACTICES-C.md, docs/AGENTS.md, OBLIO-CORE.md, and the services they depend on (Settings, Parts, Styles, Theme, Menus, BarWidgets, Wallpaper, Displays, User, Glass, Battery, Apps). I also read Quickshell's own `ClippingRectangle.qml`. I ran `qmllint` read-only; nothing was changed.

**qmllint can't check this code.** Every `import qs.*` fails to resolve, so each file is flooded with `[unqualified]` warnings and the PRACTICES-C §11 lint gate is impossible today. Whatever lint signal survived is cited below.

---

### 1. Structure

#### Files (one line each)
**settings/** (1973 lines)
- `SettingsPanel.qml` (559): the whole Settings window.
  - IpcHandler `settings`, plus `Menus.requested`.
  - The page registry: a JS array keyed by *title*, with Parts that have options appended.
  - Overlay with a Card: drag, 8 resize Grips, sidebar (Avatar profile + page list), header, Flickable with a Loader for the current page, a custom scrollbar.
  - Three hard-wired Banners for the Display and Wallpaper drafts, and the close handler that reverts and discards those drafts.
- `BarLayout.qml` (505): the bar widget editor.
  - Island rows: drag header, Segmented style, trash, Flow of chips with hand-written drag/drop hit testing, a "+" PopupList catalog, a spacing slider.
  - "Add island".
  - Options of the selected widget, grouped by `section`, with the keepOne lock rule.
- `EdgeSettings.qml` (120): Place + Shape groups for one edge panel, reading `Settings.opts[prefix+Name]` by string concatenation.
- `OptionRow.qml` (69): one schema option turned into a Toggle, Segmented, Dropdown, TextBox or ValueSlider through a Loader. Value in, `picked` out.
- `PartPage.qml` (26): a generated page; one SettingGroup of OptionRows from `Parts.part(id).options`.
- `SettingGroup.qml` (31): SectionLabel plus a card Rectangle holding a Column.
- `SettingRow.qml` (56): title and description on the left, a control slot on the right, a Divider from the second row on.
- `ShapePicker.qml` (83): three preview tiles drawn with `edges/Surface`.
- `StyleCard.qml` (409): one style. Header (sample, rename, trash), roughly 30 rows (Material, Tint, Swatches, Opacity, Outline, Blur, Refraction, Highlight), and an "Applies to" chip Flow with a TargetPicker.
- `TargetPicker.qml` (115): a PopupList with a search header. Its model is rebuilt in JS from `Styles.parts` and `Apps.installed`.

**settings/pages/** (1095 lines)
- `DisplayPage.qml` (148): monitor tabs, mode/rate/scale/rotation, arrangement, "Use defaults".
- `AppearancePage.qml` (263):
  - ModeTile, accent Swatches, a StyleCard per style, "New style";
  - fonts, read by **two `fc-list` Processes in the page**;
  - shadow and animations.
- `WallpaperPage.qml` (370): two drop slots, a folder gallery (**FolderListModel in the page**), a Drag ghost.
- `BarPage.qml` (41), `DockPage.qml` (63), `WindowsPage.qml` (83), `InputPage.qml` (61), `BatteryPage.qml` (66): hand-written rows of Toggle, Slider and Segmented bound straight to `Settings.opts.X` / `Settings.set("X")`.

**controls/** (1550 lines)

| Control | Purpose | Reaches singletons |
|---|---|---|
| Anim | the one NumberAnimation spec | Theme |
| Spring | SpringAnimation scaled by animation speed | Theme |
| Button, IconButton | pill / round buttons | Theme |
| Toggle, Segmented, Dropdown, ValueSlider, TextBox | value controls: value in, intent signal out | Theme (Dropdown: Icons) |
| Swatches | colour row plus a rainbow ring that opens **its own ColorPicker** | Theme; accent palette and "Accent color" are the defaults |
| ColorPicker | Overlay window with wheel, brightness and hex | Theme, through Overlay/Card |
| PopupList | QtQuick.Controls Popup with an optional header Loader and a ListView | Theme |
| ListRow, MenuEntry, PopupHeader | popup/menu rows and header | Theme |
| SectionLabel, Divider, PlusMark, Glyph, Tooltip | small visuals | Theme |
| DragArea | MouseArea with a click/drag threshold | none |
| Avatar | the user's face in a circle (ClippingRectangle) | **User** |
| Overlay | full-screen layer window; registers with Menus | **Parts, Menus, Hyprland** |
| Card | part-styled card plus GlassShape | **Parts, Styles** |
| GlassShape | reports its shape to oblio-glass every frame | **Styles, Glass** |
| Popover | Overlay + Card next to a target | through Overlay/Card |

The folder mixes two kinds of things:
- generic primitives: Button, Toggle, Segmented, Dropdown, Slider, TextBox, rows;
- shell infrastructure: Overlay, Card, GlassShape, Popover, ColorPicker, Avatar, which are tied to Parts, Styles, Glass, Menus and User.

**Overlapping controls:**
- ListRow, MenuEntry, the BarLayout catalog delegate, the TargetPicker delegate, the Dropdown delegate and the SettingsPanel sidebar row are all "icon/image + title (+ subtitle) + hover row".
- ValueSlider, the ColorPicker brightness bar and the SettingsPanel scrollbar are three hand-written drag tracks.
- Button and IconButton overlap with the hand-made close glyph in SettingsPanel (lines 410-427).

#### How a settings page is built today
Three different ways:
1. **Hand-written page** (Bar, Dock, Windows, Input, Battery, Appearance, Display, Wallpaper).
   - A `Column { spacing: 22 }` of SettingGroups.
   - Each row is a SettingRow with a control whose `value: Settings.opts.k` and whose `onX: Settings.set("k", v)`.
   - The ranges, choices, labels and descriptions live only in the page. Settings.qml has no schema (no ranges, labels or validation).
2. **Generated from a schema.**
   - A Parts entry with `options` automatically gets a sidebar entry (SettingsPanel line 30) and `PartPage`, i.e. OptionRow per option.
   - BarLayout re-implements the same rendering with `section` + `keepOne` (lines 450-482).
3. **Composite editors embedded in pages:** EdgeSettings (prefix-templated keys), StyleCard, BarLayout.

Registration is the hand-written `pages` array plus a `Component { id: xPage }` in SettingsPanel. Lookup is by display **title** (`openPage("Search Tool")`; callers: Bar.qml:72 "Bar", DesktopMenu.qml:183/189 "Wallpaper"/"Desktop").

Draft pages (Display, Wallpaper) need panel-side code: the banners at lines 519-539, the close handler at lines 52-56, and the call to `Displays.refresh()` in `open()`.

#### Dependencies
- SettingsPanel depends on Settings, Displays, Wallpaper, User, Parts, Menus, Icons, and on controls Overlay, Card, Avatar, Button, Anim.
- **Import cycle:** `qs.settings` (SettingsPanel) imports `qs.settings.pages`, and every page imports `qs.settings` for SettingGroup and friends.
- Pages depend on Settings plus their domain service (Displays, Wallpaper, Styles, BarWidgets, Battery, Glass, Apps).
- ShapePicker depends on `qs.edges` (Surface).
- StyleCard depends on Styles, Glass, Swatches, which brings in ColorPicker, Overlay, a PanelWindow and Card.

---

### 2. Findings

Severity: critical = bug, crash or leak; major = breaks a PRACTICES-C rule with real cost; minor = style.

#### Critical (bugs, or likely bugs)
1. **`controls/TextBox.qml:24`: `reset()` destroys the value→text binding.** (§6, declarative)
   - `function reset() { input.text = box.value }` is a JS assignment over the binding `text: box.value` (line 52), and it is called on Esc (line 63).
   - After one Esc, later `value` changes never reach the field. Example: press Esc in ColorPicker's hex field, then drag the wheel, and the hex text stays stale. The same happens in StyleCard's rename box and OptionRow's text option. TargetPicker calls `reset()` on every close.
   - Fix: `input.text = Qt.binding(() => box.value)`, or keep `input.text` unbound and sync it in `onValueChanged`.
2. **Possible lost writes on rapid nested-var assignments (needs testing).** (§2, §7 settings)
   - These pages write through whole-copy rewrites of nested `var` maps or lists in JsonAdapter:
     - every StyleCard slider calls `Styles.set` → `Settings.set("styles", deepCopy)`;
     - every PartPage slider calls `Parts.set` → `Settings.set("parts", …)`;
     - BarLayout spacing and options call `BarWidgets.change` → `Settings.set("barWidgets", …)`.
   - A slider drag sends one of these per mouse move.
   - docs/AGENTS.md records that "JsonAdapter `property var` holding a nested map: a second assignment right after the first was silently ignored (read back old)". Each rewrite is built from the current (possibly stale) value, so a dropped write can make the final value wrong.
   - I could not test this read-only. Test: drag Desktop › Icon size quickly, release, then compare settings.json with the shown value.
   - Fix (service side): coalesce slider moves (apply on release, or once per frame), and/or keep these in a plain property + `FileView.setText`, as docs/AGENTS.md already prescribes. Long term: typed setters in core.
3. **`controls/Glyph.qml:29`: `readonly property real scale` shadows `Item.scale`** (qmllint `property-override`).
   - Any future `Glyph { scale: … }` or `Behavior on scale` fails with "read-only property", and `g.scale` no longer means the item's scale.
   - Fix: rename it `inkScale`.
4. **`settings/SettingsPanel.qml:558`: `PartPage { part: root.pages[root.page].part }` (likely warning, uncertain).** Moving from a part page to a normal page can evaluate this binding to `undefined` before the Loader swaps components, which gives an "Unable to assign [undefined] to QString" warning. Fix: `?? ""`, or a typed page registry.
5. **`controls/Swatches.qml:95` with `StyleCard.qml:240/278` (uncertain).** Hidden tint and outline Swatches get `value: "theme"`, so `custom.selected` is true and `color: sw.value` is the string "theme", an invalid colour (probably a log warning). Fix: Swatches should not exist while its row is hidden (Loader), or it should guard non-hex values.

#### Major
6. **Every Swatches builds its own ColorPicker: a full Overlay PanelWindow, Card, GlassShape, two CurveRenderer Shapes and a TextBox.** (`Swatches.qml:108`; §6 lazy, §9 lightness)
   - Opening Appearance with N styles creates 2N+1 picker windows: the accent one plus tint and outline per StyleCard, including those whose rows are hidden.
   - Each picker's GlassShape may also register with Glass.items while hidden (uncertain: depends on whether item `visible` is true inside an unmapped window). Glass's flush walks those items.
   - Fix: one shared picker instance (like DesktopMenu), opened through a request API (`ColorPick.open(value, title, screen, onPicked)`), or `LazyLoader { active: picker requested }` inside Swatches.
7. **TargetPicker's model is rebuilt eagerly and on every style change.** (`TargetPicker.qml:20-37`; §6 heavy bindings, §5 models)
   - The binding runs while the popup is closed, once per StyleCard.
   - For every installed app it calls `Styles.free` (a linear scan) and `Apps.appIcon`, which means `DesktopEntries.byId`/`heuristicLookup` plus `Quickshell.iconPath`.
   - It re-runs on every `Styles.list` change (every slider step on any style) and every Hyprland toplevel change. It also resets the ListView model each time.
   - Fix: `model: opened ? candidates : []`; move candidate building into `Styles.candidates(query)`; later a core filtered app model.
8. **One StyleCard slider step fans out to most of the panel's bindings.** (`StyleCard.qml:41`, `Styles.qml:121-125`; §6, §9; not measured)
   - One step deep-copies the whole styles list, rewrites `Settings.styles`, and recomputes `Styles.list`, `rules`, `glassPresets`, `hyprRules` and `hyprBlur`. It also triggers a Hyprland dispatch, every Card's `look`, every GlassShape's `style`, and every StyleCard's `style` object, so all roughly 30 rows per card re-read `card.style[key]`. TargetPicker models are hit as in #7.
   - Fix: `Styles.setField(uid, key, value)` that changes one field, then coalesce or commit on release. Measure frame time while dragging first (§9).
9. **System I/O inside pages.** (§1: QML presentation holds no I/O; §7)
   - `AppearancePage.qml:83-92` runs two `fc-list` processes each time the page is created, and parses and filters fonts in the view (`familyList`, a regex blocklist).
     - This disagrees with `Theme.installed()`, which uses `Qt.fontFamilies()`. Two sources answer "is this font installed", so the "isn't installed" note at line 182 can contradict the list.
     - Fix: a `Fonts` service / oblio-core `FontList` (QFontDatabase families + `isFixedPitch`, no process) that Theme also uses.
   - `WallpaperPage.qml:266-273` FolderListModel reads the picture folder in the view. Fix: `Wallpaper.pictures` model (core: image folder model).
10. **Wallpaper gallery: a Repeater in a Flow (no virtualisation), and each tile is a ClippingRectangle.** (`WallpaperPage.qml:27-42, 289-347`; §6 delegates, §10 effects)
    - Confirmed in `/usr/lib/qt6/qml/Quickshell/Widgets/ClippingRectangle.qml`: one ClippingRectangle is a hidden Rectangle with `layer.enabled`, a ShaderEffectSource and a ShaderEffect, i.e. **two offscreen textures plus a shader per tile**.
    - All tiles are instantiated and every image is decoded at once (sourceSize about 2× tile width), with no virtualisation for a folder of hundreds of images.
    - Fix: a GridView with a minimal delegate; round the corners with one ShaderEffect that samples the Image directly (Image is a texture provider, so no FBO), or one mask per grid; decode asynchronously at sourceSize.
11. **The settings value model has no schema; most hand-written pages could be generated.** (§2 one owner, §7 "Settings: defaults, validation", §13 no duplicate logic)
    - Ranges, steps, units, labels and descriptions exist only in pages; Settings.qml has defaults only.
    - The IPC `set` (`SettingsPanel.qml:143`) writes any key with any value: no validation, and `JSON.parse` without try.
    - Rows that are pure schema:
      - InputPage: all 5;
      - WindowsPage: 6 of 7;
      - DockPage: the 3 toggles; Position too, with a `visibleWhen`;
      - BarPage: 1;
      - BatteryPage: 4 (with `enabledWhen`/`muted`);
      - EdgeSettings: 7 (prefix-templated);
      - AppearancePage: fonts 3 (choices from a provider), shadow 3, animations 2.
    - That is roughly 35 of the 58 SettingRows.
    - Fix: a Settings schema (key → type, default, from/to/step/unit or choices, label, about) that is the single source for defaults, validation (load + IPC) and generated rows; Parts/BarWidgets options use the same format.
12. **Two booleans encode a three-state enum.** (§2 "mutually exclusive states are one enum")
    - `focusKeyboard` + `focusScroll` map to follow_mouse 1/2/0. The (true, *) case makes `focusScroll` meaningless.
    - The rule lives twice: `WindowsPage.qml:26-27` (`enabled: !focusKeyboard; checked: focusKeyboard || focusScroll`) and `Settings.qml:66`.
    - Fix: `focusMode: "hover" | "click" | "clickScroll"` with a migration.
13. **Business rules in views:**
    - `BarLayout.qml:473-476` keepOne lock. BarWidgets.setOption does not enforce it, so IPC can break it. Fix: `BarWidgets.locked(uid, key)`, enforced in setOption.
    - `BarLayout.qml:48` `split` duplicates `Bar.qml:20` (and EdgeSettings:71 again). Fix: `BarWidgets.split`.
    - `DisplayPage.qml:54-58`: what resolution change implies for rate and scale. Fix: `Displays.setResolution(v)`.
    - `DisplayPage.qml:16,104-108`: "only enabled display can't be turned off". Fix: `Displays.canDisable(m)`.
    - `DisplayPage.qml:145`: `discard(); reset(mon)` as two calls. Fix: `reset` discards its own draft.
    - `WallpaperPage.qml:51, 231, 303-304`: the lock-follows-desktop rule repeats `Wallpaper.lock` (`Wallpaper.qml:20`). Fix: `Wallpaper.pendingFor(target)`, `Wallpaper.used(path)`.
    - `BatteryPage.qml:15`: estimate capitalisation belongs in Battery.
    - StyleCard tint palettes (lines 243-244, 281) are design data in a view; move them to Theme or Styles.
14. **SettingsPanel knows page internals; the draft protocol is duplicated.** (§1 no reaching into unrelated components, §13)
    - Banners compare `root.pages[root.page].content === displayPage/wallpaperPage` (lines 520, 534).
    - `onShownChanged` reverts Displays and discards both drafts.
    - `open()` calls `Displays.refresh()`.
    - Pages carry spacer hacks for the banner: DisplayPage:137-147 (`30 + 56` px) and WallpaperPage:352 (48 px).
    - Fix: each page entry declares an optional `draft` object `{ dirty, pending?, apply(), discard(), revert() }`. The panel renders one generic DraftBanner, reserves `flick.bottomMargin` while it is shown, and calls `discard`/`revert` on close.
15. **Page identity is the display title.** (`SettingsPanel.qml:21-41`) Callers in Bar.qml, DesktopMenu.qml and IPC must pass "Search Tool" or "Bar" literally. Renaming a page breaks callers silently. Fix: a stable `id` per page (`display`, `bar`, …, the part id).
16. **The whole Settings window is always instantiated.** (§6 lazy; `shell.qml:65`) The Overlay PanelWindow, Card + GlassShape, sidebar Repeater, Avatar (ClippingRectangle = 2 FBO + shader; it loads `~/.face`) and 8 Grips exist from shell start. Only the page body is lazy. Fix: keep a small Scope (IpcHandler + Menus connection) and `LazyLoader` the window on first open. Measure RSS before and after.
17. **Eager hidden subtrees.**
    - StyleCard builds all Blur/Refraction/Highlight rows (`visible: false` Columns, lines 288-343) for solid styles.
    - BarPage builds BarLayout and EdgeSettings while the bar is off.
    - Every Dropdown creates a PopupList with a ListView bound to its options while closed. The font Dropdowns may then create delegates, each loading a different family (uncertain: ListView may populate up to the cache buffer while closed).
    - Fix: Loader / `LazyLoader { active: opened || visible }`.
18. **Module import cycle `qs.settings` ↔ `qs.settings.pages`.** (§1 no cycles) The `settings/` folder also mixes the shared kit (SettingGroup, SettingRow, OptionRow, PartPage) with page-specific editors (BarLayout, EdgeSettings, ShapePicker, StyleCard, TargetPicker). Fix: see section 5.
19. **Reusable controls reach into domain singletons.** (§4 "reusable controls get their data through required properties")
    - Avatar reads `User.display` and `User.faceUrl`; it should take `source` and `initial`.
    - Swatches defaults to the accent palette and "Accent color"; it should take `colors` and `title` as required.
    - Card, GlassShape and Overlay read Styles, Parts, Glass and Menus. That is acceptable only if they are moved out of `controls/` into a "shell surfaces" module and documented as infrastructure, not primitives.
20. **Untyped API across the board.** (§6 typed everything)
    - 46 of 51 functions are untyped; the only typed ones are the 5 IpcHandler functions, where Quickshell requires it. 19 take parameters, e.g. `EdgeSettings.get(name)`/`set(name, v)`, `Overlay.open(screen)`, `Popover.open(screen, target, edge, owner)`, `ColorPicker.open(value, screen)`, `DisplayPage.looks(res, s)`, `BarLayout.dropAt(p)`.
    - 41 `property var` (32 non-`modelData`). Avoidable ones include:
      - `Overlay.screen` → ShellScreen;
      - `Popover.owner` → Item;
      - `GlassShape.last` → string;
      - `EdgeSettings.o`;
      - `DisplayPage.monitors/mon/cfg` and `WallpaperPage.edited`, which are aliases of service state.
    - Unavoidable until core models exist: options arrays and `value` of Segmented/Dropdown.
21. **No `pragma ComponentBehavior: Bound` anywhere** (0 files in the shell).
    - Delegates use `required property` (good) but reach outer scope unqualified or through `parent.modelData` (Segmented:44,56; SettingsPanel:336,347,358).
    - Inline components rely on unbound outer ids: Grip uses `card` and `overlay`; StyleCard's Slider uses `card`; Banner uses `parent.parent.text` (lines 117, 126; qmllint `missing-property`).
    - Adding Bound makes these legal and checkable.
22. **BarLayout drag-and-drop is hand-written hit testing.**
    - It keeps registries of live items in mutable var maps (`flows`, `rows`; lines 23, 29, 126-127, 207-208).
    - It duck-types `children.filter(c => c.uid !== undefined)` (lines 63, 122).
    - Every chip's DropMark binding calls `laneRow.chips().indexOf(chip)`, O(n²) (line 227).
    - This is a third DnD mechanism, next to WallpaperPage's Drag/DropArea ghost and the dock's.
    - Fix: Drag + DropArea per lane/chip (`keys: ["oblio/bar-widget"]`), dropIndex from the DropArea under the pointer.
23. **GlassShape runs JS every frame.** (`GlassShape.qml:34-42`; §6 "JS out of per-frame paths") While active, each `frameSwapped` walks the parent opacities, maps two points and `JSON.stringify`s, for the Settings card too (scrolling, hover animations, slider drags). This is by design and documented, but it is the clearest candidate for C++ (section 4).
24. **Magic numbers bypass Theme.** (§3 no magic numbers, §6 one source)
    - 15 literal `font.pixelSize` values outside the type scale: Dropdown:57,99; ListRow:38; MenuEntry:36; BarLayout:81,273,334; WallpaperPage:161; SettingsPanel:243,285,339,417; StyleCard:77,113; TargetPicker:84.
      - SettingsPanel:285 uses 16 where `Theme.textLarge` exists; ColorPicker:72 writes `textTitle + 2`.
    - No spacing tokens: page spacing 22, page margins 28, row inset 16, panel 880×600 / 640×480, sidebar 200, row heights 26/36/40/46/32.
    - Literal colours:
      - `#e5484d` danger in WallpaperPage:149 instead of `Theme.danger`;
      - AppearancePage ModeTile palette (lines 31-48) duplicates Theme's dark and light backgrounds;
      - ShapePicker:38;
      - SettingsPanel:231 `#8c000000`;
      - `Icons.battery[8]` (SettingsPanel:29).
25. **QtQuick.Controls is loaded for one Popup** (`PopupList.qml:7`, the only import in the shell). The whole Controls module and its style load for one control (uncertain cost). It also has its own close policy, separate from Overlay/Menus. Consider an Item-based popup or Overlay.

#### Minor
26. 30 inline `NumberAnimation`/`ColorAnimation { duration: Theme.ms(N) }` with ad-hoc N (120/140/160/180/200/220) for the same kind of hover transition (IconButton 120, Button and Segmented 140, Toggle and ValueSlider 160). Anim is used only 3 times in scope. They all go through Theme.ms (compliant), but the spec is not "one". Add `Theme.motionHover`, or a `ColorAnim` control.
27. qmllint id shadowing: ColorPicker id `wheel` shadows MouseArea's `wheel` signal (line 78 vs 143); PopupList id `top` (line 35).
28. Slider output is rounded again in some pages (`Math.round(v)`: BatteryPage, AppearancePage shadow and speed, StyleCard) but not others; ValueSlider already quantises to `step`/`decimals`.
29. The edge options array is identical in BarPage:35 and DockPage:15; it should be EdgeSettings' default.
30. OptionRow falls back silently to a slider for an unknown `kind` (line 22); its Dropdown and TextBox width 220 differs from the 250 implicit width elsewhere.
31. `removeIsland` (BarWidgets:464) with an unknown uid gives `splice(-1, 1)` and deletes the last island. Safe from BarLayout, unsafe from IPC. Removing an island doesn't clear `ed.selected`.
32. `Settings.set` from the IPC lives in SettingsPanel; it belongs in Settings.qml (the owner).
33. Sizing by parent: `width: parent ? parent.width : 0` in 8 controls; BarPage also sets `width: parent.width`.

---

### 3. Duplication and inconsistency

| Pattern | Copies |
|---|---|
| Chip × remove button | BarLayout 258-286 ≡ StyleCard 97-122 (identical) |
| "+" add chip | BarLayout 291-308 ≡ StyleCard 382-399 |
| Dashed "add row" | BarLayout 404-436 ("Add island") ≡ AppearancePage 147-174 ("New style") |
| Chip body (pill, card, hairline, icon+name) | BarLayout chip + ChipLabel 72-91, BarLayout ghost 486-504, StyleCard Chip 54-96 |
| Popup row (icon/image + title + subtitle + hover) | BarLayout 317-369, TargetPicker 51-114, Dropdown 81-142, ListRow, MenuEntry, SettingsPanel sidebar 318-360 |
| Schema → rows | PartPage vs BarLayout 450-482 (sections + keepOne only in the latter) |
| Card container (groupRadius, card fill, hairline) | SettingGroup, StyleCard root, AppearancePage new-style, WallpaperPage slot frame |
| Preview tile with selected border and label | ShapePicker tile ≡ AppearancePage ModeTile |
| Drag tracks | ValueSlider, ColorPicker brightness 157-188, SettingsPanel scrollbar |
| Icon button | IconButton vs SettingsPanel close Text+MouseArea 410-427 |
| Drag-and-drop | BarLayout manual hit testing (chips and islands, two variants), WallpaperPage Drag/DropArea |
| Draft/apply/discard | Displays and Wallpaper each own it; the panel's banners special-case both |
| Rules duplicated with services | `split` (×3), wallpaper lock-same (×4), focus follow_mouse (×2), installed fonts (×2), vertical-edge check (×5 shell-wide) |
| Text | 67 Text items, 48 repeats of `font.family: Theme.fontUi`; no Label control with roles |

---

### 4. Backend split: logic to move out of views

| Logic now in a view or control | Target | API it needs |
|---|---|---|
| fc-list + family filter (AppearancePage) | `Fonts` service → oblio-core `FontList` (QFontDatabase, no process) | `uiFamilies: model`, `monoFamilies: model`, `has(name): bool`; Theme uses `has` |
| FolderListModel + decode (WallpaperPage) | Wallpaper → core `ImageFolderModel` (watch the parent too, async thumbnails) | `pictures: model {path, name, thumb}`, `pendingFor(target)`, `used(path)` |
| Resolution implications, canDisable, reset+discard | Displays | `setResolution(v)`, `canDisable(m): bool`, `reset(m)` that discards; later core over Hyprland monitor objects (OBLIO-CORE "small ones, if measured") |
| keepOne lock, island split, option sections | BarWidgets | `locked(uid, key)`, `split: bool`, `sections(type): list`, setOption enforcing keepOne |
| Target candidates, tint palettes | Styles | `candidates(query): model` (core: app model + filter proxy), `palette.tint(mode)`, `setField(uid, key, value)` |
| Whole-list rewrites per slider step | Settings → core `Settings` (QSaveFile, schema JSON, migrations, validation) | typed setters: `set(key, value): bool` validated against the schema, `setPartOption(part, key, v)`, `setStyleField(uid, key, v)`, `moveWidget(uid, island, index)`; coalesced saves; `schema(key)` for generated rows |
| IPC `settings set` | Settings | validates against the schema; returns an error |
| Focus booleans | Settings | `focusMode` enum + migration |
| Battery sentence | Battery | `estimateText` |
| GlassShape per-frame JS | core `GlassShape` QQuickItem: scene rect + effective opacity in `updatePolish`/`itemChange`, coalesced per window in `afterAnimating`; Glass keeps only the dispatch | measure first (frame time while scrolling Settings) |
| Page registry + draft protocol | `SettingsPages` (QML singleton; no C++ needed) | `pages: [{id, title, icon, subtitle, source|schema, draft?}]`, `open(id)` |

---

### 5. Proposed target structure

```
controls/            primitives only: Theme (and Icons) are the only singletons allowed
  Button IconButton Toggle Segmented Dropdown ValueSlider TextBox Swatches
  Label (role: heading|title|body|label|caption, subtle)  ListRow (+selected, heading mode; replaces MenuEntry rows)
  Chip (icon|image, text, removable → removed())  AddChip  AddRow  PreviewTile (default slot, selected, label)
  PopupList  Tooltip  Divider  SectionLabel  PlusMark  Glyph  DragArea  Anim  Spring
surfaces/ (qs.surfaces)  shell infrastructure, may read services: Overlay Card GlassShape Popover ColorPicker Avatar
settings/            the panel only: Settings.qml (Scope: IpcHandler + LazyLoader) + SettingsWindow.qml
settings/kit/        SettingGroup SettingRow OptionRow OptionList(schema → groups/rows) SchemaPage DraftBanner
settings/pages/      only the hand-made pages: DisplayPage WallpaperPage AppearancePage(+styles/) BarPage(+bar/)
settings/bar/        BarLayout IslandRow WidgetChip
settings/styles/     StyleCard TargetPicker
settings/edges/      EdgeSettings ShapePicker (or generated from a prefix-templated schema)
services/SettingsPages.qml   registry: id, title, icon, subtitle, source | schema, draft
```
Import direction: pages → kit → controls. The panel → registry → pages. No cycle.

#### Shared-control conventions
1. Inputs are typed properties. The essential ones are `required` (`Segmented.options`, `value`; `Chip.text`). No defaults that carry domain data (no accent palette in Swatches).
2. Outputs are intent signals only (`picked(v)`, `moved(v)`, `toggled(b)`, `edited(s)`, `clicked()`, `removed()`). A control never writes its own `value` and never writes service state.
3. Primitives read only Theme (tokens) and Icons. Everything else comes in through properties. Domain components go in `surfaces/`.
4. Every size, colour and duration is a Theme token. Add spacing tokens (`space(n)`, `pagePadding`, `rowInset`, `groupSpacing`), `textLarge` in use, a hover duration, and `palette(mode)` for previews.
5. `pragma ComponentBehavior: Bound` in every file with delegates or inline components; `required property` model data; qualified ids; typed functions (`function open(screen: ShellScreen): void`).
6. Anything not on screen yet is lazy: popups, pickers and option sections in Loader/LazyLoader with `active: opened || visible`. No Process, FileView or FolderListModel in controls or pages.
7. Never assign over a binding inside a control. Use `Qt.binding` or one-way sync.
8. Delegates: no ClippingRectangle, no effects, no clip. Use ListView/GridView for long lists.

#### Checklist: adding a settings page
1. Options of a shell part? Add `options` to its Parts entry. Done: the page is generated (PartPage).
2. Plain settings keys? Add each key to the Settings schema (type, default, range or choices, label, about; optional `visibleWhen`/`enabledWhen`/`describe`). Add one registry entry `{ id, title, icon, subtitle, schema: [{ group, keys }] }`. No QML file.
3. Custom UI needed? Create `pages/XPage.qml`:
   - root Column with `spacing: Theme.groupSpacing`, built from kit components only;
   - reads one service and writes only through that service's functions;
   - no I/O and no business rule (ask the service for `canX`/`locked`/`pending`).
4. Edits that need confirming? The service implements `{ dirty, apply(), discard(), revert?() }`. Give it as `draft:` in the registry; the panel handles banner, space and close.
5. Register with a stable `id`; callers use `Menus.openSettings(id)`.
6. Use Bound, required and typed members; lazy popups; Theme tokens only. Run qmllint once qs import resolution is set up.
7. Test: `qs ipc call settings page <id>`, screenshot, and `settings.json` before/after diff (back it up first), including a fast slider drag (finding #2).

---

### 6. Numbers

| | Count |
|---|---|
| Files in scope | 44: controls 26 (1550 lines), settings kit/editors 10 (1973), pages 8 (1095); **4618 total** |
| Largest | SettingsPanel 559, BarLayout 505, StyleCard 409, WallpaperPage 370, AppearancePage 263, ColorPicker 242 |
| `property var` | 41 (9 `required … modelData`, 32 others; BarLayout 9) |
| Functions | 51: 46 untyped (19 with parameters), 5 typed (IpcHandler only), 5 of them Connections `onX` handlers |
| `pragma ComponentBehavior: Bound` | 0 (whole shell) |
| `required property` | 24 occurrences across 13 files |
| Signals | 14 (all intent-style; none named `set`) |
| Loaders | 3 kinds: the page Loader (one page alive at a time: lazy, good), the OptionRow Loader per option, the PopupList header Loader |
| Always instantiated instead of lazy | the Settings window (from shell.qml); a ColorPicker window per Swatches (2N+1 on Appearance); a PopupList + ListView per Dropdown; a TargetPicker model per StyleCard; hidden StyleCard sections; BarLayout + EdgeSettings while the bar is off |
| Repeaters | 12; 3 over ScriptModel (good), 1 over FolderListModel in a Flow (unvirtualised) |
| Effects/layers | no direct `layer.enabled`/MultiEffect. Indirect: ClippingRectangle (layer + ShaderEffectSource + ShaderEffect) per wallpaper tile, 2 slots, ghost, Avatar; Surface attached-outline layer in ShapePicker; CurveRenderer Shapes in Swatches (per instance) and ColorPicker |
| `clip: true` | 5 (SettingsPanel ×2 Flickables, PopupList ListView, TextBox input, ShapePicker tile; the tile is inside a delegate) |
| Behaviors / inline animations | 33 Behaviors; 30 inline `duration: Theme.ms(N)`; Anim used 3× in scope |
| Text items / repeated font family | 67 / 48 |
| Literal font sizes outside the scale | 15 |
| SettingRow uses | 58; ~35 are pure schema rows |
| qmllint (beyond import noise) | unresolved-alias ×2, missing-property ×3, property-override ×1 (Glyph.scale), id-shadows ×2, incompatible-type ×2 |

Nothing here was measured at runtime: no frame times, RSS or CPU. Findings #2, #4, #5, #8, #16, #17 and #25 need a measurement or a live check before acting on them.


---

## HY · Hyprland config, setup, greeter, updates

Finding IDs in this section are local: `C1` here is `HY-C1` everywhere else in this file.

This was read-only. I read every file in scope in full, plus services/Windows.qml, dock/Genie.qml, services/Settings.qml, docs/OBLIO-CORE.md, the Hyprland stubs (`/usr/share/hypr/stubs/hl.meta.lua`) and the glass LoadGuard. The only things I ran were timings of env.lua's detection commands and `pacman -Qi` queries.

### 1. Structure

#### Files (lines)

- **hypr/hyprland.lua (24):** requires 12 modules, then `pcall(dofile, settings.lua)`.
- **modules/env.lua (52):**
  - Fields: `oblio.shell`, `oblio.qs`, `oblio.vm`, `oblio.nvidia`, `oblio.nvidia_only`, `oblio.hybrid`.
  - Env vars: QT_QPA_PLATFORMTHEME, GSK_RENDERER on hybrid machines, cursor, NVIDIA.
  - Runs 3 `io.popen` calls.
- **monitors.lua (14):** one catch-all monitor rule at scale 1.
- **input.lua (38):** kb_layout read from /etc/vconsole.conf, follow_mouse 2, natural scroll, 3 three-finger gestures (one of them closes the window).
- **layout.lua (19):** dwindle, gaps 5/20.
- **decorations.lua (41):** border colours, rounding 10, shadow, the default blur.
- **glass.lua (18):** `hl.plugin.load` of ~/.local/share/oblio-glass/oblio-glass.so, then `og.config`.
- **animations.lua (45):** 6 curves, a `base` table of 17 leaves, `oblio.animate(factor,on)`, `oblio.motion`.
- **misc.lua (37):** wallpaper/logo off, swallow on (regex lists terminals), vrr 3, direct scanout, VM cursor.
- **windowrules.lua (117):** 18 window rules and 2 layer rules, including the contract tags `oblio-hidden` / `oblio-still`.
- **windows.lua (566):**
  - minimize/restore phases (`s.fx`), show desktop, per-workspace floating mode;
  - `focus_quietly`, the desktop-keys click hook;
  - the state file $XDG_RUNTIME_DIR/oblio-windows.lua and the channel $XDG_RUNTIME_DIR/oblio-fx;
  - wraps every `oblio.*` function so it saves state.
- **binds.lua (122):** 85 binds (72 via `key()`, 13 via `hl.bind`), plus the `oblio-menu` submap.
- **autostart.lua (10):** on hyprland.start: `dbus-update-activation-environment --systemd --all`, hyprpolkitagent, `oblio.qs`, `xhost +SI:localuser:root`.
- **alacritty/alacritty.toml (10):** imports oblio-theme.toml (written by apply-theme) and local.toml.
- **fastfetch/config.jsonc + oblio.txt:** final and hand-made by the user. Audited only, no issues.
- **greeter/hyprland.lua (68):** a second copy of the vconsole/VM/NVIDIA detection (2 `io.popen`), monitor rule, config; runs `qs -p /usr/share/oblio/greeter; hyprctl dispatch 'hl.dsp.exit()'`.
- **greeter/shell.qml (258):** greetd flow, PAM prompts, users from /etc/passwd, sessions from an `sh` scan, state.json, per-user look.json, a palette copied from Theme.
- **greeter/Login.qml (535):** clock, card, password field, user/session lists, reboot/poweroff.
- **greeter/Backdrop.qml (85):** wallpaper, or two drifting glows on an infinite 28 s loop.
- **desktop/setup (309).**
- **oblio-desktop (96):** downloads a commit tarball and runs setup.
- **oblio-update (56):** adds [oblio], runs `pacman -Syu`, compares the desktop commit, runs `oblio-desktop --update`.

#### Load order

env → monitors → input → layout → decorations → glass → animations → misc → windowrules → windows → binds → autostart → settings.lua (dofile, errors swallowed).

docs/AGENTS.md's order leaves out glass.lua (the doc has drifted). The dependencies are implicit:
- animations, windows and binds assume env already created `oblio`;
- windows.lua's save wrapper wraps every function that exists at that moment, including `oblio.animate`;
- settings.lua calls `oblio.animate`.

#### The `oblio` global

| Field | Defined | Used by |
|---|---|---|
| shell | env:8 | env:9 only |
| qs | env:9 | binds:9,10,117; autostart:7; setup:289 (`hyprctl dispatch 'function() hl.exec_cmd(oblio.qs) end'`) |
| vm | env:26 | binds:4,28,32; misc:31 |
| nvidia / nvidia_only / hybrid | env:27/29/31 | env only (the greeter recomputes them) |
| animate, motion | animations:36-44 | settings.lua (Settings.qml:77); windows.lua `ms()` |
| state | windows:54 | windows only (internal state leaked into the global) |
| minimize, restore, restore_last, focus, toggle_app, close, toggle_desktop, toggle_mode, ready, done, desktop_keys | windows.lua | binds (C, ALT+C, SHIFT+D, T) and services/Windows.qml |

#### Contract between windows.lua and the shell

**Lua → shell:** lines appended to `$XDG_RUNTIME_DIR/oblio-fx`. Format: `SEQ VERB ARGS…`, space-separated, no version, no epoch. The file is truncated to empty once it passes 32 KB (windows:69).

| Line | Meaning |
|---|---|
| `leave ADDR X Y W H ACTIVE` | put a picture over the window |
| `arrive ADDR X Y W H` | the window is coming back here |
| `go ADDR MS` | fly the picture in MS |
| `drop ADDR` | remove the picture |
| `keys` | the desktop lets go of the keyboard |

The shell (Windows.qml:64-81) re-reads the whole file on every change and keeps lines whose `seq > last`.

**Shell → Lua:** `Hyprland.dispatch("function() oblio.<fn>(<lua literal>) end")`, built only in Windows.qml:38-59:
- `toggle_app{…}`, `focus"0x…"`, `restore`, `close{…}`;
- `desktop_keys(bool)`, re-sent on configreloaded;
- `ready(addr, way)`, `done(addr, way)` with way = `out`/`in`.

**Other Lua the shell generates:**
- Settings.qml:44-78 (`hl.config` + `oblio.animate`, also written to settings.lua);
- Styles.qml:256 (rules and blur);
- Glass.qml:88 (`og.shapes`);
- Displays.qml:135 (`hl.monitor`);
- Menus.qml:29 (submap);
- bar/widgets/Workspaces.qml:22 (focus workspace).

**Hyprland → shell processes:** binds spawn `sh -c 'qs -p … ipc call search|settings toggle'` and `menus close`.

#### What setup does, in order

1. Args, root check.
2. `pacman -T`, then `sudo pacman -Syu --needed --noconfirm` for missing packages.
3. Read the manifest.
4. `place` ~/.config/oblio-shell (whole folder).
5. `place` each desktop/config file into ~/.config/{hypr,alacritty,fastfetch}, then rewrite `~/.local/state/oblio-desktop/installed.sha256`.
6. SF Pro → ~/.local/share/fonts/SF Pro, then `fc-cache`.
7. WhiteSur and WhiteSur-dark → ~/.local/share/icons, plus the Nautilus icon links.
8. oblio-glass build (stamp = sha of sources + `pacman -Q hyprland`) → ~/.local/share/oblio-glass/{oblio-glass.so,stamp}; live unload/load and `hyprctl reload`.
9. Greeter:
   - `sudo install` of /usr/share/oblio/greeter/*.qml and /etc/greetd/oblio-hyprland.lua;
   - creates /var/lib/oblio-greeter{,/users,/users/$USER};
   - writes /etc/greetd/config.toml if it isn't Oblio's.
10. Enable greetd (or disable the other display manager with `--greeter`).
11. Restart the portal if it lacks Settings.
12. `pkill` qs and re-exec it through Hyprland.
13. Write `~/.local/state/oblio-desktop/version`.

### 2. Findings

#### Critical

**C1. windows.lua can resize hidden (swallowed) windows. Hyprland aborts on that (docs/AGENTS.md).** §8, HARD RULE.
- `toggle_desktop` (windows.lua:384-388) minimizes every window that is `w.mapped` and does not exclude `w.hidden`. A terminal swallowed by mpv gets minimized with `saved.floating = true`.
- On the way back, `oblio.restore` (303-309) runs float enable + `resize` + `move` with no `hidden`/`mapped` guard. That is the guard `float_window` (438) and `tile_window` (464) do have.
- The same path is reached when a minimized terminal launches a GUI child that swallows it.
- **Uncertain:** whether a floating hidden window reaches `CSpace::resizeTarget`. Not tested. Test it with `.local-dev/swallow-crash/run.sh` plus a show-desktop variant.
- **Fix:** one guarded helper `geometry(address, fn)` that refuses `hidden`/`not mapped` and leaves the work `pending`. Use it in `float_window`, `tile_window` and `restore`. Make `toggle_desktop` skip hidden windows.

**C2. SUPER+M ends the session at once (binds:37).** §8 "never cut the user off"; risks data loss.
- setup does not install hyprshutdown, so the fallback `hyprctl dispatch 'hl.dsp.exit()'` kills every app with no confirmation.
- **Fix:** route it to the shell's power menu with a confirmation, or install hyprshutdown and drop the hard-exit fallback.

#### Major

**M1. Channel sequence numbers go backwards after a reload, so the shell silently drops messages.** §8 (out-of-order events).
- `shell()` increments `s.seq` (windows:67), but `s.seq` is only persisted by `save()`.
- `focus_quietly` → `shell("keys")` runs unsaved from the window.open timer (503-508) and the mouse:272 hook (539-546).
- After a reload (which every setup file copy triggers), `s.seq` comes back lower, and Windows.qml:72 drops every line until seq passes `last`. The lost lines can be `keys` (the desktop keeps the keyboard) or `leave` (no animation; the 300 ms deadline runs out).
- **Fix:** at load, set `s.seq = max(s.seq, last seq in CHANNEL)`; the file is the truth. Better, add an epoch per Lua state (see §4).

**M2. Channel rotation loses lines, and the shell re-parses everything per message.** §7, §9.
- windows:69 truncates the file mid-stream; lines the shell has not read yet are gone.
- Windows.qml:64-81 reloads and splits up to 32 KB (about 1000 lines) in JS on every message, during animations.
- **Fix:** rotate only right after the shell acknowledges, or write an epoch header after truncating, and make the reader tail from an offset. A C++ reader in oblio-core does this naturally. Measure first.

**M3. The state file is written non-atomically, loaded with `dofile`, and falls back to /tmp.** §7 Files, §8.
- `save()` (56-59) truncates, then writes. A crash mid-write gives a corrupt file; `pcall(dofile)` then returns nil and every minimized place/order is lost.
- `dofile` executes the file with full `io`/`os` access. With XDG_RUNTIME_DIR unset, STATE and CHANNEL (32, 64) are in world-writable /tmp: another user can plant code or a symlink.
- Windows.qml:84 has no fallback, so with XDG_RUNTIME_DIR unset the two sides disagree.
- **Fix:**
  - write to a temp file, then `os.rename`;
  - `loadfile(STATE, "t", {})`;
  - no /tmp fallback: without XDG_RUNTIME_DIR, disable the feature and log it.

**M4. Stale state survives a Hyprland restart within the same login** (a crash, or start-hyprland again; the runtime dir isn't wiped).
- `s.saved`, `s.order`, `s.placed`, `s.floated` keep addresses, and Hyprland addresses are pointers that can be reused: a new window could inherit an old place.
- Stale `s.order` tails make `restore_last` a silent no-op.
- **Fix:** store `HYPRLAND_INSTANCE_SIGNATURE` in the state and discard the state when it differs. On `hyprland.start`, prune to existing windows.

**M5. env.lua spawns 3 processes at every config load and blocks the compositor.** §9 lightness.
- env.lua:25,29,31 run `systemd-detect-virt`, `sh|cat|sort` and `sh|ls|grep`. Measured here: about 6-8 ms together.
- They run at every reload, and setup triggers several reloads.
- env.lua:31: `tonumber("") > 1` raises if popen fails, which aborts every later module.
- The greeter (21, 26) duplicates the work.
- **Fix:** plain `io.open` reads (`/sys/class/drm/card%d/device/vendor` for d = 0..15; VM from the `hypervisor` flag in /proc/cpuinfo or /sys/class/dmi/id). Or compute once per session into `$XDG_RUNTIME_DIR/oblio-machine.lua` (loaded with an empty env), shared with the greeter.

**M6. A broken settings.lua is ignored silently** (hyprland.lua:19-24, `pcall(dofile)` with no report). §3 "never swallow a failure".
- All user settings vanish with no message.
- **Fix:** on error, `hl.notification` plus a log line; keep a last-good copy.

**M7. Shell strings built by interpolation.** §7 "argument lists, not shell strings".
- windows:80: `notify-send … '%s' '%s'`.
- env:9: `oblio.qs` breaks on a `'` in the path.
- binds:91-93 and :37 are shell programs.
- `hl.exec_cmd` takes only a string (stubs), so quoting is unavoidable.
- **Fix:** one `oblio.shq()` in a shared lib, used for every value placed in `exec_cmd`. Use `hl.dsp.exit()` directly instead of `hyprctl dispatch` inside sh.

**M8. One process per key press for shell menus** (binds:9-10, 117). §9 "one process, no helper per action".
- SUPER+R, SUPER+I and the submap's close spawn `sh` + `qs ipc call`, about 50 ms each per docs/AGENTS.md.
- **Fix:** Lua writes `menu search toggle` / `menu close` to the (versioned) channel the shell already watches. No process, and faster.

**M9. Focus changes from keybinds bypass the "keys" rule** (binds:41, 44, 55, 58-62; Workspaces.qml:22). §1 one entry point; AGENTS FOCUS rule.
- Arrow focus, ALT+Tab `cycle_next` and workspace switches never send `keys`, so the desktop layer may keep the keyboard. **Uncertain:** not tested.
- **Fix:** in the `window.active` handler, `if desktop_keys then shell("keys") end`. Merge it with the duplicate handler (414/528).

**M10. Over-broad window rules** (windowrules:41, 43, 56).
- `^(.*[Cc]alc.*)$` matches `libreoffice-calc`: LibreOffice Calc opens floating at 17 % × 43 % of the screen.
- `^(.*dialog.*)$` is equally broad.
- **Fix:** explicit anchored class lists (`org.gnome.Calculator`, `qalculate-gtk`, `kcalc`, …).

**M11. setup reloads Hyprland once per copied file, with a mix of old and new modules** (setup:118-120, in `find` order).
- Each `mv` into ~/.config/hypr triggers autoreload, and each reload:
  - runs env's 3 processes;
  - finishes running flights (windows:549);
  - reloads glass.
- A new hyprland.lua requiring a module not yet copied shows the red banner.
- **Fix:** stage the hypr folder, copy modules before hyprland.lua (sorted). Better: `misc.disable_autoreload = true` plus one `hyprctl reload` at the end of setup.

**M12. setup is not idempotent or transactional.** §8.
- A no-op run still makes 5 or more `sudo` calls (245-250, 267) and always restarts the shell (286-290).
- The manifest (125) and version file (301) are written non-atomically.
- Files dropped from the repo are never removed from ~/.config (old modules, rofi). The manifest already knows what Oblio installed.
- The directory swap `rm -rf; mv` (106-107) leaves a gap. coreutils 9.12 here has `mv --exchange`.
- The greeter's stale .qml files are never removed.
- **Fix:**
  - `cmp -s` before every sudo;
  - restart qs only when the shell or fonts changed;
  - remove manifest entries that are gone from the repo and unedited;
  - write atomically.

**M13. Glass (and later oblio-core) never gets rebuilt after a pacman upgrade** (oblio-update:41-44).
- If the desktop commit is unchanged, oblio-update exits, so setup's stamp check never runs.
- After a Hyprland update, LoadGuard pauses glass and glass styles silently draw as blur until the next desktop commit.
- The sources aren't kept on the machine: oblio-desktop deletes them (trap).
- With oblio-core, a missing rebuild could stop the shell from starting at all.
- **Fix:** keep the installed commit's source in ~/.local/share/oblio-desktop/src, add `oblio-desktop --rebuild` (stamp-checked builds only), and have oblio-update always run it after pacman.

**M14. Undeclared runtime dependencies.**
- `notify-send` (libnotify) is used by windows:80 and Battery. On this laptop it is only present via limine-snapper-sync, yet setup claims any Arch system.
- btop (binds:87) comes only from Oblio's base tools component.
- zen-browser has no fallback (setup:71-73, binds:8).
- **Fix:** add libnotify (and btop, or drop the bind); browser via `xdg-open`/the default handler.

**M15. The shell has no supervisor** (autostart:7). §8.
- If qs crashes there is no dock, bar or settings, and an open `oblio-menu` submap stays on (only Q/I/R leave it).
- **Fix:** a respawn loop or a systemd user unit with Restart=on-failure; or at least a bind that restarts it.

**M16. Greeter: Escape breaks the password binding.** §6 "no assigning over a binding".
- Login.qml:333 does `text = ""` over `text: ui.greeter.password` (330).
- After that, a failed attempt's `reset()` leaves the dots in the field while `password` is `""`. Enter then sends an empty password, which counts toward pam_faillock (deny 3 = lockout).
- **Fix:** Escape sets `ui.greeter.password = ""`.

**M17. Error-unsafe global toggles.**
- `quietly()` (84-89): if `fn` errors, `cursor:no_warps` stays true for the whole session. `get_config` returns `(any, err?)` and isn't checked; the same goes for `zoom()` (binds:78).
- `toggle_desktop`: `together = true` (376-392) stays set on error, which disables `finish_running` until the next reload.
- **Fix:** pcall, and always restore.

**M18. Two owners of the Hyprland defaults.** §2 one owner.
- layout:7-8, decorations:4-29 and input:23-30 versus Settings.qml:183-236 (gaps, border, rounding, shadow, follow_mouse, scroll, sensitivity).
- The inactive border colour exists 3 times: decorations:8, Settings:52, Genie:159.
- **Fix:** keep in the modules only what Settings doesn't manage. Defaults in one data file that Settings reads, with setup writing the first settings.lua from it.

**M19. Lua code generated in 7 places in the shell, with unescaped values.** §7 "protocol strings built in exactly one place".
- Example: Settings:46 `layout = "${o.layout}"`. A bad value is a Lua syntax error, which M6 then swallows silently.
- **Fix:** see §4: send data, not code.

**M20. Greeter: continuous GPU work while idle.** §9, §10. Not measured.
- When there is no wallpaper, an infinite 28 s drift (Backdrop:54-58) sits under a full-screen MultiEffect blur (Login:163-173, blurMax 64), so the screen is redrawn and blurred every frame at 165 Hz.
- **Fix:** measure; then blur a static snapshot, or stop the drift.

**M21. Greeter: no fallback login** (greeter hyprland.lua:67).
- If qs fails (e.g. a broken Quickshell update), Hyprland exits, greetd restarts it, and the loop repeats with no fallback login.
- **Uncertain:** greetd's restart behaviour, not tested.
- **Fix:** after N quick failures, fall back to agreety.

**M22. The desktop update runs unsigned code with sudo** (oblio-desktop:91-96).
- [oblio] packages are signed, but the desktop is a GitHub tarball trusted on TLS alone, and setup then runs sudo.
- **Fix:** sign the tarball (or a sha list) with the existing repo key, and verify it before extracting.

#### Minor

- **windows.lua structure:**
  - `window.active` is registered twice (414, 528).
  - `pending` is not persisted (475).
  - The save wrapper (556-564) also wraps foreign functions (`oblio.animate`) and only the ones defined before it; make it an explicit `api()` per function.
  - `oblio.state or load()` is dead code after a reload.
  - `s.floating` workspace ids are never pruned.
- **windows.lua magic numbers:**
  - deadline table inline (123); "covering" 300 is not scaled by `ms()`;
  - timers `timeout = 1` (508, 523) mean "next tick";
  - cascade/size 0.6, 0.65, 6, 32 (440-452).
  - binds: step 40 (47), zoom 0.3/1/3 (77-84).
- **windows.lua behaviour edge cases:**
  - `latest()` (157): a `focus_history_id` of -1 (never focused) sorts as most recent. Uncertain.
  - `toggle_desktop` restores the old batch even after new windows opened (377-380).
  - `toggle_mode` / `follow_mode` act on windows in an fx phase, so the picture flies to a stale rect (490-493).
  - window.open calls `float_window` synchronously (499), while move_to_workspace was deferred to a timer for exactly the "being placed" crash. Uncertain; make it consistent.
- **binds.lua duplicates and spawns:**
  - J and X both togglesplit (33-34); V and ALT+Space both toggle float (31-32).
  - Escape spawns `hyprctl kill` (36): a process.
  - Screenshots hard-code ~/Pictures/Screenshots (91), not XDG_PICTURES_DIR.
- **windowrules:** `persistent_size` for every floating window (25) is a third owner of floating size, next to `s.placed` and the per-app size rules.
- **input:38:** a 3-finger swipe down closes the window (easy to trigger by accident).
- **autostart (4 processes):**
  - `--all` exports the whole environment (the AGENTS incident class); use an explicit variable list.
  - `xhost +SI:localuser:root` is a security trade-off.
- **setup glass build:**
  - The stamp ignores hyprutils/aquamarine (LoadGuard protects against loading a mismatch).
  - The live unload/load (233-237) swaps a working copy for a paused one when the running Hyprland is older than the installed headers. Skip it if `hyprctl version` ≠ `pacman -Q hyprland`.
- **setup other:**
  - `pkill` then an immediate exec, with no wait or check (287-289).
  - `-Syu --noconfirm` upgrades Hyprland under a running session (79).
- **oblio-update:50:** parses JSON with sed at an 8-space indent (fragile).
- **Greeter:**
  - Reboot/poweroff have no confirmation (Login:444-445).
  - The 24 h clock is fixed (124).
  - Icon codepoints and palette are copied from Icons/Theme.
  - `/var/lib/oblio-greeter/users/$USER` is owned by the user, who could symlink `wallpaper` to a file the greeter can read (low risk).
- **Naming and timing coupling:**
  - The channel file and the Genie layer namespace are both named `oblio-fx`.
  - Genie's own timings (settle 16, noPicture 250) break the "Lua owns all timings" contract and are coupled to Lua's covering 300.

### 3. Duplication and inconsistency

- **Paths:**
  - `XDG_CONFIG_HOME or HOME/.config` in hyprland.lua:19, env:8, setup:19, Settings.qml:15.
  - `XDG_DATA_HOME` in glass.lua:5 and setup:144/164/216.
  - `XDG_RUNTIME_DIR` in windows:32/64 (/tmp fallback) and Windows.qml:84 (no fallback).
  - `XDG_STATE_HOME` in setup:84/299 and oblio-update:31.
  - Nested tests would be better off deriving the paths from the config file's own location.
- **Machine detection:** env.lua and greeter/hyprland.lua (vm, nvidia_only, vconsole layout; input.lua:4-13 against greeter:12-19).
- **Session discovery:** greeter shell.qml:195-226 against oblio-desktop `sessions()`.
- **Apps:**
  - terminal: binds:6 `alacritty`, Desktop.qml:464, dockPinned `Alacritty`, swallow_regex;
  - files: binds:7 `nautilus --new-window`, Desktop.qml:446, dockPinned, the windowrules Nautilus rule;
  - browser: binds:8 against setup:71.
- **Constants shared as bare strings:**
  - `special:minimized`: windows:28, Windows.qml:26.
  - The `oblio-hidden` / `oblio-still` tags: windows.lua 130-133, 518, 551 and windowrules:104-110.
  - The `oblio-fx` namespace: Genie:59, windowrules:115.
  - The inactive border colour: 3 places (M18).
- **Defaults:** the Hyprland modules and Settings.qml (M18).
- **Ways to run a command:** `hl.exec_cmd`, `hl.dsp.exec_cmd` through `run()`, `hl.dispatch(hl.dsp.exec_cmd())`, `hyprctl dispatch` inside sh.
- **Redundant binds:** J/X, V/ALT+Space, and the mouse:272 hook lives in windows.lua instead of binds.lua.

### 4. Backend split and interfaces

**windows.lua stays in Lua, inside Hyprland.** I agree with OBLIO-CORE.md.
- Phases, deadlines, focus, floating mode and the crash guards have to run synchronously in Hyprland's event loop and dispatch order.
- Moving them across a process boundary reintroduces the races the phase numbers solve. Nothing in windows.lua belongs in oblio-core.

**What moves to oblio-core:** only the shell's end of the channel.
- A `WindowFx` adapter: inotify, tail from an offset, typed signals `leaving(WindowId, QRect, bool)` and so on.
- It replaces Windows.qml's whole-file JS parse (M2), which should be measured first.
- Windows.qml stays the API.

**Specify the channel (versioned, typed, one file of documentation, both ends validate).**
- **Lua → shell line:** `oblio1 EPOCH SEQ VERB args`.
  - EPOCH is random per Lua state, so the reader resets `last` when it changes (fixes M1/M4).
  - Fixed arity per verb; `ADDR` must match `^0x%x+$`; booleans `0|1`.
  - Unknown verbs are logged and skipped.
  - Add `menu PART ACTION` (fixes M8).
  - Rotation: a new epoch header after truncation, and the reader reads from its offset (fixes M2).
  - Constants (paths, verbs, tags) live in one Lua lib and are mirrored once in QML (or core).
- **Shell → Lua:** a single entry `oblio.call(1, "verb", …)` that checks the version, the argument types and the address pattern, then saves.
  - Windows.qml (later a core `HyprCall` with a Lua literal encoder) is the only producer.
- **Settings, Styles, Displays, Glass: send data, not code.**
  - Add Lua appliers `oblio.apply_settings(t)`, `oblio.apply_styles(t)`, `oblio.apply_monitors(t)`.
  - settings.lua becomes `return { … }` written by one escaping encoder, loaded with `loadfile(…, "t", {})`, applied by a module, with errors reported (fixes M6/M19).
  - The Lua lives in Lua; the shell owns the data.
- **setup:** build oblio-core alongside oblio-glass with one shared `build_component NAME SRC STAMP_PKGS DEST` function:
  - stamp = sha of sources + `pacman -Q` of the ABI packages (glass: hyprland, hyprutils, aquamarine; core: qt6-base, qt6-declarative, quickshell);
  - build in mktemp, install with `mv --exchange`.
  - Order: build both before copying config (glass.lua and shell.qml then find new builds) and restart the shell last.
  - oblio-update runs `--rebuild` every time (fixes M13).
  - Policy when a build fails: glass falls back to blur; core still needs the user's decision (OBLIO-CORE.md decision 1).

### 5. Target structure and conventions

```
hypr/hyprland.lua          loader only: require lib, modules in a documented order, apply settings (reported errors)
hypr/lib/oblio.lua         paths (once), shq(), log/notify, constants (MINIMIZED, tags, channel), safe(fn), geometry guard
hypr/lib/channel.lua       versioned emitter (epoch, seq from file, rotation)
hypr/lib/state.lua         atomic save, loadfile with empty env, instance stamp, prune
hypr/modules/…             as now; windows.lua split into windows/fx.lua (phases), windows/mode.lua
                           (floating), windows/focus.lua (focus_quietly, keys, desktop hook), windows/api.lua
                           (oblio.call + validation + save); the contract rules (oblio-hidden/still) move next to fx
hypr/modules/apply.lua     appliers for the settings.lua data
```

**Adding a module:**
- One concern per file; add the `require` line to hyprland.lua with a one-line reason for its position.
- Read `oblio.*` only through lib; no `io.popen`; no `exec_cmd` with values except through `shq`.
- Named handler functions; at the top, state what it owns and what it puts in `oblio`.
- No geometry dispatch except through the guard.

**Adding a keybind:**
- Only in binds.lua, as rows `{ keys, action, desc }`. The shell can later list or edit them; one source.
- App commands come from `oblio.apps` (written to settings.lua by Settings), never literals.
- Shell actions go over the channel, not `qs ipc`.

**Adding a window rule:**
- windowrules.lua, always with a `name`, anchored exact classes, a comment naming the app.
- Never `.*X.*` without a test list.
- Rules that belong to a contract live with their owner.

**Adding a setup step:** a function `step_x` that is:
- idempotent: checks first, makes no change and no sudo when already done;
- staged + atomic install;
- registered in the manifest, so it can be removed later;
- placed in the order: packages → builds → config (one Hyprland reload) → greeter (sudo only on change) → services → shell restart (only on change) → version;
- tested twice: a fresh run and a no-op second run.

**Tests (§12):** windows.lua's phases can be unit-tested with a fake `hl` table under plain Lua. Unverified: I didn't check whether a standalone `lua` is installed. Then functionally in the nested and swallow-crash harnesses (C1, M1, N reloads).

### 6. Numbers

- **Lines:**
  - hypr config: 1103 total, of which windows.lua 566, binds 122, windowrules 117;
  - setup 309; oblio-desktop 96; oblio-update 56;
  - greeter 946 (535 + 258 + 85 + 68).
- **io.popen:** 3 calls per config load (env), about 6-8 ms measured; greeter 2.
- **Process-spawning paths:**
  - binds: 21 `run()` binds plus 3 submap binds (`hl.exec_cmd`);
  - windows.lua: 1 (`notify-send`);
  - autostart: 4 per start;
  - shell-side `qs ipc` per menu key.
- **hl.timer:** 5, all in windows.lua (conceal, phase deadline, SETTLE, open, move).
- **hl.on:** 8 (windows.lua 6 including `window.active` twice; autostart 1; greeter 1).
- **Binds:** 85 in binds.lua plus 1 in windows.lua.
- **Rules:** 18 window rules, 2 layer rules.
- **windows.lua internals:** `hl.dispatch` 18, `shell()` 7, `save()` 7 (plus the wrapper), `quietly()` 10.
- **setup:** 12 `sudo` calls, ≥5 even on a no-op run.
- **Lua code generated by the shell:** 7 producer files.


---

## GL · oblio-glass plugin

Finding IDs in this section are local: `C1` here is `GL-C1` everywhere else in this file.

**What was and wasn't checked.** I read every file in `desktop/glass/`, the shell and Lua side of the interface, and the glass block in `desktop/setup`. I diffed the fork against the local upstream copy (`/home/tudor/oblio/.local-dev/hyprglass`, v1.2.0). The whole fork landed in one commit (27fb0cd), so git history gives no baseline; the diff does.

Nothing was built, run or measured. Every cost below is read from the code. Points I could not confirm are marked "unverified".


**Main result.** Oblio uses about a quarter of this plugin. Of 13,213 lines, roughly 8,000–9,000 belong to features Oblio never turns on. Several of those still run every frame or on every event: a hook on the busiest function in the render pass, a socket event every frame while a floating window moves, and a decoration doing per-frame work on every window. The work that is really needed is: shapes on layers, one style per shape group, window glass by tag, blur, and the glass pass.

---

### 1. Structure

#### 1.1 Files, one line each (lines)

**Plugin wiring and state**
- `main.cpp` (1193): plugin init/exit, all event listeners, the two function hooks, layer glass entry, layer-popup and subsurface bracketing, duplicate-window removal, forcing shadows on, pointer-glow damage.
- `Globals.hpp` (241): the single global state struct plus `PHANDLE`, plugin name and version.

**Configuration and the Lua API**
- `PluginConfig.hpp` (513) / `.cpp` (1357): 143 config keys, preset value structs, the 5 Lua functions (`og.preset`, `og.layer`, `og.config`, `og.shapes`, `og.style`), preset inheritance resolution, validation.
- `BuiltInPresets.hpp` (210): default values plus 5 presets (`high_contrast`, `subtle`, `clear`, `glass`, `pomme`).

**Rendering**
- `GlassRenderer.hpp` (248) / `.cpp` (784): sample map, background blit, blur plan, blur passes, frost copy, blending a window's own content, and `applyGlassEffect` (about 50 uniforms).
- `ShaderManager.hpp` (173) / `.cpp` (251): compiles the glass program, up to 16 variants, the blur program and 4 contour programs, lazily.
- `ShaderVariants.hpp` (75): feature bits mapped to `#define`s.
- `Shaders.hpp` (1086): every GLSL source as raw strings in a static `unordered_map` (glass 876, blur 45, contour ~150).

**Layer glass**
- `GlassLayerSurface.hpp` (243) / `.cpp` (869): per-layer and per-popup state: sample, redirect to a temp framebuffer, composite, mask modes, contour, shapes.
- `GlassLayerPassElement` (37+88) and `GlassLayerCompositeElement` (31+35): the pass elements before and after the layer surface.
- `LayerGeometry.hpp` (71): box conversions.

**Window glass**
- `GlassDecoration.hpp` (179) / `.cpp` (731): the window decoration: enable via tags, cache, focus light, frost, removing Hyprland's blur.
- `GlassPassElement` (42+122): the window glass pass element.
- `WindowGeometry.hpp` (56), `WorkspaceAnimation.hpp` (25), `RenderGuards.hpp` (37).

**Cache invalidation**
- `BackgroundDamageObserver` (24+446): listens to every surface commit for live resampling, plus the deferred-resample timer.
- `Hash.hpp` (31).

**Upstream features Oblio does not use**
- `GlassSnapshotElement` (39+172): x-ray snapshot.
- `Frost` (139+77): extra blur where windows lie behind the glass.
- `Contour` (204+315): traced-outline distance field.
- `GlassSubsurfaceState` (111+362), `GlassSubsurfacePassElement` (40+60), `GlassSubsurfaceCompositeElement` (38+41), `SubsurfaceGeometry.hpp` (84): glass behind app subsurfaces.
- `ItemHints` (33+211), `item-helper/helper.c` (414), `oblio_glass_item_helper_api.h` (102), `protocols/oblio-glass-item-v1.xml` (218), `MemfdLoad` (10+47), `ItemHelperBlob.S` (17): a client protocol served from a persistent helper library.
- `GeometryEvents` (12+55): socket2 events for floating-window geometry.

**Load safety and diagnostics**
- `LoadGuard` (46+73), `HyprlandIdentity.hpp` (121), `BuildChannel.hpp` (6): version checks and the duplicate-copy check.
- `Diagnostics` (132+676): counters, GPU timers, the `hyprctl oblio_glass status|stats|items` command.

**Build**
- `Makefile` (111), `README.md` (16), `LICENSE` (28), `.hyprland-version` (1), `.gitignore` (4).

**Size against upstream.** The fork is 12,302 lines of .cpp/.hpp against upstream's 11,872. Oblio's own changes are concentrated in `Shaders.hpp` (151 changed lines), `PluginConfig.cpp` (149), `GlassLayerSurface.cpp` (69), `GlassRenderer.cpp` (62) and `main.cpp` (38: pointer glow, shapes in `shouldGlassLayer`, removal of "no list = glass every layer"). 23 files are unchanged from upstream apart from the rename.

#### 1.2 Render path per frame

**`render.stage` listeners** (4 separate listeners, `main.cpp:995-1037`):
- At RENDER_PRE: `GeometryEvents::scan()` walks every window.
- At RENDER_BEGIN: `frameSerial++`, duplicate-tracking reset, sweeping `subsurfaceGlass` and popup states, x-ray frame begin, and the fingerprint reset with fade-outs folded in.
- At RENDER_PRE_WINDOWS: x-ray copy queued.
- At RENDER_PRE_WINDOW (every window): duplicate-copy detection (`isRedundantCopy`, may redirect Hyprland's own pass into a sink), folding undecorated windows into the fingerprint, glass for internal-fullscreen windows.
- At RENDER_LAST_MOMENT: fingerprint compared with last frame; a change bumps the per-monitor scene generation.

**Windows.** A `CGlassDecoration` is attached to every window. Its `draw()` runs every frame for every window: fingerprint fold, `resolveEnabled` (tags), noblur property upkeep, and for glassed windows it queues a `CGlassPassElement`. That element's `renderPass()` runs one of:
- cache hit: one glass draw;
- miss: blit (plus up to 4 edge stretches), 2×N blur draws (N = 2 for pomme-based styles), optional own-content blend, optional frost copy, then the glass draw.

**Layers.** The hook on `IHyprRenderer::renderLayer` (`hkRenderLayer`) runs for every layer, every frame. It:
- refreshes the observer;
- erases dead layer states (a scan of all states, per layer call);
- runs `shouldGlassLayer`, which builds a `"ns@monitor"` string.

For a shaped layer it queues three things:
1. A pre element (`sampleAndRedirect`): resample if needed (blit + blur at half resolution), then redirect `currentFB` to a monitor-sized temp framebuffer and clear the layer box.
2. Hyprland's own `renderLayer`, which draws the layer into that temp framebuffer.
3. A post element (`compositeAndRestore`): restore `currentFB`, then one full-layer-box shader pass that draws the glass and composites the layer on top. It evaluates up to 16 shape distance functions per pixel and is scissored to damage.

**Hook on `CRenderPass::add`.** `hkRenderPassAdd` sees every pass element of every frame. It only acts for layer popups or subsurface items, and both are off in Oblio.

**Cache.** Per-monitor scene generation is bumped by window events, layer moves, `og.style`, monitor layout changes and the fingerprint. The commit observer marks a layer or window dirty when a commit overlaps its padded box. `live_resample_fps = 0`, so dirty marks resample at the commit rate.

#### 1.3 Lua API (`hl.plugin.oblio_glass` = `og`) and who calls it

| Function | Caller in Oblio |
|---|---|
| `og.config{...}` | `modules/glass.lua:13`: `enabled=false`, `layers={enabled=true, mask_mode="alpha", live_resample_fps=0}` |
| `og.style(name, {...})` | `services/Styles.qml:212`: live via `Hyprland.dispatch` (Styles.qml:256) and written into settings.lua (`hyprRules`) |
| `og.shapes(ns, shapes \| nil, style \| nil, monitor?)` | `services/Glass.qml:78,84,88`: one dispatch per frame that changed, carrying every changed `ns@screen` group |
| `og.preset`, `og.layer` | unused (`og.style` reuses the preset code internally) |

- **Window glass** goes through Hyprland window rules that add the tags `+oblio_glass_enabled` and `+oblio_glass_preset_oblio-style-<uid>-app` (Styles.qml:176-177).
- **Availability** is probed with `hyprctl -j plugin list` (Glass.qml:20-41).

#### 1.4 Shapes channel

1. `GlassShape.qml` checks itself on every `frameSwapped` of its window: it multiplies ancestor opacities into a strength and runs `JSON.stringify` on its shape (GlassShape.qml:23-37).
2. `Glass.changed()` coalesces with `Qt.callLater`, then `flush()` groups shapes by namespace and screen, builds Lua source text, skips groups that did not change, and sends one `Hyprland.dispatch("function() ... og.shapes(...) ... end")`.
3. Hyprland compiles and runs that chunk. `handleLuaShapes` parses up to 16 shapes (any extra are dropped silently), stores them in `layerShapes[key]` and `layerShapeStyle[key]`, and damages the boxes of the matching layers (or whole monitors when no state exists yet).

The shapes arrive asynchronously, at least one frame after the content they describe.

---

### 2. Findings

#### Critical: compositor crash or corruption risks, version handling

**C1. A throw inside the render pass.** `ShaderManager.cpp:10-17`. PRACTICES-C §3 Errors.
- `loadShaderSource` throws `std::runtime_error`.
- It is reached from `initializeIfNeeded()`, which is called inside pass `draw()` (`GlassLayerSurface.cpp:451`, `GlassDecoration.cpp:483`).
- An exception escaping Hyprland's render loop terminates the compositor and ends the session.
- Latent today: the names are constants and all present. One typo in a refactor crashes on the first glass draw.
- Fix: return an empty optional and mark compile failed. Also, `contains` followed by `at` is a double lookup.

**C2. Unchecked `dynamic_cast` dereferenced.** `GlassRenderer.cpp:23-25` (`fbId`), `GlassLayerSurface.cpp:562`, `:693`. §3 Ownership/Interfaces.
- `dynamic_cast<CGLFramebuffer*>(...)->getFBID()` would crash on any framebuffer that is not GL.
- 0.57 only ships the GL renderer (checked `/usr/include/hyprland/src/render/`), so this is latent.
- `GlassSnapshotElement.cpp:56-61` already does it safely.
- Fix: one helper returning an optional, used everywhere, bailing out on failure.

**C3. Framebuffer redirect with no guaranteed restore.** `GlassLayerPassElement.cpp:73-80`, `GlassLayerSurface.cpp:559-579, 689-704`.
- The pre element redirects `ctx.m_data.currentFB` to the temp framebuffer. Only the post element restores it.
- Both elements allow simplification. The code comment says the post element is "in practice" discarded whenever the pre one is. That is not a guarantee.
- If the pre element draws and the post element is simplified away, the rest of the frame renders into the temp framebuffer: the screen is corrupted for that frame. `m_redirectedThisFrame` only protects the opposite case.
- Unverified whether this can actually trigger.
- Fix: return `true` from `disableSimplification()` on the composite element, and add a safety net that restores any outstanding redirect at RENDER_POST_WINDOWS / RENDER_LAST_MOMENT.

**C4. Version mismatch: rebuild trigger and load check.** `desktop/setup:217-236`, `LoadGuard.cpp:13-34`, `HyprlandIdentity.hpp:65-76`.
- The setup stamp hashes the sources plus `pacman -Q hyprland` only. LoadGuard pauses the plugin when the aquamarine, hyprutils, hyprlang, hyprgraphics or hyprcursor versions differ. After a library-only update the plugin stays paused (glass silently falls back to blur) and setup never rebuilds.
- Inside a running session, setup unloads and reloads a build compiled against the *installed* headers into the *running* Hyprland. After `pacman -Syu` without a re-login, those differ. `compare()` treats the same release line as a match (0.57.2 vs 0.57.3 passes) unless both sides carry commit hashes.
- So a patch-level ABI change can be loaded into a mismatched compositor. Unverified whether Hyprland's own plugin system refuses on the API hash.
- Fix: put `pacman -Q hyprland aquamarine hyprutils hyprlang hyprgraphics hyprcursor` in the stamp. Require an exact match at load (commit, or the full tag for releases). In setup, live-load only when `hyprctl version` equals the installed package version; otherwise leave it for the next login.

**C5. Unused, never-unloadable code and a client-facing protocol in the compositor.** `ItemHints.cpp:121-199`, `main.cpp:1136`, `helper.c:299-322`. §1 (no speculative machinery), §9 (lightness).
- At every plugin init the plugin writes an embedded `.so` to a memfd and loads it with `RTLD_NODELETE|RTLD_GLOBAL`. It can never be unloaded and it pollutes the global symbol namespace.
- It advertises the `oblio_glass_item_manager_v1` Wayland global to every client. No Oblio client uses it (it is the subsurface-items feature, which is off).
- Retired globals are kept allocated until Hyprland exits.
- Fix: delete it (see §4: it is the template to reuse if Oblio ever adopts a protocol).

#### Major: PRACTICES-C violations with real cost

**M1. A hook on the hottest function, for features Oblio does not use.** `main.cpp:633-822, 1103-1123`. §1, §9.
- `CRenderPass::add` is hooked unconditionally. Every pass element of every frame goes through a trampoline plus branches.
- Its only uses are subsurface items (off) and layer popup glass (off). It also conflicts with any other plugin hooking the same function.
- Fix: remove the hook along with both features.

**M2. Geometry events on by default and unused.** `PluginConfig.cpp:112`, `main.cpp:998-1008`, `GeometryEvents.cpp:33-49`.
- Every frame, `scan()` walks all windows and rebuilds a map (node allocations per floating window per frame).
- While a floating window is dragged, it posts `oblio_glass>>geometry` on socket2 every frame. Quickshell delivers each event to `Glass.qml:38-41`'s `onRawEvent`, waking the shell's JS at screen rate. Nothing in Oblio reads these events.
- Fix: delete the feature.

**M3. Heap allocations every frame.** §3 Qt specifics, §9.
- Preset names are returned as `std::string` by value. Oblio's names are longer than libstdc++'s 15-character small-string buffer: "oblio-style-default" is 19 characters, "oblio-style-style-…-app" longer. Each return heap-allocates.
  - `GlassLayerSurface.cpp:178` and `GlassDecoration.cpp:227`: `resolvePresetName()`, called 12× in `GlassLayerSurface.cpp` across the per-frame paths.
  - `PluginConfig.cpp:1283`: `resolvePresetOnlyFloat` copies the name on every call, 4× per draw.
- `shapesKey()` builds a `"ns@monitor"` string for every lookup (`PluginConfig.hpp:58`; used per layer per frame in `main.cpp:373`, `GlassLayerSurface.cpp:184, 251`).
- `GlassDecoration.cpp:169-171, 200-201`: four `std::string` tag constructions per window per frame, **for every window, glassed or not**.
- `GlassLayerSurface.cpp:159-176`: `settingsChain()` copies settings structs that contain `optional<string>`; it is called from several per-frame and per-commit paths.
- Fix: in a flat style struct (`SStyle`, defined in M17), resolved once when `og.style` arrives. Each layer state keeps a style handle updated by `og.shapes`. Keys are interned (ids, or a pair key with heterogeneous lookup).

**M4. 39 preset lookups per glass draw.** `GlassRenderer.cpp:27-40, 526-718`.
- Each lookup walks string-keyed maps (style, then inherited pomme, then theme config, then global config, then hardcoded default) to upload about 50 uniforms.
- Fix: upload from the resolved flat `SStyle` defined in M17 (ideally one UBO or cached uniforms).

**M5. Every window carries a decoration and does per-frame work.** `main.cpp:134-143, 1071-1075`, `GlassDecoration.cpp:329-374, 666-703`.
- Oblio sets `enabled=false`; only tagged windows get glass. Yet every window gets fingerprint hashing, tag string lookups and noblur upkeep each frame.
- `updateWindow()` damages the window box padded by 120 px **before** checking whether glass is enabled (`:673` comes before `:675`). Unglassed windows cause extra repaints on every update.
- Fix: decorate only windows whose rules enable glass, or at least return before any damage.

**M6. Pointer glow damages unglassed windows on every mouse move.** `main.cpp:69-92, 966`.
- On each motion event it walks all layer states and **all decorations, which means all windows**, and damages 280×280 px boxes (current and previous pointer position).
- With a hardware cursor these frames would otherwise not be rendered. It runs even when no style has `pointer_glow > 0`.
- Fix: only glass whose style has pointer glow, and only when the pointer is within reach of it.

**M7. Full-screen sample and draw for small shapes.** `GlassLayerSurface.cpp:475, 493`, `Shaders.hpp` `pickShape`.
- The sample and blur box is the layer box (or the protocol region, which Oblio never has), not the union of the shapes.
- Oblio's full-screen overlays (the Settings scrim, Search, the toasts strip, the previews strip) therefore sample and blur the whole monitor plus 2×120 px padding for one card.
- The composite pass runs over the whole layer box (scissored to damage) with up to 16 shape distance functions per pixel.
- Fix: sample the bounding box of the shapes plus padding, and draw the quad over that bounding box only.

**M8. One monitor-sized temp framebuffer per glassed layer.** `GlassLayerSurface.hpp:123`, `.cpp:552-557`.
- Each glassed layer keeps a 1920×1080 ARGB8888 temp framebuffer (about 8.3 MB) plus its own sample framebuffer.
- With bar, dock, popup, previews, notifications, settings and search that is roughly 58 MB of VRAM (estimate, not measured).
- Layer brackets never nest. Popups already share one framebuffer per monitor (`Globals.hpp:52-61`).
- Fix: one per monitor for all layers.

**M9. The commit observer watches every surface in the session.** `BackgroundDamageObserver.cpp:165-294, 413-446`.
- With `layers.enabled` it puts two listeners on every surface.
- On each damaged commit it builds a region and, for every layer state, calls `liveResampleEnabled()` (copying the settings chain), `resolveMaskSource()` and a surface-tree walk (`ownsContentSurface`).
- The function is needed (live background) but the cost scales with commits × layers.
- Fix: precompute each layer's padded sample box and a plain bool once per frame.

**M10. The plugin silently overrides a value Settings owns.** `main.cpp:853-887`. §2 (one owner).
- `ensureShadowsForWindowGlass` sets `decoration:shadow:enabled = true` whenever any window has glass.
- Settings sets `enabled = shadowOpacity > 0` (`Settings.qml:58-63`).
- Fix: drop it. If window glass really needs the shadow pass, Styles/Settings should enforce that explicitly.

**M11. 19 `try/catch` sites, many of them `catch (...) {}` that swallow silently.** §3 Errors.
- `GlassDecoration.cpp:48-55, 63-69, 163-191, 197-212, 228-241`, `GlassLayerSurface.cpp:113-118, 190-198`, `BackgroundDamageObserver.cpp:312-335, 346-363`.
- Nothing in them throws except `bad_alloc`.
- Fix: remove them; make the code non-throwing.

**M12. Mutable globals outside the state object, some with constructors.** §3 "no globals with constructors", §8.
- `PluginConfig.cpp:430, 531, 802`: `s_pendingPresets`, `s_oblioGlassCalledThisReload`, `s_pendingLayers`.
- `main.cpp:71`: `s_lastPointer`.
- `GeometryEvents.cpp:18-22`.
- `Diagnostics.cpp:31, 55, 59`: `s_counters`, `s_queryRings`, `s_stageNanoseconds`, plus `s_command` and the static in `recordStateDesync`.
- `ItemHints.cpp:66, 77`; `BackgroundDamageObserver.cpp:126`.
- `Shaders.hpp:6`: `SHADERS`, a static `unordered_map` built at load time.
- Fix: everything in the one state struct, created in init and destroyed in exit; shader sources as `constexpr std::string_view`.

**M13. Hooks and the decoration handle are not RAII; stale ownership comment.** §3 Ownership.
- The hooks are raw `CFunctionHook*` removed by hand (`Globals.hpp:213, 216`; `main.cpp:1084-1090, 1178-1186`).
- `WP<CGlassDecoration>` is dereferenced with `.get()`, justified by "lock() asserts on a unique-owned pointer" (`Globals.hpp:35-37`, `GlassDecoration.hpp:72`). That is stale: in 0.57 decorations are `SP` (`PluginAPI.hpp:267`, `WindowPresentation.hpp:104`).
- `CGlassDecoration` redeclares `m_window` and `m_self`, which the base already has (`IHyprWindowDecoration.hpp:72-79`, which provides `owningWindow()` and `self()`).
- Fix: an RAII hook wrapper; use `.lock()` and the base class accessors.

**M14. Live API calls write into Hyprland's config-error list.** `PluginConfig.cpp:593-596`; used by `og.shapes` (`:955, :973`) and by `og.style` through the preset parser (`:726, :732`).
- Errors go through `luaConfigManager().addError`. Unverified: whether these errors show the red banner, which docs/AGENTS.md says stays until a successful reload.
- Fix: live calls return `false, msg` to Lua and log; they never touch configerrors.

**M15. Light/dark machinery is redundant.** `PluginConfig.cpp:155-233` (76 keys), `SOverridableConfig` ×3, `resolveThemeIsDark` (tags and `default_theme`) evaluated every draw.
- The shell already resolves the theme and sends identical `dark` and `light` tables (Styles.qml:199, 212).
- Fix: remove.

**M16. The look has more than one source.** §2.
- Styles.qml sets about 19 fields. The rest of Oblio's look comes from `makePomme()` (`BuiltInPresets.hpp:151-194`): blur_iterations 2, refraction_flow 1, fresnel 0.1, specular 0.4, bevel_tint 0.5, edge_thickness 0.024, glass_opacity, tints. More comes from `GlobalDefaults` and the plugin config defaults.
- Fix: the shell sends a complete style; the plugin's default is one `constexpr SStyle`; drop `inherits`.

**M17. "-1 means unset" merging.** `PluginConfig.cpp:482-528, 1251-1347`.
- No field can hold a negative value, and the sentinel is overloaded: `refraction_corner_radius < 0` already means "use the shape's".
- Fix: a flat style struct, `SStyle`, with every field set. No sentinels and no inheritance.

**M18. Shaders compile in the middle of a frame.** `GlassLayerSurface.cpp:450-454`, `GlassDecoration.cpp:482-486`, `ShaderManager.cpp:214-231`.
- The first glass draw, and the first use of each variant, compile GLSL inside the render pass: a frame stall plus GL state churn.
- Fix: compile up front. With the variants gone there is one program to compile.

**M19. Every style re-send forces a resample.** `PluginConfig.cpp:941-945`, `Styles.qml:247-258`.
- Each `og.style` bumps the scene generation and damages all monitors.
- Styles re-sends every style whenever any rule changes, so all glass resamples even when nothing about the style changed.
- Fix: compare with the stored style and invalidate only when it differs.

**M20. Changes Hyprland's rendering of windows without glass.** `main.cpp:191-316`.
- The duplicate-removal logic redirects Hyprland's own pass to drop the first copy of a floating window drawn over a fullscreen one, for **every** window. The code itself says "a wrong true drops a window for a frame".
- Fix: apply it only to windows that have glass, or drop it together with window glass.

**M21. Mutates client protocol state during render.** `main.cpp:411-440, 596-607`.
- `SLayerBlurSuppression` flips the client's `m_hasBackgroundEffect` / `m_blurRegion` around `renderLayer`, relying on how `shouldBlur` works internally.
- For Oblio it is redundant: Styles already sets `blur = false` for parts the plugin draws (Styles.qml:75, 165).
- Fix: remove.

**M22. Build flags and dead build files.** §3, §11.
- `Makefile:6`: `-g -O2` with no `-Wall -Wextra -Wpedantic -Wshadow`.
- `Makefile:93-105`: a `test` target for a `tests/` folder that is not in the repo.
- `.hyprland-version` is not used by anything in Oblio, and README.md:5 says the plugin is "pinned" to it, which is false.
- `BuildChannel.hpp` is an upstream CI concept.

**M23. Stale state is never pruned.**
- `layerShapes` and `layerShapeStyle` entries for a removed monitor stay (`onMonitorGone`, `main.cpp:94-102`, does not erase them).
- Presets of deleted styles stay until the next reload, because there is no `og.unstyle`.

**M24. Diagnostic counters always on.** `Diagnostics.cpp:465-565`.
- About ten hash-map lookups per frame, more per draw.
- Fix: put them behind the debug flag, or use fixed per-monitor slots.

#### Minor: style

- Four separate `render.stage` listeners, each switching on the stage (`main.cpp:995-1037`); merge into one.
- `hkRenderLayer` erases dead states on every layer call, which is O(layers²) per frame (`main.cpp:524-526`); and it calls `refreshEnabled()` on every call (`:498`).
- `glassDecorationFor` is a linear scan, called per window per frame: O(windows²) (`main.cpp:152-159`).
- C-style casts: `((renderLayerFn)...->m_original)` 7× (`main.cpp:505-618`), `:636`, `(void*)hk...`, `(uint64_t)5000` (§3).
- Magic numbers:
  - blur factor `12.0f` (GlassRenderer.cpp:138, GlassDecoration.cpp:634);
  - `0.006` (lens), `60.0` (concave cap), `0.35` (chroma), `0.15 / 0.08 / 0.06` (rim lights);
  - `140.0` written in the shader (Shaders.hpp:751) and again as `POINTER_REACH_PX` (GlassRenderer.hpp:114);
  - the shape loop bound `16` and `regionRects[64]` duplicated as `MAX_SHAPES` / `MAX_REGION_RECTS`. Inject them as `#define`s from C++.
- The notification colour literal `CHyprColor{1.0,0.8,0.2,1.0}` is repeated about 8 times.
- Inconsistent names: plugin "oblio-glass", config/hyprctl "oblio_glass", messages "[oblio_glass]", and usage strings still say `hg.layer` / `hg.preset` (`PluginConfig.cpp:759, 1038`).
- `glIsEnabled` queries in hot paths, next to a comment saying "without querying" (`GlassRenderer.cpp:202, 408-416, 441`).
- The blur shader computes `exp()` weights per pixel per tap; precompute them as uniforms.
- `SMaskInfo` is about 1.6 KB on the stack per draw, mostly the 64 region rects Oblio never uses.
- Shell side:
  - `full = true` is still supported (Glass.qml:58, plugin) but `GlassShape` never sends it since rofi was removed: dead on both sides.
  - `GlassShape` runs `JSON.stringify` per item per `frameSwapped`.
  - `Glass.qml` starts a `hyprctl` process on every reload instead of reading `hyprctl -j oblio_glass status`.
- Threading is fine: no threads, everything on Hyprland's main thread. Unverified: that the GL context is current when `PLUGIN_EXIT` destroys programs and framebuffers (`main.cpp:1189-1192`).

---

### 3. Fork machinery Oblio does not use

Checked by grep over `desktop/oblio-shell` and `desktop/config` and by reading `glass.lua` and `Styles.qml`.

| Feature | Used by Oblio? | Lines it costs (approx.) |
|---|---|---|
| `oblio_glass_item_v1` protocol + persistent helper (ItemHints, helper.c, api.h, xml, MemfdLoad, ItemHelperBlob.S, Makefile rules) | No. Still loaded and advertised at every init. | ~1,100 |
| Subsurface item glass (`GlassSubsurface*`, `SubsurfaceGeometry`, most of `hkRenderPassAdd`, 3 keys) | No (`subsurfaces.enabled` false). Hook installed anyway. | ~940 |
| Layer popup glass (`bracketLayerPopup`, `popupScope`, POPUP target paths, 5 keys) | No: shell popups are their own layers | ~200 |
| Contour mask (Contour.*, 4 contour shaders, CONTOUR blocks, ShaderManager and observer parts) | No (`mask_mode = "alpha"` and shapes take precedence) | ~950 |
| Mask modes auto/alpha/region, protocol region rects, fixed layer shape (`og.layer shape`), mask threshold/feather | No: layers are glassed only when shaped, and shapes skip the alpha test | ~350 |
| X-ray snapshot (GlassSnapshotElement + calls) | No (xray 0) | ~270 |
| Frost (Frost.*, renderer, decoration, shader) | No (frost 0) | ~330 |
| Focus light | No (focus_light 0) | ~120 |
| Lens edge / edge_height / rim reflection | No (edge_height 0) | ~130 |
| Self sample (`blendOwnContent` + observer part) | No | ~160 |
| GeometryEvents | No, and **on by default** | ~80 |
| Dark/light theme overrides, theme tags, `default_theme` | Redundant: the shell resolves the theme | ~300 (76 keys) |
| Built-in presets high_contrast, subtle, clear, glass | No (only pomme, as the base) | ~80 |
| `og.preset`, `og.layer`, most of `og.config` validation | `og.config` for 3 keys only; the other two unused | ~450 |
| manage_blur suppression (layers) and `manage_window_blur` noblur | Layer part redundant; window noblur needed | ~60 |
| `skip_opaque_windows`, `windows.background_cache` kill switch, `blur_fold`, `debug:mode` | Not set by Oblio | ~120 |
| Shader variant system (`ShaderVariants.hpp`, variant compile, unordered map) | All 4 features unused, so one program would do | ~150 |
| Duplicate-copy removal | Only needed for glassed floating windows over fullscreen | ~150 (keep, but scope it) |
| Diagnostics status/stats/items | Useful for measuring; the subsurface, x-ray, frost and contour parts are dead | 808, about 500 of it removable |
| LoadGuard duplicate detection, BuildChannel, Nix commit-only logic | Partly; simplify to an exact match | ~100 |
| Unused shader parameters (adaptive dim/boost, vibrancy darkness, specular angle, centre dome, fresnel colour/tint, bevel colour/shadow, refraction_spread < 1) | Held at off or fixed by pomme | ~60 shader lines |

In total, roughly 8,000–9,000 of 13,213 lines are removable.

What must stay: shapes on layers, window glass by tag, sample/blur/glass, the cache with scene generation, fingerprint and commit observer, pointer glow, and load safety.

---

### 4. The shell-to-plugin interface

**What it is now.**
- **`og.shapes`** takes positional arguments: namespace, a table of shapes or `nil` to remove, the style name, and the monitor. Shape coordinates are layer-local logical px rounded to 0.5; `radius` is a number or four numbers, negative for a capsule; `strength` is 0..1; `full` is unused.
- **Transport.** Each call travels as Lua source text, compiled by Hyprland on every animation frame. Extra shapes beyond 16 are dropped silently.
- **`og.style`.** Loosely typed: about 19 keys plus `inherits = "pomme"` plus duplicate `dark`/`light` tables. An unknown style name falls through silently to plugin defaults.
- **Windows.** Two tags, with the preset name encoded in the tag string.
- **Feedback.** Errors land in the config error list. The shell learns nothing back except "the plugin is loaded".

**Assessment.** It is not minimal, it is only partly typed, and it is late: shapes arrive at least one frame after the content commit they describe. The style is resent with every shapes call.

**What it should be (now, Lua):**
- `og.style(id, {complete flat SStyle})` and `og.unstyle(id)`. All fields required and validated. Unchanged values cause no invalidation.
- `og.shapes(ns, monitor, { {x, y, w, h, r = {tl, tr, br, bl}, strength}, ... }, styleId)`. Remove with `og.shapes(ns, monitor)`. Drop `full`.
- Both return `ok` or `false, err` to the caller instead of touching configerrors.
- Window glass: one tag `oblio_glass:<styleId>`. Window rules remain the place where class matching lives.
- `hyprctl -j oblio_glass status` as the availability probe.

**Once oblio-core exists.**
- **Best option:** a private Wayland protocol on the shell's layer surface, double-buffered and latched on `wl_surface.commit` (like ext-background-effect's blur region, but carrying radii, strength and a style id). Shapes then land atomically with the frame they belong to: no lag, no Lua compile, no IPC socket, typed by the protocol XML. Styles could still go through Lua (they change rarely) or through the same protocol's manager.
- **Two caveats:**
  1. A protocol served from a reloadable plugin needs exactly the reload-safety trick the item-helper implements: a persistent helper, inert objects after unload. That code is a template to adapt, not just something to delete.
  2. oblio-core must reach the QWindow's `wl_surface`. In Qt that is `QNativeInterface::Private`, i.e. not public API, which collides with PRACTICES-C §4 "public Qt API only". Unverified whether Quickshell exposes it.
- **If that is a no:** keep the Lua dispatch but issue it from C++ in oblio-core (typed structs serialised in one place, one batched call per frame). Glass.qml becomes a thin projection.

Either way, the protocol strings should be built in exactly one adapter (§7).

---

### 5. Proposed target structure and conventions

```
desktop/glass/
  Makefile            -std=c++23 -Wall -Wextra -Wpedantic -Wshadow; a debug build with -fsanitize; stamp of hyprland + its libraries
  src/
    Plugin.cpp        init/exit, exact-version LoadGuard, RAII hooks and listeners, one SState (unique_ptr)
    State.hpp         SState: styles, layer states, decorations, per-monitor scratch (one temp FB, scene generation); no other globals
    Style.hpp/.cpp    SStyle (flat, every field) + constexpr kDefault (today's pomme baked in) + Lua parse/validate
    LuaApi.cpp        og.style / og.unstyle / og.shapes (and og.status); errors returned, never configerrors
    LayerGlass.*      renderLayer hook, state per (layer, monitor): shapes, style handle, sample FB; pre/post elements;
                      sample box = union of the shapes; restore safety net
    WindowGlass.*     decoration only for tagged windows; duplicate removal only for them; noblur
    Sampler.*         sample map, blit + edge clamp, blur plan, blur passes (shared temp FB)
    GlassPass.*       one program, uniforms from SStyle (or a UBO), constants injected as #defines
    Invalidation.*    scene generation, fingerprint, commit observer (precomputed boxes, plain bools)
    Gl.hpp            optional<GLuint> fbId, scissor/state helpers
    Diagnostics.*     counters + GPU timers behind debug; status
    shaders/glass.frag, blur.frag   (embedded at build: #embed or generated header)
```

**Conventions**
- No exceptions anywhere, and no `catch`.
- `[[nodiscard]]` results.
- Every Hyprland resource (hooks, listeners, timers, framebuffers, programs) owned by an RAII member of `SState`; exit order is the declaration order.
- No allocation on per-frame or per-commit paths. Add a debug counter to prove it.
- Every constant defined once in C++ and passed to the shader.
- Hyprland settings owned by Settings are never written by the plugin.
- Pure-logic unit tests (`sampleMapFor`, `planBlur`, style parsing, LoadGuard) in a test build.

**Expected size:** about 3,000–4,000 lines. Nothing would be lost visually: every feature removed is unused or held at its off value.

---

### 6. Numbers

**Lines.** 13,213 in total; 12,302 in `src/*.cpp` + `src/*.hpp`; upstream v1.2.0 has 11,872. Largest files: `PluginConfig.cpp` 1357, `main.cpp` 1193, `Shaders.hpp` 1086, `GlassLayerSurface.cpp` 869, `GlassRenderer.cpp` 784, `GlassDecoration.cpp` 731, `Diagnostics.cpp` 676, `PluginConfig.hpp` 513, `BackgroundDamageObserver.cpp` 446, `helper.c` 414. The full per-file list is in §1.1.

**What the plugin installs.**

| Item | Count |
|---|---|
| Function hooks | 2 (`renderLayer`; `CRenderPass::add`, unused) |
| Event-bus listeners in init | 17, 4 of them on `render.stage` |
| Observer listeners | 2 bus listeners + 2 per surface (commit, destroy) for **every surface in the session** |
| Item-helper listeners | 2 per item surface |
| Window decorations | 1 per window, every window |
| Timer | 1 |
| hyprctl command | 1 |
| Lua functions | 5 (Oblio uses 3) |
| Wayland global | 1 |
| Persistent `NODELETE` library | 1 |

**Per-frame work on Hyprland's side.**
- Each glassed layer:
  - cache hit: clear plus one full-layer-box composite;
  - miss: blit (+ up to 4 stretch blits) and 2×N blur draws, N = 2 for pomme-based styles, so 4.
- Each glassed window: 1 draw on a hit; on a miss, blit + 4 blur draws + draw, plus an own-content blend or frost copy if those were enabled.
- Every window, glassed or not: fingerprint hash, tag lookups (4 string allocations), duplicate check.
- Every frame: the geometry scan; up to 39 preset lookups per glass draw.

**Configuration and shaders.**
- 143 config keys: 38 overridable × 3 (global, dark, light) = 114, plus 29 others. Oblio sets 4 of them.
- 5 built-in presets; Oblio uses 1 (`pomme`, as the base).
- Shader programs: up to 21 (1 default glass + up to 15 variants + blur + 4 contour). Oblio needs 2.
- Shader lines behind unused feature switches: lens edge 101, focus light 32, frost 14, contour 73 (plus the ~150-line contour shaders).
- 2026-12-04: Phase 1 done (all tasks, six lanes in worktrees, merged into main). Incidents: the laptop ran out of
  memory once (the lint gate started one g++ per CPU in several lanes at once; fixed in 698b28b; lanes now run two at a
  time) and the usage limit stopped the lanes twice; nothing was lost. Synced to the laptop: configerrors empty,
  screenshot clean, glass "version check: match", settings.lua without stale blur rules, a live minimize/restore with
  the epoch channel. Greeter needs the user's sudo install. Notes for later phases: 1F.1 contains render errors with
  try/catch (Phase 4 replaces it); setup still restarts the shell every run, the manifest isn't atomic, stale greeter
  files aren't removed (2.8); Quickshell logs a command that fails to start, passphrase included (3.2).
- 2026-12-04: Phase 2 tasks 2.1 (docs/CONVENTIONS.md), 2.2 (settings.lua is data, `return { version = 1, ... }`, applied
  by lib/apply.lua; Hypr.qml the one Lua encoder + socket requests; HyprConfig owns settings.lua; Settings is a store)
  and 2.8 (setup in steps, build_component, idempotent, kept source + --rebuild, signed desktop releases) done and
  synced: configerrors empty, options unchanged, second setup run a no-op. Open: ST-m5 glass-shapes half (no og "clear
  all"); before the shell first writes settings.lua (fresh install) Hyprland runs its built-in defaults (setup could
  write a first one); `--update` limited to the 5 newest signed versions; no freshness check on latest.asc.
- 2026-12-04: 2.6 and 2.9 done (Paths, Format, Demand, Draft, Picker, ConfirmAction, Notifications.post/setDnd, Audio,
  Media, Session, Bt, DockApps, Apps.launch/key, Battery/Network enums, new controls), merged and synced (configerrors
  empty, log clean, screenshot fine). Lint baseline lowered to 361 qmllint (from 472). Hand-offs in 2.6b.
- 2026-12-04 late: 2.3, 2.4, 2.6b, 2.7 done, merged, synced: settings.json migrated to version 2 (focusMode clickScroll,
  follow_mouse still 2), windows.lua split into windows/*.lua + lib/, channel "oblio1 EPOCH SEQ VERB" live (minimize/
  restore through oblio.call checked live), menu keys are global shortcuts, display try/keep/revert in Lua, env.lua
  without processes (5.7 -> 0.2 ms per load), binds one table (SUPER+X and SUPER+ALT+Space removed as duplicates).
  Left in Phase 2: 2.5 (folder split + typing sweep) and 2.10.
- 2026-12-08: 2.10 done (binds use the chosen terminal/file manager via settings.lua `apps`, focusMode/lockWallpaper read
  directly and the compatibility keys removed, Windows page focus is one 3-way choice, Fonts service, popup width
  tokens, Styles default from the schema). docs/RESTRUCTURE.md added: how the restructure is run (lanes, worktrees,
  saving, resuming, syncing, next phases).
- 2026-12-08: 2.5 done (surfaces/ split from controls/, settings/kit + bar/styles/edges editors, generic DraftBanner,
  explicit start order in shell.qml; Bound, typed functions, required inputs and real types across services, controls,
  surfaces and views). qmllint 472 -> 94 over Phase 2 (5 left in the shell, 89 in the greeter). Bugs found on the way
  and fixed: desktop paste / copy-into-folder silently broken since 63cd158 (an id shadowing a property), DockMenu rows
  on a closed window, a desktop right-click payload with an empty typed list. PHASE 2 DONE, synced and verified
  (configerrors empty, log clean, live minimize/restore, second setup run a no-op). Next: Phase 3 (docs/RESTRUCTURE.md 7).
- 2026-12-08: Phase 3 started. Measured before (docs/MEASUREMENTS.md "Before Phase 3"): file change -> icon ~310 ms,
  26 full listings + 111 children per 30 s download, 300 ms desktop stall at start with 302 items (3.1); network poll
  30-72 processes a minute, the shell's only steady children (3.2); notifications save/load under 1 ms (3.3 only for
  robustness); backlight read 11 ms a minute (3.4, small); a style opacity preview costs 9.7 ms of JS, so a fast drag
  drops to 41-50 fps now that rules follow it (3.5: profile first); glass on/off no difference (3.7 not for speed);
  the wallpaper page keeps +72 MiB after closing with 200 pictures (3.8 ImageFolderModel or a GridView in QML).
- 2026-12-08: 3.0 done (desktop/core: CMake module Oblio.Core, one shared library; first class UserInfo replaces
  User.qml's getent; tests + ASan/UBSan via tools/core-check; setup builds core with CMake (build_in), stops before
  installing anything when it fails (D3), restarts the shell after a new core; the shell starts as `env
  QML_IMPORT_PATH=... qs -p ...` (oblio.qs); autostart says on screen when core is missing; lint gate runs clang-tidy,
  clazy, shellcheck; CI builds and tests core before packing). Before it: the user's pacman -Syu left glass unloaded
  (refused old build, setup never loaded the new one): fixed. Synced: core built in about 4 s, shell restarted with the
  import path, Settings sidebar name from UserInfo, glass loaded, second setup run a no-op. Notes for later: pipefail
  `grep -q` races in oblio-update:19, oblio-install:292/507/637, oblio-repos:17 (base/packages: updpkgsums); glass
  clazy findings (8 non-POD globals, 2 C-linkage functions returning C++ types) for 4.4; qmllint baseline 94 -> 170
  only because Quickshell 0.3.2 was built against Qt 6.12.0 and the system has 6.12.1 (Quickshell.Hyprland doesn't
  resolve in qmllint; qs warns at start): lower it again once Quickshell is rebuilt.
- 2026-12-08: Quickshell guard (lane QS, not in the original plan; the user asked): oblio-quickshell check/rebuild/
  restart in oblio-settings, oblio-update rebuilds Quickshell after pacman when it no longer matches Qt, a pacman hook
  warns after a plain -Syu. A rebuilt quickshell 0.3.2-1.1 for Qt 6.12.1 was made for the laptop (322 s build).
- 2026-12-08: 3.1 done (lane 3A, merged f3c3581, synced): the desktop runs on oblio-core (DesktopFolder, FileOps,
  Launch, FileClipboard, UserDirs); Desktop.qml 1115 -> 874 lines (layout/selection/carry stay QML until 5.6). Nested:
  new file -> icon 305-327 ms -> 40-59 ms; a 30 s download 26 re-listings + 111 children -> 0 + 0, main thread 1.25 s
  -> 0.45 s; startup icons drawn 880 -> 450 ms, the 300 ms stall (Q-5) gone; +25 MiB RSS, +7 threads. Live: shell with
  no child processes, a new Desktop file appeared, second setup run a no-op. Follow-ups: GLib can't open terminal apps
  (micro for .txt) without a known terminal: make Launch use the Settings terminal (Phase 5.6 or a small task);
  Paths.desktop() unused; 5.6: delegates from model roles (each change still ~8.5 ms of JS: every icon re-reads info).
- 2026-12-08: 3.2 done (lane 3B, effort high, merged, synced): network on oblio-core Connectivity (QtDBus, iwd agent,
  NetworkModel); findings IO-C1 final, BAR-C2, IO-M1, IO-M16, IO-M17 (network), IO-m9, IO-m10 (online part), IO-m11,
  BAR-M3 (network). Nested: children 8/20 per 30 s (closed/open) -> 0/0, main thread 15.6/31.6 -> 8.7/8.0 ms, +9 MiB.
  All actions tested only on a mock iwd (private bus); real bus read-only (same list as the old shell). CI runs the
  network tests with their mock. Live: no child processes, popup lists the real networks, second setup run a no-op.
  NOT TESTED on the real iwd: wrong-password detection, signal agent after Wi-Fi off/on (the user's first real
  connect is the test). Left: more than one Wi-Fi device (IO-m10 rest), hidden-network UI, enterprise networks.
- 2026-12-09: 3.5 and 3.8 done IN QML (lane 3D), no C++ needed; the user agreed (2026-12-08) to drop 3.6, 3.7 and
  FontList ([-] = dropped: no measured cost), UserInfo came with 3.0, the Hyprland request client already exists
  (Hypr.request). 3.5: the settings.lua text was a binding rebuilt 4x per style preview (8.6 of 9.4 ms): now built only
  when written; a style preview 9.4 -> 0.4-0.9 ms, fast drag 28-47 fps with 10-20 slow frames -> 62 fps, 0 slow, qs
  38 % -> 10 %; files written byte-identical. 3.8: wallpaper gallery a GridView over Wallpaper.qml's folder model (only
  while shown), +132 MiB open / +80 kept -> +33 / +17-24. Synced: log clean, settings.lua and settings.json unchanged,
  Wallpaper page drawn, second setup run a no-op. ST-M2 / SET-8 "final" (a typed C++ store) stay open only if wanted
  for structure. Risk: the gallery finds its Flickable by walking up parents (Phase 5 settings refactor: pass it in).
- 2026-12-09: 3.3 and 3.4 done (lane 3C, merged 2ca6a71, synced). 3.3: only the store moved (NotificationStore; no
  model: the history is 100 entries, a model would gain nothing measurable): QSaveFile, 100 ms write delay, version,
  broken file -> .bak-DATE, reload handover; burst of 20: 20 -> 2 file writes, main thread 193-220 -> 132-148 ms. 3.4:
  Backlight (sysfs type, udev, logind SetBrightness, curve in one place), brightness keys = global shortcuts, no
  brightnessctl; idle with the widget 16-17.5 -> 2.2-2.4 ms main thread a minute, wakeups 7-8/s -> 0.7-0.8/s. Live:
  shell without children, log clean, a real brightness key went through Hyprland -> shell -> logind -> screen and the
  bar followed (udev), value restored exactly, second setup run a no-op. Findings IO-C2/C3 final, IO-M7 (no model by
  decision), IO-M2, IO-M3, IO-M14, IO-m12, IO-m13. Risk: a SIGTERMed shell can lose the last 100 ms of history.
  PHASE 3 tasks all done or dropped (3.6, 3.7). Each lane measured its "After" in MEASUREMENTS.md; the full re-measure
  of every scenario is Phase 6. CI core job fixed 704f1cf (failed since 3.1): passes once pushed (to check).
- 2026-12-09: PHASE 3 CLOSED. Pushed; CI green (Desktop run on a516bea: core job builds + 8 test programs, signed
  desktop release a516bea published; Packages green). Laptop = repo = GitHub (audit.sh: only a stale local pacman db
  for [oblio] and the user's untracked PRACTICES-A.md). Phase 3 in short: the shell runs with NO helper processes at
  idle (desktop files, network, brightness native in oblio-core); slider 60 fps; wallpaper page -100 MiB. Next:
  Phase 4 (slim oblio-glass), one lane alone.
- 2026-12-09: SUPER+X restored (togglesplit, next to SUPER+J): Phase 2 had removed it as a duplicate (fad485d).
- 2026-12-09: PHASE 4 done (lane 4A, merged, synced): tasks 4.1-4.6. desktop/glass 13,354 -> 4,797 lines (243 of them
  tests); new Lua API with the shell changed in the same commit (70b19d6). Found on the way: 4.4's `make test` caught a
  shape outside its layer drawing a 2 px strip; layer glass over a window's glass could be up to 9/255 stale (main had
  it too). Window glass does not need the shadow pass. Measured (MEASUREMENTS "After Phase 4"): GPU -27 % scrolling
  Settings, -23 % or more with a window moving over glass; Hyprland's CPU the same (still about
  1.6x that of its own blur, cause not measured); Hyprland's memory +1 to +1.7 MB (cause not looked into). Accepted by the user: up to 1/255 rounding from 4.3.
  Live: swapped in without a re-login (Hyprland's PID unchanged), bar and dock glass within 1/255 of the pre-sync
  screenshot, style values in settings.lua equal, Settings drawn with glass, settings.json unchanged, log clean,
  second setup run a no-op. NOT TESTED: HDR, scaled or rotated screens, X11 windows. Left (small): a full-screen overlay
  that animates makes every glass layer on that monitor resample each frame (only those above the commit need it).
  CI: new job `glass` (make test; a compile against Arch's Hyprland that may fail without failing the job). Next: Phase 5.
- 2026-12-09 (evening): **Glass flicker fixed** (reported by the user after the Phase 4 sync). 4.x had made a layer's sample
  box follow its glass: a card that moved got an odd, then an even sample width, so the half-resolution blur shifted every
  frame. Now sampled over a 32 px grid on the layer (`sampleGridBox`, Shapes.hpp), and new shapes damage what is sampled.
  Nested, 165 Hz, passive frame capture: sliding card 33 unsteady frames -> 0 (before Phase 4: 0); real toasts 160 strong
  reversals -> 30 (before: 19); still cards within 1/255 of before Phase 4; a window moving behind a still card = as before
  Phase 4. Dock previews: between the two, mostly the windows' own motion. Lesson: compare MOVING glass, frame by frame,
  not only still pictures (.local-dev/phase4/flicker/: cap, flip, ab, go3-go7.sh).
- 2026-12-09 (evening): **PHASE 4 CLOSED for good.** The user confirmed the flicker fix by eye and pushed; CI green, signed
  release 50b4d5a. Checkup: laptop = repo = GitHub (audit.sh: only the stale local [oblio] db and the user's untracked
  PRACTICES-A.md), setup a no-op, no crashes, the shell without child processes. Phase 5 checked against the code and
  split into waves (RESTRUCTURE.md section 7). Next: Phase 5, wave 1.
- 2026-12-10: **PHASE 5, WAVE 1 done** (5.1 lane 5A, 5.3 + 5.4 lane 5B; merged 029fb7b, synced). Compared with the base:
  169 bar/dock stills and 44 popups within 2/255 (base against itself: 1/255); bar motion in 13 scenes and toast motion frame
  by frame: the same. Both lanes together in one nested session: 10 reloads, no leak, no new warnings. Live: shell log clean,
  a card counted down and folded, settings.json unchanged, second setup run a no-op. Seen on the way: a smart panel
  that didn't notice windows already there, and typed lists of own types breaking on reload (both 5A's own, fixed).
  Differences kept: a popup closes with its removed widget; over-long Bluetooth/volume lists scroll; the toast line moves
  63 times a second instead of 165; cards stay on their screen; a second wallpaper change waits for the fade.
  Measured (3 cards counting down, plugged in): qs 7.0-7.7 -> 5.6-6.9 %, Hyprland 5.4-5.6 -> 3.4-4.2 %; items in the
  bar's window 295 -> 175. Bar length changes and reload memory: no difference.
  Not tested: a real second monitor in use, tray app menus, network rows.
  Open bugs, all from before Phase 5 (for the user to decide): a shell notice's card (battery, desktop errors) vanishes when
  an app's notification comes or goes (onValuesChanged drops every key not in `live`); a card its app closes stays up
  (`tracked` is probably still true then); an app icon that isn't found leaves a 16 px gap; a body cut after 5 lines shows
  no "…"; the last 8 px jump when a folded card goes; unplugging a card's screen hides it until the next batch.
