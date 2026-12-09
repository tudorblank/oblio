#pragma once

// The glass shapes a layer gets from the shell, and the window tag. No Hyprland include: tests/ builds it alone.

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <hyprutils/math/Box.hpp>

// A window gets glass by one tag, oblio_glass:<style id> (a window rule's `tag`).
inline constexpr std::string_view TAG_PREFIX = "oblio_glass:";

// The style id a window's tags name; nullopt without the tag. Hyprland stores tags a rule set
// with a trailing '*'.
[[nodiscard]] inline std::optional<std::string_view> glassTagStyle(const std::set<std::string>& tags) {
    for (const auto& tag : tags) {
        if (!tag.starts_with(TAG_PREFIX))
            continue;
        std::string_view id = std::string_view(tag).substr(TAG_PREFIX.size());
        if (id.ends_with('*'))
            id.remove_suffix(1);
        return id;
    }
    return std::nullopt;
}

// The most shapes one layer gets (the shader's arrays are this long).
inline constexpr int MAX_SHAPES = 16;

// How far past a shape its antialiased edge reaches (the shader's EDGE_OUTER_PX), px, with room.
inline constexpr double GLASS_EDGE_PX = 2.0;

// Far beyond any monitor, but small enough that scaled sums and squares in the shader and the
// box maths stay finite.
inline constexpr double SHAPE_LIMIT_PX = 16384.0;

// A glass shape the shell sends for its layer (og.shapes): layer-local logical px; radii top-left,
// top-right, bottom-right, bottom-left, a negative one a capsule's.
struct SGlassShape {
    float                x = 0, y = 0, w = 0, h = 0;
    std::array<float, 4> radii{};
    float                strength = 1.0f; // materialized 0..1: lensing and presence ramp in together
};

// What og.shapes gave a layer on one monitor: its shapes and the style they are drawn in.
struct SLayerShapes {
    std::vector<SGlassShape> shapes;
    std::string              style;
};

// Any negative radius means a capsule.
[[nodiscard]] inline float clampShapeRadius(double value) noexcept {
    return value < 0.0 ? -1.0f : static_cast<float>(std::min(value, SHAPE_LIMIT_PX));
}

// A shape's rect (x, y, w, h) in its layer's pixel box: box-local, whole px; none when it has no area.
[[nodiscard]] inline std::optional<std::array<float, 4>> shapePixelRect(const SGlassShape& shape, double scale) noexcept {
    const auto w = static_cast<float>(shape.w * scale), h = static_cast<float>(shape.h * scale);
    if (!(w > 0.0f && h > 0.0f))
        return std::nullopt;
    return std::array<float, 4>{static_cast<float>(std::round(shape.x * scale)), static_cast<float>(std::round(shape.y * scale)), std::round(w), std::round(h)};
}

// A shape's corner radii in px: at most half its short side, which a capsule's are.
[[nodiscard]] inline std::array<float, 4> shapePixelRadii(const SGlassShape& shape, const std::array<float, 4>& rect, double scale) noexcept {
    const float          half = std::min(rect[2], rect[3]) / 2.0f;
    std::array<float, 4> radii{};
    for (size_t i = 0; i < radii.size(); i++)
        radii[i] = shape.radii[i] < 0.0f ? half : std::min(shape.radii[i] * static_cast<float>(scale), half);
    return radii;
}

// The part of a layer's pixel box its shapes' glass is drawn in: their union and its edge, inside
// the box. The corner stays an even number of px from the layer's, so a half-resolution sample
// keeps the grid a whole-box one has. None without a shape that has an area.
[[nodiscard]] inline std::optional<Hyprutils::Math::CBox> shapesPixelBox(const std::vector<SGlassShape>& shapes, const Hyprutils::Math::CBox& layer, double scale) {
    constexpr double FAR = std::numeric_limits<double>::infinity();
    double x0 = FAR, y0 = FAR, x1 = -FAR, y1 = -FAR;
    int    count = 0;
    for (const auto& shape : shapes) {
        if (count >= MAX_SHAPES)
            break;
        const auto rect = shapePixelRect(shape, scale);
        if (!rect)
            continue;
        count++;
        x0 = std::min(x0, static_cast<double>((*rect)[0]));
        y0 = std::min(y0, static_cast<double>((*rect)[1]));
        x1 = std::max(x1, static_cast<double>((*rect)[0] + (*rect)[2]));
        y1 = std::max(y1, static_cast<double>((*rect)[1] + (*rect)[3]));
    }
    x0 = std::max(0.0, std::floor((x0 - GLASS_EDGE_PX) / 2.0) * 2.0);
    y0 = std::max(0.0, std::floor((y0 - GLASS_EDGE_PX) / 2.0) * 2.0);
    x1 = std::min(layer.w, x1 + GLASS_EDGE_PX);
    y1 = std::min(layer.h, y1 + GLASS_EDGE_PX);
    if (!(x1 > x0 && y1 > y0))
        return std::nullopt;
    return Hyprutils::Math::CBox{layer.x + x0, layer.y + y0, x1 - x0, y1 - y0};
}

// What is sampled for that glass: its box out to a grid on the layer, inside the layer. Glass that
// moves or grows stays on one sample until it crosses a line; a sample box that followed it would
// shift the half-resolution blur by a fraction of a pixel every frame, which shimmers.
inline constexpr double SAMPLE_GRID_PX = 32.0;

[[nodiscard]] inline Hyprutils::Math::CBox sampleGridBox(const Hyprutils::Math::CBox& glass, const Hyprutils::Math::CBox& layer) {
    const auto   down = [](double value) { return std::floor(value / SAMPLE_GRID_PX) * SAMPLE_GRID_PX; };
    const auto   up   = [](double value) { return std::ceil(value / SAMPLE_GRID_PX) * SAMPLE_GRID_PX; };
    const double x0 = std::max(0.0, down(glass.x - layer.x)), y0 = std::max(0.0, down(glass.y - layer.y));
    const double x1 = std::min(layer.w, up(glass.x + glass.w - layer.x)), y1 = std::min(layer.h, up(glass.y + glass.h - layer.y));
    return {layer.x + x0, layer.y + y0, x1 - x0, y1 - y0};
}
