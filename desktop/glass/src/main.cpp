#include "BackgroundDamageObserver.hpp"
#include "Diagnostics.hpp"
#include "GlassDecoration.hpp"
#include "GlassLayerCompositeElement.hpp"
#include "GlassLayerPassElement.hpp"
#include "GlassLayerSurface.hpp"
#include "GlassRenderer.hpp"
#include "Globals.hpp"
#include "Hash.hpp"
#include "LayerGeometry.hpp"
#include "LoadGuard.hpp"
#include "PluginConfig.hpp"
#include "RenderGuards.hpp"
#include "WindowGeometry.hpp"

#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/state/WorkspaceState.hpp>
#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/helpers/time/Time.hpp>
#include <hyprland/src/managers/SessionLockManager.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/pass/Pass.hpp>
#include <hyprland/src/render/pass/SurfacePassElement.hpp>
#include <hyprland/src/helpers/Color.hpp>
#include <hyprland/src/config/ConfigManager.hpp>
#include <hyprland/src/config/supplementary/propRefresher/PropRefresher.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprutils/utils/ScopeGuard.hpp>

#include <algorithm>
#include <cstdlib>
#include <dlfcn.h>
#include <format>
#include <optional>
#include <string_view>
#include <vector>

void RenderGuards::reportRenderError(const char* where, const char* what) noexcept {
    static bool reported = false;
    if (reported || !PHANDLE)
        return;
    reported = true;
    try {
        HyprlandAPI::addNotification(PHANDLE, std::format("[{}] {} failed: {}; that draw was skipped", PLUGIN_NAME, where, what),
                                     CHyprColor{1.0, 0.2, 0.2, 1.0}, 10000);
    } catch (...) {}
}

static void clearLayerGlassOnClose(PHLLS layerSurface) {
    if (!g_pGlobalState || !layerSurface)
        return;

    // Drop cached layer glass immediately. Otherwise the previous glass output
    // can remain in the damage history while Hyprland switches to its close
    // snapshot path, showing stale/black pixels for a frame.
    std::erase_if(g_pGlobalState->layerSurfaces, [&](const auto& pair) {
        return pair.first == layerSurface.get() || pair.second->getLayerSurface() == layerSurface;
    });

    if (auto monitor = layerSurface->m_monitor.lock())
        g_pHyprRenderer->damageMonitor(monitor);
}

// The rim lights up around the pointer (pointer_glow): as it moves, repaint the glass of styles with
// a glow near where it was and where it is, the glow's reach only, never whole windows
static Vector2D s_lastPointer{-1e9, -1e9};
static void onPointerMove(const Vector2D& pointer) {
    if (!g_pGlobalState)
        return;
    const double reach = GlassRenderer::POINTER_REACH_PX;
    const CBox   now{pointer.x - reach, pointer.y - reach, 2 * reach, 2 * reach};
    const CBox   before{s_lastPointer.x - reach, s_lastPointer.y - reach, 2 * reach, 2 * reach};
    s_lastPointer = pointer;
    const auto touch = [&](const CBox& glass) {
        for (const auto& near : {now, before})
            if (const auto part = glass.intersection(near); !part.empty())
                g_pHyprRenderer->damageBox(part);
    };
    for (const auto& [_, state] : g_pGlobalState->layerSurfaces) {
        if (!state || !state->shapes() || state->style().pointerGlow <= 0.0f)
            continue;
        const auto layer   = state->getLayerSurface();
        const auto monitor = layer ? layer->m_monitor.lock() : nullptr;
        if (const auto box = state->glassPixelBox(monitor))
            touch(box->copy().scale(1.0 / monitor->m_scale).translate(monitor->m_position));
    }
    for (const auto& decoration : g_pGlobalState->decorations)
        if (const auto d = decoration.get(); d && d->isGlassEnabled() && d->style().pointerGlow > 0.0f)
            if (const auto box = WindowGeometry::computePaddedGlobalBox(d->getOwner(), 0.0f))
                touch(*box);
}


// A transform, scale or mode change on a live monitor leaves boxes that read as unchanged
// while the pixels behind them are not: no per-window event reports it, so every cached
// sample (windows and layers) is stale.
static void onMonitorLayoutChanged() {
    if (!g_pGlobalState)
        return;

    for (const auto& monitor : State::monitorState()->monitors()) {
        if (!monitor)
            continue;

        g_pGlobalState->bumpSceneGeneration(monitor);
    }
}

