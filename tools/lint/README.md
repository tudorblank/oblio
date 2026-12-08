# tools/lint

One command for the desktop side. Counts only go down: `--check` fails when a category is above
`baseline.json`.

```
tools/lint/run                         everything; per tool, per category, top files
tools/lint/run --files a.qml b.lua     only these files (any mix of kinds)
tools/lint/run --check                 exit 1 if a category is above the baseline
tools/lint/run --files ... --check     same, per file and category (a new file starts at 0)
tools/lint/run --update-baseline       rewrite baseline.json (full run only), commit it with the fix
```

The full report (`file:line: [tool:category] message`) and `summary.json` go to
`$OBLIO_LINT_DIR` (default `~/.cache/oblio-lint`), together with the generated QML modules, the
glass `compile_commands.json` and a build of oblio-core (`core-<id>/`, one per checkout). Nothing is
written into the repo except by `--update-baseline`.

## What runs

| tool | files | notes |
|---|---|---|
| qmllint (qt6-declarative) | desktop/oblio-shell, desktop/greeter | see below |
| qs-rules | desktop/oblio-shell | regex checks for Quickshell traps that fail silently (docs/AGENTS.md): `{` above `pragma Singleton`, a singleton importing its own folder, a property `onX` next to a declared `x`, a signal named `set`, a property named `left` |
| luac -p (Lua 5.5, the version Hyprland links) | desktop/config, desktop/greeter | syntax |
| lua-globals | same | `luac -l -l` GETTABUP/SETTABUP on `_ENV`: reads of names outside the Lua globals + `hl`, `oblio` (often a local function defined below its caller) and writes to any global but `oblio` |
| shellcheck, else `bash -n` | desktop/setup, oblio-shell/scripts, oblio-desktop, oblio-update, tools/*, tools/installer/* | `-s bash -x` |
| g++ -fsyntax-only | desktop/glass/src (+ the C protocol helper) | the Makefile's flags and pkg-config, `-Wall -Wextra -Wpedantic -Wshadow`; third-party headers as `-isystem` so only our code warns; a header warning counts once |
| clang-tidy, clazy-standalone | desktop/glass/src | only when installed, with the generated compile_commands.json (same flags minus GCC-only `--no-gnu-unique`) |
| core-build | desktop/core | CMake + Ninja build in the lint cache (tests on, warnings not errors, `nice`, at most 2 jobs): its `compile_commands.json` for the two below, its `qml/` folder for qmllint. Compiler warnings themselves are gated by `tools/core-check` and CI (`-Werror`), not counted here |
| clang-tidy, clazy-standalone | desktop/core (sources and tests) | clang-tidy with `desktop/core/.clang-tidy` (the reasons for each check turned off are in it), clazy levels 0 and 1; GCC-only `-mno-direct-extern-access` (Qt adds it) dropped from the commands |

clazy prints its warnings on stderr (until 2026-12-08 only stdout was read, so they were never counted);
both streams are read now. A line `error: ...` with no place (an unknown flag, a missing header) is counted as `tool-error` on
the file being checked: that file wasn't really checked.

### QML

Quickshell generates the `qs.<folder>` modules at runtime, so plain qmllint can't resolve them. The
script copies the shell into `$OBLIO_LINT_DIR/qml/qs/<folder>/` with a qmldir per folder (files with
`pragma Singleton` declared as `singleton`) and lints the copies, one qmllint run per folder with
`-I <qml root>` and `-i <that folder's qmldir>`. Copies, not links: qmllint follows links back to the
real folder, which has no qmldir. Line numbers are the same; paths are mapped back. `Oblio.Core` comes from
the core build (`-I <core build>/qml`): if it doesn't build, every file importing it reports the import.

`.qmllint.ini` (written next to the copies) is qmllint's defaults plus `UnusedImports=warning`, with the
QtDesignStudio categories off (they're for Design Studio `.ui.qml` files).

Not counted (shown as "known Quickshell qmltypes gaps"), each checked against Quickshell 0.3.2's
installed `.qmltypes`:
- `Type PanelWindow is not creatable`: exported as uncreatable, the plugin provides the real window.
- unresolved `BluetoothAdapter` / `FileViewAdapter`: property types written without their C++ namespace.
- `Member "values" not found on type "UntypedObjectModel"`: a `QObjectList` qmllint can't resolve.

`Note: ...` lines (the second half of id-shadows-member) aren't counted separately.

## Missing tools

The run lists them (`n/a`). On Arch: `shellcheck` (shellcheck), `clang-tidy` (clang), `clazy-standalone`
(clazy), `luac` (lua), `cmake` + `ninja` (core-build). When one gets installed its categories are not gated until the baseline is
updated (`--update-baseline` after fixing or accepting what it finds).
