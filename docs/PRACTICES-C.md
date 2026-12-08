# Oblio engineering practices (C)

The merged standard from two drafts: A (architecture, state, reliability) and B (Qt, QML and C++
specifics, measured facts for this machine). Written 2026-12-03 for Qt 6.12, Quickshell 0.3.2, C++20.
[A n] / [B n] mark which draft (and section) a rule came from; [CG ...] = C++ Core Guidelines.
Section 14 lists where A and B differed and what won; sources are at the end.

Priorities, in order, when rules pull against each other:
1. Correct (one source of truth, no lost or half-written state, no crashes).
2. Never cut the user off (the session, the network, the shell).
3. Light: little CPU, memory, wakeups, packages, processes.
4. Smooth: no frame waits for I/O; animations stay on time.
5. Simple: one way to do each thing, no abstraction without a real boundary.
6. Measured: every speed claim has a before and after number.

---------------------------------------------------------------------------------------------------

## 1. Architecture

Layers (a direction of dependencies, not four folders):

```
Presentation    QML: components, visual state, animation, gestures, focus
     |
Services        services/*.qml singletons: the shell's API; orchestrate, hold no I/O
     |
Core            oblio-core (C++): models, state, invariants, file/D-Bus/IPC adapters
     |
Platform        Hyprland (+ windows.lua), filesystem, D-Bus services, GIO
```

- Dependencies point down only. QML never knows how a D-Bus call or a Hyprland dispatch is built; a
  service never knows how a dock item is drawn; core never depends on QML. [A 1.1, B 1]
- Every subsystem has one reason to exist and a written contract (what it owns, what it exposes, how
  it fails). [A 1.1, 2.4]
- One canonical entry point per operation (windows: services/Windows.qml → windows.lua; nothing else
  dispatches window actions). [A 9, AGENTS.md contract]
- No god objects (no MainController, no App singleton holding everything), no circular service
  dependencies, no component reaching into an unrelated component's properties. [A 1.1, 2.5]
- No abstraction without a real boundary: no interface with one implementation "for later", no
  generic compositor layer for compositors Oblio doesn't support. 40 interfaces to replace 40 calls is
  worse. [A 1.1, 4.1]
- Classes: a class when there is an invariant to keep, a struct when fields vary independently;
  neither god objects nor one class per trivial calculation. [A 1.2, CG C.2]

## 2. State

- Every piece of authoritative state has exactly one owner; everything else is a projection of it.
  [A 1.3]
  | State | Owner |
  |---|---|
  | Windows, focus, workspaces | Hyprland; Oblio's window phases, saved places, timings: windows.lua |
  | Settings | services/Settings.qml (settings.json), Hyprland parts written to settings.lua |
  | Desktop files | the Desktop folder on disk; positions: desktop.json via Desktop |
  | Pinned apps, dock order | Settings |
  | Notification history | services/Notifications.qml (later oblio-core) |
  | Hover, press, animation progress, temporary selection highlight | the QML component |
- Flow is intent → request → observe → update: QML expresses an intention, the owner issues the
  request, the result is observed from the platform, the model updates, QML reacts. QML never decides
  a thing happened because a button was clicked. [A 1.3]
- Optimistic UI only with a reconciliation path and a deadline (the genie flight: every phase ends by
  report or deadline, `finish()` puts the window where it truly is). [A 1.3, AGENTS.md]