// A closing window is drawn from a snapshot with no decoration draw(), so it drops out of the
// fingerprint once and nothing else changes while it fades or when it is gone. Folding the
// fade-outs makes every fade step and their removal a change; with none, nothing is folded.
static void foldFadeouts(const PHLMONITOR& monitor, size_t& hash) {
    for (const auto& fadeout : Desktop::fadingOutState()->fadeouts()) {
        if (!fadeout || fadeout->monitor() != monitor)
            continue;

        const auto box = fadeout->renderBox();
        Hash::hashCombine(hash, fadeout.get(), fadeout->alpha(), box.x, box.y, box.w, box.h);
    }
}

// Only windows whose rules ask for glass carry the decoration: oblio_glass_enabled (or enabled = true),
// never oblio_glass_disabled.
static bool wantsWindowGlass(const PHLWINDOW& window) {
    if (!window || !window->m_ruleApplicator)
        return false;
    const auto& tags = window->m_ruleApplicator->m_tagKeeper;
    if (tags.isTagged(std::string(TAG_DISABLED)))
        return false;
    const auto& enabled = g_pGlobalState->config.enabled;
    return (enabled && **enabled) || tags.isTagged(std::string(TAG_ENABLED));
}

CGlassDecoration* glassDecorationFor(const PHLWINDOW& window) {
    for (const auto& decoration : g_pGlobalState->decorations) {
        auto* deco = decoration.get();
        if (deco && deco->ownsWindow(window))
            return deco;
    }
    return nullptr;
}

// Gives a window the decoration or takes it away, as its rules now say (open, rules, reload).
static void syncWindowGlass(const PHLWINDOW& window) {
    if (!window)
        return;
    auto* current = glassDecorationFor(window);
    const bool want = wantsWindowGlass(window);
    if (want && !current) {
        auto decoration = makeShared<CGlassDecoration>(window);
        g_pGlobalState->decorations.emplace_back(decoration);
        decoration->m_self = decoration;
        HyprlandAPI::addWindowDecoration(PHANDLE, window, std::move(decoration));
    } else if (!want && current) {
        current->damageEntire();
        std::erase_if(g_pGlobalState->decorations, [current](const auto& decoration) { return decoration.get() == current; });
        HyprlandAPI::removeWindowDecoration(PHANDLE, current);
    }
}

static void syncAllWindowGlass() {
    for (const auto& window : Desktop::windowState()->windows())
        if (window && !window->isHidden() && window->mapped())
            syncWindowGlass(window);
}

static void onCloseWindow(PHLWINDOW window) {
    std::erase_if(g_pGlobalState->decorations, [&window](const auto& decoration) {
        auto* deco = decoration.get();
        return !deco || deco->getOwner() == window;
    });
}

// Hyprland skips window decorations when internal fullscreen mode is
// FSMODE_FULLSCREEN, queue the glass pass from RENDER_PRE_WINDOW to avoid double-queue.
// The caller has already gated on the real monitor pass and locked both handles.
static void drawGlassForFullscreenWindow(Render::CRenderContext& ctx, const PHLWINDOW& window, const PHLMONITOR& monitor) {
    // decorations render normally, draw() already ran
    if (Fullscreen::controller()->getFullscreenModes(window).internal != Fullscreen::FSMODE_FULLSCREEN)
        return;

    // solitary frames render no background to sample
    if (monitor->m_solitaryClient.lock() == window)
        return;

    if (auto* deco = glassDecorationFor(window))
        deco->draw(ctx, monitor, 1.f, window->presentation().renderPresentation(dynamicPointerCast<Workspace::CWorkspacePresentable>(window->m_workspace))); // alpha unused, recomputed in renderPass
}

// Every window drawn over the monitor, in z-order, goes into its render-order fingerprint (glass
// or not, decorated or not): a window moving, fading or restacking behind glass changes it.
// Hyprland draws some windows twice a frame (floating over fullscreen): only the first counts.
static void foldWindow(const PHLWINDOW& window, const PHLMONITOR& monitor) {
    auto& folded = g_pGlobalState->foldedThisFrame;
    if (std::ranges::find(folded, window.get()) != folded.end())
        return;
    folded.push_back(window.get());

    const auto workspace = window->m_workspace;
    const Vector2D workspaceRenderOffset =
        (workspace && !(window->m_state & Desktop::View::WINDOW_STATE_PINNED)) ? workspace->m_renderOffset->value() : Vector2D();
    const auto fullscreenMode = Fullscreen::controller()->getFullscreenModes(window).internal;
    const auto presentation   = window->presentation().renderPresentation(dynamicPointerCast<Workspace::CWorkspacePresentable>(workspace));

    auto& fingerprint = g_pGlobalState->renderFingerprints[monitor->m_id];
    Hash::hashCombine(fingerprint.runningHash, window.get(), window->positionAnimation()->value(), window->sizeAnimation()->value(),
                      presentation.alpha * presentation.fadeAlpha, fullscreenMode, workspaceRenderOffset);
}

