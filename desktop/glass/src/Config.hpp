#pragma once

#include <hyprland/src/config/values/ConfigValues.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>

// plugin:oblio_glass:*, set with hl.config({ plugin = { oblio_glass = { ... } } })
struct SPluginConfig {
    SP<Config::Values::CBoolValue> layersEnabled;
    // resample glass when a surface behind it commits, at most that often a second (0: every frame)
    SP<Config::Values::CBoolValue> layersLiveResample;
    SP<Config::Values::CIntValue>  layersLiveResampleFps;
    SP<Config::Values::CBoolValue> windowsLiveResample;
    SP<Config::Values::CIntValue>  windowsLiveResampleFps;
    // counters and GPU stage timers (Diagnostics.hpp)
    SP<Config::Values::CBoolValue> debugTimers;

    void registerValues(HANDLE handle);
};
