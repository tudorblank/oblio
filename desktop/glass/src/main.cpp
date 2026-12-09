#include "BackgroundDamageObserver.hpp"
#include "Diagnostics.hpp"
#include "Geometry.hpp"
#include "GlassDecoration.hpp"
#include "GlassLayerSurface.hpp"
#include "GlassRenderer.hpp"
#include "GlobalState.hpp"
#include "LoadGuard.hpp"
#include "LuaApi.hpp"
#include "Notify.hpp"
#include "PassElements.hpp"
#include "WindowGlass.hpp"

#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/pass/Pass.hpp>
#include <hyprland/src/render/Renderer.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <ranges>
#include <string>

namespace {

PLUGIN_DESCRIPTION_INFO description(std::string_view text) {
    return {std::string(PLUGIN_NAME), std::string(text), std::string(PLUGIN_AUTHOR), std::string(PLUGIN_VERSION)};
}

// A paused copy stays listed, with the reason as its description: an error would read as a broken plugin.
PLUGIN_DESCRIPTION_INFO pause(const LoadGuard::SVerdict& verdict) {
    notify(ENotice::Warning, "paused: " + verdict.message);
    return description(std::format("Paused ({}): {}", LoadGuard::reasonCode(verdict.reason), verdict.message));
}

// ── Events ───────────────────────────────────────────────────────────────────

void beginFrame(const PHLMONITOR& monitor) {
    ++g_state->frameSerial;
    g_state->hashedWindows.clear();
    g_state->dedupe.reset();
    // layers destroyed without a close
    std::erase_if(g_state->layers, [](const auto& entry) { return !entry.second->layer(); });
    // the setting it follows may change without a config reload
    BackgroundDamageObserver::refresh();
    // never in the middle of the pass
    g_state->shaders.init();
    if (!monitor)
        return;
    Diagnostics::add(Diagnostics::ECounter::Frames, monitor->m_id);
    g_state->monitorState(monitor->m_id).hash = 0;
    WindowGlass::hashFadeouts(monitor);
}

// All windows are drawn, the pass is not yet: a change reaches this frame's glass.
void endFrame(const Event::SRenderStageEvent& event) {
    if (const auto& monitor = event.monitor) {
        auto& state = g_state->monitorState(monitor->m_id);
        if (state.hash != state.lastHash) {
            state.lastHash = state.hash;
            g_state->sceneChanged(monitor);
        }
    }
    if (event.context && !g_state->layers.empty())
        g_pHyprRenderer->currentPass(event.context->get()).add(makeUnique<CGlassRedirectGuard>());
}

void onRenderStage(const Event::SRenderStageEvent& event) {
    switch (event.stage) {
        case RENDER_BEGIN: beginFrame(event.monitor); break;
        case RENDER_PRE_WINDOWS:
        case RENDER_POST_WINDOWS: g_state->dedupe.resetEpoch(); break;
        case RENDER_PRE_WINDOW:
            if (event.context)
                WindowGlass::beginWindow(event.context->get());
            break;
        case RENDER_POST_WINDOW: WindowGlass::endWindow(); break;
        case RENDER_LAST_MOMENT: endFrame(event); break;
        case RENDER_POST: g_state->dedupe.reset(); break;
        default: break;
    }
}

// The rim lights up around the pointer (pointer_glow): as it moves, only the part of a glass it
// left and the part it is on now are drawn again.
void onPointerMove(const Vector2D& pointer) {
    const auto around = [](const Vector2D& at) {
        constexpr double REACH = GlassRenderer::POINTER_REACH_PX;
        return CBox{at.x - REACH, at.y - REACH, 2 * REACH, 2 * REACH};
    };
    const std::array lit = {around(pointer), around(g_state->lastPointer)};
    g_state->lastPointer = pointer;
    const auto redraw = [&lit](const CBox& glass) {
        for (const auto& box : lit)
            if (const auto part = glass.intersection(box); !part.empty())
                g_pHyprRenderer->damageBox(part);
    };
    for (const auto& state : g_state->layers | std::views::values) {
        if (!state->shapes() || state->style().pointerGlow <= 0.0f)
            continue;
        const auto layer   = state->layer();
        const auto monitor = layer ? layer->m_monitor.lock() : nullptr;
        if (const auto box = state->glassBox(monitor))
            redraw(box->copy().scale(1.0 / monitor->m_scale).translate(monitor->m_position));
    }
    for (const auto& ref : g_state->decorations)
        if (const auto decoration = ref.lock(); decoration && decoration->glassed() && decoration->style().pointerGlow > 0.0f)
            if (const auto box = Geometry::windowGlobalBox(decoration->window(), 0.0f))
                redraw(*box);
}

void onWindowFullscreen(const PHLWINDOW& window) {
    if (!window)
        return;
    g_state->sceneChanged(window->m_monitor.lock());
    if (const auto decoration = WindowGlass::decorationOf(window))
        decoration->onFullscreenChanged();
}

void onLayerClosed(const PHLLS& layer) {
    if (!layer)
        return;
    // at once: its last glass would show for a frame while Hyprland fades its picture out
    g_state->layers.erase(layer.get());
    if (const auto monitor = layer->m_monitor.lock())
        g_pHyprRenderer->damageMonitor(monitor);
}

void onConfigReloaded() {
    LuaApi::endReload();
    BackgroundDamageObserver::refresh();
    // also what gives the windows that were open when the plugin loaded theirs: Hyprland reloads
    // its config after every load
    WindowGlass::syncAll();
}

void listen() {
    auto&      events = Event::bus()->m_events;
    const auto on     = [](auto& event, auto handler) { g_state->listeners.push_back(event.listen(std::move(handler))); };
    const auto windowChangesScene = [](const PHLWINDOW& window) {
        if (window)
            g_state->sceneChanged(window->m_monitor.lock());
    };

    on(events.render.stage, [](const Event::SRenderStageEvent& event) { onRenderStage(event); });
    on(events.input.mouse.move, [](const Vector2D& pointer, Event::SCallbackInfo&) { onPointerMove(pointer); });

    on(events.window.open, [](const PHLWINDOW& window) { WindowGlass::sync(window); });
    on(events.window.updateRules, [](const PHLWINDOW& window) { WindowGlass::sync(window); });
    on(events.window.close, [](const PHLWINDOW& window) { WindowGlass::forget(window); });
    on(events.window.fullscreen, [](const PHLWINDOW& window) { onWindowFullscreen(window); });
    on(events.window.active, [=](const PHLWINDOW& window, Desktop::eFocusReason) { windowChangesScene(window); });
    on(events.window.moveToWorkspace, [=](const PHLWINDOW& window, const PHLWORKSPACE&) { windowChangesScene(window); });
    on(events.workspace.active, [](const PHLWORKSPACE& workspace) {
        if (workspace)
            g_state->sceneChanged(workspace->m_monitor.lock());
    });
    on(events.layer.closed, [](const PHLLS& layer) { onLayerClosed(layer); });

    // a mode, scale or transform change moves no box, only what is behind it
    on(events.monitor.layoutChanged, [] { g_state->allScenesChanged(); });
    on(events.monitor.removed, [](const PHLMONITOR& monitor) { g_state->forgetMonitor(monitor); });

    on(events.config.preReload, [] { LuaApi::beginReload(); });
    on(events.config.reloaded, [] { onConfigReloaded(); });
}

} // namespace

