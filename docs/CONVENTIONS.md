# Oblio conventions

The rules every change to the desktop follows: new code, and any code a change touches. Short on
purpose; the reasons and sources are in PRACTICES-C.md, the verified facts in AGENTS.md. When a rule
here can't be kept, say why in a comment next to the exception.

## 1. Layers

```
views       QML items: drawing, animation, gestures, focus          (bar/ dock/ desktop/ settings/ ...)
services    services/*.qml singletons: the shell's API              (one per external system or domain)
adapters    Hypr.qml / HyprConfig.qml, Windows.qml <-> windows.lua, oblio-core (C++, `import Oblio.Core`)
platform    Hyprland, files, D-Bus, processes
```

- oblio-core (desktop/core, docs/OBLIO-CORE.md) is the shell's C++ part: one class per platform job, used
  only by the service of that domain (`services/User.qml` wraps `UserInfo`). Views never import
  `Oblio.Core`; the service keeps its name and API, so views don't change when its work moves to C++.

- Dependencies point down only. A view never builds a command, a Lua string or a D-Bus call; it calls
  a typed service function. A service never knows how something is drawn.
- One owner per piece of state; everything else reads it. One entry point per operation.
- No cycles between services. If two services need each other, a third one composes them (example:
  HyprConfig reads Settings, Styles, Theme and Displays; none of them writes to Hyprland).

## 2. Every file

- **Header contract.** The first comment says, in a few lines: what the file owns, what it exposes,
  how it fails (an `available` property, an error signal) and what happens on a reload. Views only need
  one line saying what they show.
- `pragma ComponentBehavior: Bound` in every QML file that has delegates or inline components.
- Properties are typed. `property var` only for real JS values (maps, lists of objects) and with a
  reason; also for lists of the shell's own QML types (a typed one breaks on a shell reload). Inputs a component can't work without are `required`.
- Functions are typed: `function open(screen: ShellScreen): void`.
- Qualified access: `root.x`, `item.y`, never a bare name from an outer scope; `function onX()` inside
  `Connections`.
- Enums (or one phase string checked in one place) instead of piles of booleans.
- Numbers are named: intervals, deadlines and limits are `readonly property int` with a name, or carry
  a comment with the measurement they came from.
- Minimal comments: only where the code can't say it (a trap, a measurement, a contract).
- Names: never a signal called `set`, never a property called `left`, never a property named
  `on<Capital>...` (QML takes it for a change handler). No `{` above `pragma Singleton`. A singleton
  never imports its own folder. The lint gate checks these.

## 3. Views

- **No system I/O in views.** No `Process`, `FileView`, `FolderListModel`, `Socket`,
  `Hyprland.dispatch` or `Quickshell.execDetached` in bar/, dock/, desktop/, settings/, controls/.
  Ask the service.
- **Theme tokens only.** Colours, sizes, radii, spacing, fonts and durations come from `Theme` (and
  bar sizes from `BarWidgets.metrics`). No hex colours and no `thickness * N` in views.
- **Motion.** Every duration goes through `Theme.ms(t)`; animations use `Anim` or `Spring`. Timers for
  hover grace and the like are not animations and stay plain.
- **Outside text is plain.** Anything that comes from an app, a window, a file name, a notification or
  the network uses `textFormat: Text.PlainText` (the default `AutoText` renders `<img src=http...>` and
  fetches it). Rich text only after the service sanitized it.
- **Lazy.** Popups, pickers, menus and option sections load only when opened (`Loader` or
  `LazyLoader` with `active: opened`). Never around trivial items.
- **Children report, parents act.** A delegate or control emits intent signals (`picked(v)`,
  `activated()`, `removed()`); its parent or a service does the work. A control never writes its own
  `value` over a binding and never writes service state.
- **Delegates are minimal.** Data through `required property` from the model; no state that must
  survive; no `clip`, no effects, no Layouts inside. ListView/GridView for long lists, Repeater only
  for short fixed sets. Repeat over keys (ScriptModel), not fresh JS arrays.
