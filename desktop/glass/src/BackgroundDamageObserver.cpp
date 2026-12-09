#include "BackgroundDamageObserver.hpp"

#include "Geometry.hpp"
#include "GlassDecoration.hpp"
#include "GlassLayerSurface.hpp"
#include "GlassRenderer.hpp"
#include "GlobalState.hpp"

#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/protocols/XDGShell.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/protocols/core/Subcompositor.hpp>
#include <hyprland/src/protocols/types/SurfaceRole.hpp>

#include <algorithm>
#include <ranges>

using namespace Desktop::View;

namespace {
    // Hyprland's own T1-parent walk guards against a cycle in the parent chain.
    constexpr int MAX_TREE_DEPTH = 64;

    bool isEnabled() {
        return !g_state->observerListeners.empty();
    }

    // Root of the tree a surface belongs to: the window's, layer's or lock screen's, or the topmost
    // popup of a layer's.
    SP<CWLSurfaceResource> ownerRootSurface(SP<CWLSurfaceResource> resource) {
        for (int depth = 0; resource && depth < MAX_TREE_DEPTH; ++depth) {
            const auto role = resource->m_role;
            if (role->role() == SURFACE_ROLE_SUBSURFACE) {
                const auto subsurface = static_cast<CSubsurfaceRole*>(role.get())->m_subsurface.lock();
                if (!subsurface)
                    return nullptr;
                resource = subsurface->m_parent.lock();
                continue;
            }

            if (role->role() == SURFACE_ROLE_XDG_SHELL) {
                const auto xdgSurface = static_cast<CXDGSurfaceRole*>(role.get())->m_xdgSurface.lock();
                const auto popup      = xdgSurface ? xdgSurface->m_popup.lock() : nullptr;
                if (!popup)
                    return resource;

                const auto parent = popup->m_parent.lock();
                if (!parent) // layer-shell popup: no toplevel above it
                    return resource;

                resource = parent->m_surface.lock();
                continue;
            }

            return resource;
        }

        return nullptr;
    }

    // The window a surface belongs to; null for a layer's.
    PHLWINDOW ownerWindow(const PHLWINDOW& viewWindow, const SP<CWLSurfaceResource>& resource) {
        if (viewWindow)
            return viewWindow;

        const auto ownerWl = CWLSurface::fromResource(ownerRootSurface(resource));
        return ownerWl ? CWindow::fromView(ownerWl->view()) : nullptr;
    }

    // What Hyprland does not draw changes nothing behind a glass (as it decides it itself on a commit).
    bool isDrawn(const PHLVIEW& view, const PHLWINDOW& window) {
        if (!window)
            return true;

        if (!window->mapped())
            return false;

        if (view->type() == VIEW_TYPE_WINDOW && window->isHidden())
            return false;

        return !window->m_workspace || window->m_workspace->visible();
    }

    void onSurfaceCommit(const SP<CWLSurfaceResource>& resource) {
        const auto& config  = g_state->config;
        const bool  layers  = config.layersEnabled->value() && config.layersLiveResample->value() && !g_state->layers.empty();
        const bool  windows = config.windowsLiveResample->value() && !g_state->decorations.empty();
        // as Hyprland tests it: without damage nothing changed
        if ((!layers && !windows) || !resource->m_current.updated.bits.damage)
            return;

        const auto wlSurface = CWLSurface::fromResource(resource);
        const auto view      = wlSurface ? wlSurface->view() : nullptr;
        // no glass is drawn under the lock
        if (!view || view->type() == VIEW_TYPE_LOCK_SCREEN)
            return;

        const auto viewWindow       = CWindow::fromView(view); // only for a window's root surface
        const auto committingWindow = ownerWindow(viewWindow, resource);
        if (!isDrawn(view, committingWindow))
            return;

        // none for what Hyprland would not draw
        const auto box = wlSurface->getSurfaceBoxGlobal();
        if (!box)
            return;

        CRegion damage = wlSurface->computeDamage(box);
        // X11 clients draw at their own scale; only a root surface carries it
        if (viewWindow && viewWindow->backend().isX11() && viewWindow->backend().surfaceScale() != 1.f)
            damage.scale(static_cast<float>(1.0 / viewWindow->backend().surfaceScale()));
        // Hyprland has consumed a dmabuf commit's damage already: it may be all of the surface
        if (damage.empty())
            damage = CRegion(CBox{0.0, 0.0, box->w, box->h});
        const CBox damaged = damage.translate(box->pos()).getExtents();

        // what a window or a layer draws itself is not behind its glass
        if (layers)
            for (const auto& state : g_state->layers | std::views::values) {
                const auto layer = state->layer();
                if (layer && layer->mapped() && state->watchBox() && state->watchBox()->overlaps(damaged) && !state->ownsSurface(resource))
                    state->markBackgroundDirty();
            }
        if (windows)
            for (const auto& ref : g_state->decorations) {
                const auto decoration = ref.lock();
                const auto window     = decoration ? decoration->window() : nullptr;
                if (!window || window == committingWindow)
                    continue;
                const auto sampled = Geometry::windowGlobalBox(window, GlassRenderer::SAMPLE_PADDING_PX);
                if (sampled && sampled->overlaps(damaged))
                    decoration->markBackgroundDirty();
            }
    }

