#pragma once

#include "Style.hpp"

#include <array>

#include <hyprland/src/config/shared/Types.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <typeinfo>
#include <unordered_map>
#include <vector>

// Window tag naming the style a window's glass is drawn in
inline constexpr std::string_view TAG_PRESET_PREFIX = "oblio_glass_preset_";

// Window tags for per-window enable/disable. Override the global `enabled` setting.
// `oblio_glass_disabled` always wins if both are present.
inline constexpr std::string_view TAG_ENABLED  = "oblio_glass_enabled";
inline constexpr std::string_view TAG_DISABLED = "oblio_glass_disabled";

// Hyprland stores dynamic tags (the `tag` window rule effect) with a trailing '*'.
// CTagKeeper::isTagged() normalizes this for exact lookups, but code iterating
// getTags() or registering preset names must strip it itself so "firefox" and
// "firefox*" refer to the same preset.
inline std::string stripDynamicTagMarker(std::string_view tag) {
    if (tag.ends_with('*'))
        tag.remove_suffix(1);
    return std::string(tag);
}

// A glass shape the shell sends for its layer (og.shapes): layer-local logical px; radii top-left,
// top-right, bottom-right, bottom-left, a negative one a capsule's.
struct SGlassShape {
    float                x = 0, y = 0, w = 0, h = 0;
    std::array<float, 4> radii{};
    bool                 full = false; // the whole layer, whatever its size (an app's layer, like rofi)
    float                strength = 1.0f; // materialized 0..1: lensing and presence ramp in together
};

// What og.shapes gave a layer on one monitor: its shapes and the style they are drawn in.
struct SLayerShapes {
    std::vector<SGlassShape> shapes;
    std::string              style;
};


// Instrumentation mode (plugin:oblio_glass:debug:mode). Isolates the render-pass
// cost from the GL pipeline cost for A/B measurement: hints_only skips all GL
// work in the pass elements while keeping their boundingBox/needsLiveBlur/
// disableSimplification hints; gl_work_only runs the GL pipeline as normal but
// forces needsLiveBlur/disableSimplification off on both pass elements.
enum class EDebugMode { OFF, HINTS_ONLY, GL_WORK_ONLY };

// Parses "off"/"hints_only"/"gl_work_only"; nullopt for anything else.
[[nodiscard]] std::optional<EDebugMode> parseDebugMode(std::string_view value);

// Reads plugin:oblio_glass:debug:mode, falling back to OFF for an unset global
// state or an unrecognized value (validateConfig() warns about the latter).
[[nodiscard]] EDebugMode currentDebugMode();

namespace ConfigKeys {
inline constexpr auto ENABLED             = "plugin:oblio_glass:enabled";
inline constexpr auto MANAGE_WINDOW_BLUR  = "plugin:oblio_glass:manage_window_blur";
inline constexpr auto SKIP_OPAQUE_WINDOWS = "plugin:oblio_glass:skip_opaque_windows";
inline constexpr auto BLUR_FOLD           = "plugin:oblio_glass:blur_fold";
inline constexpr auto DEBUG_MODE   = "plugin:oblio_glass:debug:mode";
inline constexpr auto DEBUG_TIMERS = "plugin:oblio_glass:debug:timers";
inline constexpr auto LAYERS_ENABLED            = "plugin:oblio_glass:layers:enabled";
inline constexpr auto LAYERS_MASK_THRESHOLD             = "plugin:oblio_glass:layers:mask_threshold";
inline constexpr auto LAYERS_LIVE_RESAMPLE              = "plugin:oblio_glass:layers:live_resample";
inline constexpr auto LAYERS_LIVE_RESAMPLE_FPS          = "plugin:oblio_glass:layers:live_resample_fps";
inline constexpr auto LAYERS_FORCE_LIVE_RESAMPLE        = "plugin:oblio_glass:layers:force_live_resample";
// accepted and ignored: shapes decide what gets glass (glass.lua still sets it)
inline constexpr auto LAYERS_MASK_MODE                  = "plugin:oblio_glass:layers:mask_mode";
inline constexpr auto LAYERS_MASK_FEATHER               = "plugin:oblio_glass:layers:mask_feather";
inline constexpr auto WINDOWS_BACKGROUND_CACHE  = "plugin:oblio_glass:windows:background_cache";
inline constexpr auto WINDOWS_LIVE_RESAMPLE     = "plugin:oblio_glass:windows:live_resample";
inline constexpr auto WINDOWS_LIVE_RESAMPLE_FPS = "plugin:oblio_glass:windows:live_resample_fps";
} // namespace ConfigKeys

struct StringConfigPtr {
    void* const*          dataptr = nullptr;
    const std::type_info* type    = nullptr;
};

inline std::string_view readStringConfig(const StringConfigPtr& ptr) {
    if (!ptr.dataptr || !ptr.type)
        return {};

    if (*ptr.type == typeid(Config::STRING)) {
        const auto* value = *reinterpret_cast<Config::STRING* const*>(ptr.dataptr);
        return value ? std::string_view(*value) : std::string_view{};
    }

    return {};
}

// A Hyprland key stored as a bool: read through its reported type, so a key that
// reports anything else reads as unset instead of as a misread byte.
struct BoolConfigPtr {
    void* const*          dataptr = nullptr;
    const std::type_info* type    = nullptr;
};

inline bool readBoolConfig(const BoolConfigPtr& ptr) {
    if (!ptr.dataptr || !ptr.type || *ptr.type != typeid(bool))
        return false;

    return **reinterpret_cast<const bool* const*>(ptr.dataptr);
}

struct SPluginConfig {
    Config::BOOL* const*    enabled           = nullptr;
    // Glass replaces Hyprland's blur for glassed windows: when set, the plugin
    // marks them with the noblur window property so Hyprland composites them
    // against the live framebuffer (which contains the glass) instead of its
    // pre-frame cached blur.
    Config::BOOL* const*    manageWindowBlur  = nullptr;
    // Skip glass for windows CWindow::opaque() reports as opaque: nothing behind
    // them is visible, so sampling and blurring their background is wasted work.
    Config::BOOL* const*    skipOpaqueWindows = nullptr;
    // Derives a smaller blur pass count from the requested radius (GlassRenderer::
    // foldBlurPasses) instead of always running blur_iterations passes at full radius.
    Config::BOOL* const*    blurFold          = nullptr;

    // Performance diagnostics (see Diagnostics.hpp for the hyprctl side)
    StringConfigPtr         debugMode;
    Config::BOOL* const*    debugTimers = nullptr;

    Config::BOOL* const*    layersEnabled                 = nullptr;
    Config::FLOAT* const*   layersMaskThreshold           = nullptr;
    Config::BOOL* const*    layersLiveResample            = nullptr;
    Config::INTEGER* const* layersLiveResampleFps         = nullptr;
    Config::BOOL* const*    layersForceLiveResample       = nullptr;
    Config::FLOAT* const*   layersMaskFeather             = nullptr;

    Config::BOOL* const*    windowsBackgroundCache = nullptr;
    Config::BOOL* const*    windowsLiveResample    = nullptr;
    Config::INTEGER* const* windowsLiveResampleFps = nullptr;

};

void registerConfig(HANDLE handle);
void initConfigPointers(HANDLE handle, SPluginConfig& config);

// Forget the pending presets/layers before the config is parsed again (preReload callback)
void beginConfigReload();

// Swap pending data into active maps (reloaded callback). A reload that stopped before running
// any oblio_glass.* call and failed keeps what the last good one committed.
void commitPendingStyles();

// Validate config values and notify user of misconfigurations
void validateConfig();
