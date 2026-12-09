#pragma once

// How strong a blur is drawn: at which size, radius and number of passes. No Hyprland include:
// tests/ builds it alone.

#include "Style.hpp"

#include <algorithm>
#include <cmath>

namespace GlassRenderer {

// One pass of the blur shader reads this many texels each way: a larger radius would be cut off
// short of its 3 sigma.
inline constexpr int BLUR_TAP_CAP = 32;
// passes a strong blur may be split into so none is cut off
inline constexpr int BLUR_MAX_PASSES = 16;
// blur_strength 1 = this much radius, full-resolution px
inline constexpr float BLUR_RADIUS_PER_STRENGTH = 12.0f;
// Half size is 4x cheaper, but a weak blur shows the lower resolution.
inline constexpr int   BLUR_DOWNSCALE           = 2;
inline constexpr float BLUR_DOWNSCALE_THRESHOLD = 0.35f; // blur_strength

struct SBlurPasses {
    float radius;
    int   count;
};

// N passes at radius r blur like one at r * sqrt(N) (gaussians compound): the fewest passes of the
// same total blur that stay under the tap cap, never more than asked for unless one would pass it.
[[nodiscard]] inline SBlurPasses splitBlurPasses(float radius, int passes) noexcept {
    const float total  = radius * std::sqrt(static_cast<float>(passes));
    const float ratio  = total / static_cast<float>(BLUR_TAP_CAP);
    const int   needed = static_cast<int>(std::ceil(std::min(ratio * ratio, static_cast<float>(BLUR_MAX_PASSES))));
    const int   count  = std::max(1, needed);
    if (count == passes)
        return {radius, passes};
    return {total / std::sqrt(static_cast<float>(count)), count};
}

struct SBlurPlan {
    int   downscale;
    float radius; // px of the downscaled sample
    int   passes;
};

[[nodiscard]] inline SBlurPlan planBlur(const SStyle& style) noexcept {
    const int  downscale = style.blurStrength >= BLUR_DOWNSCALE_THRESHOLD ? BLUR_DOWNSCALE : 1;
    const int  asked     = static_cast<int>(std::clamp<int64_t>(style.blurIterations, 1, BLUR_ITERATIONS_LIMIT));
    const auto passes    = splitBlurPasses(style.blurStrength * BLUR_RADIUS_PER_STRENGTH / static_cast<float>(downscale), asked);
    return {downscale, passes.radius, passes.count};
}

} // namespace GlassRenderer
