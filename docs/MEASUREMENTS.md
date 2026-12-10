# Oblio desktop measurements

Baseline numbers for the restructure (docs/AUDIT.md task 0.2, also oblio-core step 0). Every later change made for
performance is measured again with the same scenario and compared with the numbers here. Since Phase 0: "Before
Phase 3" and each task's "After 3.x" section; Phase 4 adds "Before/After Phase 4" (glass); Phase 6 re-measures all.

## Machine and method

- Laptop: Ryzen 7 5800H (8 cores, 16 threads), about 5.6 GiB usable RAM plus 5.6 GiB zram swap, screen eDP-1
  1920x1080 at 165 Hz, scale 1. On battery, CPU governor `performance`.
- Software: kernel 7.3.5-2-cachyos, Hyprland 0.57.2, Quickshell 0.3.2, Qt 6.12.0. Shell style Default = glass
  (oblio-glass loaded).
- Scripts: `.local-dev/measure/` (local, not in the repo), read-only, everything from `/proc`:
  - `snap.sh [-i SEC] PID...`: CPU % over the interval (100 % = one core), RSS, PSS (`smaps_rollup`), swap, open
    file descriptors, threads, context switches per second summed over all threads (voluntary + involuntary; the
    stand-in for wakeups).
  - `spawns.sh [-v] PID SECONDS`: child processes started by PID, by command. `/proc` is polled every 5 ms; a child
    counts as PID's when its parent chain leads to PID, or when it carries PID's own `HL_INITIAL_WORKSPACE_TOKEN`
    (Hyprland gives each app it starts its own token; children detached with a double fork keep it). A child that
    lives less than one poll can be missed, so the system-wide fork count (`/proc/stat` "processes", which also
    counts threads) is printed as a ceiling.
  - `baseline.sh [-m MIN]`: the idle scenario against the running shell (`qs -p ~/.config/oblio-shell`, found by its
    exact command line) and its parent Hyprland: one sample per minute plus the spawn watch the whole time.
- Not available on this machine (nothing installed for this): strace, bpftrace, perf, pidstat, ltrace, smem,
  valgrind, heaptrack, hyperfine. Frame times come from the nested runs (scenarios 2-12).

## Scenarios

### 1. Idle, 10 minutes, the user's bar

2026-12-03 22:20-22:30, `baseline.sh -m 10`. The running session, nothing touched. Two windows open (terminals),
the shell up for 3.5 hours. The bar is the user's (three islands: settings | brightness, volume, clock, workspaces,
media, notifications, network, bluetooth, battery | power), dock at the bottom, Default style = glass. The user
could have been at the machine; a second test session (nested Hyprland) was open but idle.

| Per-minute samples (min / mean / max) | qs | Hyprland |
|---|---|---|
| CPU (% of one core) | 0.08 / 0.14 / 0.30 | 0.02 / 0.23 / 0.67 |
| RSS (MiB) | 65.6 / 69.8 / 72.6 | 55.6 / 56.0 / 56.0 |
| PSS (MiB) | 43.4 / 60.5 / 64.8 | 36.0 / 47.3 / 48.6 |
| Swapped out (zram, MiB) | 225.4 / 225.8 / 227.8 | 77.9 / 77.9 / 77.9 |
| Open fds | 76 (flat) | 166-172 |
| Threads | 70 (flat) | 25 (flat) |
| Context switches /s, all threads | 8.9 / 15.1 / 39.4 | 3.9 / 17.3 / 45.6 |

- qs context switches by thread (mean /s): main thread 6.0, a QThread 4.3, Wayland event thread 2.4, thread pool 1.5,
  render thread 0.3. After the first 4 minutes (screen quiet) qs settled at about 9-10 /s and Hyprland at about 4 /s.
- Most of the shell's memory is in swap: about 226 MiB swapped against about 70 MiB resident, so RSS alone
  understates its size (about 295 MiB in all). Hyprland: about 78 MiB swapped, 56 MiB resident.
- Child processes started by qs: 160 in 600 s seen (16 per minute): `busctl` 79, `networkctl` 59, 21 that exited
  before their command line could be read, all on the 6-second network timer (they start at x.62 s every 6 s). The
  code runs 3 commands every 6 s (30 per minute: networkctl, busctl GetManagedObjects, and busctl GetOrderedNetworks
  whenever a Wi-Fi station exists; see scenario 2), so about half were too short-lived for the 5 ms poll.
  One `wl-copy` was the parallel test's, not the shell's. Hyprland started none. System-wide forks and clones:
  1,788 in the 10 minutes.
- An earlier 10-minute run (22:09, while the parallel test was busy: load average 9.9) gave qs 0.22 % CPU mean,
  0.42 % max, 24 context switches /s mean; its child count is not used (it counted processes of a terminal the
  dock had started).
- The measuring script itself used about 13 % of one core (it lists `/proc` about 165 times a second).

### Nested session: how scenarios 2-12 were measured

2026-12-03, 22:34-22:55. All in one **nested session**: a second Hyprland running as a window inside the user's
session (`.local-dev/desktop-spike/session.sh`, its own HOME, private D-Bus, one headless output `SPIKE` 1600x900 at
60 Hz, Hyprland animations off, no oblio-glass, Default style = blur, default bar), with a copy of the shell
(`/tmp/oblio-testshell`) and of windows.lua. Nested numbers are **relative, not absolute**: the nested qs renders
into a headless output through the host compositor, has no swap pressure (its RSS includes what the host shell
keeps in zram) and runs a default configuration. Compare them with each other and with later nested runs, not with
scenario 1.

- The copy carries log probes only (`.local-dev/phase0-lab/`: `probes.py`, `frames.py`, `dkprobe.py`, `wpprobe.py`):
  every shell window logs a line with a millisecond timestamp on each `frameSwapped`; `fstats.py` turns them into
  frame intervals. "Slow frames" = intervals above 25 ms (1.5x the 16.7 ms refresh). Qt redraws only when something
  changes, so pauses with nothing moving are not frames; where a run has such pauses (between key presses, a held
  pointer), intervals over 100 ms are left out and said so.
- `netsafe.py` makes the copy's network actions (connect, disconnect, forget, power, scan) log instead of run: the
  nested shell reads the real `iwd`/`networkd` over the system bus, and nothing may act on them.