// ── Duplicate window copies ──────────────────────────────────────────────────

// Every special workspace with alpha left gets its own pass over the same window
// list, and no render stage names the workspace a pass is drawing.
static bool otherSpecialWorkspaceVisible(const PHLWORKSPACE& workspace) {
    for (const auto& ref : State::workspaceState()->workspaces()) {
        const auto other = ref.lock();
        if (!other || other == workspace || other->type() != Workspace::eWorkspaceType::SPECIAL)
            continue;
        if (other->m_alpha->value() > 0.f)
            return true;
    }
    return false;
}

// Mirrors renderWorkspaceWindowsFullscreen(): a floating window allowed over
// fullscreen is rendered once below the fullscreen window and once above it.
// True only for the first of those two copies, false whenever anything is
// unclear — a wrong true drops a window for a frame.
// Caller established: real monitor pass, not a snapshot, and !isFullscreen(window).
// The fullscreen-window lookup gates the clauses that walk state
// (isFadingOutUnderFullscreen, shouldRenderOverFullscreen, shouldRenderWindow),
// so an ordinary window render pays member loads and that one lookup.
static bool isRedundantCopy(const PHLWINDOW& window, const PHLMONITOR& monitor) {
    const auto& dedupe = g_pGlobalState->dedupe;

    // the "and floating ones too" loop, below the fullscreen window
    if (!window->isFloating())
        return false;

    // pinned windows get a third render after the workspace passes, and nothing
    // in the render stages tells it apart from these two
    if ((window->m_state & Desktop::View::WINDOW_STATE_PINNED))
        return false;

    // the "then render windows over fullscreen" loop must redraw it
    if (!window->mapped())
        return false;

    // this must be the copy below the fullscreen window, which is rendered
    // between the two loops
    if (dedupe.sawFullscreen)
        return false;
    if (std::ranges::find(dedupe.dropped, window.get()) != dedupe.dropped.end())
        return false;

    const auto workspace = window->m_workspace;

    // the fullscreen render path runs for this workspace
    if (!workspace || workspace->m_monitor != monitor)
        return false;
    if (workspace != monitor->m_activeWorkspace && workspace != monitor->m_activeSpecialWorkspace)
        return false;

    // the loop between the two must find its fullscreen window, or it bails out
    // before the second one and this copy is the only one of the frame
    const auto fullscreenWindow = Fullscreen::controller()->getFullscreenWindow(workspace);
    if (!fullscreenWindow || fullscreenWindow->m_workspace != workspace || !Fullscreen::controller()->isFullscreen(fullscreenWindow))
        return false;

    if (window->m_monitor == workspace->m_monitor && (workspace->type() == Workspace::eWorkspaceType::SPECIAL) != window->onSpecialWorkspace())
        return false;
    if (workspace->type() == Workspace::eWorkspaceType::SPECIAL && (window->m_monitor != workspace->m_monitor || otherSpecialWorkspaceVisible(workspace)))
        return false;

    if (window->isFadingOutUnderFullscreen() || !window->shouldRenderOverFullscreen())
        return false;

    // the pre-filter both loops share
    if (window->presentation().alphaValue(Desktop::View::WINDOW_ALPHA_FADE) * window->presentation().alphaValue(Desktop::View::WINDOW_ALPHA_FULLSCREEN) == 0.f)
        return false;

    return g_pHyprRenderer->shouldRenderWindow(window, monitor);
}

// Only a window drawing glass needs its first copy dropped: its glass must sample the scene once.
static bool isGlassed(const PHLWINDOW& window) {
    const auto* deco = glassDecorationFor(window);
    return deco && deco->isGlassEnabled();
}

