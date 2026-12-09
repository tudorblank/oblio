#pragma once

#include "HyprlandIdentity.hpp"

#include <cstdint>
#include <hyprland/src/plugins/PluginAPI.hpp>

#include <optional>
#include <string>
#include <string_view>

// Decides, before PLUGIN_INIT touches anything else, whether this copy may run.
// A paused copy registers nothing: no hook, decoration, listener, config value,
// hyprctl command, protocol global or GL object.
namespace LoadGuard {

enum class EPauseReason : uint8_t {
    None,
    HyprlandVersion, // built for another Hyprland commit or tag, or no way to tell
    Dependencies,    // same Hyprland, other aquamarine/hyprutils/... versions
    Duplicate,       // another oblio_glass copy is already active
};

struct SVerdict {
    EPauseReason               reason   = EPauseReason::None;
    HyprlandIdentity::EVerdict identity = HyprlandIdentity::EVerdict::Unknown;
    std::string                message; // "built for Hyprland v0.57.2 (11cbc6c577b8), running v0.57.3 (...)"
};

// Calls only getHyprlandVersion() and __hyprland_api_get_hash(): both
// extern "C" and unchanged across Hyprland versions, so they are safe to call
// from a build made for another Hyprland.
[[nodiscard]] SVerdict checkCompatibility(HANDLE handle);

// Reads Hyprland's plugin list, whose layout comes from our headers: call it
// only once checkCompatibility() passed. Empty when no other copy is active.
[[nodiscard]] std::optional<std::string> otherActiveCopyPath();

// OBLIO_GLASS_SKIP_VERSION_CHECK, read from Hyprland's own environment.
[[nodiscard]] bool skipRequested();

[[nodiscard]] std::string_view reasonCode(EPauseReason reason) noexcept;

// `versionCheck` in `hyprctl oblio_glass status`, for a copy that went on to load.
[[nodiscard]] std::string_view checkResult(const SVerdict& verdict) noexcept;

} // namespace LoadGuard
