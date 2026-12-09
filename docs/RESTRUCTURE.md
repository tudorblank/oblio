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
| Glass engine research, plugin state (Phase 4) | docs/GLASS.md (sections 11c/11d), AUDIT.md section 5 GL |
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
10. Push: pushes are made by the user, never by a lane or the coordinator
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

## 7. Next phases (after Phase 3)

Order and the tasks are in AUDIT.md section 3. Phases 0-3 are closed (Phase 3 on 2026-12-09). Notes for each:
- **Phase 3, oblio-core (closed)**: desktop/core, one shared library, built by setup's `build_component` (stamp:
  sources + `pacman -Q qt6-base qt6-declarative quickshell`), loaded through QML_IMPORT_PATH in oblio.qs; D3: no QML
  fallback, a failed build keeps the last good one and stops setup. Classes: UserInfo, files/ (3.1), network/ (3.2),
  NotificationStore (3.3), Backlight (3.4); 3.5/3.8 fixed in QML; 3.6/3.7 dropped. How to add a class: CONVENTIONS.md
  "Add an oblio-core class"; facts and test switches: OBLIO-CORE.md. CI builds and tests it (desktop.yml job core).
- **Phase 4, slim oblio-glass** (NEXT): ONE lane, alone (C++ builds against Hyprland's headers are heavy; build lock
  anyway). Read GLASS.md (sections 11c/11d), AUDIT.md Phase 4 + the GL findings (section 5 GL, table "section 3" of
  what Oblio uses), CONVENTIONS.md. Order: 4.6's BEFORE numbers first (Hyprland CPU with glass on/off, 0.2 scenarios
  that involve glass: .local-dev/phase3/3M/sG.sh), then 4.1 cut -> 4.2 flat SStyle -> 4.3 render costs -> 4.4 hygiene
  (incl. the clazy findings: 8 non-POD globals, 2 C-linkage functions returning C++ types; -Wall -Wextra -Wpedantic
  -Wshadow; a sanitizer build) -> 4.5 new Lua API + Glass.qml/Styles.qml -> 4.6 after numbers + line count. Every step:
  pixel compare against the current build in the glass harness (.local-dev/phase1/1F/run.sh; small shapes:
  .local-dev/glass-small/run.sh), nested Hyprland only (started THROUGH the host, never from the terminal). The 1F
  try/catch render guard goes with the no-exception design (4.4). The user runs Default = glass (blur 1.1, refraction
  90, opacity 28): their look must stay pixel-identical unless a change is agreed. Live swap on sync: setup loads a
  new build only when the running Hyprland's tag+abiHash match the headers (else at the next login).
- **Phase 5, view refactors**: one lane per area (bar, dock, notifications, search/wallpaper, settings, desktop,
  greeter), two at a time, each following the CONVENTIONS checklist; pixel compare where nothing should change.
  Carried over from Phase 3: WallpaperPage finds its Flickable by walking up parents (pass it in, 5.5); Launch should
  use the Settings terminal (GLib can't open terminal apps like micro without a terminal it knows; 5.6 or small task);
  Paths.desktop() unused; desktop delegates from model roles (5.6).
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