static void beginWindowRender(Render::CRenderContext& ctx) {
    // Before any early return: snapshots and foreign renders queue their glass
    // into the pass they render, and before the dedupe redirect below.
    g_pGlobalState->dedupe.windowPass = &g_pHyprRenderer->currentPass(ctx);

    // the real monitor pass only: overview/screencopy framebuffers and snapshots
    // render the window once and have no scene behind to sample
    if (ctx.m_data.projectionType != Render::RPT_MONITOR || ctx.m_renderingSnapshot)
        return;

    const auto window  = ctx.m_data.currentWindow.lock();
    const auto monitor = ctx.m_data.pMonitor.lock();
    if (!window || !monitor)
        return;

    // overview/thumbnail plugins render this window standalone into their own
    // framebuffer — a foreign replay must not touch dedupe bookkeeping either,
    // not just skip glass.
    if (RenderGuards::isForeignRender(ctx))
        return;

    auto& dedupe = g_pGlobalState->dedupe;

    // the flag only goes up and nothing after it is a candidate, so the
    // fullscreen lookup stops once the fullscreen window has been rendered
    if (!dedupe.sawFullscreen) {
        if (Fullscreen::controller()->isFullscreen(window))
            dedupe.sawFullscreen = true;
        // renderWindow queues its surfaces, shadow and border through
        // addPassElement, so redirecting the pass for its duration drops that
        // whole copy, popups included. Our own glass is skipped in queueGlassPass.
        else if (!dedupe.guard && isGlassed(window) && isRedundantCopy(window, monitor)) {
            dedupe.sink.clear();
            dedupe.guard = g_pHyprRenderer->redirectPass(ctx, &dedupe.sink);
            dedupe.dropped.push_back(window.get());
        }
    }

    foldWindow(window, monitor);
    drawGlassForFullscreenWindow(ctx, window, monitor);
}

static void endWindowRender() {
    auto& dedupe = g_pGlobalState->dedupe;
    dedupe.windowPass = nullptr;
    if (!dedupe.guard)
        return;

    dedupe.guard.reset();
    dedupe.sink.clear();
}

static void onRenderStage(const Event::SRenderStageEvent event) {
    if (!g_pGlobalState)
        return;

    switch (event.stage) {
        case RENDER_BEGIN:
            // one serial per monitor frame, including the solitary fast path
            // which emits no RENDER_PRE_WINDOWS
            ++g_pGlobalState->frameSerial;
            g_pGlobalState->foldedThisFrame.clear();
            g_pGlobalState->dedupe.reset();
            // before any glass is queued: never a compile in the middle of the pass
            g_pGlobalState->shaderManager.initializeIfNeeded();
            if (const auto monitor = event.monitor)
                Diagnostics::recordFrame(monitor->m_id);
            break;
        case RENDER_PRE_WINDOWS:
            g_pGlobalState->dedupe.resetEpoch();
            break;
        case RENDER_PRE_WINDOW:
            if (event.context)
                beginWindowRender(event.context->get());
            break;
        case RENDER_POST_WINDOW: endWindowRender(); break;
        // defensive: both stages are past the last renderWindow of the frame, so
        // a leaked guard is released and the sink drops its buffer references
        case RENDER_POST_WINDOWS: g_pGlobalState->dedupe.resetEpoch(); break;
        case RENDER_LAST_MOMENT:
            if (event.context && !g_pGlobalState->layerSurfaces.empty())
                g_pHyprRenderer->currentPass(event.context->get()).add(makeUnique<CGlassLayerRedirectGuard>());
            break;
        case RENDER_POST: g_pGlobalState->dedupe.reset(); break;
        default: break;
    }
}

// ── Layer surface support ────────────────────────────────────────────────────

static bool shouldGlassLayer(const PHLLS& layerSurface) {
    if (!layerSurface)
        return false;

    // the shell sent shapes for it (on every monitor, or on this one)
    const auto monitor = layerSurface->m_monitor.lock();
    return g_pGlobalState->findLayerShapes(layerSurface->m_namespace, monitor ? std::string_view(monitor->m_name) : std::string_view{}) != nullptr;
}

// Lazy state of a layer, replacing a stale entry whose weak ref died (a new object
// allocated at the same address).
static std::shared_ptr<CGlassLayerSurface> layerGlassState(const PHLLS& layerSurface) {
    auto& layerStates = g_pGlobalState->layerSurfaces;
    auto  it          = layerStates.find(layerSurface.get());
    if (it == layerStates.end())
        it = layerStates.emplace(layerSurface.get(), std::make_shared<CGlassLayerSurface>(layerSurface)).first;
    else if (!it->second->getLayerSurface())
        it->second = std::make_shared<CGlassLayerSurface>(layerSurface);
    return it->second;
}

using renderLayerFn = void (*)(Render::IHyprRenderer*, Render::CRenderContext&, PHLLS, PHLMONITOR, const Time::steady_tp&, bool, bool, bool);

