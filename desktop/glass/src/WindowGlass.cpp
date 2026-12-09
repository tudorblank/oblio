#include "WindowGlass.hpp"
#include "Geometry.hpp"
#include "GlassDecoration.hpp"
#include "GlobalState.hpp"
#include "Hash.hpp"
#include "Shapes.hpp"

#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/desktop/state/FadingOutState.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/pass/Pass.hpp>

#include <algorithm>

namespace {

// Every window drawn over the monitor goes into its hash, in order: one that moves, fades, opens,
// closes or restacks is a change of what is behind the glass. Hyprland draws some twice: once counts.
void hashWindow(const PHLWINDOW& window, const PHLMONITOR& monitor) {
    auto& hashed = g_state->hashedWindows;
    if (std::ranges::contains(hashed, window.get()))
        return;
    hashed.push_back(window.get());

    const auto     workspace    = window->m_workspace;
    const Vector2D offset       = workspace && !Geometry::isPinned(window) ? workspace->m_renderOffset->value() : Vector2D{};
    const auto     presentation = window->presentation().renderPresentation(dynamicPointerCast<Workspace::CWorkspacePresentable>(workspace));
    Hash::hashCombine(g_state->monitorState(monitor->m_id).hash, window.get(), window->positionAnimation()->value(), window->sizeAnimation()->value(),
                      presentation.alpha * presentation.fadeAlpha, Fullscreen::controller()->getFullscreenModes(window).internal, offset);
}

// Every special workspace still visible is drawn over the same windows, and nothing tells which one
// a pass is for.
bool otherSpecialWorkspaceVisible(const PHLWORKSPACE& workspace) {
    return std::ranges::any_of(State::workspaceState()->workspaces(), [&workspace](const auto& ref) {
        const auto other = ref.lock();
        return other && other != workspace && other->type() == Workspace::eWorkspaceType::SPECIAL && other->m_alpha->value() > 0.f;
    });
}

// Whether a window about to be drawn will be drawn again over the fullscreen window, as Hyprland's
// renderWorkspaceWindowsFullscreen() decides it. False whenever that is not sure: a wrong yes
// loses a window for a frame.
bool isDrawnAgain(const PHLWINDOW& window, const PHLMONITOR& monitor) {
    const auto& dedupe = g_state->dedupe;

    // a pinned one is drawn a third time, which looks the same from here
    if (!window->isFloating() || Geometry::isPinned(window) || !window->mapped())
        return false;
    if (dedupe.sawFullscreen || std::ranges::contains(dedupe.dropped, window.get()))
        return false;

    const auto workspace = window->m_workspace;
    if (!workspace || workspace->m_monitor != monitor)
        return false;
    if (workspace != monitor->m_activeWorkspace && workspace != monitor->m_activeSpecialWorkspace)
        return false;

    // without it Hyprland stops after the first copy
    const auto fullscreen = Fullscreen::controller()->getFullscreenWindow(workspace);
    if (!fullscreen || fullscreen->m_workspace != workspace || !Fullscreen::controller()->isFullscreen(fullscreen))
        return false;

    const bool special = workspace->type() == Workspace::eWorkspaceType::SPECIAL;
    if (window->m_monitor == workspace->m_monitor && special != window->onSpecialWorkspace())
        return false;
    if (special && (window->m_monitor != workspace->m_monitor || otherSpecialWorkspaceVisible(workspace)))
        return false;

    if (window->isFadingOutUnderFullscreen() || !window->shouldRenderOverFullscreen())
        return false;
    if (window->presentation().alphaValue(Desktop::View::WINDOW_ALPHA_FADE) * window->presentation().alphaValue(Desktop::View::WINDOW_ALPHA_FULLSCREEN) == 0.f)
        return false;
    return g_pHyprRenderer->shouldRenderWindow(window, monitor);
}

} // namespace

// ── Which windows ────────────────────────────────────────────────────────────

std::optional<std::string_view> WindowGlass::styleOf(const PHLWINDOW& window) {
    if (!window || !window->m_ruleApplicator)
        return std::nullopt;
    return glassTagStyle(window->m_ruleApplicator->m_tagKeeper.getTags());
}

