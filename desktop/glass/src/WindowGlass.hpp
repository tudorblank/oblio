#pragma once

#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/helpers/memory/Memory.hpp>
#include <hyprland/src/render/Renderer.hpp>

#include <optional>
#include <string_view>

class CGlassDecoration;

// Which windows have glass, and what they do in a frame.
namespace WindowGlass {

// The style a window's rules tag it with (oblio_glass:<style>); none: no glass.
[[nodiscard]] std::optional<std::string_view> styleOf(const PHLWINDOW& window);
[[nodiscard]] SP<CGlassDecoration>            decorationOf(const PHLWINDOW& window);

// Gives a window its decoration or takes it away, as its rules now say.
void sync(const PHLWINDOW& window);
void syncAll();
void forget(const PHLWINDOW& window);
// Takes every one away.
void removeAll();

// Before and after Hyprland draws a window (RENDER_PRE_WINDOW, RENDER_POST_WINDOW).
void beginWindow(Render::CRenderContext& ctx);
void endWindow();
// What a monitor frame starts with: the windows fading out, which are drawn as pictures.
void hashFadeouts(const PHLMONITOR& monitor);

} // namespace WindowGlass
