#pragma once

// One glass look. No Hyprland include: tests/ builds it alone.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>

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

// A field of SStyle and its Lua key.
struct SStyleField {
    std::string_view                                         key;
    std::variant<float SStyle::*, int64_t SStyle::*> member;
};

// og.style takes all of these, nothing else.
inline constexpr std::array STYLE_FIELDS = {
    SStyleField{"blur_strength", &SStyle::blurStrength},
    SStyleField{"blur_iterations", &SStyle::blurIterations},
    SStyleField{"noise_strength", &SStyle::noiseStrength},
    SStyleField{"refraction_strength", &SStyle::refractionStrength},
    SStyleField{"refraction_mode", &SStyle::refractionMode},
    SStyleField{"refraction_falloff", &SStyle::refractionFalloff},
    SStyleField{"refraction_corner_radius", &SStyle::refractionCornerRadius},
    SStyleField{"refraction_flow", &SStyle::refractionFlow},
    SStyleField{"refraction_spread", &SStyle::refractionSpread},
    SStyleField{"chromatic_aberration", &SStyle::chromaticAberration},
    SStyleField{"fresnel_strength", &SStyle::fresnelStrength},
    SStyleField{"fresnel_tint", &SStyle::fresnelTint},
    SStyleField{"fresnel_color", &SStyle::fresnelColor},
    SStyleField{"specular_strength", &SStyle::specularStrength},
    SStyleField{"specular_angle", &SStyle::specularAngle},
    SStyleField{"bevel_strength", &SStyle::bevelStrength},
    SStyleField{"bevel_size", &SStyle::bevelSize},
    SStyleField{"bevel_tint", &SStyle::bevelTint},
    SStyleField{"bevel_angle", &SStyle::bevelAngle},
    SStyleField{"bevel_shadow", &SStyle::bevelShadow},
    SStyleField{"bevel_color", &SStyle::bevelColor},
    SStyleField{"glass_opacity", &SStyle::glassOpacity},
    SStyleField{"edge_thickness", &SStyle::edgeThickness},
    SStyleField{"edge_thickness_px", &SStyle::edgeThicknessPx},
    SStyleField{"lens_distortion", &SStyle::lensDistortion},
    SStyleField{"pointer_glow", &SStyle::pointerGlow},
    SStyleField{"brightness", &SStyle::brightness},
    SStyleField{"contrast", &SStyle::contrast},
    SStyleField{"saturation", &SStyle::saturation},
    SStyleField{"vibrancy", &SStyle::vibrancy},
    SStyleField{"vibrancy_darkness", &SStyle::vibrancyDarkness},
    SStyleField{"adaptive_dim", &SStyle::adaptiveDim},
    SStyleField{"adaptive_boost", &SStyle::adaptiveBoost},
    SStyleField{"tint_color", &SStyle::tintColor},
};

// nullptr for a key no field has.
[[nodiscard]] constexpr const SStyleField* styleField(std::string_view key) noexcept {
    const auto* const it = std::ranges::find(STYLE_FIELDS, key, &SStyleField::key);
    return it == STYLE_FIELDS.end() ? nullptr : it;
}

// A blur of more passes than this costs more than it shows.
inline constexpr int64_t BLUR_ITERATIONS_LIMIT = 5;

// A complete style from (key, value) pairs: every field once, finite, colours 0xRRGGBBAA, whole
// blur passes; or what is wrong with it.
[[nodiscard]] inline std::expected<SStyle, std::string> parseStyle(std::span<const std::pair<std::string_view, double>> values) {
    SStyle                                style;
    std::array<bool, STYLE_FIELDS.size()> seen{};
    for (const auto& [key, value] : values) {
        const auto* const field = styleField(key);
        if (!field)
            return std::unexpected(std::format("unknown field '{}'", key));
        auto& given = seen[static_cast<size_t>(field - STYLE_FIELDS.data())];
        if (given)
            return std::unexpected(std::format("'{}' given twice", key));
        given = true;
        if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
            return std::unexpected(std::format("'{}' is not a finite number", key));
        if (const auto* const whole = std::get_if<int64_t SStyle::*>(&field->member)) {
            const bool   passes = key == "blur_iterations";
            const double low = passes ? 1.0 : 0.0, high = passes ? static_cast<double>(BLUR_ITERATIONS_LIMIT) : 4294967295.0;
            if (value < low || value > high || value != std::floor(value))
                return std::unexpected(std::format("'{}' must be {}", key, passes ? std::format("a whole number 1..{}", BLUR_ITERATIONS_LIMIT) : "a colour 0xRRGGBBAA"));
            style.*(*whole) = static_cast<int64_t>(value);
        } else
            style.*std::get<float SStyle::*>(field->member) = static_cast<float>(value);
    }
    for (size_t i = 0; i < STYLE_FIELDS.size(); i++)
        if (!seen[i])
            return std::unexpected(std::format("missing '{}'", STYLE_FIELDS[i].key));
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
