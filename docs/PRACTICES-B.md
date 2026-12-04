# QML / C++ best practices (B)

Research notes for Oblio's shell and oblio-core, written 2026-12-03 against what runs here: Qt 6.12.0,
Quickshell 0.3.2, C++20. Every rule says what to do or avoid and why. The source is in brackets; the
list of sources is at the end. [tested] = checked on the laptop.

Goal behind all of it: a shell that is light (little CPU, memory, wakeups), smooth (no frame ever
waits for I/O) and simple (one way to do each thing).

---------------------------------------------------------------------------------------------------

## 1. Where things belong

| Belongs in QML | Belongs in C++ (oblio-core) |
|---|---|
| Layout, looks, animation, gestures, focus | File system, D-Bus, sockets, parsing, process-free I/O |
| Small static lists (a menu's entries) | Large or changing data sets: models (QAbstractListModel) |
| Glue: bindings from a service to a control | Anything that can block, or costs more than ~1 ms |
| State of one control | State shared by the whole shell (one owner) |

- DO keep business logic in C++ and the UI in QML; QML is for declarative UI, C++ for heavy work. [BP]
- DO make C++ types unaware of QML: push data in (properties, required properties, singletons), never
  look QML objects up from C++ by objectName (a QML refactor silently breaks it). [BP]
- DO keep the shell's services/ singletons as the API the rest of the shell sees; let them wrap C++
  types. Callers don't change when the inside moves to C++. (OBLIO-CORE.md, consistent with [BP])
- AVOID moving logic to C++ "because C++ is faster" without a measurement: the QML compiler makes
  simple bindings and typed functions fast, sometimes faster than a call into C++. [PERF 6.8+]
- AVOID one process per widget or per job: one process uses far less memory. [QS-FAQ] In C++ the same
  rule means: no helper processes (gio, busctl, sh) for work a library call can do.

## 2. Building the module

- DO use CMake with `qt_standard_project_setup(REQUIRES 6.x)` and one `qt_add_qml_module` per module;
  it generates qmldir, .qmltypes, the plugin and registration. Manual `qmlRegisterType` is legacy. [MOD]
- DO register types declaratively with `QML_ELEMENT` / `QML_NAMED_ELEMENT` / `QML_SINGLETON` /
  `QML_UNCREATABLE` / `QML_VALUE_TYPE` from `<QtQml/qqmlregistration.h>`. Only registered types can be
  analysed at compile time (qmllint, compiler, qmlls). [INT]
- DO keep AUTOMOC on: .qmltypes is generated from moc output. Without .qmltypes, tooling is blind. [MOD]
- DO list C++-level dependencies in `DEPENDENCIES` (e.g. QtQuick when subclassing QQuickItem), or lint
  and compilation fail in confusing ways. [MOD]
- DO match directory names to the URI exactly (`Oblio.Core` → `Oblio/Core/`, case included): the
  engine finds a module by its path. [MOD]
- DO use a separate backing library + trivial plugin (the default); don't rename the plugin's output
  (it is written into qmldir). [MOD]
- AVOID versioning (`VERSION` other than a plain 1.0, `QML_ADDED_IN_VERSION`, `REVISION`): the docs call
  it fragile; the shell and module ship together. [MOD]
- AVOID `NO_GENERATE_QMLTYPES`, `NO_LINT`, `NO_IMPORT_SCAN` without a concrete reason. [MOD]
- DO use only public Qt API (QAbstractListModel, QML_ELEMENT, QtDBus, QThread, QtConcurrent).
  Quickshell itself uses private Qt API and must be rebuilt for every Qt release, or it crashes on an
  ABI mismatch [QS-BUILD]; a public-API module survives Qt patch releases, but a rebuild stamp
  (sources + `pacman -Q qt6-base qt6-declarative quickshell`) still rebuilds it after any update.
- Loading into Quickshell: Quickshell statically links its own modules and documents no plugin API
  [QS-BUILD], but its engine is a normal QQmlEngine. **[tested]** A module outside the shell loads with
  `QML_IMPORT_PATH=<dir>` in qs's environment, and equally with `//@ pragma Env QML_IMPORT_PATH=<dir>` at
  the top of shell.qml (one place, travels with the shell); without either: "module ... is not
  installed". Tested with a QML-only module; a C++ plugin is found through the same qmldir lookup
  (still to test with the real .so).
- DO build in a temp dir and install atomically (write next to the target, rename over it), like the
  glass plugin: a running qs must never see a half-written .so.
- DO turn on warnings: `-Wall -Wextra -Wpedantic -Wshadow -Wold-style-cast -Wconversion` (the last two at
  least as warnings), and `-Werror` in the CI/test build only. [KDE, QtCC]
- DO compile with `QT_NO_CAST_FROM_ASCII`, `QT_NO_CAST_TO_ASCII`, `QT_NO_KEYWORDS` (use Q_SIGNALS /
  Q_SLOTS / Q_EMIT): catches accidental encoding conversions and macro clashes (e.g. with GLib's
  `signals`). [KDE]

## 3. Exposing C++ to QML

Registration
- DO prefer a registered singleton (app-wide service) or an instantiable type (QML creates and
  configures it). [INT]
- AVOID context properties (`setContextProperty`): the docs say they "should be avoided"; tooling can't
  see them, and they don't reach Bound delegates. [INT, PRAGMA]
- DO derive every registered type from QObject (Q_GADGET for value types); visual items from QQuickItem.
- DO use `QML_UNCREATABLE("reason")` for types QML may see but not create (enums, results). [INT]

Properties
- DO give every non-CONSTANT property a NOTIFY signal named `<name>Changed`; without it bindings never
  update and QML warns. [INT, clazy qproperty-without-notify]
- DO emit NOTIFY only when the value really changed: every emit re-evaluates every binding on it. [INT]
- DO mark properties set once `CONSTANT` (no notification cost). [INT]
- DO mark properties and invokables `FINAL` when not meant to be overridden: lets the QML compiler
  trust the type, and avoids shadowing surprises. [INT]
- CONSIDER `BINDABLE` (Q_OBJECT_BINDABLE_PROPERTY): the QML engine then tracks it directly instead of
  relying on signals. Rules when you do: getter only reads, setter only writes (logic in a setter does
  not run when a binding writes); no intermediate writes (each one notifies); compute in a local, write
  once; group related writes with `QScopedPropertyUpdateGroup` so observers never see a half-updated
  object; non-bindable values read inside a binding are silently not tracked; bindable properties
  are not thread-safe. [BIND]
- AVOID `typedef`/`using` aliases in Q_PROPERTY types: they confuse moc. [INT]
- DO keep grouped sub-objects read-only and created before QML touches them (else "Cannot set properties
  on ... as it is null"). [INT]

Methods and signals
- DO expose actions as `Q_INVOKABLE` (or public slots); keep them non-blocking: start the work, report
  through a signal or a property change. [INT, PERF]
- AVOID a function call per frame or per delegate from a binding when a property would do: properties
  are cached and change-tracked, calls are re-run on every evaluation. [PERF]
- DO declare enums with `Q_ENUM` (scoped `enum class`), capitalised values. [INT, CG Enum.3]
- DO register non-builtin signal argument types; an unregistered type arrives in QML as nothing,
  silently. [INT]

Data crossing the boundary
- KNOW the copies: `QVariantList` / `QVariantMap` convert to JS on every crossing; a `QList<T>` property
  is a value (sequence) type: reading or writing one element copies the whole list. Large or changing
  lists belong in a model, never in a list property. [DATA, PERF]
- DO use `QQmlListProperty<T>` for lists of QObjects, a QAbstractListModel for data rows. [INT]
- DO keep `Q_GADGET` value types small (QML copies them on every sub-property write). [DATA]
- Ownership: QObjects returned from an invokable become JS-owned (the GC may delete them) unless they
  have a parent or `QQmlEngine::setObjectOwnership(obj, CppOwnership)`. Give them a parent. [DATA, GC]
- AVOID handing QML QObjects whose lifetime C++ doesn't control; prefer exposing data (models,
  gadgets, plain values) over handing out objects.

## 4. Models

- DO subclass `QAbstractListModel` for lists QML shows; implement `rowCount`, `data`, `roleNames`
  (stable role names = what delegates' required properties bind to). [INT, BP]
- DO update models with the exact begin/end calls (`beginInsertRows`/`endInsertRows`,
  `beginRemoveRows`, `dataChanged` with the changed roles only); never `beginResetModel` for a small
  change: a reset rebuilds every delegate (the same lesson as FolderListModel in DESKTOP.md). [MODELTEST]
- DO apply model changes on the GUI thread only; fetch/compute in a worker, deliver results by queued
  signal, insert on the GUI thread. [THREAD-EX, forum consensus]
- DO batch: coalesce many file events into one model update per frame/tick (the desktop already
  debounces gio info by 100 ms).
- DO run `QAbstractItemModelTester` over every model in tests: it re-checks invariants on every change.
  [MODELTEST]
- AVOID storing state in delegates (they are created and destroyed while scrolling); store it in the
  model. [BP]

## 5. Threads and async I/O

Golden rule: the GUI thread (bar, dock, desktop, notifications, all on one thread) never waits. Budget
per frame at 165 Hz is ~6 ms, of which QML's own work takes some. [PERF]

- NEVER block the GUI thread: no synchronous file reads of unknown size, no blocking D-Bus `call()`
  (default timeout ~25 s), no `waitForFinished`, no `QThread::sleep`. [PERF, DBUS]
- NEVER spin a local `QEventLoop` or `processEvents()` from code QML calls: bindings and animations
  keep running and can destroy the very objects your loop is in. [PERF]
- DO use the worker-object pattern for long-lived background work: QObject worker, `moveToThread`,
  talk only through queued signals/slots; `thread.started → worker.start`, `worker.finished →
  thread.quit`, `finished → deleteLater`. [THR]
- DO use `QtConcurrent::run` / `QThreadPool` for one-shot jobs (parse a file, read a folder),
  returning a QFuture; watch it with QFutureWatcher or `.then(context, ...)` so the result lands on the
  GUI thread. [THR]
- AVOID subclassing QThread for workers: its slots run in the OLD thread (clazy thread-with-slots). [THR]
- AVOID creating children in a worker's constructor (they belong to the wrong thread); create them in
  the slot that runs in the worker thread. [THR-WIKI]
- NEVER touch QML/Qt Quick objects or the model from a worker thread. [THR]
- NEVER `delete` an object owned by another thread; `deleteLater()`. [THR]
- DO shut down cleanly: `requestInterruption()` / `quit()`, then `wait()`; a QThread deleted while
  running crashes. [THR]
- AVOID `terminate()` (locks stay held, data half written). [THR]
- AVOID `BlockingQueuedConnection` unless you are certain the threads differ (same thread = deadlock). [THR]
- DO share as little as possible: pass results by value (implicitly shared Qt containers are cheap to
  copy) instead of sharing data under a mutex. When a lock is needed: RAII (`QMutexLocker`,
  `std::scoped_lock`), short critical sections, never call unknown code (callbacks, signals with
  direct connections) while holding it. [THR-SYNC, CG CP.20-CP.43]
- Prefer event-driven I/O on the GUI thread over threads when the OS offers it: inotify via
  QSocketNotifier, D-Bus signals, GIO async calls. No thread needed, no locks, wakeups only when
  something happens.
- GLib: **[tested]** QtCore here links GLib, so Qt runs GLib's main loop (unless `QT_NO_GLIB` is set);
  GIO async calls and GFileMonitor on the default main context are dispatched inside Qt's event loop.
  Don't start a second GMainLoop. [GLIB-forum]
- Timers: no polling where a signal exists. When polling is unavoidable, poll only while someone
  watches (Network.qml already does), and use coarse timers (`Qt::VeryCoarseTimer`) for anything
  measured in seconds, so the CPU can sleep.

## 6. Lifetime, ownership and Quickshell's reload

- DO express ownership in types: QObject parent for QObjects, `std::unique_ptr` for everything else;
  a raw pointer or reference never owns. No naked `new`/`delete` outside a parent assignment or
  make_unique. [CG R.1, R.3, R.11, R.20, R.21]
- DO follow the rule of zero; if you write one of destructor/copy/move, write or delete all five.
  QObjects are never copied. [CG C.20, C.21]
- DO use the 4-argument `connect(sender, signal, context, lambda)`: the connection dies with the
  context object. The 3-argument lambda form outlives the receiver and crashes later. Note: with a
  context the connection is AutoConnection (queued across threads). [clazy connect-3arg-lambda]
- NEVER capture locals by reference in a lambda that runs later (connect, timers, D-Bus replies,
  futures): capture by value or `this` with a context. [CG F.53, clazy lambda-in-connect]
- AVOID `[=]` in member functions (it captures `this` implicitly). [CG F.54]
- Quickshell reload: every reload builds a NEW QQmlEngine and new singleton instances, then destroys
  the old engine [QS-SRC generation.cpp]. Consequences:
  - QML singletons from oblio-core are created again on every reload: construction must be cheap, and
    the destructor must stop watchers, timers and threads completely (no orphans, no duplicate
    watchers after ten reloads).
  - Process-wide C++ state (statics) survives reloads; keep it to nothing, or to caches that are safe to
    share. Never a static QObject. [KDE, QtCC]
  - Test: reload the shell N times, check thread count, fd count and RSS stay flat.

## 7. C++ language rules that matter most

- C++20, ISO C++ plus Qt's macros; no exceptions across Qt code (Qt doesn't use them; report failures
  through return values or error signals, `[[nodiscard]]` on results). [QtCC, CG E.27]
- `const` by default (variables, member functions, reference parameters). [CG Con.1-Con.4]
- Parameters: cheap types by value, others by `const&`; return values, not out-parameters; a struct
  for several outputs. [CG F.15-F.21]
- Initialise everything; `{}` initialisation; default member initialisers. [CG ES.20, ES.23, C.45]
- `explicit` single-argument constructors. [CG C.46, KDE]
- `enum class` over bools in signatures: `load(Recursive)` reads, `load(true)` doesn't (boolean
  parameter trap). [QtAPI]