// Mirrors renderLayer()'s abovelock early-out: while locked, every layer is
// offered twice per frame (workspace pass, then the lockscreen pass) and
// Hyprland draws it in only one of them. Glass queued for the other has no
// surface over it: region-mode glass would then paint over the lock screen.
static bool layerSkippedForLock(const PHLLS& layerSurface, bool lockscreen) {
    if (!layerSurface)
        return true;

    const bool aboveLock = layerSurface->m_ruleApplicator->aboveLock().valueOrDefault();
    if (lockscreen)
        return !aboveLock;

    return aboveLock && g_pSessionLockManager && g_pSessionLockManager->isSessionLocked();
}

static void hkRenderLayer(Render::IHyprRenderer* thisptr, Render::CRenderContext& ctx, PHLLS layerSurface,
                           PHLMONITOR monitor, const Time::steady_tp& now, bool popups, bool lockscreen, bool workspaceScene) {
    const auto& config = g_pGlobalState->config;

    // layers:enabled can flip without a config reload (hyprctl eval), so follow it
    // here too; this is a no-op once the observer is in the requested state.
    // self_sample is followed from the window path, which resolves it anyway.
    BackgroundDamageObserver::refreshEnabled();

    // Hyprland renders closing layers from snapshots. Do not inject the glass
    // pipeline while that snapshot is being captured: the snapshot framebuffer
    // starts transparent/black, so sampling it as a background can bake a black
    // rectangle into the fade-out snapshot.
    if (ctx.m_renderingSnapshot) {
        ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);
        return;
    }

    // Leave a foreign render entirely alone: no cache creation, no generation bump,
    // no layer registration. Its framebuffer holds content the real frame must not
    // inherit, and its geometry is not the one our caches are keyed on.
    if (RenderGuards::isForeignRender(ctx)) {
        ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);
        return;
    }

    if (layerSkippedForLock(layerSurface, lockscreen)) {
        ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);
        return;
    }

    // Prune dead layer surfaces whose weak_ptr has expired (layer was destroyed
    // but never got a replacement at the same raw pointer address)
    std::erase_if(g_pGlobalState->layerSurfaces, [](const auto& pair) {
        return !pair.second->getLayerSurface();
    });

    const bool layerGlassed = config.layersEnabled && **config.layersEnabled && shouldGlassLayer(layerSurface);

    if (popups) {
        ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);
        return;
    }

    if (layerGlassed) {
        const auto state = layerGlassState(layerSurface);

        if (!layerSurface->mapped()) {
            ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);
            return;
        }

        float alpha = layerSurface->alpha().getTotal();
        if (alpha < 0.001f) {
            ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);
            return;
        }

        // nothing to glass this frame (no shapes): render as Hyprland normally would
        if (!state->shapes()) {
            ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);
            return;
        }

        // Pre-surface: sample+blur background, redirect currentFB → temp FBO
        CGlassLayerPassElement::SGlassLayerPassData preData{state, alpha};
        g_pHyprRenderer->currentPass(ctx).add(makeUnique<CGlassLayerPassElement>(preData));

        // Original renderLayer: the surface renders into the redirected temp FBO.
        ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);

        // Post-surface: restore currentFB, apply glass masked by temp FBO alpha, blit surface
        CGlassLayerCompositeElement::SGlassLayerCompositeData postData{state, alpha};
        g_pHyprRenderer->currentPass(ctx).add(makeUnique<CGlassLayerCompositeElement>(postData));

        state->damageIfMoved();
        return;
    }

    // Call the original renderLayer
    ((renderLayerFn)g_pGlobalState->renderLayerHook->m_original)(thisptr, ctx, layerSurface, monitor, now, popups, lockscreen, workspaceScene);
}

// Window glass samples a background Hyprland only composites while the shadow
// decoration is in the render pipeline: without it, it reads stale or black content.
static void ensureShadowsForWindowGlass() {
    if (!g_pGlobalState)
        return;

    const auto& config = g_pGlobalState->config;
    // enabled = 0 with oblio_glass_enabled tags is a whitelist: it still needs shadows
    const bool windowGlassInUse = (config.enabled && **config.enabled) ||
        std::ranges::any_of(g_pGlobalState->decorations, [](const auto& decoration) {
            auto* glassDecoration = decoration.get();
            return glassDecoration && glassDecoration->isGlassEnabled();
        });
    if (!windowGlassInUse)
        return;

    const auto shadowEnabled = Config::mgr()->getConfigValue("decoration:shadow:enabled");
    if (!shadowEnabled.dataptr || !shadowEnabled.type)
        return;

    if (*shadowEnabled.type != typeid(Config::BOOL))
        return;

    // Set the value the way hl.config() does at runtime. hyprctl eval would do
    // the same but also clears the list hyprctl configerrors shows.
    auto* const shadow = *reinterpret_cast<Config::BOOL* const*>(shadowEnabled.dataptr);
    if (!*shadow) {
        *shadow = true;
        Config::Supplementary::refresher()->scheduleRefresh(Config::Supplementary::REFRESH_WINDOW_STATES);
    }
}