- **Hide with `visible: false`.** Opacity 0 only to keep a layout slot, with a comment. Nothing
  invisible keeps animating.
- **Shell surfaces** are registered once in `Parts` (namespace, floor) and take their look from
  `Styles.look(part)`; menus use `Popover`/`Overlay`/`Card`.

## 4. Services

- **One service per external system** (Hyprland, iwd/networkd, BlueZ, UPower, the file system...).
  Protocol strings, paths, command lines and Lua are built in that one place.
- **Typed calls.** `setPercent(value: int)`, not `set("5%+")`. States are enums; lists are keyed by a
  stable platform id (an address, an object path), never by a display name.
- **Failures are visible.** An `available` property and an error signal with a code; the view picks
  the wording. Nothing fails silently: at least a log line.
- **Intent -> request -> observe.** A click asks; the service sends the request; the state changes
  when the platform says so. "Busy" is a phase that the platform's answer (or a deadline) ends.
- **Events, not polling.** Hyprland events, D-Bus signals, file watches. If polling can't be avoided,
  it runs only while something on screen needs it, through one `hold(who)` / `release(who)` pair, with
  a coarse named interval.
- **Processes** only when no library or D-Bus call can do it:
  - an argument list, never `sh -c` with values pasted in;
  - the exit status is checked (a started process is not a finished job) and failures reported;
  - no secrets in arguments;
  - anything that can outlive a moment runs under `setpriv --pdeathsig TERM --` (Quickshell doesn't
    stop children when qs dies, and a destroyed Process kills only its direct child).
- **State that changes is a plain property written with `FileView.setText(JSON)`.** Never
  JsonAdapter for it: an adapter write during another write reloads the older bytes and loses the
  newer value. Read the file text and parse it yourself so a parse error is seen, keep defaults then,
  and never write over a file that failed to parse. Don't watch your own file.
- **Settings** is a store: keys, defaults, validation, saving. It doesn't talk to Hyprland or the
  system; services read it and push.

## 5. Hyprland

- **Lua is built in one place.** `services/Hypr.qml` encodes values (`Hypr.lua(value)`: strings with
  Lua escapes, numbers, booleans, lists and maps as tables) and dispatches them: `Hypr.run(code)`,
  `Hypr.call(fn, [args])`, `Hypr.dsp(name, arg)`, and `Hypr.checked(what, code)` when the reply
  matters (a Lua error comes back as `Hypr.failed`). `Hypr.request(cmd, reply)` asks Hyprland's socket
  (`"j/monitors all"`) without a process. Hyprland's events are parsed once there too
  (`Hypr.configReloaded`, `Hypr.monitorsChanged`). Nothing else calls `Hyprland.dispatch`.
- **Settings for Hyprland are data.** `services/HyprConfig.qml` composes one table (settings, styles,
  monitors), writes it to `~/.config/hypr/settings.lua` as `return { version = 1, ... }` only when it
  changed, applies it live and re-applies after `configreloaded`. A new Hyprland option Settings manages
  is a field in that data, never a Lua string. Lua applies it with `oblio.apply_settings`,
  `oblio.apply_styles`, `oblio.apply_monitors` (modules/apply.lua), loading the file with an empty
  environment so it can't run code. A broken file is reported and skipped; the defaults stay.
- **One owner per Hyprland option.** If Settings manages an option, the modules don't set it; the
  defaults live in Settings.
- Never auto-reload: Hyprland reload starts a fresh Lua state. Windows state lives in
  `$XDG_RUNTIME_DIR/oblio-windows.lua`; shared paths and constants in `lib/oblio.lua`.
- Values in `exec_cmd` go through `shq()`. No `io.popen` in modules that run at every config load.

## 6. Reload test

Anything that touches lifecycle (processes, watchers, sockets, timers, files) passes this before it
lands: N shell reloads (and one `hyprctl reload` in the nested session) with the fd, thread and
child-process counts and RSS flat, no duplicate notifications or alerts, nothing half-written.
Everything sent to Hyprland is derived from bindings and sent again on start and on `configreloaded`.