// ── What Hyprland calls ──────────────────────────────────────────────────────

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

// Asked by another copy before it loads (LoadGuard.cpp): a paused one does not count.
APICALL EXPORT bool oblio_glass_instance_active() {
    return g_state != nullptr;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    PHANDLE = handle;
    // nothing that depends on Hyprland's insides may run before this
    const auto verdict = LoadGuard::checkCompatibility(handle);
    if (verdict.reason != LoadGuard::EPauseReason::None) {
        if (!LoadGuard::skipRequested())
            return pause(verdict);
        notify(ENotice::Warning, verdict.message + ": check skipped (OBLIO_GLASS_SKIP_VERSION_CHECK), Hyprland may crash");
    }
    if (const auto otherPath = LoadGuard::otherActiveCopyPath())
        return pause({.reason = LoadGuard::EPauseReason::Duplicate, .message = "already loaded from " + *otherPath});

    g_state               = std::make_unique<SGlobalState>();
    g_state->versionCheck = LoadGuard::checkResult(verdict);
    g_state->config.registerValues(handle);
    LuaApi::registerFunctions();
    Diagnostics::registerCommand();
    listen();
    g_state->renderLayerHook.install();
    // Hyprland reloads its config now: onConfigReloaded() does the rest
    return description(PLUGIN_DESCRIPTION);
}

APICALL EXPORT void PLUGIN_EXIT() {
    if (!g_state)
        return;
    // nothing calls back from here on
    g_state->listeners.clear();
    BackgroundDamageObserver::disable();
    g_state->renderLayerHook.remove();

    // framebuffers and programs are freed in Hyprland's context
    Render::GL::g_pHyprOpenGL->makeEGLCurrent();
    Diagnostics::shutdown();
    g_state->dedupe.reset();
    for (const auto* name : GLASS_ELEMENTS)
        g_pHyprRenderer->context().m_pass.removeAllOfType(name);
    WindowGlass::removeAll();
    g_state->layers.clear();
    g_state->shaders.destroy();
    g_state.reset();
}