// Deferred so the value is never written inside a config reload or a render pass
void scheduleShadowsForWindowGlass() {
    if (g_pGlobalState && g_pEventLoopManager)
        g_pGlobalState->shadowFixLock = g_pEventLoopManager->doLaterLock([] { ensureShadowsForWindowGlass(); });
}

// ── Hook target resolution ───────────────────────────────────────────────────

// Hyprland 0.57.0 symbols. Itanium mangling encodes the full signature, so a match is exactly the overload the hooks were written for.
namespace HookSymbols {
    inline constexpr auto RENDER_LAYER =
        "_ZN6Render13IHyprRenderer11renderLayerERNS_14CRenderContextEN9Hyprutils6Memory14CSharedPointerIN7Desktop4View13CLayerSurfaceEEENS5_IN7Monitor8CMonitorEEERKNSt6chrono10time_"
        "pointINSD_3_V212steady_clockENSD_8durationIlSt5ratioILl1ELl1000000000EEEEEEbbb";
    // The same overload as findFunctionsByName() reports it (nm --demangle=auto): the fallback accepts this exact signature only, so another arity is never hooked.
    inline constexpr auto RENDER_LAYER_DEMANGLED =
        "Render::IHyprRenderer::renderLayer(Render::CRenderContext&, Hyprutils::Memory::CSharedPointer<Desktop::View::CLayerSurface>, "
        "Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, std::chrono::time_point<std::chrono::_V2::steady_clock, "
        "std::chrono::duration<long, std::ratio<1l, 1000000000l> > > const&, bool, bool, bool)";
}

// dlsym first: findFunctionsByName() runs nm on the Hyprland binary, a fork from
// the compositor that slows down its startup. The dladdr check, against a
// function the Hyprland executable defines, rejects a same-named symbol from
// any other loaded object.
static void* resolveHyprlandFunction(const char* mangledName, const std::string& fallbackSearch, bool (*accept)(const SFunctionMatch&)) {
    Dl_info hyprland{};
    Dl_info symbol{};
    void*   address = dlsym(RTLD_DEFAULT, mangledName);
    if (address && dladdr(reinterpret_cast<void*>(&HyprlandAPI::findFunctionsByName), &hyprland) && dladdr(address, &symbol) && symbol.dli_fbase == hyprland.dli_fbase)
        return address;

    for (const auto& match : HyprlandAPI::findFunctionsByName(PHANDLE, fallbackSearch)) {
        if (accept(match))
            return match.address;
    }
    return nullptr;
}

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

// Internal linkage on purpose: never shared with another loaded file.
static bool s_instanceActive = false;

// Read by a later copy's LoadGuard::otherActiveCopyPath() through dlsym.
APICALL EXPORT bool oblio_glass_instance_active() {
    return s_instanceActive;
}

