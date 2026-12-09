#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <format>
#include <algorithm>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

// One glass look, every field set. The defaults are Oblio's base look ("pomme", dark):
// whatever a style leaves out draws like that.
struct SStyle {
    float   blurStrength        = 1.0f; // 1 = 12 px of blur radius
    int64_t blurIterations      = 2;
    float   noiseStrength       = 0.0f;
    float   refractionStrength  = 2.0f;
    float   refractionMode      = 0.0f; // 0 bulge, 1 concave
    float   refractionFalloff   = 1.0f; // power on the edge curve
    float   refractionCornerRadius = -1.0f; // px; negative = the shape's own corners
    float   refractionFlow      = 1.0f;
    float   refractionSpread    = 1.0f;
    float   chromaticAberration = 0.0f;
    float   fresnelStrength     = 0.1f;
    float   fresnelTint         = 0.0f;
    int64_t fresnelColor        = 0xffffff00; // RRGGBBAA
    float   specularStrength    = 0.4f;
    float   specularAngle       = 0.0f;
    float   bevelStrength       = 0.5f;
    float   bevelSize           = 4.0f; // logical px
    float   bevelTint           = 0.5f;
    float   bevelAngle          = 315.0f;
    float   bevelShadow         = 0.0f;
    int64_t bevelColor          = 0xffffff00;
    float   glassOpacity        = 1.0f;
    float   edgeThickness       = 0.024f; // of the shape's short side
    float   edgeThicknessPx     = 0.0f;   // logical px; 0 = edgeThickness
    float   lensDistortion      = 0.0f;
    float   pointerGlow         = 0.0f;
    float   brightness          = 1.1f;
    float   contrast            = 0.9f;
    float   saturation          = 1.0f;
    float   vibrancy            = 0.0f;
    float   vibrancyDarkness    = 0.0f;
    float   adaptiveDim         = 0.0f;
    float   adaptiveBoost       = 0.0f;
    int64_t tintColor           = 0x1a1a1a4a;

    bool operator==(const SStyle&) const = default;
};

inline constexpr SStyle DEFAULT_STYLE{};

// Every field's Lua key: og.style takes all of them, nothing else.
inline constexpr std::array<std::string_view, 34> STYLE_FIELDS = {
    "blur_strength", "blur_iterations", "noise_strength", "refraction_strength", "refraction_mode", "refraction_falloff",
    "refraction_corner_radius", "refraction_flow", "refraction_spread", "chromatic_aberration", "fresnel_strength", "fresnel_tint",
    "fresnel_color", "specular_strength", "specular_angle", "bevel_strength", "bevel_size", "bevel_tint", "bevel_angle",
    "bevel_shadow", "bevel_color", "glass_opacity", "edge_thickness", "edge_thickness_px", "lens_distortion", "pointer_glow",
    "brightness", "contrast", "saturation", "vibrancy", "vibrancy_darkness", "adaptive_dim", "adaptive_boost", "tint_color",
};

