#include "Notify.hpp"
#include "GlobalState.hpp"

#include <format>
#include <hyprland/src/helpers/Color.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>

void notify(ENotice kind, const std::string& text) {
    constexpr float SHOWN_MS = 10000;
    // not addNotificationV2: it passes Hyprland types inside std::any, which a paused copy must not
    HyprlandAPI::addNotification(PHANDLE, std::format("[{}] {}", PLUGIN_NAME, text),
                                 kind == ENotice::Error ? CHyprColor{1.0, 0.2, 0.2, 1.0} : CHyprColor{1.0, 0.8, 0.2, 1.0}, SHOWN_MS);
}