    void watchSurface(const SP<CWLSurfaceResource>& resource) {
        if (!resource)
            return;

        const WP<CWLSurfaceResource> key = resource;

        auto&                        watched = g_state->watchedSurfaces;
        if (watched.contains(key))
            return;

        const auto wlSurface = CWLSurface::fromResource(resource);
        if (!wlSurface)
            return;

        auto& entry  = watched[key];
        entry.commit = resource->m_events.commit.listen([key] {
            if (const auto surface = key.lock())
                onSurfaceCommit(surface);
        });
        // safe in its own callback: the signal holds it for the whole emit
        entry.destroy = wlSurface->m_events.destroy.listen([key] { g_state->watchedSurfaces.erase(key); });
    }

    void watchView(const PHLVIEW& view) {
        if (!isEnabled() || !view)
            return;

        watchSurface(view->resource());
    }

    void flushHeldMarks() {
        if (!g_state)
            return;
        for (const auto& ref : g_state->decorations)
            if (const auto decoration = ref.lock())
                decoration->flushHeldMark();
        for (const auto& state : g_state->layers | std::views::values)
            state->flushHeldMark();
    }

    void enable() {
        // the plugin may load before it: the next refresh() tries again
        if (isEnabled() || !PROTO::compositor)
            return;

        // windows, layers, popups and subsurfaces, after Hyprland's own commit handler
        g_state->observerListeners.push_back(Event::bus()->m_events.view.create.listen([](const PHLVIEW& view) { watchView(view); }));
        // an XWayland window has its surface only from its map on
        g_state->observerListeners.push_back(Event::bus()->m_events.window.open.listen([](const PHLWINDOW& window) { watchView(window); }));
        // those there are already
        PROTO::compositor->forEachSurface([](const SP<CWLSurfaceResource>& resource) {
            const auto wlSurface = CWLSurface::fromResource(resource);
            if (wlSurface && wlSurface->view())
                watchSurface(resource);
        });
    }
}

void BackgroundDamageObserver::refresh() {
    if (g_state->config.layersEnabled->value() || g_state->config.windowsLiveResample->value())
        enable();
    else
        disable();
}

void BackgroundDamageObserver::disable() {
    g_state->observerListeners.clear();
    g_state->watchedSurfaces.clear();
    auto& timer = g_state->deferredResampleTimer;
    if (!timer)
        return;
    timer->cancel();
    if (g_pEventLoopManager)
        g_pEventLoopManager->removeTimer(timer);
    timer.reset();
}

void BackgroundDamageObserver::deferResample(std::chrono::steady_clock::time_point deadline) {
    if (!g_pEventLoopManager || !isEnabled())
        return;
    const auto delay = std::max(deadline - std::chrono::steady_clock::now(), std::chrono::steady_clock::duration::zero());
    auto&      timer = g_state->deferredResampleTimer;
    if (!timer) {
        timer = makeShared<CEventLoopTimer>(delay, [](const SP<CEventLoopTimer>&, void*) { flushHeldMarks(); }, nullptr);
        g_pEventLoopManager->addTimer(timer);
        return;
    }
    // one due earlier arms it again for this one
    if (!timer->armed() || timer->leftUs() > std::chrono::duration<float, std::micro>(delay).count())
        timer->updateTimeout(delay);
}