- CPU, RSS, PSS, threads, fds, context switches: `measure.py snap` (100 % = one core). Children: `measure.py spawns`
  (5 ms `/proc` poll; it costs about 13 % of a core itself and was never running during a frame-time window, except
  in scenario 3 where frames don't matter). Short-lived children are missed: the code's own rate is given next to it.
- `QSG_RENDER_TIMING=1` was tried (scenario 7): render and sync took 0 ms per frame at millisecond resolution, all
  frame time was the swap/vsync wait, and the logging itself added about 1.7 % of a core. All other runs had it off.
- Input: a virtual pointer with moves every 8 ms (`phase0-lab/fastdrag`, 125 Hz like a real mouse) and the virtual
  keyboard, both on the nested display only.

### 2. Network popup open

Method: `net2.sh`. 30 s with the popup closed (the bar's network widget only), then the popup opened by a click on
the bar icon and 30 s open; closed again with `qs ipc call menus close` (no row touched). The copy's scan on open was
blocked (the real shell runs one `iwctl station DEV scan` per open).

| | Closed | Open |
|---|---|---|
| Poll timer | every 6 s | every 2.5 s |
| Commands per tick (from the code) | 3: `busctl` GetManagedObjects, `networkctl list`, then `busctl` GetOrderedNetworks | same 3 |
| Commands per minute (code) | 30 | 72 (+1 `iwctl` scan per open) |
| Children seen in 30 s (5 ms poll) | 11 | 17 |
| System-wide forks + clones in 30 s | 32 | 74 |
| qs CPU (% of one core, 30 s mean) | 0.10 | 0.20 |
| qs RSS (MiB) | 452 | 460 |

- GetOrderedNetworks also runs every tick while the popup is closed (as soon as a Wi-Fi station exists), so the
  closed rate is 3 commands per 6 s, not 2. About half of the children live less than one 5 ms poll.

### 3. Desktop folder with 300 files and a download in progress

Method: `dl3.sh`. 300 items made at once on the nested Desktop (250 text files, 50 pictures, 25 folders: about 105
are on screen), then 15 s idle, then a file growing by 64 KB every 50 ms for 20 s (`big.download.part`, renamed to
`big.download` at the end), watched for 30 s.

| | Value |
|---|---|
| 300 items appear: full listings | 1, all 302 icons listed 363 ms after the burst started |
| qs RSS before / after the 300 icons | about 435 MiB / 497 MiB (+62 MiB) |
| qs CPU, 10 s around the burst | 4.5 % |
| qs CPU idle with 300 items | 0.40 % |
| Download, 30 s: full re-listings of the folder | **26** (each one a `sh` + `gio info` of all 302 items) |
| Download, 30 s: children seen | 86 (172 per minute): `sh` 41, `gio` 24, 9 unread, network 8, `mkdir`/`rm` 2 |
| Download, 30 s: system-wide forks + clones | 250 |
| Download, 30 s: qs CPU / nested Hyprland CPU | 5.3 % / 0.17 % (about 8 % during the 20 s of writing) |
| Desktop window frames during the download | 37 in 20 s (the icons barely redraw) |

- Every change event from `gio monitor` (about 1.3 per second while a file grows) re-lists the whole folder.
- Startup with the 302 items: bar, wallpaper and desktop drew their first frame at 450 ms, the listing arrived at
  733 ms, and the desktop then stalled 423 ms (no frame between 488 and 911 ms) while it built the icons.

### 4. Select all on the desktop

Method: `selall4.sh`, 302 items. A click on empty desktop (it takes the keys), then Ctrl+A; 4 runs. A probe in the
copy's `Desktop.selectAll()` logs its start and, via `Qt.callLater`, the end of that JS turn.

| | Value (4 runs) |
|---|---|
| `selectAll()` + the bindings it triggers (GUI thread busy) | 27-31 ms |
| Key handled to the first desktop frame | 50-55 ms (3 refresh intervals) |
| Frames | 2, 2-4 ms apart, none slow |
| qs CPU over the 2 s around it | 2.5-3.5 % |

### 5. StyleCard slider drag

Method: `slider5.sh`. Settings > Appearance, Default style's Opacity slider, a real pointer drag: press, 100 moves
8 ms apart (about 0.9 s), 200 ms still, release. Counts from probes in the copy; a style apply is one
`Hyprland.dispatch`.

| | Drag right (30 -> 93 %) | Drag left (93 -> 21 %) | Slow drag, 15 moves 60 ms apart |
|---|---|---|---|
| Frames while moving (mean / p95 / max interval) | 16.8 / 22 / 25 ms (about 61/s) | 16.7 / 22 / 27 ms | one frame per move |
| Slow frames while moving | 0 | 2 (26-27 ms) | n/a |
| qs CPU / nested Hyprland CPU (2.5 s window) | 24.8 % / 4.4 % | 24.4 % / 4.4 % | 8.8 % / 3.6 % |
| Settings value changes (save timer restarts) | 63 | 69 | 15 |
| settings.json writes | 1 (400 ms after release) | 1 | 1 |
| Style applies = Hyprland dispatches | **1**, 950 ms after the press (after the last move) | 1 | **15** (one per move) |
| Saved value = shown value after release | yes (93 / 93 %) | yes (21 / 21 %) | yes (63) |

- ST-M9 / SET-2 with a real drag: NOT REPRODUCED. Every save wrote the value the slider showed.
- The style apply timer is restarted by every change (40 ms debounce), so a fast drag (moves under 40 ms apart)
  updates Hyprland's rules only once, after the pointer stops; shell surfaces follow live. Each save is followed by
  `fileChanged` and a reload of the file the shell just wrote.

### 6. Settings open and scroll

Method: `set6.sh` and `scroll6.sh`, right after a fresh start of the nested shell. Opened by `qs ipc call settings
open` (the ipc call itself returns in 37 ms); first frame from the probe. Scroll: 20 wheel notches 0.1-0.15 s apart
over the Appearance page.

| | First open | Second open |
|---|---|---|
| ipc call -> first Settings frame | 74 ms | 61 ms |
| Open animation | 16 frames, mean 15.7 ms, max 17 ms, none slow | same, max 19 ms |
| qs RSS before -> open -> closed | 414.1 -> 447.6 -> 435.7 MiB | 435.7 -> 450.7 -> 438.2 MiB |
| qs PSS before -> open -> closed | 321.0 -> 348.7 -> 340.9 MiB | 340.9 -> 353.0 -> 344.6 MiB |
| Threads open / closed | 73 / 66 | 73 / 66 |

| Scroll, 20 notches in 2.9 s | Value |
|---|---|
| Frames | 185 in 3.07 s (60/s: the scroll animation runs between notches) |
| Interval mean / p95 / max | 16.7 / 19 / 27 ms |
| Slow frames | 2 |
| qs CPU / nested Hyprland CPU | 14.7 % / 5.5 % |

- SET-16: the first open costs about +34 MiB RSS, of which about 22 MiB stays after closing; later opens add about
  12-15 MiB while open and give it back. The Display page is already built at start (it is the first page).

### 7. Three toasts counting down

Method: `toast7.sh`. The notification server on the private bus was checked first: `busctl --user status
org.freedesktop.Notifications` -> the nested qs. 3 x `notify-send -t 10000`, measured over 8 s of the countdown.

| | Idle (8 s, nothing on screen) | 3 toasts counting down (8 s) |
|---|---|---|
| qs CPU | 0.00 % | **14.0 %** |
| Nested Hyprland CPU | 0.00 % | **7.2 %** |
| qs context switches /s | 9.4 | 1,335 |
| Toast window frames | 0 | 484 in 8.05 s (60/s), mean 16.7 ms, p95 17, max 18, none slow |

- The countdown line redraws the toast layer at the full refresh rate for the whole timeout. With
  `QSG_RENDER_TIMING` on: render and sync 0 ms per frame, the whole interval is the swap wait; qs 15.7 % (the
  logging costs about 1.7 points).

### 8. Minimize and restore

Method: `minres8.sh`, an `alacritty` window (floating, 600x300) through the windows.lua copy
(`oblio.minimize` / `oblio.restore` by `hyprctl dispatch`); times from the dispatch to each channel message the shell
took (probe), genie frames from the probe. 4 pairs.

| | Minimize | Restore |
|---|---|---|
| First message (`leave` / `arrive`) | +5-6 ms | +8 ms |
| `go` (motion starts) | +62-92 ms | +77-79 ms (with `keys`) |
| `drop` (done) | +274-305 ms | +519-522 ms (includes the 250 ms hold) |
| Genie frames during the flight (go -> done) | about 60/s, max 19 ms, none slow | about 60/s, max 19 ms, none slow |
| Pauses outside the flight | 26-28 ms before `go`, about 51 ms after `drop` | about 51 ms waiting for `go`, about 51 ms at `drop` |
| qs / nested Hyprland CPU (3 s around one pair) | 6.7 % / 3.7 % | |

- The pauses are the picture waiting still for the next message, not dropped frames.

### 9. Dock previews with 2 and 8 tiles

Method: `prev9.sh`. N `alacritty` windows of one class (each running `sleep`, nothing changes in them), the pointer
held on the dock icon, measured over 6 s with the card open, then 6 s closed. Probes count capture re-attaches and
when a tile gets its picture.

| Tiles | qs CPU | Nested Hyprland CPU | Previews frames | Re-attaches at open |
|---|---|---|---|---|
| 2 | 14.0-15.5 % | 10.3-10.8 % | 60/s, max 18-26 ms | 2 |
| 3 | 15.2 % | 11.6 % | 60/s, max 19 ms | n/a |
| 4 | 14.8 % | 12.0 % | 60/s, max 25 ms | n/a |
| 5 | 15.0 % | 12.6 % | 60/s, max 25 ms | n/a |
| 6 | 14.0 % | 12.8 % | 60/s, max 20 ms | 5 |
| 8 | 14.7 % | 13.5 % | 60/s (365 in 6.07 s), max 20 ms, none slow | 11 |
| Card closed | 0.00-0.17 % | 0.00 % | 0 | |

- The card redraws at the full refresh rate even though no window changes: every 33 ms capture is a new picture.
  qs stays about 15 % whatever the count; Hyprland's share grows with each tile (about +0.5 % per tile). qs gains
  about 7 threads while the card is open.
- DK-M2 CONFIRMED: at 8 tiles the card is wider than the 1600 px output: tile 7 is cut at the right edge and tile 8
  is off-screen (screenshot). By the formula the card overflows from 7 tiles at 1600 px.
- DK-M3 NOT REPRODUCED here: each tile re-attaches once (1-2 ticks) before its first picture, which arrives about
  25 ms later; a minimized window's tile got its picture the same way. A slow first frame (sleeping dGPU) can't be
  made in the nested session.
- A first 2-tile run read 3.0 % / 1.8 %: the card closed about 1 s into the 6 s window (frames stop there); not used.

### 10. Search typing

Method: `search10.sh`. `qs ipc call search open`, then 10 letters through the virtual keyboard about 0.25 s apart.
Intervals over 100 ms (waiting for the next key) left out. 2 runs.

| | Value |
|---|---|
| ipc call -> first Search frame | 46-51 ms |
| Open animation | 36 frames, mean 16.1 ms, max 17 ms, none slow |
| Typing 10 letters (2.5 s): frames | 69-70 (about 6-7 per key: the pill's spring) |
| Interval mean / p95 / max while typing | 16.5 / 18 / 18 ms (one run had one 29 ms frame) |
| qs CPU / nested Hyprland CPU | 8.0-8.7 % / 4.0-4.7 % |

### 11. 20 shell reloads

From the Phase 0.1 lab (same nested session type, 2026-12-03): 20 live reloads of the nested shell (an in-place edit
of the copy's `shell.qml`, 6 s apart), after each one:

| | Start | After 20 | Per reload |
|---|---|---|---|
| RSS | 449,744 kB | 470,400 kB | about +1 MB (noisy) |
| Open fds | 74 | 94 | +1 exactly: one more `quickshell/vfs/oblio/tooling.lock`, Quickshell's own |
| Threads | 69 | 69 | flat |
| Child processes | 2 | 2 | flat (the two `gio monitor`; old ones are stopped) |

### 12. One `hyprctl reload`

Method: `reload12.sh`, 5 reloads of the **nested** Hyprland (its small test config plus the windows.lua copy, not
Oblio's full config), with children watched for 4 s around each. `env.lua`'s `io.popen` cost isolated by timing a
dispatch of an empty Lua function against one that runs `dofile(env.lua)` (10 each).

| | Value |
|---|---|
| `hyprctl reload` call returns after | 76 ms the first time, then 8-11 ms |
| Children of Hyprland | 0 |
| Children of qs per reload | 2: `hyprctl -j plugin list` (Glass probe on `configreloaded`) and one more too short to read |
| qs CPU, 4 s window | 3.8 % the first time, then 0-0.5 % |
| Empty dispatch | 4.3-5.7 ms |
| `dofile(env.lua)` (3 `io.popen`: `systemd-detect-virt`, `cat`, `ls`/`grep`) | 80 ms the first time, then 12.1-14.8 ms |

- `env.lua` blocks the compositor for about 8 ms per config load (about 75 ms when the commands are cold), on the
  main thread, at every reload and at login.

### Shell startup

Method: `startup.sh`, 4 restarts of the nested qs (only it, by its exact command line), the start time taken in the
script that starts it; first frames from the probes; memory 10 s later. One note file on the Desktop.

| | Value (4 runs) |
|---|---|
| Process start -> first frame of wallpaper, bar and desktop | 431-443 ms (all in the same frame) |
| -> first dock frame | 439-447 ms |
| CPU time used in the first 10 s | 0.57-0.58 s |
| RSS / PSS 10 s after start | 415-420 / 322-327 MiB |
| Threads / fds | 70-71 / 68-69 |

- With 302 Desktop items: first frame at 450 ms, icons drawn at 911 ms (scenario 3).

### Wallpaper after a fade (DK-m16)

Method: `wpprobe.py` logs both Images 1 s after each fade; `QSG_RENDERER_DEBUG=render` for the wallpaper window.
Two generated 800x450 PNGs set one after the other through `qs ipc call settings set wallpaper`.

- DK-m16 CONFIRMED: after the fade both Images are visible, opacity 1, loaded, with the same source, and the
  renderer draws "Opaque: 2 nodes in 2 batches" on every later wallpaper frame (during the fade: 1 opaque + 1
  alpha). Both pictures stay as textures. With opaque pictures the depth test keeps the hidden one from costing
  much fill; the wallpaper layer only redraws when something on it changes.
- Side note (nested only, not checked on real outputs): the nested shell also kept a wallpaper window for the
  disabled `WAYLAND-1` output (1280x720).

## Before Phase 3 (2026-12-08, main 2a1cf73)

Fresh "before" numbers for Phase 3 (the shell's I/O into the C++ module, docs/AUDIT.md 3.0-3.8), on main after Phases
1-2 (folder split, typing sweep, channel v1, Settings store). Same machine, same scripts and the same nested
conditions as the baseline above, so the columns compare; where a scenario existed on 2026-12-03 its number is in the
column "baseline (2026-12-03)".

### Method (what changed since the baseline)

- Scripts: copies of `.local-dev/measure/` and `.local-dev/phase0-lab/` in `.local-dev/phase3/3M/` (local), with the
  probe anchors moved to the Phase 2 layout (`probes3m.py`, `frames.py`, `netsafe.py`).
- Nested session (`3M/session.sh`): the baseline's conditions: headless output `SPIKE` 1600x900 at 60 Hz, Hyprland
  animations off, no oblio-glass, a fresh HOME (default settings: default bar, Default style = blur), private D-Bus.
  Its Hyprland config is the baseline's small one plus the worktree's `lib.oblio`, `windowrules`, `windows/*`,
  `apply` and `display` (no `animations.lua`, so `oblio.motion` stays 1 like the baseline's windows.lua copy). New: a
  private `XDG_RUNTIME_DIR` (`/tmp/o3M`), so the channel `oblio-fx` and the qs sockets are the session's own. Test
  shell copy `/tmp/oblio-3M-shell`: apply-theme and Session stubbed, network actions blocked, probes added.
- New measure: **main-thread time** = CPU time of the qs main thread (`/proc/PID/task/PID/schedstat`, ns), over the
  window given. It is where all QML/JS runs; the render and image threads are not in it.
- Benches: some costs are too small for one probe (Date.now() has 1 ms steps), so a test IPC (`qs ipc call m3 ...`)
  repeats them N times on the main thread and the time is divided by N.
- Nested numbers are relative, as before: compare with the baseline's nested numbers, never with the live scenario 1.
- The qs in the nested session uses 410-480 MiB RSS against about 411-420 MiB on 2026-12-03 (same conditions).

### P1. Idle, 10 minutes, the user's bar (LIVE) — CONFIRMED

2026-12-08 13:26-13:36, `baseline.sh -m 10` against the running session (read-only, `/proc` only). Two terminals
open. The host qs had been restarted 9 minutes before (so nothing of it was in swap yet, unlike the baseline's 3.5
hours); the user may have been at the machine (Hyprland's busier minutes 1-2 and 8-10).

| Per-minute samples (min / mean / max) | qs | baseline qs | Hyprland | baseline Hyprland |
|---|---|---|---|---|
| CPU (% of one core) | 0.13 / 0.15 / 0.20 | 0.08 / 0.14 / 0.30 | 0.42 / 1.13 / 3.00 | 0.02 / 0.23 / 0.67 |
| RSS (MiB) | 502.7 / 503.2 / 503.6 | 65.6 / 69.8 / 72.6 | 59.3 (flat) | 55.6 / 56.0 / 56.0 |
| PSS (MiB) | 430.3 / 430.8 / 431.2 | 43.4 / 60.5 / 64.8 | 41.8 (flat) | 36.0 / 47.3 / 48.6 |
| Swapped out (zram, MiB) | 0 | 225.4 / 225.8 / 227.8 | 73.2 (flat) | 77.9 |
| Open fds | 76 (flat) | 76 (flat) | 171 (flat) | 166-172 |
| Threads | 72 (flat) | 70 (flat) | 26 (flat) | 25 (flat) |
| Context switches /s | 20.2 / 22.1 / 25.7 | 8.9 / 15.1 / 39.4 | 37.1 / 101.0 / 253.7 | 3.9 / 17.3 / 45.6 |

- Children of qs: **159 in 600 s (15.9 per minute)**: `busctl` 78, `networkctl` 58, 23 that exited before they could
  be read. Same as the baseline (160, 16 per minute) and all from the network timer (3 commands every 6 s = 30 per
  minute by the code; the 5 ms poll sees about half). **Brightness: 0 children** (the widget reads sysfs in-process;
  `brightnessctl` runs only on a change, none happened). Hyprland: 0 children. System-wide forks + clones: 1,250.
- qs context switches by thread (mean /s): main 8.7, a QThread 6.4, Wayland events 4.7, thread pool 1.7. About 7 /s
  more than the baseline in total; the 1 Hz brightness read accounts for about 6 /s of it (scenario PB).
- Memory: about 503 MiB resident and nothing swapped, against about 70 MiB resident + 226 MiB swapped (about 295 in
  all) on 2026-12-03 after 3.5 hours. The two can't be compared: a fresh qs has not been pushed to zram yet. Hyprland
  is about the same (59 resident + 73 swapped).
- The measuring script used 11.4 % of one core (169 polls /s).

### PS. Shell startup (nested) — CONFIRMED

`sS.sh`: 4 restarts of the nested qs only (by its exact command line), start time from the script that starts it.

| | Desktop: 1 note | baseline (1 note) | Desktop: 302 items | baseline (302) |
|---|---|---|---|---|
| Start -> first frame of wallpaper, bar, desktop | 408-411 ms (same frame) | 431-443 ms | 411-414 ms | 450 ms |
| -> first dock frame | 418-421 ms | 439-447 ms | 419-425 ms | n/a |
| Desktop listing arrives | about 530 ms | n/a | about 700 ms (reader starts at 523 ms) | 733 ms |
| Icons drawn (first desktop frame after the listing) | 537-541 ms | n/a | **874-892 ms** | 911 ms |
| Desktop stall (no frame) while the icons are built | 102-103 ms | n/a | **298-314 ms** (plus 136-140 ms earlier) | 423 ms |
| CPU time in the first 10 s (all threads) | 0.47-0.49 s | 0.57-0.58 s | 0.74-0.77 s | n/a |
| Main-thread time in the first 10 s | 242-247 ms | n/a | 448-466 ms | n/a |
| RSS / PSS 10 s after start (MiB) | 409-415 / 288-295 | 415-420 / 322-327 | 463-478 / 342-357 | n/a |
| Threads / fds | 68-69 / 67-68 | 70-71 / 68-69 | 69-72 / 68-71 | n/a |

- The `getent passwd` for the profile name (services/User.qml) starts at +339 ms and answers at +418 ms: in the
  middle of startup, but the process wait is off the main thread; its parse is one line.
- 302 Desktop items add about 210 ms of main-thread time and 0.27 s of CPU to startup, and the desktop window shows
  nothing new for about 300 ms while the icons are created (Q-5: 423 ms on 2026-12-03). The listing itself (gio info of
  302 files) takes about 180 ms in its own processes; its parse in JS 5-6 ms and the apply (the `info` assignment and
  the bindings it runs) 19-21 ms.

### P6. Settings open and scroll (nested) — CONFIRMED

`s6.sh` right after a fresh start, `s6scroll.sh` (20 notches over Appearance, 0.1 s apart).

| | First open | baseline | Second open | baseline |
|---|---|---|---|---|
| ipc call returns | 24 ms | 37 ms | 24 ms | n/a |
| ipc call -> first Settings frame | 54 ms | 74 ms | 45 ms | 61 ms |
| Open animation | 16 frames, mean 15.7, max 17 ms, none slow | 16 frames, max 17 ms | 16 frames, max 18 ms | max 19 ms |
| Main-thread time, 3 s from the call | 16.2 ms | n/a | 12.6 ms | n/a |
| qs RSS before -> open -> closed (MiB) | 411.5 -> 438.0 -> 422.8 | 414.1 -> 447.6 -> 435.7 | 422.8 -> 443.4 -> 428.8 | 435.7 -> 450.7 -> 438.2 |
| qs PSS before -> open -> closed (MiB) | 290.7 -> 310.6 -> 300.4 | 321.0 -> 348.7 -> 340.9 | 300.4 -> 316.0 -> 306.4 | 340.9 -> 353.0 -> 344.6 |
| Threads open / closed | 75 / 68 | 73 / 66 | 75 / 68 | 73 / 66 |

| Scroll, 20 notches in 2.7 s | Value | baseline |
|---|---|---|
| Frames | 176 in 2.92 s (60/s) | 185 in 3.07 s |
| Interval mean / p95 / max | 16.7 / 18 / 21 ms | 16.7 / 19 / 27 ms |
| Slow frames | 0 | 2 |
| qs CPU / nested Hyprland CPU | 6.7 % / 3.2 % | 14.7 % / 5.5 % |

- SET-16 now: the first open costs +26.5 MiB RSS, +11 MiB stays after closing (was +34 / +22); later opens add
  about 15-20 MiB while open and give most back.

### P5. StyleCard opacity slider fast drag (nested) — CONFIRMED, slower than the baseline

`s5.sh`: Settings > Appearance, Default style's Opacity slider, a real pointer drag: press, 100 moves 8 ms apart,
200 ms still, release. Probes count Settings.set calls (preview while dragged, a real one on release), saves of
settings.json, style applies (`HyprConfig.applyStyles`, one `Hypr.checked` dispatch each) and settings.lua writes.
The slow drag (15 moves 60 ms apart) did not run (a script error; not repeated).

| | Drag right (30 -> 97 %) | Drag left (97 -> 18 %) | baseline right / left |
|---|---|---|---|
| Frames while moving | 56 in 1.12 s (50/s) | 45 in 1.10 s (41/s) | about 61/s both |
| Interval mean / p95 / max | 20.4 / 31 / 107 ms | 24.9 / 37 / 189 ms | 16.8 / 22 / 25 and 16.7 / 22 / 27 ms |
| Slow frames (> 25 ms) while moving | **14** | **19** | 0 and 2 |
| qs CPU / nested Hyprland CPU (2.5 s window) | **38.4 %** / 2.8 % | **38.8 %** / 2.4 % | 24.8 % / 4.4 %, 24.4 % / 4.4 % |
| Main-thread time (drag + 1.5 s) | **832 ms** | **853 ms** | n/a |
| Settings changes | 58 previews + 1 real | 63 previews + 1 real | 63 / 69 (each a save-timer restart) |
| settings.json writes | 1, at release (4,391 bytes, write under 1 ms) | 1 | 1 / 1 |
| Style applies = Hyprland dispatches | **22** (first 115 ms after the press, then about every 50 ms) | **21** | **1** / 1 (after the pointer stopped) |
| settings.lua writes | 1 | 1 | n/a |
| Saved value = shown value | yes (97) | yes (18) | yes |

- Bench (`m3 styleBench`, Settings closed): one preview change of a style's opacity costs **9.7 ms** of main-thread
  JS (484-490 ms per 50), synchronously, before anything is drawn. A plain setting's preview (`gapsIn`) costs 2.4 ms
  (117-120 ms per 50). Building the settings.lua text (`Hypr.luaPretty` of settings + styles, 2.7 kB) costs 2.3 ms
  each time (113 ms per 50); it is a binding (`HyprConfig.text`), so it is rebuilt on every change, preview or not.
- 58-63 previews x 9.7 ms = about 560-610 ms of the 1.1 s drag spent in that one cascade: half of every frame's
  budget, so the slider frames drop to 41-50/s. On 2026-12-03 a style apply was debounced (restarted 40 ms timer: 1 apply per fast drag); since 1B.9
  (Q-4, on purpose: window rules follow the drag) `stylesTimer` starts only when not running (16 ms), so a drag sends
  about 20 dispatches to Hyprland. Live following is intended; the cost per preview is the problem.

### P3. 300 Desktop items and a growing download (nested) — CONFIRMED

`s3.sh`, same as `dl3.sh`: 300 items made at once (250 text files, 50 pictures, 25 folders), 15 s idle, then a file
growing by 64 KB every 50 ms for 20 s (`.part`, renamed at the end), watched for 30 s.

| | Value | baseline |
|---|---|---|
| 300 items appear: full listings | 1, all 302 in `info` 393 ms after the burst started | 1, 363 ms |
| qs RSS before / after the 300 icons (MiB) | 468 / 518 (+49) | 435 / 497 (+62) |
| qs CPU, 10 s around the burst | 3.1 % | 4.5 % |
| qs CPU idle with 300 items | 0.20 % | 0.40 % |
| Download, 30 s: full re-listings | **26** (29 `gio monitor` lines) | 26 |
| Download, 30 s: children seen | **111** (222 per minute): `xargs` 25, `gio` 23, `bash` 19, `sh` 15, `setpriv` 9, 12 unread, network 6, `mkdir`/`rm` 2 | 86 (172 per minute) |
| Download, 30 s: system-wide forks + clones | 331 | 250 |
| Download, 30 s: qs CPU / nested Hyprland CPU | 4.3 % / 0.1 % | 5.3 % / 0.17 % |
| Download, 30 s: qs main-thread time | **1,252 ms** (48 ms per listing) | n/a |
| Per listing, in JS: parse / apply | 9 ms / 21 ms (234 + 549 ms over the 26) | n/a |
| Desktop window frames during the download | 35 | 37 |

- Each listing is now a chain of about 4-5 processes (`setpriv` -> `bash` -> `setpriv` -> `xargs` -> `gio info`, since
  the Phase 2 reader runs every child under `--pdeathsig`), against 2 (`sh`, `gio`) on 2026-12-03: more children for
  the same 26 listings. Still one whole re-listing per change event.

### P3b. File change -> icon (nested, 302 items present) — CONFIRMED (new)

`s3b.sh`: one new file written on the Desktop, 10 runs 2.5 s apart; times from the write. Then one delete.

| Step (10 runs) | min / mean / max |
|---|---|
| `gio monitor` reports it | 0 / 0.8 / 1 ms |
| Listing starts (100 ms settle timer) | 101 / 102 / 103 ms |
| New `info` (listing of 303 files done + parsed: 9-10 ms) | 280 / 282 / 284 ms |
| Icon item created | 303 / 311 / 320 ms |
| **First desktop frame showing it** | **305 / 314 / 327 ms** |

- Delete: monitor +2 ms, listing +103 ms, `info` +285 ms, first frame (its fade starts) +326 ms.
- Of the about 310 ms: 100 ms is the settle timer, about 170 ms the `gio info` of all 303 files in child processes,
  about 30 ms JS (parse 9-10 ms, apply 17-23 ms) and the icon. An incremental reader (3.1: only the changed entry) would
  remove the 170 ms listing and most of the 30 ms; the settle timer is a choice.

### P4. Select all, 302 items (nested) — CONFIRMED

`s4.sh`: a click on empty desktop, then Ctrl+A; 4 runs.

| | Value (4 runs) | baseline |
|---|---|---|
| `selectAll()` + the bindings it triggers | 22-26 ms | 27-31 ms |
| selectAll start -> first desktop frame | 36-40 ms | 50-55 ms |
| Main-thread time, 2 s around it | 25-29 ms | n/a |
| Frames | 2, 2 ms apart, none slow | 2, 2-4 ms apart |
| qs CPU over the 2 s | 2.5 % | 2.5-3.5 % |

### After 3.1: Desktop files on oblio-core (nested, 2026-12-08, lane 3A) — CONFIRMED

Same nested conditions and scripts as P3, P3b, P4 and PS above (lane copies in `.local-dev/phase3/3A/`: `sA3.sh`,
`sA3b.sh`, `s4.sh`, `sS.sh`, probes moved to the new code by `probes3a.py`: `listed` = a whole listing, `sync` = the
JS that takes one batch of changes into `info`, measured to the end of the event-loop turn, bindings included).
The Desktop code measured above is the same at 2a1cf73 and at the lane's base 799086b.

| | Before (P3/P3b/P4/PS) | After 3.1 |
|---|---|---|
| File change -> first frame showing its icon (10 runs) | 305 / 314 / 327 ms | **40 / 49 / 59 ms** (in `info` at 17-18 ms) |
| Delete -> first frame (fade starts) | 326 ms | 56 ms |
| 300 items appear: all in `info` | 393 ms, 1 listing | 140 ms, 4 batches, 0 listings (JS 176 ms) |
| qs RSS before / after the 300 icons (MiB) | 468 / 518 | 462 / 525 |
| qs CPU, 10 s around the burst | 3.1 % | 5.4 % |
| qs CPU idle with 300 items | 0.20 % | 0.00 % |
| Download 30 s: whole re-listings | 26 | **0** (27 single-file changes) |
| Download 30 s: desktop child processes | 111 | **0** (7 seen: the network widget's `busctl`/`networkctl`) |
| Download 30 s: qs main-thread time | 1,252 ms (48 ms per listing) | **446 ms** (JS 8.5 ms per change) |
| Download 30 s: qs CPU | 4.3 % | 1.7 % |
| Startup, 302 items: listing in JS | about 700 ms | 219-248 ms (JS 28-29 ms) |
| Startup, 302 items: icons drawn | 874-892 ms | **433-463 ms** (in the desktop's first frame) |
| Startup: first frame of wallpaper/bar/desktop | 411-414 ms | 413-442 ms |
| Startup: desktop stall while icons are built | 298-314 ms (+136-140 earlier) | none (the 138-140 ms gap after the first frame remains) |
| Startup: main thread / CPU first 10 s | 448-466 ms / 0.74-0.77 s | 424-440 ms / 0.74-0.77 s |
| Select all (run 1; code unchanged) | 22-26 ms, frame +36-40 ms | 24 ms, frame +38 ms |
| 10 shell reloads, 302 items | fds 64, threads 64, 2 `gio` children (base, same session) | fds 66 flat, threads 71 flat, 0 children |
| qs RSS after a reload, 47 items | about 463 MiB (base, same session) | about 490 MiB |

- The change path is now: GFileMonitor event -> 16 ms coalescing -> that one file read on the worker thread ->
  queued to the GUI thread -> `sync` (1 new path: 16-27 ms of JS and bindings, a new file re-sorts and lays out all
  302) -> the icon. Most of what is left is every icon's bindings re-reading the shared `info` map;
  task 5.6 (delegates from model roles) removes that.
- The first version re-sorted all 301 paths and re-ran the layout on every change (19 ms per change in the
  download, 769 ms main thread); `paths` is now sorted again only when a file comes, goes, or changes name,
  kind or hidden (446 ms).
- RSS is about +25 MiB and threads +7 against the base in the same session: GIO's modules (gvfs, libproxy) load
  in-process, and the folder, file-ops and GLib pool threads, against two `gio monitor` children before.
- The burst's 5.4 % CPU (vs 3.1 %) is 300 single-file reads in the worker plus 4 batches of JS instead of one
  listing; it ends with the burst (idle 0.00 %).

### After 3.2: Network on oblio-core (nested, 2026-12-08, lane 3B) — CONFIRMED

P2's method (`s2.sh`, + context switches of all qs threads), both runs in the same nested session against the real
iwd/networkd, read only: before = the lane's base 3eb851f with netsafe (actions log instead of run), after = the lane
with `OBLIO_NETWORK_READONLY=1` (every action and scan refused in the core and logged, no agent registered). No row
touched. Release build of the core.

| | Closed, before | Closed, after | Open, before | Open, after |
|---|---|---|---|---|
| Children seen in 30 s | 8 (`busctl` 4, `networkctl` 4) | **0** | 20 | **0** |
| System-wide forks + clones in 30 s | 43 | 21 | 59 | 28 |
| qs main-thread time per 30 s | 15.6 ms | **8.7 ms** | 31.6 ms | **8.0 ms** |
| qs context switches per 30 s | 268 | 219 | 360 | 236 |
| qs CPU (30 s mean) | 0.10 % | 0.07 % | 0.17 % | 0.03 % |
| qs RSS (MiB) | 403 | 412 | 427 | 436 |
| Threads | 69 | 69 | 76 | 76 |

- Same networks, order, connection and strength in the popup (screenshots differ in 18 of 720,480 bytes: the
  cursor). The popup no longer polls at all: changes arrive as D-Bus signals.
- RSS +9 MiB: QtDBus and the module's objects (QtDBus already ran in-process for Quickshell's own services).
- 10 live reloads on the mock bus: fds 63 -> 64 at the first, 65 after the 10th; threads 69-70; 0 children; RSS +40
  MiB at the first (as P11), then about +0.4 MiB each; after every reload exactly 1 agent and 1 signal agent, on the
  new shell's connection.

### After 3.5: style slider, in QML (nested, 2026-12-09, lane 3D) — CONFIRMED

P5's method (`s5.sh`: Default style's Opacity slider, 100 moves 8 ms apart then 200 ms still; slow drag 15 moves 60
ms apart), both builds in the same nested session on fresh default settings (Default = blur 30 %); frame rates
leave out the 200 ms pause. New probes count
how often each binding runs per preview. Before = the lane's base 704f1cf.

Where the 9.7 ms per preview went (bench, Settings closed, 50 previews): `HyprConfig.text` (the settings.lua text,
`Hypr.luaPretty` 2.1 ms) was a binding over `settings`, `monitors` and `styles`, and `styles` is rebuilt once for
each of its four inputs (blur, layer rules, window rules, presets): **the text was built 4 times per preview**, about
8.6 ms. Everything else together was under 1 ms: Styles.list, uids and defaultParts once (the deep copy, normalize and
check 0.04 ms), Card.look 8x, GlassShape.style 26x, EdgePanel.look 2x (each under 0.03 ms); `Hypr.lua(styles)` per
live apply 0.36-0.49 ms. A plain setting (2.4 ms) was the same text, built once.

Change: the text is a function, built only when the file is about to be written (400 ms after the last change) and
when Hyprland's config reloads. Live rules still follow the drag, at most once a frame (Q-4).

| | Before | After |
|---|---|---|
| One style preview (bench, JS) | 9.3-9.5 ms (10.5 with Appearance open) | **0.43-0.9 ms** |
| One plain setting preview (`gapsIn`) | 2.3 ms | **0.02 ms** |
| Fast drag right: frames while moving (two runs) | 47/s and 28/s; 10 and 18 slow (> 25 ms) | **62/s** (mean 16.1 ms, max 22 ms), **0 slow** |
| Fast drag left (two runs) | 42/s and 34/s; 17 and 20 slow | **62/s** (mean 16.2 ms, max 21 ms), **0 slow** |
| qs CPU, 2.5 s window | 37.6 % | **10.4 %** |
| Main-thread time, drag + 1.5 s | 813-847 ms (13-21 ms per preview) | **143-173 ms** (about 2.1 ms per preview, frames and applies included) |
| Previews / saves / settings.lua writes | 61-62 / 1 / 1 | 69-76 / 1 / 1 |
| Style applies (Hyprland dispatches) | 19-22 | 33-37 (once a frame: more frames now) |
| Slow drag: main thread / applies | 255 ms / 17 | 86 ms / 17 |
| Glass material (no plugin in the nested session) | | 149 ms, 0 slow, 37 applies |
| Saved value = shown value | yes (100, 15) | yes (100, 15) |

- Same end state, byte for byte: a fixed sequence (Default glass 28 %, a second style with the bar, all apps and one
  app; 20 previews then a real value on each) leaves identical settings.json, settings.lua and last style dispatch in
  both builds. Appearance page screenshots at 0, 3, 8 and 16 wheel notches: identical (the bar clock aside).
- No C++ StyleModel/SettingsStore needed for speed: what is left per preview is under 1 ms of JS.

### After 3.8: Wallpaper page gallery, in QML (nested, 2026-12-09, lane 3D) — CONFIRMED

PF's case with a stricter "before": 200 pictures (1920x1080 JPEG, 18 MB), fresh qs, Settings first opened and closed
once on Input (its own cost is not the gallery's), then the Wallpaper page opened, scrolled 12 notches and closed,
twice (`sW.sh`). Change: the gallery is a GridView only as tall as the part of the page on screen, moved and scrolled
with the Settings page (tiles where a full grid puts them), delegates reused; thumbnails `cache: false` (decoded at the
same size as before); the folder model lives in Wallpaper.qml and exists only while the page's window is shown
(LazyLoader + hold/release), so its list, watch and thread go when Settings closes or the page changes.

| | Before | After |
|---|---|---|
| RSS before -> open -> closed (MiB) | 422 -> 555 (**+132**) -> 502 (**+80**) | 425 -> 458 (**+33**) -> 450 (**+24**) |
| Second open -> closed (MiB) | 557 -> 506 (+84; 521 ten seconds later) | 467 -> 443 (**+17**) |
| Same with an empty folder (control) | | +24 open, +5-8 closed |
| 10 open/scroll/close cycles, RSS closed | 512-523 MiB | 439-459 MiB (no growth) |
| First open: main / all threads over 5 s | 59 / **733 ms** | 24 / **129 ms** |
| First open: first frame | 79 ms | 56 ms |
| Scroll, 12 notches | 60/s, 0 slow, main 33-60 ms | 60/s, 0 slow, main 55-107 ms |
| Threads open -> closed | 77 -> 70 | 77 -> 69 |

- What stays after closing (+17-24 MiB against +5-8 with no pictures) is the allocator keeping freed decode buffers,
  not live objects: it does not grow over 10 cycles.
- Scrolling builds rows as they come (reused delegates, 3 rows ahead), so its main thread is a little higher; frames
  stay at 60/s.
- Screenshots identical to the base (bar clock aside): page at 0, 3 and 12 notches; a tile clicked, the lock screen's
  own picture switched on and a tile dragged onto it, a drag held over the Desktop slot (ghost mid-drag), the dropped
  result. Folder changed live (5 pictures, a missing folder: the empty text, back). 10 shell reloads with the page
  open: fds 64, threads 69, no children, RSS flat after the first.
- An ImageFolderModel in oblio-core is not needed for this: the gallery's cost was every tile existing and decoded at
  once, which a GridView fixes in QML.

### After 3.3/3.4: notification store and backlight on oblio-core (nested, 2026-12-09, lane 3C) — CONFIRMED

PN's and PB's method in one nested session (same HOME, Release core builds): before = the lane's base 704f1cf (its
brightness write stubbed to a log line), after = the lane. Notifications only on the nested bus (its
`org.freedesktop.Notifications` owner checked = the nested qs). The after shell read the real `amdgpu_bl1` (read only;
its writes went to a mock logind on a private bus, the real value stayed 18611 throughout).

| | Before | After |
|---|---|---|
| Fill 100 with DND on: main-thread time | 114-146 ms | **49-51 ms** |
| Burst of 20: main-thread time over 5 s | 193-220 ms | **132-148 ms** |
| Burst of 20: qs CPU (5 s) | 13.4-13.6 % | 8.6-8.8 % |
| Burst of 20: history file writes (inotify `moved_to`) | 20 | **2** |
| Idle 60 s with the brightness widget: main-thread time | 15.9-17.5 ms | **2.2-2.4 ms** |
| Idle 60 s: qs context switches (all threads) | 423-481 (7-8 /s) | **41-49 (0.7-0.8 /s)** |
| Fresh start, 12 s: RSS / threads / fds | 417-419 MiB / 69 / 63 | 419-420 MiB / 69 / 65 |

- Notifications: the writes leave the main thread and a burst is one or two writes (100 ms delay); the main-thread gain
  is larger than the 0.5 ms per save measured in PN because each save no longer stringifies 100 entries in JS. The
  bell's list stays a JS array: a model would only replace the ScriptModel diff while the popup is open (not worth it).
- Backlight: nothing polls; the value comes from udev events. fds +2 in the fake-folder run (a file watcher and the
  test bus); the real-folder run has the same fd count as before (64).
- Slider drag (fake folder + mock logind): one SetBrightness every 16 ms (6 calls in 81 ms), the last one the
  slider's end value; a held key: one call per repeat (40 ms), nothing sent at the ends.
- 10 live reloads, each right after a notification: RSS +50 MiB at the first (Q-1), then flat (500-510 MiB); fds 67 ->
  69 at the first, then flat; threads back to 70 after the pool's idle expiry; 0 children; every "reload i" entry in
  the file exactly once (the new shell's store makes the old one write first).

### P8. Minimize and restore, empty Desktop vs 302 items (nested) — CONFIRMED

`s8.sh`: an `alacritty` window (floating 600x300) through the worktree's windows Lua (`oblio.minimize` /
`oblio.restore`), times from the dispatch to each channel message the shell took; 4 pairs each.

| | Empty Desktop | 302 items | baseline (1 note) |
|---|---|---|---|
| Minimize: `leave` / `go` / `drop` | +5-6 / +43-54 / +240-266 ms | +5-6 / +42-46 / +254-258 ms | +5-6 / +62-92 / +274-305 ms |
| Restore: `arrive` / `go` (with `keys`) / `drop` | +6 / +74-75 / +516-518 ms | +6-7 / +73-84 / +516-517 ms | +8 / +77-79 / +519-522 ms |
| Genie frames in the flight | 62-67/s, max 18 ms between `go` and `drop` | same | about 60/s, max 19 ms |
| Pauses outside the flight | 29-30 ms before `go`, 50 ms at `drop` (minimize); 50 ms waiting for `go` and at `drop` (restore) | same | 26-28 / 51 ms |
| Main-thread time per pair | 41-50 ms | 46-57 ms | n/a |
| qs / nested Hyprland CPU (3 s around a pair) | 3.0-3.3 % / 2.0-2.3 % | 3.7-4.0 % / 1.7-2.3 % | 6.7 % / 3.7 % |
| Desktop window frames during a pair | 2-3 (no redraw of the icons) | 2-3 | n/a |

- OBLIO-CORE step 0 item 1, nested: 302 icons cost about +0.5 points of qs CPU and +5 ms main-thread per pair;
  timings and genie frames are the same. The desktop layer is not redrawn during the flight. In the nested session
  there is no glass and no blur pass over the desktop layer, so the GPU side of the question (blending/sampling under
  the window on the real screen) is NOT MEASURED here; live it needs the user's go-ahead (OBLIO-CORE step 0).

### PN. Notifications: history of 100 and a burst of 20 (nested) — CONFIRMED (new)

`sN.sh`. The private bus was checked first: `busctl --user status org.freedesktop.Notifications` -> the nested qs's
pid. Do Not Disturb on, 100 `notify-send` (summary + a 90-character body, 7 app names), then DND off and a burst of
20 (`-t 4000`).

| | Value |
|---|---|
| Fill 100 (DND, no cards): wall / main-thread time | 2.5 s / 73 ms (0.7 ms per notification) |
| `record()` per notification (its JS turn, incl. the save) | 0.5 ms mean, max 3 ms |
| One history save: `JSON.stringify` of 100 entries + `FileView.setText` | **0.4 ms** stringify (39 ms per 100), 0.5 ms with the write (10 ms per 20) |
| notifications.json size, 100 entries | 24,498 bytes |
| Load at startup: `JSON.parse` + the filter of 100 entries | **0.32 ms** (32 ms per 100) |
| Burst of 20: sent in | 153 ms |
| Burst of 20: main-thread time over 5 s | 166 ms (idle: 3.6 ms per 5 s) |
| Burst of 20: `record()` turns | 46 ms in all, max 9 ms |
| Burst of 20: qs CPU / nested Hyprland CPU (5 s) | 9.6 % / 3.4 % |
| Toast window frames (4.2 s) | 252, 60/s, max 18 ms, none slow |

- The history store costs well under a millisecond per save and per load at 100 entries. Of the burst's 166 ms of
  main-thread time, 46 ms are `record()` (store included); the rest is the toast cards (creation, countdown at 60/s).

### PB. Brightness poll (nested, reads the real `amdgpu_bl1`, no writes) — CONFIRMED (new)

The nested shell sees the laptop's backlight (sysfs is shared), so the bar widget's 1 Hz read runs as it does live.
Nothing was written (no scroll, no slider). A/B: the same copy with the poll timer switched off, each 60 s idle right
after a fresh start.

| 60 s idle | Poll on (1 Hz) | Poll off | Cost of the poll |
|---|---|---|---|
| qs main-thread time | 34.4-36.6 ms | 24.2 ms | about **11 ms per minute** (0.2 ms per read) |
| qs CPU | 0.08 % | 0.05 % | 0.03 points |
| qs context switches /s (whole process) | 9.1-10.3 | 2.9 | about **6 per second** |
| Children | 0 | 0 | 0 (the read is in-process; `brightnessctl` only on a change) |

- Live (P1): 0 brightness children in 10 minutes; the extra 6 context switches /s match the live qs's +7 /s since the
  baseline. Writes (scroll/slider: `brightnessctl` each, throttled to one per 60 ms) were NOT MEASURED: they would
  change the host's brightness.

### PF. Fonts, user name, wallpaper gallery (nested) — CONFIRMED (new)

`sF.sh` on a fresh qs: Settings > Appearance opened for the first time (`Fonts.load()`: two `fc-list`), then the
Wallpaper page with 200 pictures (1920x1080 JPEG, 18 MB) in `~/Pictures/Wallpapers` (FolderListModel + Repeater).

| | Value |
|---|---|
| Appearance first open: call -> first frame | 80 ms |
| Appearance first open: main-thread time over 3 s | 47 ms |
| `Fonts.load()` -> both lists in | 36 ms wall (two `fc-list`, 8-9 ms each by hand); JS 7 ms (159 families) + 1 ms (46 mono) |
| `getent passwd` at startup | +339 -> +418 ms after qs start, one-line parse |
| Wallpaper page, 200 pictures, first open: call -> first frame | 78 ms (then one 48 ms frame) |
| Wallpaper page first open: main-thread time over 5 s | 66 ms |
| Wallpaper page: qs RSS before -> open -> closed (MiB) | 429 -> **556** -> 501 (+127 open, **+72 kept**) |
| Wallpaper page second open: main / all threads over 6 s | 14 ms / 202 ms (the pictures decoded again) |
| Wallpaper page second open: RSS open -> closed (MiB) | 559 -> 512 |

- The gallery makes all 200 thumbnails at once (a Repeater in a Grid, every picture decoded at twice the tile width
  on the image threads), visible or not; about +127 MiB while open and +72 MiB that stays. An image folder model with
  only visible tiles (3.8 `ImageFolderModel`, or a GridView) is where that memory goes; the main thread is not the cost.

### P2. Network popup (nested; actions blocked) — CONFIRMED

`s2.sh`, as `net2.sh`: 30 s closed (bar widget only), then the popup opened by a click on the bar icon and 30 s open
(its one scan blocked, logged), closed with `qs ipc call menus close`. No row touched.

| | Closed | baseline | Open | baseline |
|---|---|---|---|---|
| Poll timer (code) | 6 s | 6 s | 2.5 s | 2.5 s |
| Commands per minute (code) | 30 | 30 | 72 (+1 scan per open) | 72 |
| Children seen in 30 s | 7 | 11 | 20 | 17 |
| System-wide forks + clones in 30 s | 32-42 | 32 | 54-63 | 74 |
| qs CPU (30 s mean) | 0.10 % | 0.10 % | 0.17 % | 0.20 % |
| qs main-thread time per 30 s | 18 ms | n/a | 36 ms | n/a |
| qs RSS (MiB) | 410.5 | 452 | 426.8 | 460 |

- Unchanged since the baseline: 3 processes per tick whether the popup is open or not. The cost is the process
  churn (forks, wakeups, 30-72 short processes a minute) more than CPU.

### P11. 20 shell reloads (nested) — CONFIRMED

`s11.sh`: 20 live reloads (an in-place edit of the copy's `shell.qml`, 6 s apart), after each one:

| | Start | After 20 | Per reload | baseline per reload |
|---|---|---|---|---|
| RSS | 433,328 kB | 478,624 kB | +40 MB at the first, then about +0.25 MB (noisy, 464-480 MB) | about +1 MB |
| Open fds | 71 | 71 | **flat** | +1 (Quickshell's `vfs/.../tooling.lock`) |
| Threads | 69 | 69 | flat | flat |
| Child processes | 2 (`gio` monitors) | 2 | flat | flat |

- The baseline's +1 fd per reload (Q-1) did not show here. One difference: the session has its own
  `XDG_RUNTIME_DIR`, so the shell's vfs folder is fresh; whether that is why is NOT TESTED.

### PG. Glass on vs off: what GlassShape costs the shell (nested) — CONFIRMED (new)

`sG.sh`, a second nested session with oblio-glass loaded (the host's build, `modules/glass.lua`); the Default style
switched between glass and blur, each on a fresh qs, twice each. Settings opened on Appearance, then 20 notches of
scroll (the panel's GlassShape checks its shape after every frame while glass is on).

| | Glass (2 runs) | Blur (2 runs) |
|---|---|---|
| Idle 10 s: qs main-thread time | 4.6-5.1 ms | 4.8-5.3 ms |
| Settings open: main-thread time over 3 s | 53.7-55.6 ms | 54.6-57.2 ms |
| Open animation | 16 frames, max 17 ms | 15-16 frames, max 20-21 ms |
| Scroll 20 notches: main-thread time | 64.7-74.6 ms | 67.9-70.7 ms |
| Scroll: frames | 175-176 in 2.9 s, max 22-23 ms, none slow | 174, max 19-22 ms, none slow |
| Scroll: qs CPU / nested Hyprland CPU | 5.8-6.5 % / 3.5-4.0 % | 5.8-6.0 % / 3.7-4.0 % |
| Settings close: main-thread time | 12.0-13.3 ms | 12.6-13.5 ms |

- No difference beyond run-to-run noise: the per-frame shape checks (a few `mapToItem` + one `JSON.stringify` per
  shape) don't show at this size. Startup children: the Glass probe and the Displays read now go over Hyprland's
  socket (`Hypr.request`): a `hyprctl reload` started **0** children of qs (2 on 2026-12-03).

### Not measured, and why

- 3.6 (ThemeExporter / GreeterSync): `apply-theme` writes the user's GTK themes, gsettings and the login screen's look in
  `/var/lib/oblio-greeter`; it is stubbed in every test copy. It runs only when the theme changes (not on a timer).
- Brightness writes (`brightnessctl` per scroll step / slider move): they would change the laptop's brightness.
- Minimize/restore on the real screen with glass and the desktop layer (the GPU side of OBLIO-CORE step 0 item 1):
  needs the user's go-ahead (a live window minimized, desktop icons on and off).
- The slow slider drag of P5 (a script error; the fast drags are the case that matters).

### What this says for Phase 3

Per task: the cost measured above that it would remove, and whether it looks worth doing on numbers alone (the
audit's correctness items are separate reasons and are not weighed here).

- **3.1 Files (DesktopFolder, Thumbnails, FileOps)** — worth doing; the biggest I/O cost. Today every change re-lists the
  whole folder: a file change takes 305-327 ms to show (about 170 ms of it the `gio info` of all 303 files, 30 ms of
  JS); a 20 s download makes 26 full listings, 111 child processes (4-5 per listing since the Phase 2 `setpriv` chain)
  and 1.25 s of main-thread time (48 ms per listing) in 30 s; startup with 302 items costs +210 ms main thread and a
  300 ms desktop stall. An incremental, threaded reader removes the listings, the children and most of the JS.
- **3.2 Network** — worth doing for the churn, not the CPU: 30 short processes a minute with the bar alone, 72 with the
  popup open (live: 15.9 per minute seen, the shell's only steady children), 0.10-0.17 % CPU, 18-36 ms main thread per
  30 s. Signals instead of polls remove all of them; the CPU gain is about 0.1 point.
- **3.3 Notifications store** — not worth it for speed: a save of 100 entries is 0.4-0.5 ms, the load 0.3 ms, the file
  24 KB. Only the robustness items (atomic write, versioning, corrupt file) speak for it.
- **3.4 Backlight** — small: the 1 Hz read costs about 11 ms of main thread a minute and about 6 wakeups a second, no
  processes. Events (uevent/POLLPRI, already shown to work) remove that; writes through logind remove one
  `brightnessctl` per step (not measured). Worth doing as a small lane, not for a visible gain.
- **3.5 SettingsStore / StyleModel** — the one clear performance problem in the shell's own code, made visible by the Q-4
  fix (rules now follow the drag): one style preview costs 9.7 ms of synchronous JS (a plain setting 2.4 ms; rebuilding the settings.lua
  text 2.3 ms on every change), so a fast opacity drag runs at 41-50 frames/s with 14-19 slow frames, 38 % CPU, about
  830 ms of main thread, and sends 21-22 style rule sets to Hyprland instead of 1. Worth fixing; first find where the
  9.7 ms goes (the settings.lua text binding rebuilt per preview is a QML-side cause that may be enough; the 16 ms
  per-frame apply is intended), then decide whether the C++ store is needed.
- **3.6 ThemeExporter + GreeterSync** — not measured (see above); it runs only on a theme change, so no speed case.
- **3.7 WindowFx reader + GlassShape** — not worth it for speed: glass on vs off shows no difference in main-thread time
  or frames (open 54-56 vs 55-57 ms, scroll 65-75 vs 68-71 ms), and the channel delivers each message within 5-8 ms of
  the dispatch (minimize `go` +42-54 ms, restore `go` +73-84 ms, both faster than on 2026-12-03).
- **3.8 Small ones** — `FontList`: two `fc-list` once per run, 36 ms wall, 8 ms JS: not worth it for speed. `UserInfo`:
  one `getent` at startup, off the main thread: not worth it. Hyprland request client: already done in QML
  (`Hypr.request` over the socket; 0 children on a reload). `ImageFolderModel`: **worth it** (or a GridView in QML): the
  Wallpaper page with 200 pictures decodes all of them at once, +127 MiB while open and +72 MiB that stays after
  closing, about 200 ms of image-thread CPU per open.

Also seen (not Phase 3 tasks): minimize/restore and Settings open/scroll are faster and cheaper than on 2026-12-03
(qs CPU around a minimize/restore pair 3.0-4.0 % vs 6.7 %; scroll 6.7 % vs 14.7 %); 302 Desktop icons change neither.
The +1 fd per shell reload (Q-1) did not show in 20 reloads.

## Other measured facts

- Backlight changes are announced (2026-12-03, `brightnessctl -d amdgpu_bl1 s 1%+`, then back to the exact raw
  value 18611): each write gave a kernel `change` uevent for `amdgpu_bl1` (subsystem backlight) within about 20 ms,
  and `poll()` with POLLPRI on `actual_brightness` woke with the new value (19275, then 18504). `poll()` on
  `brightness` did not wake. So the 1 Hz sysfs poll can be replaced by either event.
- Hyprland request socket: connect, send `j/plugin list`, read until Hyprland closes: one reply chunk of 200 bytes,
  4.7 ms round trip, no process needed.

## Before Phase 4 (glass) (2026-12-09, main 7652553)

### Method

Lane 4A's nested session (`.local-dev/phase4/4A/measure.sh`): a Hyprland started by the host (env -i, private D-Bus,
own HOME), headless output GLASS 1600x900@60, Hyprland animations off, the worktree's hypr Lua (glass module +
appliers) and shell, plus a layer of six test glass cards (40x24 up to 900x34, part "menus"). Plugin = main's
desktop/glass built once (`baseline.so`). Settings = a copy of the user's settings.json (Default = glass, blur 1.5,
refraction 90, opacity 10, pointer light on) with a bar of widgets that don't change on their own and shell animations
off. Variants: **glass** (as is, two runs), **blur** (Default's material = blur: the plugin's blur preset), **none**
(no plugin: Hyprland's blur draws the styles). Per run, after 12 s of settling:
1. idle 10 s, pointer parked away from glass;
2. Settings opened, then 20 scroll notches over the page (virtual pointer, 0.1 s apart), measured over 4 s;
3. a floating 640x340 terminal (no glass of its own) moved over the cards in 100 steps of 8x3 px (one dispatch each).

CPU = scheduler time of the nested Hyprland and of qs (`mt.py`, /proc schedstat). GPU = the plugin's own stage
timers (`hyprctl oblio_glass stats`, GL_EXT_disjoint_timer_query, averaged per monitor frame; turned on with
`og.config({ debug = { timers = true } })` for these runs only). RSS from /proc.

### Numbers

| | Glass (2 runs) | Blur | None (Hyprland blur) |
|---|---|---|---|
| Idle 10 s: Hyprland CPU | 77.6-101.2 ms | 101.5 ms | 91.2 ms |
| Idle 10 s: qs CPU | 0.3-0.4 ms | 0.5 ms | 0.6 ms |
| Idle: frames / layer glass draws per frame | 107-122 / 2.0 | 121 / 2.0 | - |
| Idle GPU per frame: layer composite / sample | 323-332 / 36 µs | 276 / 35 µs | - |
| Settings + scroll 4 s: Hyprland CPU (main / all threads) | 186.7-192.3 / 234-240 ms | 189.3 / 236.5 ms | 115.4 / 152.5 ms |
| Settings + scroll 4 s: qs CPU (main / all) | 60.0-60.9 / 174-181 ms | 65.7 / 189.8 ms | 63.0 / 230.5 ms |
| Scroll: frames, layer draws per frame, blur passes per frame | 118, 3.76, 5.14 | 118, 3.76, 5.14 | - |
| Scroll: sampled / glassed megapixels per frame | 2.83 / 3.10 | 2.83 / 3.10 | - |
| Scroll GPU per frame: layer sample / composite / glass effect | 1.62 / 2.37 / 1.95 ms | 1.62 / 2.17 / 1.41 ms | - |
| Window moved over glass, 4 s: Hyprland CPU (main / all) | 198.5-203.0 / 242-249 ms | 200.3 / 244.4 ms | 92.8 / 138.7 ms |
| Window move: frames, layer draws, blur passes, sampled mpx per frame | 133, 2.95, 4.51, 2.46 | 133, 2.95, 4.51, 2.46 | - |
| Window move GPU per frame: layer sample / composite | 1.40 / 2.40 ms | 1.40 / 2.18 ms | - |
| Hyprland RSS at start / after the three scenes | 234.7-234.9 / 238.9-239.0 MB | 234.9 / 238.8 MB | 227.6 / 235.9 MB |

- With the plugin, moving content behind glass (scroll, a window moving) costs the nested Hyprland about twice the CPU
  of Hyprland's own blur (+75-110 ms per 4 s), and 1.4-1.6 ms of GPU per frame to resample (blit + 4-5 blur passes over
  2.5-2.8 megapixels: the whole layer box, a full-screen one for Settings) plus 2.2-2.4 ms to composite.
- Blur through the plugin costs the same as glass except the glass shader itself (composite 2.17 vs 2.37 ms).
- The plugin adds about 7 MB to Hyprland's RSS at start (the item helper library, shaders, the config tables).
- Idle: the nested Hyprland renders about 11 frames a second with or without the plugin (its own backend); each
  frame composites 2 glassed layers from the cache (no resample).
- desktop/glass: **13,354 lines** (`find desktop/glass -type f | xargs wc -l`, 62 files).

## After Phase 4 (glass) (2026-12-09)

### Method

The same script, scenes and settings, main's plugin and shell ("before") and this one ("after") taking turns on the
same evening, three runs each, on battery. Three things changed, so the "before" here is measured again and the table above is
not comparable line by line:
- **Idle was not idle.** The table above timed a Hyprland start-up notification animating. Dismissed first now.
- **The stage timers lost results** (3 kept per stage, more layers than that on screen), unevenly. 48 now, also in
  the copy of main's plugin measured here.
- **GPU total** is new: the nested Hyprland's busy time from the driver (`/proc/PID/fdinfo`, `gpu.py`), everything
  it draws, not just glass. Under about 250 ms per 4 s it is noise (the clock wanders).

A fourth scene: a 300x180 glass card moving at 60 Hz in a full-screen overlay, 6 s (`scene-move.sh`, two runs; the
CPU ran slower by then, so only before and after compare).

### Numbers (glass)

| | Before | After | |
|---|---|---|---|
| Idle 10 s: Hyprland CPU / GPU | 1.5-1.7 / 0 ms | 1.5-1.6 / 0 ms | same |
| Settings + scroll 4 s: GPU total | 1009-1027 ms | 743-748 ms | -27 % |
| Scroll: sampled / glassed megapixels per frame | 2.83 / 3.10 | 1.24 / 1.02 | -56 / -67 % |
| Scroll GPU per frame: layer sample / composite | 1.66-1.67 / 4.32-4.33 ms | 0.82 / 2.45-2.46 ms | -51 / -43 % |
| Scroll: Hyprland CPU (main / all threads) | 186-194 / 233-242 ms | 180-191 / 220-234 ms | about -3 % |
| Window moved over glass 4 s: GPU total | 809-821 ms | 502-632 ms | -23 % or more |
| Window move: sampled / glassed megapixels per frame | 2.46 / 1.69 | 0.85-0.88 / 0.50 | -65 / -70 % |
| Window move GPU per frame: layer sample / composite | 1.40 / 2.40 ms | 0.55-0.56 / 0.90-0.91 ms | -60 / -62 % |
| Window move: frames in 4 s | 133 | 146-149 | +11 % |
| Window move: Hyprland CPU (main / all threads) | 198-202 / 244-248 ms | 192-209 / 230-250 ms | same (more frames) |
| Card moving in an overlay 6 s: GPU total | 2756-2796 ms | 1959-1973 ms | -29 % |
| Card moving: GPU per frame, sample / composite | 1.89-1.91 / 3.29 ms | 1.04-1.06 / 1.26 ms | -45 / -62 % |
| Card moving: Hyprland CPU (main / all threads) | 657-664 / 821-827 ms | 665-668 / 823-827 ms | same |
| Hyprland RSS at start / after the three scenes | 234.3-235.0 / 239.0-239.2 MB | 235.2-236.1 / 240.2-240.9 MB | **+1 to +1.7 MB** |
| desktop/glass | 13,354 lines, 62 files | **4,797 lines, 43 files** (243 of them tests) | -64 % |

Blur as the Default style (one run each): scroll GPU 932 -> 693 ms, window move 780 -> 611 ms, Hyprland CPU the same.
No plugin (Hyprland's own blur, after): scroll GPU 1159 ms, CPU 114 / 151 ms; window move GPU 374 ms, CPU 96 / 144 ms.

- **Better:** the GPU work, by about a quarter to a third in total, because only the box around the glass is
  sampled, blurred and shaded. Scrolling in Settings now takes less GPU than Hyprland's own blur (744 vs 1159 ms).
- **Not better:** Hyprland's CPU. Moving things behind glass still costs it about twice what Hyprland's own blur does
  (190 vs 115 ms per 4 s). Where it goes was not measured.
- **Worse:** Hyprland's memory, by 1 to 1.7 MB (why was not looked into).

## After Phase 5, wave 1 (2026-12-10)

Nested session, plugged in, 165 Hz, glass. Three notification cards counting down; base 8 runs, after 7 runs.

| | Before | After | |
|---|---|---|---|
| qs CPU | 7.0-7.7 % | 5.6-6.9 % | about -15 % |
| qs main thread | 2.2-2.3 % | 2.0-2.5 % | same |
| Hyprland CPU | 5.4-5.6 % | 3.4-4.2 % | about -30 % |
| Frames per second | 165 | 63 | the line moves in 16 ms steps |

Two runs earlier that day, power state not noted, gave other absolute numbers (qs 14-15 % before): compare only within one
table. Also: items in the bar's window 295 -> 175; a hidden bar with a seconds clock, 20 s: main thread 14.8 -> 12.4-13.1 ms.
No difference: ten bar length changes (308-338 / 311-333 ms), memory over 36 reloads (PSS 356-367 / 361-375 MB), GPU memory
of the wallpaper (130-136 MB both).