- `override` (or `final`) on every override, never repeated `virtual`. [QtCC, CG C.128]
- No C-style casts; `qobject_cast` for QObjects, not dynamic_cast. [QtCC, KDE]
- No globals with constructors; `Q_GLOBAL_STATIC` if one is unavoidable. [QtCC]
- Qt containers: iterate a non-const Qt container with `std::as_const(c)` (range-for on a non-const
  shared container detaches = deep copy); don't call `keys()`/`values()` just to loop; `reserve()` when
  the size is known. [clazy range-loop, container-anti-pattern, reserve-candidates]
- Strings: `u"..."_s` / `QStringLiteral` for literals, `QLatin1StringView` for ASCII comparisons,
  `QAnyStringView` for parse-and-discard parameters; never `auto` on a `QString` concatenation (it's a
  QStringBuilder holding temporaries: crash). [QtAPI, clazy auto-unexpected-qstringbuilder]
- No magic numbers; named constants. [CG ES.45]
- Small functions, one job each; guard clauses. [CG F.2, F.3, F.56]

## 8. Errors and logging

- DO use `Q_LOGGING_CATEGORY` (`oblio.core.desktop`, ...), off below warning by default; debugging
  turns one category on with `QT_LOGGING_RULES` instead of adding prints.
- DO surface user-relevant failures to QML as a signal or an error property; the shell decides how to
  tell the user (a notification).