// Returning normally keeps Hyprland from reporting a failed load: the copy
// stays listed, with the reason as its description. addNotification, not V2:
// V2 passes Hyprland types inside std::any.
static PLUGIN_DESCRIPTION_INFO pausedDescription(HANDLE handle, const LoadGuard::SVerdict& verdict) {
    HyprlandAPI::addNotification(handle, std::format("[{}] Paused: {}", PLUGIN_NAME, verdict.message), CHyprColor{1.0, 0.8, 0.2, 1.0}, 10000);
    return {std::string(PLUGIN_NAME), std::format("Paused ({}): {}", LoadGuard::reasonCode(verdict.reason), verdict.message), std::string(PLUGIN_AUTHOR),
            std::string(PLUGIN_VERSION)};
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    // Nothing that depends on Hyprland's internal layout may run before this.
    const auto verdict = LoadGuard::checkCompatibility(handle);
    if (verdict.reason != LoadGuard::EPauseReason::None) {
        if (!LoadGuard::skipRequested())
            return pausedDescription(handle, verdict);
        HyprlandAPI::addNotification(handle,
                                     std::format("[{}] {}: check skipped (OBLIO_GLASS_SKIP_VERSION_CHECK), Hyprland may crash", PLUGIN_NAME, verdict.message),
                                     CHyprColor{1.0, 0.8, 0.2, 1.0}, 10000);
    }

    if (const auto otherPath = LoadGuard::otherActiveCopyPath())
        return pausedDescription(handle, {.reason = LoadGuard::EPauseReason::Duplicate, .message = std::format("already loaded from {}", *otherPath)});

    PHANDLE          = handle;
    s_instanceActive = true;

    g_pGlobalState               = std::make_unique<SGlobalState>();
    g_pGlobalState->versionCheck = LoadGuard::checkResult(verdict);

    g_pGlobalState->listeners.push_back(Event::bus()->m_events.window.open.listen([](PHLWINDOW w) { syncWindowGlass(w); }));
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.window.updateRules.listen([](PHLWINDOW w) { syncWindowGlass(w); }));

    g_pGlobalState->listeners.push_back(Event::bus()->m_events.window.close.listen([&](PHLWINDOW w) { onCloseWindow(w); }));
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.input.mouse.move.listen([](Vector2D pointer, Event::SCallbackInfo&) { onPointerMove(pointer); }));

    g_pGlobalState->listeners.push_back(Event::bus()->m_events.layer.closed.listen([&](PHLLS layerSurface) { clearLayerGlassOnClose(layerSurface); }));

    g_pGlobalState->listeners.push_back(Event::bus()->m_events.monitor.layoutChanged.listen([]() { onMonitorLayoutChanged(); }));

    // Z-order / visibility changes invalidate layer glass caches on the affected monitor only.
    // Per-monitor to avoid triggering re-samples on idle monitors (feedback loop).
    auto bumpWindowMonitor = [&](PHLWINDOW w) {
        if (w) if (auto mon = w->m_monitor.lock()) g_pGlobalState->bumpSceneGeneration(mon);
    };
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.window.active.listen(
        [=](PHLWINDOW w, Desktop::eFocusReason) { bumpWindowMonitor(w); }));
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.window.fullscreen.listen(
        [=](PHLWINDOW w) {
            bumpWindowMonitor(w);
            if (auto* deco = glassDecorationFor(w))
                deco->onFullscreenStateChanged();
        }));

    g_pGlobalState->listeners.push_back(Event::bus()->m_events.render.stage.listen(
        [](Event::SRenderStageEvent event) { onRenderStage(event); }));

    // Render-order fingerprint: restart the running hash at RENDER_BEGIN with the
    // monitor's fade-outs, then at RENDER_LAST_MOMENT compare it to last frame's and
    // bump scene generation on a change. Both fire inside renderMonitor() strictly
    // before endRender() runs the render pass, so a bump here reaches this same
    // frame's resample checks.
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.render.stage.listen(
        [](Event::SRenderStageEvent event) {
            if (event.stage != RENDER_BEGIN)
                return;
            if (const auto monitor = event.monitor) {
                auto& fingerprint       = g_pGlobalState->renderFingerprints[monitor->m_id];
                fingerprint.runningHash = 0;
                foldFadeouts(monitor, fingerprint.runningHash);
            }
        }));
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.render.stage.listen(
        [](Event::SRenderStageEvent event) {
            if (event.stage != RENDER_LAST_MOMENT)
                return;
            const auto monitor = event.monitor;
            if (!monitor)
                return;
            auto& fingerprint = g_pGlobalState->renderFingerprints[monitor->m_id];
            if (fingerprint.runningHash == fingerprint.lastHash)
                return;
            g_pGlobalState->bumpSceneGeneration(monitor);
            fingerprint.lastHash = fingerprint.runningHash;
        }));
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.window.moveToWorkspace.listen(
        [=](PHLWINDOW w, PHLWORKSPACE) { bumpWindowMonitor(w); }));
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.workspace.active.listen(
        [&](PHLWORKSPACE ws) {
            if (ws) if (auto mon = ws->m_monitor.lock()) g_pGlobalState->bumpSceneGeneration(mon);
        }));

    // Clear pending presets/layers before config re-parse, commit after
    g_pGlobalState->listeners.push_back(Event::bus()->m_events.config.preReload.listen([&]() {
        beginConfigReload();
    }));

    g_pGlobalState->listeners.push_back(Event::bus()->m_events.config.reloaded.listen([&]() {
        if (!g_pGlobalState)
            return;
        initConfigPointers(PHANDLE, g_pGlobalState->config);
        commitPendingStyles();
        validateConfig();
        // config values are only final here: Hyprland reloads the config after PLUGIN_INIT returns
        BackgroundDamageObserver::refreshEnabled();
        // `enabled` may have changed, and windows that were open when the plugin loaded need theirs
        syncAllWindowGlass();
        // every reload restores the user's value
        scheduleShadowsForWindowGlass();
    }));


    registerConfig(PHANDLE);
    initConfigPointers(PHANDLE, g_pGlobalState->config);
    Diagnostics::registerHyprCtlCommand(PHANDLE);

    // windows already open get theirs on the config reload that follows every plugin load

    // Hook renderLayer for layer surface glass support
    // Fallback match for the overload Render::IHyprRenderer::renderLayer(CRenderContext&, PHLLS, PHLMONITOR, steady_tp, bool, bool, bool)
    void* const renderLayerAddress = resolveHyprlandFunction(HookSymbols::RENDER_LAYER, "renderLayer", [](const SFunctionMatch& match) {
        return match.demangled == HookSymbols::RENDER_LAYER_DEMANGLED;
    });
    const bool renderLayerFound = renderLayerAddress != nullptr;
    if (renderLayerFound) {
        g_pGlobalState->renderLayerHook = HyprlandAPI::createFunctionHook(PHANDLE, renderLayerAddress, (void*)hkRenderLayer);
        // createFunctionHook succeeds even when another plugin already owns the
        // address; only hook() reports that, and m_original then stays null
        if (g_pGlobalState->renderLayerHook && !g_pGlobalState->renderLayerHook->hook()) {
            HyprlandAPI::removeFunctionHook(PHANDLE, g_pGlobalState->renderLayerHook);
            g_pGlobalState->renderLayerHook = nullptr;
        }
    }

    if (!g_pGlobalState->renderLayerHook) {
        HyprlandAPI::addNotificationV2(PHANDLE, {
            {"text", std::string(renderLayerFound ?
                "[oblio_glass] Could not hook renderLayer (symbol found, hook failed — possibly already hooked by another plugin) — layer glass disabled" :
                "[oblio_glass] Could not hook renderLayer (symbol not found) — layer glass disabled")},
            {"time", (uint64_t)5000},
            {"color", CHyprColor{1.0, 0.8, 0.2, 1.0}},
        });
    }

    // No reloadConfig(): Hyprland reloads the config after every plugin load.
    // Until then the values parsed so far are committed here.
    initConfigPointers(PHANDLE, g_pGlobalState->config);
    commitPendingStyles();
    validateConfig();
    BackgroundDamageObserver::refreshEnabled();

    return {std::string(PLUGIN_NAME), std::string(PLUGIN_DESCRIPTION), std::string(PLUGIN_AUTHOR), std::string(PLUGIN_VERSION)};
}