// Sets the field a Lua key names; false for a key no field has.
[[nodiscard]] inline bool setStyleField(SStyle& style, std::string_view key, double value) {
    const auto f = static_cast<float>(value);
    const auto i = static_cast<int64_t>(value < -9.0e18 ? -9.0e18 : value > 9.0e18 ? 9.0e18 : value);
    if (key == "blur_strength")                 style.blurStrength = f;
    else if (key == "blur_iterations")          style.blurIterations = i;
    else if (key == "noise_strength")           style.noiseStrength = f;
    else if (key == "refraction_strength")      style.refractionStrength = f;
    else if (key == "refraction_mode")          style.refractionMode = f;
    else if (key == "refraction_falloff")       style.refractionFalloff = f;
    else if (key == "refraction_corner_radius") style.refractionCornerRadius = f;
    else if (key == "refraction_flow")          style.refractionFlow = f;
    else if (key == "refraction_spread")        style.refractionSpread = f;
    else if (key == "chromatic_aberration")     style.chromaticAberration = f;
    else if (key == "fresnel_strength")         style.fresnelStrength = f;
    else if (key == "fresnel_tint")             style.fresnelTint = f;
    else if (key == "fresnel_color")            style.fresnelColor = i;
    else if (key == "specular_strength")        style.specularStrength = f;
    else if (key == "specular_angle")           style.specularAngle = f;
    else if (key == "bevel_strength")           style.bevelStrength = f;
    else if (key == "bevel_size")               style.bevelSize = f;
    else if (key == "bevel_tint")               style.bevelTint = f;
    else if (key == "bevel_angle")              style.bevelAngle = f;
    else if (key == "bevel_shadow")             style.bevelShadow = f;
    else if (key == "bevel_color")              style.bevelColor = i;
    else if (key == "glass_opacity")            style.glassOpacity = f;
    else if (key == "edge_thickness")           style.edgeThickness = f;
    else if (key == "edge_thickness_px")        style.edgeThicknessPx = f;
    else if (key == "lens_distortion")          style.lensDistortion = f;
    else if (key == "pointer_glow")             style.pointerGlow = f;
    else if (key == "brightness")               style.brightness = f;
    else if (key == "contrast")                 style.contrast = f;
    else if (key == "saturation")               style.saturation = f;
    else if (key == "vibrancy")                 style.vibrancy = f;
    else if (key == "vibrancy_darkness")        style.vibrancyDarkness = f;
    else if (key == "adaptive_dim")             style.adaptiveDim = f;
    else if (key == "adaptive_boost")           style.adaptiveBoost = f;
    else if (key == "tint_color")               style.tintColor = i;
    else
        return false;
    return true;
}

// A complete style from (key, value) pairs: every field once, finite, colours RRGGBBAA, 1..16 blur
// passes; or what is wrong with it.
[[nodiscard]] inline std::expected<SStyle, std::string> parseStyle(std::span<const std::pair<std::string_view, double>> fields) {
    SStyle                              style;
    std::array<bool, STYLE_FIELDS.size()> seen{};
    for (const auto& [key, value] : fields) {
        const auto at = std::ranges::find(STYLE_FIELDS, key);
        if (at == STYLE_FIELDS.end())
            return std::unexpected(std::format("unknown field '{}'", key));
        const auto index = static_cast<size_t>(at - STYLE_FIELDS.begin());
        if (seen[index])
            return std::unexpected(std::format("'{}' given twice", key));
        seen[index] = true;
        if (!std::isfinite(value))
            return std::unexpected(std::format("'{}' is not a finite number", key));
        if (key.ends_with("_color") && (value < 0.0 || value > 4294967295.0 || value != std::floor(value)))
            return std::unexpected(std::format("'{}' must be a colour 0xRRGGBBAA", key));
        if (key == "blur_iterations" && (value < 1.0 || value > 16.0 || value != std::floor(value)))
            return std::unexpected(std::string("'blur_iterations' must be a whole number 1..16"));
        (void)setStyleField(style, key, value);
    }
    for (size_t i = 0; i < STYLE_FIELDS.size(); i++)
        if (!seen[i])
            return std::unexpected(std::format("missing '{}'", STYLE_FIELDS[i]));
    return style;
}

// String-keyed maps looked up by string_view without building a string.
struct STransparentHash {
    using is_transparent = void;
    size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};
template <typename T>
using StringMap = std::unordered_map<std::string, T, STransparentHash, std::equal_to<>>;

using StyleMap = StringMap<SStyle>;

// A layer's or a window's style, kept between frames: looked up again only when its name or the
// set of styles changed (an og.style that adds or drops one bumps the epoch; a restyle edits the
// entry in place, which the pointer sees).
class CStyleHandle {
  public:
    const SStyle& get(const StyleMap& styles, uint64_t epoch, std::string_view name) {
        if (!m_style || epoch != m_epoch || name != m_name) {
            if (name != m_name)
                m_name.assign(name);
            const auto it = styles.find(name);
            m_style       = it != styles.end() ? &it->second : &DEFAULT_STYLE;
            m_epoch       = epoch;
        }
        return *m_style;
    }

  private:
    std::string   m_name;
    const SStyle* m_style = nullptr;
    uint64_t      m_epoch = 0;
};