## 7. Checklists

### Add a bar widget
1. Service first: system reads and writes go into `services/<Domain>.qml` (typed functions, enums,
   `hold/release` if it polls). The widget imports only `qs.services`, `qs.controls`, `qs.bar`.
2. File `bar/widgets/<Type>.qml`, root `BarWidget`, Bound, typed.
3. Catalog entry in `BarWidgets.catalog`: type, file, name, icon, about, options (key, label, kind,
   default). Read options only through `opt(key)`.
4. `length` = content size along the bar (0 hides it); every size from the bar's metrics.
5. Outside strings: PlainText, elided.
6. Popup in `bar/popups/<Type>Popup.qml` (required data), given as a `Component` (loaded on open); `onActivated` /
   `onScrolled` call service intents only. Widgets are loaded by name: a new `qs.<folder>` import works only if
   something reachable from shell.qml imports it too.
7. Motion through `Anim`/`Theme.ms`; something that comes and goes animates `reveal`.
8. Test: all four edges; continuous, scattered and one surface; fit, fixed and full; the popup on
   every edge; N reloads with no orphaned processes and holds back at 0.

### Add an edge panel
1. Settings keys `<prefix>Edge/Shape/Roundness/Length/LengthPercent/Mode/Size`.
2. A Parts entry (namespace `oblio-<prefix>`, floor) so Styles and layer rules pick it up.
3. Add it to `Settings.edgePanels` (panels never share an edge).
4. Content as children of `EdgePanel` + `contentLength`; its own metrics.
5. An `EdgeSettings` page with the prefix.
6. Test every edge, shape, mode (always, autohide, smart) and the gaps.

### Add a settings page
1. Options of a shell part? Add `options` to its Parts entry: the page is generated (PartPage).
2. Plain keys? Each key gets a default, a type, a range or choices, a label.
3. Custom UI: `settings/pages/XPage.qml` built from the settings kit; reads one service and writes
   only through its functions; no I/O and no business rule (ask the service for `canX`, `locked`).
4. Edits that need confirming: the service offers `dirty`, `apply()`, `discard()`.
5. Test: open the page over IPC, screenshot, back up `settings.json` and diff it after, including a
   fast slider drag.

### Add an I/O service
1. One file per external system, header contract (owns, exposes, fails, reload).
2. Events first; polling only through `hold/release`.
3. Typed API, enums, stable ids; errors as a signal with a code; `available`.
4. Processes per section 4; persistence per section 4 (plain property + `setText`, one file per owner).
5. Shared helpers, not copies (paths, drafts, pickers, `Notifications.post`).
6. Anything with a safety deadline that must outlive a shell crash (display revert) lives in
   Hyprland Lua or later in oblio-core, not in the shell.
7. Reload test (section 6).

### Add a desktop feature
1. File system, D-Bus and processes go into the Desktop service (later an oblio-core class) with a
   typed API; views only call intents and never assign service properties.
2. Delegates take model roles through `required property` and hold nothing that must survive.
3. Options are declared once in the Parts schema; labels come from there.
4. Errors arrive as signals and become notifications.
5. Test in the nested session with its own HOME: a burst of file changes, N reloads, a kill in the
   middle of an operation.

### Add a Hyprland module
1. One concern per file in `desktop/config/hypr/modules/`; add its `require` to hyprland.lua with a
   one-line reason for its place in the order.
2. At the top: what it owns and what it puts into `oblio`. Shared paths and constants come from
   `lib/oblio.lua`.
3. Options Settings manages are not set here.
4. No `io.popen`; `exec_cmd` values through `shq()`; local functions defined above their callers.
5. Never resize or float a hidden or unmapped window.
6. Test: `luac -p`, a nested `hyprctl reload`, `hyprctl configerrors` right after it, a screenshot.

