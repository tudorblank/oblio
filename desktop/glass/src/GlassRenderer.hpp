#pragma once

#include "BlurPlan.hpp"
#include "SampleMap.hpp"
#include "Shapes.hpp"
#include "Style.hpp"

#include <array>
#include <GLES3/gl32.h>
#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprutils/math/Region.hpp>
#include <optional>

// The GL pipeline window and layer glass share: sample what is behind the glass, blur it, draw the
// glass. Callers own their sample framebuffers.
namespace GlassRenderer {

// How far around the pointer the rim lights up (pointer_glow), logical px.
inline constexpr float POINTER_REACH_PX = 140.0f;

// Raw GL id of a framebuffer; empty for one that is not GL-backed: the caller skips its draw.
[[nodiscard]] std::optional<GLuint> fbId(const SP<Render::IFramebuffer>& framebuffer);

// True when the frame redraws (damage) every pixel sampleBackground() would read for `box`, so a
// sample taken now has no stale pixels in it. `box` in framebuffer pixels: Hyprland draws the pass
// unrotated, so the monitor's transform never matters here.
[[nodiscard]] bool sampleRegionCovered(const CBox& box, const SP<Render::IFramebuffer>& source, const CRegion& damage);

// Copies what is behind `box`, padded, into the sample (made or resized as needed); the map says
// where it landed. False when nothing was sampled.
bool sampleBackground(Render::CRenderContext& ctx, SP<Render::IFramebuffer>& sample, const SP<Render::IFramebuffer>& source, const CBox& box, int downscale,
                      SSampleMap& map);

// Blurs the sample; `caller` is bound again afterwards, its viewport with it.
void blurBackground(Render::CRenderContext& ctx, const SP<Render::IFramebuffer>& sample, const SBlurPlan& blur, const SP<Render::IFramebuffer>& caller);

// A layer drawn into its own texture, as large as the monitor's framebuffer.
struct SLayerTexture {
    GLuint   id = 0;
    Vector2D size;
};

// A window's glass: the shape is the box, its radii top-left, top-right, bottom-right, bottom-left.
struct SWindowGlass {
    std::array<float, 4> radii{};
    float                roundingPower = 2.0f;
};

// A layer's glass: the shapes, in px of the drawn box, with the layer itself over them.
struct SLayerGlass {
    SLayerTexture layer;
    // the drawn box's place in the layer box, whole px: the noise stays laid on the layer
    Vector2D                                     noiseOrigin{0.0, 0.0};
    int                                          count = 0;
    std::array<std::array<float, 4>, MAX_SHAPES> rects{};
    std::array<std::array<float, 4>, MAX_SHAPES> radii{};
    std::array<float, MAX_SHAPES>                strength{};
};

struct SGlassDraw {
    const SP<Render::IFramebuffer>& sample;
    const SSampleMap&               sampleMap;
    const SP<Render::IFramebuffer>& target;
    CBox                            box; // framebuffer pixels
    float                           alpha = 1.0f;
    const SStyle&                   style;
};

void drawGlass(Render::CRenderContext& ctx, const SGlassDraw& draw, const SWindowGlass& window);
void drawGlass(Render::CRenderContext& ctx, const SGlassDraw& draw, const SLayerGlass& layer);

// Only the layer's own pixels: the part of a layer's box with no glass.
void drawLayerContent(Render::CRenderContext& ctx, const SP<Render::IFramebuffer>& target, const CBox& box, const SLayerTexture& layer);

} // namespace GlassRenderer