APICALL EXPORT void PLUGIN_EXIT() {
    if (!s_instanceActive || !g_pGlobalState)
        return;
    s_instanceActive = false;

    // a pending callback would run after dlclose
    g_pGlobalState->shadowFixLock.reset();

    g_pGlobalState->listeners.clear();
    BackgroundDamageObserver::setEnabled(false);
    Diagnostics::unregisterHyprCtlCommand(PHANDLE);

    // drop the redirect and the sink's elements while the plugin is still mapped
    g_pGlobalState->dedupe.reset();

    // Outside a render the context pass is empty: defence in depth only.
    auto& pass = g_pHyprRenderer->context().m_pass;
    pass.removeAllOfType("CGlassPassElement");
    pass.removeAllOfType("CGlassLayerPassElement");
    pass.removeAllOfType("CGlassLayerCompositeElement");
    pass.removeAllOfType("CGlassLayerRedirectGuard");

    Diagnostics::shutdown();

    for (auto& decoration : g_pGlobalState->decorations) {
        if (auto* deco = decoration.get())
            HyprlandAPI::removeWindowDecoration(PHANDLE, deco);
    }
    g_pGlobalState->decorations.clear();

    if (g_pGlobalState->renderLayerHook) {
        HyprlandAPI::removeFunctionHook(PHANDLE, g_pGlobalState->renderLayerHook);
        g_pGlobalState->renderLayerHook = nullptr;
    }

    // programs and framebuffers are freed in Hyprland's context
    g_pHyprOpenGL->makeEGLCurrent();
    g_pGlobalState->layerSurfaces.clear();
    g_pGlobalState->layerTempFramebuffers.clear();
    g_pGlobalState->shaderManager.destroy();
    g_pGlobalState.reset();
}