- DO fail soft at runtime (a broken folder, a missing service) and loud at build and test time.
- AVOID logging per event in hot paths (per file, per frame).

## 9. QML practices

Types and tooling
- DO type every property (`int`, `string`, `list<...>`, a QML type), not `var`: errors show at the
  declaration, the compiler can optimise, readers see the type. [BP]
- DO annotate function parameters and return types (`function f(a: int): string`): since Qt 6.7 they
  are enforced, and they let the compiler generate fast code. [PRAGMA]
- DO `pragma ComponentBehavior: Bound` in files with delegates, and pass model data through `required
  property` (named like the model's roles); outer ids then work inside delegates and tooling knows
  the types. The default will change to Bound in a future Qt. [PRAGMA]
- DO qualify access (`root.foo`, not a bare outer `foo`): unqualified lookups are slower and break when a
  type gains a same-named property. [CC, lint unqualified]
- DO use `function onFoo() {}` inside `Connections` (the `onFoo:` form there is deprecated). [lint]
- DO run qmllint with `unqualified`, `required`, `missing-property`, `unresolved-type`, `import`,
  `incompatible-type`, `read-only-property`, `duplicate-property-binding` as errors; qmlls in the editor.
  [LINT]

Bindings and JavaScript
- DO prefer declarative bindings over imperative assignments in `Component.onCompleted` (evaluated
  twice, kills the binding). [BP]
- DO keep bindings small: a binding re-runs whenever any property it reads changes. Move logic into a
  typed function or a C++ property. [PERF]
- DO cache value-type and property lookups in a local before loops; accumulate in a local, assign the
  property once. [PERF]
- AVOID JavaScript that runs per frame (script animations, per-frame timers): it runs on the GUI thread
  and drops frames. Animator types (OpacityAnimator, XAnimator, ...) run on the render thread. [PERF, SG]
- AVOID `eval`, `with`, `delete` on objects, loose `==`. [PERF, LINT]
- DO react to user intent with interaction signals (`moved`, `activated`), not `valueChanged` (which also
  fires on programmatic changes and causes loops). [BP]
- DO use a QObject singleton instead of `.pragma library` JS for shared state. [PERF]

Creating and destroying
- DO load lazily: `Loader { active: ... }` (or Quickshell's LazyLoader for non-Items) for anything not
  always shown (panels, popups, pages); unloading also stops its bindings. [PERF, QS-FAQ]
- AVOID a Loader around trivial items (each is an extra item and context). [PERF]
- DO keep delegates minimal: few items, few bindings, anchors over x/y bindings, no clip, no
  ShaderEffect, no Layouts inside. Extra parts load on demand. [PERF, BP]
- DO use ListView (reuses delegates, `reuseItems`) for long lists; Repeater only for short fixed ones.
  [PERF, QS-FAQ]
- DO define a reusable thing once as a component (file or inline `component`); many copies of an
  ad-hoc object with custom properties each create an implicit type. [PERF]
- DO destroy dynamically created objects with `destroy()`; never call `gc()` (blocks the GUI thread,
  100s of ms). [PERF]

Images and text
- DO set `sourceSize` to the displayed size (only that is decoded and kept), `asynchronous: true` for
  local images that may arrive a frame later. [PERF]
- DO use `Text.PlainText` unless styling is needed; never RichText. [PERF]
- DO prefer opaque images (JPEG, or PNG without alpha) where possible: one translucent pixel makes the
  whole image blended. [PERF, SG]

## 10. Rendering

- DO hide what isn't seen with `visible: false` (no CPU culling in the renderer; `opacity: 0` keeps the
  node and its cost). [SG]
- AVOID `clip: true` except where content truly overflows (it splits batches); never in delegates.
  Elide text instead of clipping it. [SG, PERF]
- AVOID `layer.enabled` / ShaderEffectSource / MultiEffect on things that change often: each is an
  offscreen render pass. One effect over a group beats one per item (the desktop names already learned
  this: 300 MultiEffects = 16 ms frames). [SG, AGENTS.md]
- DO keep overlapping translucent items few: they can't be batched. Target: few batches, several of
  them opaque. [SG]
- DO put frequently changing items in their own `mutabilityGroup` when they sit next to static ones (a
  ticking clock text). [SG]
- DO use `QSG_VISUALIZE=overdraw|batches|clip|changes`, `QSG_RENDERER_DEBUG=render`,
  `QSG_RENDER_TIMING=1`, `QSG_INFO=1` (nested harness) to find out instead of guessing. [SG]
- In C++ items: only QSG* objects inside `updatePaintNode()`; keep the sync phase short (the GUI thread
  is blocked during it). [SG]

## 11. Memory

- DO measure RSS before and after (+83 MB for 300 desktop files is the current baseline).
- DO free what isn't shown (Loaders, `sourceSize`, model rows not text blobs).
- KNOW: QML's GC is incremental since 6.8; JS-heavy code leaves garbage the GC collects in bursts.
  Fewer JS objects (no JS maps rebuilt per change) = fewer pauses. [GC]
- Quickshell recommends keeping jemalloc enabled (masks QML fragmentation); our C++ should avoid
  churn: reuse buffers, `reserve`, implicit sharing instead of copies. [QS-BUILD]

## 12. System interfaces

- D-Bus: async only on the GUI thread: `asyncCall` + `QDBusPendingCallWatcher` (parented) + a member
  slot or `this`-captured lambda; subscribe to signals (PropertiesChanged, InterfacesAdded) instead of
  polling. Generated proxies (`qdbusxml2cpp`) for stable interfaces. Check reply errors; `isValid()`
  doesn't mean the service exists. [DBUS]
- Files: watch, don't re-read: inotify/GFileMonitor; re-read only the changed entry. Watch the parent too
  (a deleted and re-created folder reports nothing). [AGENTS.md, DESKTOP.md]
- Writes: write to a temp file and rename (atomic); never leave a half-written state file. 
- Processes: when a helper process is truly needed, tie it to the shell's life (`setpriv --pdeathsig`
  or `prctl(PR_SET_PDEATHSIG)`) and never pass secrets as arguments (visible in /proc). [AGENTS.md, TODO]

