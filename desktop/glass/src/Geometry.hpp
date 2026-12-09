#pragma once

#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/state/WorkspaceState.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>
#include <hyprutils/math/Box.hpp>

#include <cmath>
#include <optional>

// Boxes come in three kinds: global logical px (layout coordinates), framebuffer px of a monitor
// (also the pass's: Hyprland draws it unrotated), and a monitor's own logical px (what a pass
// element's boundingBox() answers).
namespace Geometry {

[[nodiscard]] inline bool drawable(const CBox& box) {
    return std::isfinite(box.x) && std::isfinite(box.y) && std::isfinite(box.w) && std::isfinite(box.h) && box.w > 0.0 && box.h > 0.0;
}

[[nodiscard]] inline bool isPinned(const PHLWINDOW& window) {
    return static_cast<bool>(window->m_state & Desktop::View::WINDOW_STATE_PINNED);
}

// A window's box in framebuffer px.
[[nodiscard]] inline std::optional<CBox> windowPixelBox(const PHLWINDOW& window, const PHLMONITOR& monitor) {
    if (!window || !monitor)
        return std::nullopt;
    auto box = window->getWindowMainSurfaceBox();
    if (const auto workspace = window->m_workspace; workspace && !isPinned(window))
        box.translate(workspace->m_renderOffset->value());
    box.translate(-monitor->m_position + window->presentation().floatingOffset());
    box.scale(monitor->m_scale);
    box.round();
    return box;
}

// A window's box in global logical px, `padding` framebuffer px wider on each side.
[[nodiscard]] inline std::optional<CBox> windowGlobalBox(const PHLWINDOW& window, float padding) {
    if (!window)
        return std::nullopt;
    auto box = window->getWindowMainSurfaceBox();
    // a sliding workspace moves what is under a still window, which nothing else tells
    if (const auto workspace = window->m_workspace; workspace && workspace->m_renderOffset->isBeingAnimated() && !isPinned(window))
        box.translate(workspace->m_renderOffset->value());
    box.translate(window->presentation().floatingOffset());
    const auto monitor = window->m_monitor.lock();
    box.expand(padding / (monitor ? monitor->m_scale : 1.0f));
    return box;
}

// Global logical px -> framebuffer px.
[[nodiscard]] inline std::optional<CBox> toMonitorPixels(CBox box, const PHLMONITOR& monitor) {
    if (!monitor)
        return std::nullopt;
    box.translate(-monitor->m_position);
    box.scale(monitor->m_scale).round().noNegativeSize();
    return drawable(box) ? std::optional(box) : std::nullopt;
}

// Framebuffer px -> the monitor's logical px, `padding` framebuffer px wider on each side.
[[nodiscard]] inline std::optional<CBox> toPaddedLogical(std::optional<CBox> box, const PHLMONITOR& monitor, float padding) {
    if (!box || !monitor)
        return std::nullopt;
    const float scale = monitor->m_scale > 0.0f ? monitor->m_scale : 1.0f;
    box->scale(1.0 / scale).expand(padding / scale).noNegativeSize().round();
    return drawable(*box) ? box : std::nullopt;
}

// A workspace slide or fade moves everything behind a still glass. Every workspace is looked at:
// the one animating away is no longer the monitor's active or special one.
[[nodiscard]] inline bool anyWorkspaceAnimating(const PHLMONITOR& monitor) {
    for (const auto& workspace : State::workspaceState()->workspaces())
        if (workspace->m_monitor == monitor && (workspace->m_renderOffset->isBeingAnimated() || workspace->m_alpha->isBeingAnimated()))
            return true;
    return false;
}

// A render that is not the monitor's own frame: a capture, a caller's own framebuffer, or one with
// a render modifier. Its picture and its geometry must reach none of our caches.
[[nodiscard]] inline bool isForeignRender(const Render::CRenderContext& ctx) {
    // a capture runs the monitor's whole pipeline: only this tells it
    if (ctx.m_renderingCapture)
        return true;
    const auto& data = ctx.m_data;
    if (data.mainFB && data.currentFB != data.mainFB)
        return true;
    return data.renderModif.enabled && !data.renderModif.modifs.empty();
}

} // namespace Geometry
