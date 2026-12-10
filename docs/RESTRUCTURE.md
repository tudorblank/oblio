# How the restructure is run

The desktop restructure follows docs/AUDIT.md: the audit, the phased plan (tick tasks there), the decisions and a
log at the end. This file is the method: how work is split, run, tested, saved and handed over between sessions.
Read it together with docs/AGENTS.md (hard rules, machine, verified facts), docs/CONVENTIONS.md (how code is
written) and docs/PRACTICES-C.md (why).

## 1. Where things are

| What | Where |
|---|---|
| Plan, task boxes, findings by ID, decisions D1-D5, log | docs/AUDIT.md |
| Code rules and checklists (bar widget, settings page, service, Hyprland module, keybind, rule, setup step) | docs/CONVENTIONS.md |
| Engineering standard (the why) | docs/PRACTICES-C.md |
| Measurements (baseline and after each phase) | docs/MEASUREMENTS.md |
| oblio-core design, facts, test switches (Phase 3) | docs/OBLIO-CORE.md |
| Glass engine research, plugin state (Phase 4) | docs/GLASS.md section 11e |
| Lint gate | `tools/lint/run` (`--check`, `--files`, `--update-baseline`), baseline tools/lint/baseline.json |
| Per-phase working files (local, not committed) | .local-dev/phaseN/: rules.md, status.md, <lane>.log, <lane>.plan, wip/, backups |
| Nested test harnesses (local) | .local-dev/desktop-spike/, .local-dev/phase2/2A/ (real config, private runtime dir), 2C/ and 2E/ (shell copies + pixel diff), 2D/, phase3/3B/ and 3C/ (nested session with the core, mock buses), phase3/3D/ (slider + wallpaper benches), phase3/3M/ (measurement scripts, sG.sh = glass on/off), phase1/1F/run.sh and glass-small/ (glass harness), swallow-crash/desktop.sh, measure/, vpointer/, vkey/ |

## 2. Roles

- **Coordinator** (the main conversation): plans a wave, creates worktrees, writes the lane prompts, starts lanes,
  receives reports, forwards hand-offs, merges, syncs to the laptop, verifies, ticks AUDIT.md, commits, keeps
  .local-dev/phaseN/status.md current. It does small glue fixes itself; anything bigger is a lane.
- **Lane** (a background worker with its own worktree): does one set of tasks on files it owns, tests them in a
  nested session or a scratch HOME, commits after every step, reports.

## 3. A wave, step by step (coordinator)

1. Pick at most **two** lanes whose files don't overlap (this laptop has about 6 GB; more lanes ran it out of memory
   once). A task that touches everything (a folder move, a typing sweep) runs alone.
2. For each lane: `git worktree add -q .lanes/lane-<L> -b phaseN-<L> main` (create it yourself: worktrees
   made automatically are deleted when the lane changed nothing before stopping). The .lanes/ folder is in .git/info/exclude.
3. Copy the lane rules (section 5) to .local-dev/phaseN/rules.md, adjusting the phase name.
4. Lane prompt: lane name; worktree path and branch; "read rules.md first; if <L>.log/<L>.plan exist you are a resumed
   run"; the docs to read; the tasks with their finding IDs; the steps in commit order; the files it owns and the files
   it must not touch (with who owns them); the tests it must run; what to report (sync notes, hand-offs, risks).
5. Write one line per wave into status.md (lanes, branches, what is left) and keep the memory note in step.
6. When a lane reports: forward hand-offs to the running lane that owns the files, or note them as a task in AUDIT.md.
7. Merge: `git merge -q --no-edit phaseN-<L>` (author tudorblank). Check merge messages for footprints (an
   automatically named branch once put a tool name in a merge message: rewrite unpushed messages before pushing).
8. `tools/lint/run --check`; when the count went down, `--update-baseline` and commit it.
9. Sync (section 6), verify, tick AUDIT.md boxes + a log line, update AGENTS.md for anything that works differently,
   commit, remove the lane worktrees and branches.
10. Push: only after the user has tried the synced desktop by eye (a push publishes a signed release to every Oblio
    machine: the Phase 4 flicker went out that way). Pushes are made by the user, never by a lane or the coordinator
    (`! git -C ~/oblio push origin main`). Say how many commits wait. After EVERY push check the workflows
    (`gh run list --limit 3`): a failed Desktop run means no signed desktop release (3.1 and 3.2 went out unbuilt for
    a day because nobody looked). New core build or test dependencies go into desktop.yml's core job in the same
    commit; test them first with a bare environment (`env -i HOME=<scratch> PATH=/usr/bin ... ctest`).