## 13. Tooling

| Tool | Use |
|---|---|
| qmllint (`all_qmllint` target, `.qmllint.ini`) | every QML change; categories above as errors |
| qmlls | live lint in the editor; needs the .qmltypes of oblio-core on its import path |
| qmlformat | one formatting for QML |
| clang-format | one formatting for C++ |
| clang-tidy | `bugprone-*`, `cppcoreguidelines-*`, `modernize-*`, `performance-*`, `readability-*` (tuned) |
| clazy | Qt-specific mistakes (connects, containers, QString); level0 + level1 |
| ASan + UBSan | debug/test build, every test run |
| TSan | test build of anything threaded |
| QML Profiler / `QSG_*` env / perf / heaptrack | before optimising anything |

(Installed here: qmllint, qmlls, qmlformat. Not installed: cmake, clang, clazy.)

## 14. Testing

- DO unit-test C++ with QTest: one test class per production class, data-driven (`_data()` +
  `QFETCH`), self-contained functions, RAII/`qScopeGuard` to restore state. [TEST]
- DO wait on signals (`QSignalSpy::wait`, `QTRY_COMPARE`), never fixed `qWait` delays. [TEST]
- DO `QTest::failOnWarning()` in `init()`: a passing test prints no warnings. [TEST]
- DO run `QAbstractItemModelTester` on every model. [MODELTEST]
- DO benchmark hot paths with `QBENCHMARK` in a separate benchmarks folder; keep the measured code
  stable so numbers compare over time. [TEST]
