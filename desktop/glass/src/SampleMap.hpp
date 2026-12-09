#pragma once

// Where a glass box's background sample comes from and lands. No Hyprland include: tests/ builds it alone.

#include <algorithm>

#include <hyprutils/math/Box.hpp>
#include <hyprutils/math/Vector2D.hpp>

namespace GlassRenderer {

using Hyprutils::Math::CBox;
using Hyprutils::Math::Vector2D;

// What is sampled around a glass box, so its blur and refraction have pixels to read past its edge.
inline constexpr int SAMPLE_PADDING_PX = 120;

// The affine map from source-framebuffer pixels into the sample: the blit and the glass shader
// both take their coordinates from it. Its size is the box's, at most the framebuffer's, padded,
// whatever the box's position: a box crossing a framebuffer edge keeps its sample framebuffer.
struct SSampleMap {
    int   fullWidth = 1, fullHeight = 1;                  // the sampled rect's size, source px
    int   width = 1, height = 1;                          // the sample's size
    int   srcX0 = 0, srcY0 = 0, srcX1 = 1, srcY1 = 1;     // the sampled rect: (srcX0, srcY0) lands on sample (0, 0)
    int   readX0 = 0, readY0 = 0, readX1 = 1, readY1 = 1; // the part of it on the framebuffer, padded
    float scaleX = 1, scaleY = 1;
    // the box's own UV -> the sample's; identity until a sample is taken
    Vector2D uvOffset{0.0, 0.0};
    Vector2D uvScale{1.0, 1.0};

    // The same sample, seen from another box inside the sampled rect.
    [[nodiscard]] SSampleMap forBox(const CBox& box) const {
        SSampleMap map = *this;
        map.uvScale    = {box.w / fullWidth, box.h / fullHeight};
        map.uvOffset   = {(box.x - srcX0) / fullWidth, (box.y - srcY0) / fullHeight};
        return map;
    }

    [[nodiscard]] CBox readBox() const {
        return {static_cast<double>(readX0), static_cast<double>(readY0), static_cast<double>(readX1 - readX0), static_cast<double>(readY1 - readY0)};
    }
};

[[nodiscard]] inline SSampleMap sampleMapFor(const CBox& box, const Vector2D& framebufferSize, int downscale) {
    // Only the part of the box on the framebuffer has pixels to sample. The box's size is
    // the client's choice and can exceed any texture size the GPU accepts. A non-finite
    // coordinate lands on a bound, never in an int conversion.
    const auto   bounded = [](double value, double low, double high) { return value > low ? std::min(value, high) : low; };
    const double left    = bounded(box.x, 0.0, framebufferSize.x);
    const double top     = bounded(box.y, 0.0, framebufferSize.y);
    const double right   = bounded(box.x + box.width, left, framebufferSize.x);
    const double bottom  = bounded(box.y + box.height, top, framebufferSize.y);
    // The size never follows the position, or a box crossing an edge would reallocate its
    // sample every frame: the box moved inside the framebuffer, padded.
    const double width  = bounded(box.width, 0.0, framebufferSize.x);
    const double height = bounded(box.height, 0.0, framebufferSize.y);

    SSampleMap map;
    map.fullWidth  = static_cast<int>(width) + 2 * SAMPLE_PADDING_PX;
    map.fullHeight = static_cast<int>(height) + 2 * SAMPLE_PADDING_PX;
    map.srcX0      = static_cast<int>(bounded(box.x, 0.0, framebufferSize.x - width)) - SAMPLE_PADDING_PX;
    map.srcY0      = static_cast<int>(bounded(box.y, 0.0, framebufferSize.y - height)) - SAMPLE_PADDING_PX;
    map.srcX1      = map.srcX0 + map.fullWidth;
    map.srcY1      = map.srcY0 + map.fullHeight;
    map.readX0     = std::max(map.srcX0, static_cast<int>(left) - SAMPLE_PADDING_PX);
    map.readY0     = std::max(map.srcY0, static_cast<int>(top) - SAMPLE_PADDING_PX);
    map.readX1     = std::min(map.srcX1, static_cast<int>(right) + SAMPLE_PADDING_PX);
    map.readY1     = std::min(map.srcY1, static_cast<int>(bottom) + SAMPLE_PADDING_PX);

    map.width  = std::max(1, map.fullWidth / downscale);
    map.height = std::max(1, map.fullHeight / downscale);
    map.scaleX = static_cast<float>(map.width) / static_cast<float>(map.fullWidth);
    map.scaleY = static_cast<float>(map.height) / static_cast<float>(map.fullHeight);
    return map.forBox(box); // the glass quad spans the whole box
}

// The bezel is at most half the glass's short side: wider could only flatten its middle.
inline constexpr float BEZEL_MAX_FRACTION = 0.5f;

// The bezel's width as a fraction of the glass's short side: edge_thickness_px (logical px)
// where set, else the relative edge_thickness as it is.
[[nodiscard]] constexpr float bezelFraction(float relative, float logicalPx, float monitorScale, float shortSidePx) noexcept {
    if (!(logicalPx > 0.0f) || !(shortSidePx > 0.0f))
        return relative;
    return std::min(logicalPx * (monitorScale > 0.0f ? monitorScale : 1.0f) / shortSidePx, BEZEL_MAX_FRACTION);
}

} // namespace GlassRenderer