### Add a keybind
1. Only in binds.lua.
2. App commands come from settings data, not literals.
3. Shell actions go through Hyprland's global shortcuts or the windows.lua channel, not one `qs ipc`
   process per key.
4. Check that the keys aren't already taken (`hyprctl binds -j`); in a VM the main modifier is ALT.

### Add a window rule
1. windowrules.lua, always with a `name`, an anchored exact class (`^(org\.app\.Name)$`) and a comment
   naming the app.
2. Never `.*X.*` without a list of what it matches.
3. Rules that belong to a contract (the oblio-hidden and oblio-still tags) live with their owner
   (windows.lua); style rules are generated by Styles through HyprConfig.

### Add an oblio-core class
1. A folder per domain, `desktop/core/<domain>/` with its own `CMakeLists.txt`
   (`target_sources(oblio_core PRIVATE ...)` + `target_include_directories`), one `add_subdirectory` line in
   `desktop/core/CMakeLists.txt`. SPDX header, namespace `Oblio::Core`.
2. Header contract at the top of the header: what it owns, what it exposes, how it fails, what a reload does.
3. `QML_ELEMENT` / `QML_SINGLETON` (one singleton per domain), public Qt API only, no context properties,
   no C++ reaching into QML.
4. Properties typed, `FINAL`, `NOTIFY <name>Changed` emitted only when the value really changed;
   `CONSTANT` when fixed. Lists of rows are models (`QAbstractListModel`), never `QList`/`QVariantList`
   properties. Enums for states, typed ids (`enum class Uid : uid_t`), `[[nodiscard]]` results.
5. Failures: an `available` property and an `error` enum (or an error signal with a code), plus a
   warning in the class's logging category (`oblio.core.<domain>`). Never silent, never an exception.
6. No blocking work on the GUI thread (file reads of unknown size, NSS, D-Bus calls, processes): a
   `QtConcurrent::run` job whose result comes back through a `QFutureWatcher` member (destroyed with the
   object, so a late answer is dropped), or a worker object for long-lived work. Not
   `QFuture::then(context, ...)`: under ASan its answer went missing in 6 of 20 runs (UserInfo, tested).
7. Tests: `desktop/core/tests/tst_<class>.cpp` (QtTest, `failOnWarning`, QSignalSpy waits, data-driven
   parsers, a destroyed-early case) added with `oblio_core_test(tst_<class>)`;
   `QAbstractItemModelTester` on every model. `tools/core-check BUILD_DIR` passes, normal and with
   ASan/UBSan.
8. `tools/lint/run --files <its files> --check`: clang-tidy (`desktop/core/.clang-tidy`) and clazy add
   nothing. A new build or test dependency goes into `.github/workflows/desktop.yml` (job core) in the same commit,
   checked first with a bare environment (`env -i HOME=<scratch> PATH=/usr/bin OBLIO_CORE_REQUIRE_MOCK=1 ctest`).
   Test-only switches (a fake root, a private bus) are env vars named OBLIO_<DOMAIN>_..., documented in OBLIO-CORE.md.
9. The QML service wraps it behind the same name and API; test it in the nested session with the lane's
   build on the import path (`//@ pragma Env QML_IMPORT_PATH=<build>/qml` in the test copy's shell.qml),
   N reloads with fds, threads, children and RSS flat.

### Add a setup step
1. A function `step_x`: it checks first and changes nothing (no sudo) when already done.
2. Built or staged in a temp folder, installed atomically (rename).
3. Recorded in the manifest so a later version can remove it.
4. Its place in the order: packages, builds, config (one Hyprland reload), greeter (sudo only on
   change), services, shell restart (only when shell files changed), version.
5. Tested twice: a fresh run, then a second run that does nothing.

## 8. Before a commit

- `tools/lint/run --files <changed files>` and `tools/lint/run --check`: counts only go down.
- Shell changes load without new warnings in a nested test shell.
- Desktop changes are synced to the machine (AGENTS.md), then a screenshot.