- Mutually exclusive states are one enum / one phase, not a set of booleans: invalid combinations must
  be unrepresentable (windows.lua's `s.fx` phases are the model). Keep apart: what the platform says,
  what the shell requested, what the shell remembers for later. [A 1.4]
- No business rule in two places (QML and C++, or two services). No cache without written invalidation.
  [A 1.3]
- No delegate holds state that must survive: delegates are created and destroyed; state lives in the
  model. [A 3.4, B 4]

## 3. C++ (oblio-core)

Ownership and lifetime
- RAII for every resource (fds, watchers, threads, D-Bus watchers, processes, locks). [A 2.1, CG R.1]
- QObject parent where it states the real lifetime; `std::unique_ptr` for non-QObjects;
  `std::shared_ptr` only for truly shared ownership; `QPointer` to observe a QObject that may die
  independently; raw pointers and references never own. No naked new/delete. Never both a parent and a
  smart pointer on one object. [A 2.1-2.2, CG R.3, R.11, R.20-R.24]
- For every long-lived object, it is written down who creates, owns and destroys it. [A 2.2]
- QObjects handed to QML: parented or `CppOwnership`, never left to the JS garbage collector by
  accident; prefer exposing data (models, values) over objects. A service must never die while QML
  still holds it. [A 2.2, B 3]
- Rule of zero; all-five-or-none otherwise; QObjects are never copied. [CG C.20, C.21]
- No static QObjects, no globals with constructors; process-wide state survives Quickshell reloads
  (section 8), so keep it to nothing. [B 6]

Interfaces
- Strongly typed: `minimize(WindowId)`, not `perform(QString action, QVariant data)`. Enums for finite
  sets, typed ids for entities, `enum class` instead of bool parameters. No `void*`, no public mutable
  members, no QVariant where a type exists. [A 2.3, B 7]
- Expose to QML only what QML uses; every Q_INVOKABLE is API. [A 2.3]
- Every operation states: inputs, preconditions, whether it is sync or async, whether it can fail and
  how failure arrives. Calling a function never implies the result happened. [A 2.4]
- `const` by default; cheap types by value, others by `const&`; return values over out-parameters;
  `explicit` single-argument constructors; `override` on overrides; no C-style casts, `qobject_cast`
  for QObjects. [B 7]

Errors
- No exceptions (Qt convention): `[[nodiscard]]` results, error signals or an error property for
  async work. Never swallow a failure silently; never log per event in hot paths. [A 2.4, B 8]
- `Q_LOGGING_CATEGORY` per area (`oblio.core.desktop`), warnings on by default, debug via
  `QT_LOGGING_RULES`. [A 6, B 8]
- Fail soft at runtime (a missing service disables one feature, never the shell), loud at build and test
  time. [A 6, B 8]

Qt specifics
- 4-argument `connect` with a context object; lambdas that run later capture by value (never locals by
  reference); no `[=]` in members. [B 6]
- `std::as_const` when range-iterating Qt containers; no `keys()`/`values()` just to loop; `reserve`
  known sizes; `u"..."_s` literals; never `auto` on a QString concatenation. [B 7]
- Build with `QT_NO_CAST_FROM_ASCII`, `QT_NO_CAST_TO_ASCII`, `QT_NO_KEYWORDS`, `-Wall -Wextra
  -Wpedantic -Wshadow`; `-Werror` in the test build. [B 2]
- No magic numbers; small functions with one job. [CG ES.45, F.2]

## 4. The QML ↔ C++ boundary

- Register with `qt_add_qml_module` + `QML_ELEMENT` / `QML_SINGLETON` / `QML_UNCREATABLE`; AUTOMOC on
  (it produces the .qmltypes tooling needs); `DEPENDENCIES` filled in; directories match the URI
  (`Oblio/Core`); no versioning. [A 3.5, B 2]
- Public Qt API only (survives Qt patch updates); a rebuild stamp of sources + `pacman -Q qt6-base
  qt6-declarative quickshell` rebuilds after any update; built in a temp dir, installed atomically
  (like oblio-glass). [B 2]
- Loading: tested with the real .so (2026-12-08): `QML_IMPORT_PATH` in qs's environment, set by the launch
  line (`oblio.qs`). `//@ pragma Env QML_IMPORT_PATH=<dir>` works only with an absolute path (it takes `$HOME`
  and `~` literally), so it is used only in test copies. [B 2, OBLIO-CORE.md]
- No context properties. No C++ reaching into QML (`findChild`, objectName, setting item properties).
  QML displays what typed C++ exposes. [A 3.5, B 3]
- Properties: typed, `NOTIFY <name>Changed` emitted only on real change, `CONSTANT` when fixed,
  `FINAL` when not overridden; `BINDABLE` only following its rules (trivial getter/setter, one write,
  update groups). [B 3]
- Data: lists of rows are models, never `QList`/`QVariantList` properties (copied whole on every access);
  `Q_GADGET` values small. [B 3]
- Singletons: one per domain (Desktop, Network, Notifications...), each the single owner of its state;
  no singleton that collects other singletons; reusable controls get their data through required
  properties instead of reaching for a singleton. [A 2.5, B 1]
- Note: Quickshell owns the QQmlEngine, so engine-level APIs (`setInitialProperties`,
  `setContextProperty`, custom engine setup) aren't available to the shell anyway. [B 2, QS source]

## 5. Models

- QAbstractListModel for everything large, changing or system-backed (desktop files, windows if ever
  moved, notifications); stable identity per row; stable role names that match delegates' required
  properties. [A 3.6, B 4]
- Exact change calls: begin/endInsertRows, begin/endRemoveRows, `dataChanged` with only the changed
  roles. Never a reset for a small change. [A 3.6, B 4]
- Changes applied on the GUI thread only; bursts coalesced into one update per tick. [B 4]
- `QAbstractItemModelTester` on every model in tests. [B 4]

## 6. QML

- Declarative first: bindings describe relationships; no assigning over a binding; no state computed in
  several handlers; little `Component.onCompleted`; no binding loops; no hidden dependencies. [A 3.1, B 9]
- Typed everything: properties (never `var` without reason), function parameters and returns. [A 3.2, B 9]
- `pragma ComponentBehavior: Bound` in files with delegates; model data through `required property`;
  qualified access (`root.x`); `function onX()` in Connections. [B 9]
- Small, cohesive components: a file per meaningful thing, no 1000-line files, no one huge root item,
  no splitting trivial visuals into dozens of files. [A 3.3]
- Interaction signals (`moved`, `activated`) for user intent, not `valueChanged`. [B 9]
- Lazy: Loader/LazyLoader for anything not always shown; not around trivial items. [B 9]
- Delegates minimal: few items and bindings, anchors, no clip, no effects, no Layouts. ListView for long
  lists, Repeater for short fixed ones. [A 3.7, B 9]
- Layouts: anchors for simple relations, Layouts only where children must resize, never anchors on a
  Layout's direct child, no needless nesting. [A 3.7, B 9]
- Keep JS out of per-frame paths; Animator types for render-thread animation; no `eval`/`with`/loose
  `==`; never call `gc()`. [B 9]
- Images: `sourceSize` = shown size, `asynchronous: true`; text: PlainText. [B 9]
- Every duration through Theme.ms; every bar ratio through BarWidgets.metrics (AGENTS.md: one source).

## 7. Threads, async and system integration

- The GUI thread never waits: no sleep, no blocking file reads of unknown size, no blocking D-Bus
  `call()`, no `waitForFinished`, no `processEvents()`/local event loops. [A 2.6, B 5]
- Event-driven first: Hyprland events, D-Bus signals (PropertiesChanged...), inotify/GFileMonitor;
  polling only as a recovery reconciliation or while a widget is shown, with coarse timers. [A 4.2, B 5]
- No thread unless needed. When needed: QtConcurrent/QThreadPool for one-shot jobs, a worker object +
  moveToThread for long-lived ones; never QThread subclasses with slots; queued signals only; pass
  immutable snapshots by value; never touch QML objects or models off the GUI thread; clean shutdown
  (interrupt, quit, wait). [A 2.6, B 5]
- GLib/GIO async works in Qt's loop here (tested: QtCore links GLib); no second GMainLoop. [B 5]
- Each external system behind one adapter: Hyprland (Windows.qml ↔ windows.lua), iwd/networkd,
  BlueZ, the file system. Protocol strings are built in exactly one place; that place handles
  disconnects and reconnects. [A 4.1]
- Processes, when a library call can't do it: `QProcess`/`Quickshell.Process` with a program and an
  argument list, never a shell string with interpolated values; no `system()`; no hard-coded paths;
  check the exit status (a started process is not a finished job); tie it to the shell's life
  (`setpriv --pdeathsig`); never secrets in arguments. [A 4.3, B 12]
- Files: re-read only what changed; watch the parent too; write with `QSaveFile` (or temp + rename);
  paths from `QStandardPaths` / XDG variables, never hard-coded homes. [A 4.4, B 12]
- Settings: one owner, defaults, validation of what's read, explicit behaviour when missing or corrupt,
  migrations when the format changes. [A 4.4]

## 8. Lifecycle and reliability

- Startup: services start in a known order; a missing or failing subsystem (no Hyprland IPC yet, no
  iwd, a corrupt settings file) degrades that feature only, and says so in the log. [A 6]
- Runtime: duplicate and out-of-order events are harmless (idempotent updates, phase numbers like
  windows.lua's); stale entries are removed; overlapping requests are finished or rejected, never
  interleaved (finish_running). [A 6]
- Reload (Quickshell): every reload builds a new engine and new singletons, then destroys the old ones.
  So: cheap construction, destructors that stop every watcher, timer, thread and process; process-wide
  state is never assumed fresh. Test: N reloads, thread/fd count and RSS stay flat. [B 6]
- Shutdown: sockets closed, background work stopped, nothing half-written (QSaveFile); a killed qs
  leaves no orphans and no corrupt state. [A 6, B 6]
- Never cut the user off: no session restarts, no network changes, nested Hyprlands only through the
  host (AGENTS.md hard rule).

## 9. Performance and measuring

- Measure first, change, measure again; write the numbers down. No optimisation by feel. [A 5.1, B 15]
- What to measure: frame time (`QSG_RENDER_TIMING`, QML Profiler), shell CPU idle and busy (`pidstat`),
  wakeups, RSS (and heaptrack for C++, `qt.qml.gc.statistics` for JS), cold start to first frame. [B 15]
- Lightness budget: every new package, process, thread, timer and watcher has to justify itself; one
  process (qs), no helper process per action. [B 1, A 9]
- Keep the look: performance work targets measured bottlenecks, never removes the effects that make
  Oblio Oblio. [A 5.2]

## 10. Rendering

- `visible: false` to hide (not `opacity: 0`); nothing invisible keeps animating. [A 5.2, B 10]
- `clip` only where content overflows, never in delegates; elide text. [B 10]
- Effects (`layer.enabled`, MultiEffect, ShaderEffectSource) per group, not per item; glass and blur
  stay in oblio-glass on the compositor side. [A 5.2, B 10]
- Few overlapping translucent items; dynamic items next to static ones get their own
  `mutabilityGroup`. [B 10]
- Diagnose with `QSG_VISUALIZE` (overdraw, batches, clip, changes) and `QSG_RENDERER_DEBUG=render` in the
  nested harness. [B 10]

## 11. Build and tools

| Tool | Rule |
|---|---|
| CMake + `qt_add_qml_module` | the one build for oblio-core |
| clang-format / qmlformat | one formatting each; run before committing |
| clang-tidy (bugprone, cppcoreguidelines, modernize, performance) + clazy (level0+1) | C++ checks |
| qmllint (`.qmllint.ini`: unqualified, required, missing-property, unresolved-type, import, incompatible-type as errors) + qmlls | QML checks |
| ASan + UBSan (always in tests), TSan (threaded code) | runtime checks |
| QML Profiler, QSG_* env vars, perf, heaptrack | measurement |

Introduce them with the code they check, not all at once (cmake, clang and clazy aren't installed yet;
setup's build deps grow only by what the module needs). [A 8]

## 12. Testing

| Level | What | Where |
|---|---|---|
| Unit | C++ classes, state transitions, parsers (QTest, data-driven, QSignalSpy waits, `failOnWarning`) | no Hyprland needed |
| Model | `QAbstractItemModelTester` on every model | unit |
| Integration | services + adapters against fakes (a fake Hyprland event stream, a temp folder, a private D-Bus) | unit build |
| Functional | real behaviour in the nested harness and the VM (minimize/restore, pin, file bursts, Wi-Fi lab, reload loops, kill mid-copy) | harness |
| Benchmark | hot paths with QBENCHMARK, kept stable | separate folder |

- Business logic is testable without a real Hyprland session (fake adapter); the real integration is
  tested separately in the harness. [A 7]
- Tests restore global state (RAII/qScopeGuard), wait on signals not fixed delays, print no warnings.
  [B 14]
- The cases that must exist: pin/unpin, launch, switch, minimize/restore with saved places,
  tiled/floating toggle, windows vanishing mid-animation, duplicate/out-of-order events, IPC
  disconnect/reconnect, settings load/save/corrupt, file bursts, N reloads. [A 7, B 14]
- Tested, not assumed: anything that couldn't be tested is said so (AGENTS.md).

## 13. The enforced checklist

Architecture: one responsibility per subsystem · dependencies point down · one owner per state · one
entry point per operation · no cycles · no duplicate logic · no speculative abstraction.

State: enums/phases not boolean piles · intent → request → observe → update · optimistic UI only with
reconciliation and a deadline · delegates hold no durable state.

C++: RAII · explicit ownership (parent / unique_ptr / QPointer) · typed interfaces · no exceptions,
no silent failures · context-object connects · no globals · public Qt API only.

QML: declarative bindings · typed properties and functions · Bound + required properties · qualified
access · small components · lazy loading · minimal delegates · no business logic in visuals · no C++
poking at items.

System: GUI thread never blocks · events over polling · one adapter per external system · argument
lists not shell strings · QSaveFile · XDG paths · survive disconnects and reloads.

Quality: measure before and after · lint and format · sanitizers in tests · unit + model + integration +
functional tests · no new dependency without a reason.

## 14. Where A and B differed, and the call

| Topic | A | B | Decision |
|---|---|---|---|
| Singletons | minimise; prefer passing dependencies | services/ singletons are the shell's API; Qt recommends QML_SINGLETON for app-wide services | One singleton per domain, single owner of its state; no aggregate singleton; reusable controls take required properties |
| Window state owner | Hyprland authoritative, C++ adapter + model for windows | windows.lua owns window logic; not moving to C++ (OBLIO-CORE.md) | Hyprland is the truth; windows.lua is the window subsystem and its adapter; the shell is a projection. No C++ window model unless measurements ask for it |
| Error mechanism | signals, return types, error objects or exceptions per convention | no exceptions (Qt convention) | No exceptions; `[[nodiscard]]` results and error signals/properties |
| Init APIs | `setInitialProperties`, `setContextProperty` to avoid | Quickshell owns the engine | Engine APIs don't apply; required properties + singletons |
| Depth on Qt specifics | principles | concrete rules (threads, reload, rendering, data copies) | Both: A's principles framed, B's rules as the how |
| Tools | introduce gradually | full list | Full list as the target, introduced with the code it checks |
| Performance | profile first, keep the look | measured numbers, lightness budget | Profile first, keep the look, every package/process/timer justifies itself |
| Lifecycle | startup/runtime/shutdown questions | Quickshell reload recreates engines | Both: plus N-reload leak tests |

## Sources

- [BP] Qt 6: Best Practices for QML and Qt Quick — https://doc.qt.io/qt-6/qtquick-bestpractices.html
- [PERF] Qt 6: QML Performance Considerations — https://doc.qt.io/qt-6/qtquick-performance.html
- [CC] Qt 6: QML Coding Conventions — https://doc.qt.io/qt-6/qml-codingconventions.html
- [INT] Qt 6: C++/QML integration — https://doc.qt.io/qt-6/qtqml-cppintegration-overview.html,
  https://doc.qt.io/qt-6/qtqml-cppintegration-definetypes.html,
  https://doc.qt.io/qt-6/qtqml-cppintegration-exposecppattributes.html
- [DATA] Qt 6: Data type conversion — https://doc.qt.io/qt-6/qtqml-cppintegration-data.html
- [MOD] Qt 6: Writing QML modules / qt_add_qml_module — https://doc.qt.io/qt-6/qtqml-writing-a-module.html,
  https://doc.qt.io/qt-6/qt-add-qml-module.html
- [PRAGMA] Qt 6: QML document structure (pragmas) — https://doc.qt.io/qt-6/qtqml-documents-structure.html;
  object attributes (required properties) — https://doc.qt.io/qt-6/qtqml-syntax-objectattributes.html
- [LINT] Qt 6: qmllint and its warnings — https://doc.qt.io/qt-6/qtqml-tooling-qmllint.html,
  https://doc.qt.io/qt-6/qmllint-warnings-and-errors.html
- [BIND] Qt 6: Bindable properties — https://doc.qt.io/qt-6/bindableproperties.html, https://doc.qt.io/qt-6/qproperty.html
- [GC] Qt 6: JS memory management — https://doc.qt.io/qt-6/qtqml-javascript-memory.html
- [THR] Qt 6: Threads and QObjects, threading technologies, QThread —
  https://doc.qt.io/qt-6/threads-qobject.html, https://doc.qt.io/qt-6/threads-technologies.html,
  https://doc.qt.io/qt-6/qthread.html; [THR-SYNC] https://doc.qt.io/qt-6/threads-synchronizing.html
- [THR-WIKI] Qt wiki: QThreads general usage — https://wiki.qt.io/QThreads_general_usage
- [THR-EX] Qt 6 example: threaded song list model — https://doc.qt.io/qt-6/qtquick-models-threadedsonglist-example.html
- [SG] Qt 6: Scene graph and its renderer — https://doc.qt.io/qt-6/qtquick-visualcanvas-scenegraph.html,
  https://doc.qt.io/qt-6/qtquick-visualcanvas-scenegraph-renderer.html
- [TEST] [QTEST] [MODELTEST] Qt Test — https://doc.qt.io/qt-6/qtest-overview.html,
  https://doc.qt.io/qt-6/qttest-best-practices.html, https://doc.qt.io/qt-6/qsignalspy.html,
  https://doc.qt.io/qt-6/qtquicktest-index.html, https://doc.qt.io/qt-6/qabstractitemmodeltester.html
- [DBUS] Qt D-Bus — https://doc.qt.io/qt-6/qtdbus-index.html, https://doc.qt.io/qt-6/qdbusabstractinterface.html
- [QtAPI] Qt wiki: API Design Principles — https://wiki.qt.io/API_Design_Principles
- [QtCC] Qt wiki: Coding Conventions — https://wiki.qt.io/Coding_Conventions
- [clazy] KDAB: 32 Qt best practices with clazy; 13 signal/slot mistakes —
  https://www.kdab.com/uncovering-32-qt-best-practices-compile-time-clazy/,
  https://www.kdab.com/nailing-13-signal-slot-mistakes-clazy-1-3/
- [CG] C++ Core Guidelines — https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines
- [KDE] KDE Library Code Policy, Frameworks Coding Style — https://community.kde.org/Policies/Library_Code_Policy,
  https://community.kde.org/Policies/Frameworks_Coding_Style
- [QS-BUILD] [QS-FAQ] [QS-SRC] Quickshell: BUILD.md, HACKING.md, FAQ, src/core/generation.cpp —
  https://git.outfoxxed.me/quickshell/quickshell, https://quickshell.org/docs/v0.3.2/guide/faq,
  https://quickshell.org/docs/v0.3.2/guide/advanced
- [GLIB-forum] Qt forum on the GLib event dispatcher — https://forum.qt.io/topic/104299/integration-with-glib-event-loop