SP<CGlassDecoration> WindowGlass::decorationOf(const PHLWINDOW& window) {
    for (const auto& ref : g_state->decorations)
        if (auto decoration = ref.lock(); decoration && decoration->window() == window)
            return decoration;
    return nullptr;
}

void WindowGlass::sync(const PHLWINDOW& window) {
    if (!window)
        return;
    const auto decoration = decorationOf(window);
    const bool wanted     = styleOf(window).has_value();
    if (wanted && !decoration) {
        auto made = makeShared<CGlassDecoration>(window);
        g_state->decorations.emplace_back(made);
        HyprlandAPI::addWindowDecoration(PHANDLE, window, std::move(made));
    } else if (!wanted && decoration) {
        decoration->damageEntire();
        std::erase_if(g_state->decorations, [&decoration](const auto& ref) { return ref == decoration; });
        HyprlandAPI::removeWindowDecoration(PHANDLE, decoration.get());
    }
}

void WindowGlass::syncAll() {
    for (const auto& window : Desktop::windowState()->windows())
        if (window && !window->isHidden() && window->mapped())
            sync(window);
}

void WindowGlass::forget(const PHLWINDOW& window) {
    std::erase_if(g_state->decorations, [&window](const auto& ref) {
        const auto decoration = ref.lock();
        return !decoration || decoration->window() == window;
    });
}

void WindowGlass::removeAll() {
    const auto decorations = std::exchange(g_state->decorations, {});
    for (const auto& ref : decorations)
        if (const auto decoration = ref.lock())
            HyprlandAPI::removeWindowDecoration(PHANDLE, decoration.get());
}

// ── In a frame ───────────────────────────────────────────────────────────────

void WindowGlass::beginWindow(Render::CRenderContext& ctx) {
    auto& dedupe      = g_state->dedupe;
    dedupe.windowPass = &g_pHyprRenderer->currentPass(ctx);

    // only in the monitor's own frame: a snapshot, a capture or an overview draws a window once,
    // with nothing behind it
    if (ctx.m_data.projectionType != Render::RPT_MONITOR || ctx.m_renderingSnapshot || Geometry::isForeignRender(ctx))
        return;
    const auto window  = ctx.m_data.currentWindow.lock();
    const auto monitor = ctx.m_data.pMonitor.lock();
    if (!window || !monitor)
        return;

    const auto decoration = decorationOf(window);
    if (Fullscreen::controller()->isFullscreen(window))
        dedupe.sawFullscreen = true;
    else if (!dedupe.guard && decoration && decoration->glassed() && isDrawnAgain(window, monitor)) {
        // the whole copy goes, popups too; its glass samples the scene once
        dedupe.sink.clear();
        dedupe.guard = g_pHyprRenderer->redirectPass(ctx, &dedupe.sink);
        dedupe.dropped.push_back(window.get());
    }

    hashWindow(window, monitor);

    // Hyprland draws a fullscreen window without its decorations. A solitary one's frame draws
    // nothing else there is to sample.
    if (decoration && Fullscreen::controller()->getFullscreenModes(window).internal == Fullscreen::FSMODE_FULLSCREEN && monitor->m_solitaryClient.lock() != window)
        decoration->draw(ctx, monitor, 1.f, {});
}

void WindowGlass::endWindow() {
    auto& dedupe      = g_state->dedupe;
    dedupe.windowPass = nullptr;
    dedupe.guard.reset();
    dedupe.sink.clear();
}

// One is drawn from its picture, which no window event or decoration tells of: each step of its
// fade, and its end, is a change.
void WindowGlass::hashFadeouts(const PHLMONITOR& monitor) {
    auto& hash = g_state->monitorState(monitor->m_id).hash;
    for (const auto& fadeout : Desktop::fadingOutState()->fadeouts()) {
        if (!fadeout || fadeout->monitor() != monitor)
            continue;
        const auto box = fadeout->renderBox();
        Hash::hashCombine(hash, fadeout.get(), fadeout->alpha(), box.x, box.y, box.w, box.h);
    }
}