- DO test QML pieces with Qt Quick Test (`TestCase`, `-platform offscreen`) where logic lives in QML.
  [QTEST]
- DO test against real Oblio conditions too: the nested harness, file bursts, reload loops, a killed qs
  mid-operation (AGENTS.md, OBLIO-CORE.md).

## 15. Measuring (before and after every change that claims speed)

- Frame time and GUI-thread blocking: `QSG_RENDER_TIMING=1`, QML Profiler, a 1-px grim sampler for
  visible timing.
- CPU: `pidstat -p <qs> 1`, idle and under load; wakeups: `perf stat -e sched:sched_wakeup`/powertop.
- Memory: RSS (`/proc/<pid>/status`), heaptrack for C++, `qt.qml.gc.statistics` for the JS heap.
- Start time: qs start to first frame, cold.
- Rule: optimise only what a measurement points at; record the numbers next to the change. [PERF, CG Per.6]

## 16. Anti-patterns at a glance

| Don't | Do |
|---|---|
| Helper process per action (gio, busctl, sh) | Library call (GIO, QtDBus) |
| Polling every N s | Signals / watchers; poll only while shown |
| Re-read the whole folder on any change | Re-read the changed entry |
| `beginResetModel` for one row | `beginInsertRows`/`dataChanged` |
| JS map rebuilt + ScriptModel | QAbstractListModel |
| `var` properties, untyped functions | Typed properties and annotations |
| Context properties | Singletons / required properties |
| Blocking D-Bus `call()` on GUI thread | `asyncCall` + watcher |
| `processEvents()` / local event loop | Async + signal |
| 3-arg `connect` with lambda | 4-arg with context |
| Lambda capturing locals by reference | Capture by value |
| QThread subclass with slots | Worker object + moveToThread |
| `opacity: 0` to hide | `visible: false` |
| `clip` in delegates | Elide / design without overflow |
| Effect per item | One effect per layer/group |
| Static QObject / global ctor | Owned by the singleton, Q_GLOBAL_STATIC if needed |
| Optimising by feel | Measure, change, measure |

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