## 4. When a session stops (usage limits, crashes)

Usage limits stop lanes mid-task (it happened six times). Nothing was lost because:
- lanes commit after every step and log each commit plus what is left in <L>.log; big edits start with a <L>.plan;
- every commit loads (a format shared by two sides: the reader accepts old and new until both sides are done);
- before resuming, the coordinator backs up uncommitted edits: `git -C <worktree> diff > .local-dev/phaseN/wip/<L>.patch`;
- it checks for leftovers: a nested Hyprland or test qs still running (`pgrep -a Hyprland`, `pgrep -a qs`), a held
  `nested.lock`; stop the session with the lane's session.sh, or tell the resumed lane to reuse it;
- it resumes the same lane (same instructions, plus: where it stopped, which commits exist, which edits are uncommitted).
  A brand-new lane works too: give it the worktree, the log and the plan.
After a crash or reboot: `journalctl -b -1` for the cause (2026-12-04 it was the kernel's out-of-memory killer).

## 5. Lane rules (copy into .local-dev/phaseN/rules.md)

**Where you work**
- Only in your worktree, only the files you own. Need a change elsewhere: describe it in your report.
- The main checkout and the live machine (~/.config, ~/.local/share, /etc, /usr) are off limits: never run
  desktop/setup against the real HOME, never `hyprctl reload`/`keyword`/dispatch to the host, never touch the host qs.
- Shared harness scripts are read-only: copy them into .local-dev/phaseN/<L>/ and edit the copy. Many copy the shell
  from the main checkout: point them at your worktree. Lane-private test paths: /tmp/oblio-<L>-shell.

**Nested session lock** (one nested Hyprland at a time)
- Take: `mkdir .local-dev/phaseN/nested.lock && echo "<L> $(date +%T)" > .local-dev/phaseN/nested.lock/owner`; if it
  exists, wait (sleep 60 in a loop, at most 9 minutes per call) and do other work. A lock older than 45 min with no
  nested Hyprland running is stale: remove it and say so.
- Release: stop the session, remove your test copies and /run/user/1000/*-spike* files, `rm -r` the lock.

**Memory**
- MemAvailable >= 1500 MB before any build, nested session or heavy step (`awk '/MemAvailable/{print int($2/1024)}'
  /proc/meminfo`); else wait. Builds `nice -n 10 make -j2`, never two at once. The lint tool caps itself.

**Hard rules**
- Never restart, log out or crash the user's session; never touch the network (no iwctl/networkctl actions, never
  click network popup rows). Never `pkill -x qs`; never `pkill -f`/`pgrep -f` with a pattern in your own command line.
- Nested Hyprland only through a harness that starts it from the host (`env -i`, private D-Bus); never
  `dbus-update-activation-environment --systemd`; afterwards `systemctl --user show-environment` has no test paths.
- The host qs owns org.freedesktop.Notifications: never a second notification server on the session bus.
- Never trigger a real logout/suspend/reboot/poweroff on the host: stub them in test copies.
- No sudo, no package installs. No tool/vendor/assistant names anywhere (code, comments, commits, file names).

**Saving work**
- After every step (something that loads and passes lint): `tools/lint/run --files <touched> --check`, fix new
  warnings, then commit in the worktree as the user, one plain line:
  `git -c user.name=tudorblank -c user.email=118472364+tudorblank@users.noreply.github.com commit -q -am "..."`.
  Never push, amend or rebase.
- One line per commit in .local-dev/phaseN/<L>.log: task, done/partial/blocked, test and outcome, hash, what's left.
- Before a large edit, write .local-dev/phaseN/<L>.plan (files, commit order, what stays compatible).
- Never more than ~30 minutes of uncommitted work. Every commit loads.

**Testing**
- Every task has a test; say CONFIRMED / NOT REPRODUCED / NOT TESTED (why). Never claim a fix you didn't see work.
- QML changes load without new warnings in a nested test shell; visual work is compared pixel by pixel against the
  base commit (pdiff scripts in .local-dev/phase2/2C/ and 2E/); reload safety: N shell reloads with fds, threads,
  children and RSS flat (Quickshell itself leaks about 1 fd and 1 MB per reload: known, Q-1).
- Full `tools/lint/run --check` before the final report.

**Report**
- Per task: status, commits, test and outcome. Then: changes needed in other lanes' files, sync notes (sudo steps,
  order, migrations of user files), risks. Dense, plain language.

## 6. Sync to the laptop (coordinator only)

1. MemAvailable >= 1500 MB; battery charging or above 30 % (a dead battery mid-sync loses work).
2. Back up live state: `~/.local/state/quickshell/by-shell/oblio/*.json`, `~/.config/hypr`, `~/.config/oblio-shell` into
   .local-dev/phaseN/backup-<time>/.
3. `PATH=~/oblio/.local-dev/nosudo:$PATH desktop/setup` (one Hyprland reload, glass rebuilt only when its stamp
   changed, the shell restarted only when shell files changed).
4. Verify: `hyprctl configerrors` (an empty answer proves little: any Lua dispatch clears the list), the shell log
   (`qs log -p ~/.config/oblio-shell`: only the two known Qt warnings), a screenshot (`grim -s 0.5 -o eDP-1`), options
   that must not change (`hyprctl getoption ...`), migrated files (settings.json version, desktop.json), and a live
   check of what changed (example: a throwaway `alacritty --title oblio-victim` window minimized and restored through
   `oblio.call(1, "toggle_app", {addr})` / `"restore"`, then closed with `"close"`; watch $XDG_RUNTIME_DIR/oblio-fx).
5. A second setup run must be a no-op: no sudo lines, same qs PID.
6. Greeter or system files: give the user the exact sudo command; they run it.

## 7. The phases

Order and the tasks are in AUDIT.md section 3. Phases 0-4 are closed (Phase 4 on 2026-12-09). Notes for each:
- **Phase 3, oblio-core (closed)**: desktop/core, one shared library, built by setup's `build_component` (stamp:
  sources + `pacman -Q qt6-base qt6-declarative quickshell`), loaded through QML_IMPORT_PATH in oblio.qs; D3: no QML
  fallback, a failed build keeps the last good one and stops setup. Classes: UserInfo, files/ (3.1), network/ (3.2),
  NotificationStore (3.3), Backlight (3.4); 3.5/3.8 fixed in QML; 3.6/3.7 dropped. How to add a class: CONVENTIONS.md
  "Add an oblio-core class"; facts and test switches: OBLIO-CORE.md. CI builds and tests it (desktop.yml job core).
- **Phase 4, slim oblio-glass (closed)**: desktop/glass 13,354 -> 4,797 lines, new Lua API, `make test`; GLASS.md 11e,
  numbers in MEASUREMENTS.md "After Phase 4". Harness: .local-dev/phase4/4A/ (session.sh, scenes.sh + cmp.py = pixel
  compares, measure.sh, swap.sh = the live plugin swap replayed nested). The plugin and the shell change together.
- **Phase 5, view refactors** (wave 1 done 2026-12-10, NEXT: wave 2): the same desktop, better built. What is done and open: AUDIT.md Phase 5. Three
  waves of two lanes; a wave is merged, synced, tried by the user and pushed before the next one starts:

  | Wave | Lane | Tasks | Owns (desktop/...) |
  |---|---|---|---|
  | 1 | 5A | 5.1 bar and edges | oblio-shell/bar, edges, services/Space, BarWidgets; the edge rule in services/Settings |
  | 1 | 5B | 5.3 notifications, 5.4 search and wallpaper window | oblio-shell/notifications, search, wallpaper, services/Notifications, Wallpaper |
  | 2 | 5C | 5.2 dock, 5.8 Hyprland leftovers (both sides of Genie: one lane) | oblio-shell/dock, services/DockApps, Windows; config/hypr/windows, lib |
  | 2 | 5D | 5.5 settings UI | oblio-shell/settings, controls, surfaces, services/SettingsPages, SettingsSchema |
  | 3 | 5E | 5.6 desktop views (the biggest: a .plan first) | oblio-shell/desktop, services/Desktop; core/files (Launch) |
  | 3 | 5F | 5.7 greeter | greeter |

  Wave 1 first because the dock (5C) is an edge panel and the bar editor (5D) edits what 5A restructures.
  shell.qml, Theme, Parts, Styles and Overlay/Popover belong to the coordinator: a lane asks. Changes that cross:
  5.5's shared edge options wait for 5A; the bell's list (bar/widgets/Notifications) is 5A's, so 5B keeps the service's API.
  - **Ask the user first** (each is something they'd see or miss): greeter backdrop still or drifting, 12 or 24 h from
    the locale; one hover speed for everything (today 120-220 ms); any keybind, gesture or setting removed or renamed;
    anything whose picture changes. Everything else looks and behaves as before.
  - **Tests every lane**: still pictures against the base commit, and for anything that moves, frames recorded on both
    (.local-dev/phase5/harness/README.md: `cap` + `flip`/`ab`); N reloads; "faster" only with before/after numbers.
  - Bar and dock: all four edges, floating/attached/full, always/autohide/smart, 1-4 islands, split and scattered.
    Desktop: every Phase 1-4 behaviour in DESKTOP.md. Dock: minimize/restore both ways, animations off, 50 % and 200 %.
  - The greeter's files are installed with sudo (the user runs it) and seen only after a logout: test nested, keep the
    login path untouched unless the fallback (5.7) is the task, and say so in the report. Login must never break.
  - Carried over: WallpaperPage finds its Flickable by walking up parents (5.5); Launch should use the Settings terminal
    (GLib can't open terminal apps like micro without one it knows; 5.6); Paths.desktop() unused; Bar.lanes and
    Dock.iconRect scan children (5.1, 5.2); qmllint leftovers: 5 in the shell, 89 in the greeter (5.7).
- **Phase 6, close-out**: measure every scenario again, setup twice, update AGENTS.md / OBLIO-CORE.md / DESKTOP.md.

## 8. Lessons that cost something

- Six parallel lanes plus a 16-way compile ran the laptop out of memory (reboot): two lanes, capped builds.
- A lane overwrote a shared test folder another lane was using: lane-private test paths only.
- Worktrees created automatically vanished when a lane stopped before its first edit: create them by hand.
- A property named `onDanger` next to `danger` would have been read as a change handler: the lint gate's qs-rules
  caught it; keep that gate green.
- Merges of an automatically named branch carried the tool's name into a merge message: check messages before pushing.
- `hyprctl configerrors` is cleared by every Lua dispatch: the screenshot is the real check.
- Battery: check it before long runs and syncs.
- CI failed for a day after 3.1 (a new build dependency missing in the core job) and nobody looked: check
  `gh run list` after every push; new core dependencies go into desktop.yml in the same commit, tested under `env -i`.
- A test reached the host's session bus and opened a Files window: test environments are set BEFORE
  QGuiApplication exists (desktop/core/tests/TestEnv.h); private buses for every D-Bus test.
- Usage limits stopped lanes mid-work twice: lanes commit every step; the coordinator backs up uncommitted work
  (.local-dev/phaseN/wip/) before resuming a lane.
- Two lanes both appended to the end of MEASUREMENTS.md: the merge conflicted (keep both sections; harmless).
- Lanes may not touch real hardware state (brightness, Wi-Fi): the coordinator makes ONE live check after the sync
  and restores the exact value (brightness: busctl logind SetBrightness RAW, AGENTS.md).
- A measurement can time the wrong thing: Phase 4's first "idle" was a Hyprland start-up notification animating, and the
  plugin's timers lost results. Check what a number contains, and measure before and after side by side the same day.
- Removing a "duplicate" key removed the one the user pressed (SUPER+X): ask before dropping a keybind.
- The Phase 4 flicker: still pictures matched, so "the look is unchanged" was reported, although the lane had written that a
  grab in motion differed. A difference or risk in a lane's report is followed up before anyone is told it's fine, and
  moving things are compared frame by frame at the real refresh rate with animations on.
- A test that shows nothing proves nothing: toasts and previews "passed" because a quoting error kept them from appearing.
  Look at a screenshot of every scene once.
- A session file kept across a reboot (state.env with a PID) would make `session.sh stop` kill whatever has that number
  now: delete state.env and pid in the harness copies after every reboot, before resuming a lane.
- Two lanes, one nested session: a lane held the lock for half an hour while the other could do nothing. About 20 minutes
  per hold when someone waits.
- A first lane report is rarely the last: both wave 1 lanes were sent back, and the follow-ups found a real bug and two
  behaviour changes nobody had agreed to.
