#include "Config.hpp"

namespace {

template <typename T, typename Default>
SP<T> addValue(HANDLE handle, const char* name, const char* description, Default defaultValue) {
    auto value = makeShared<T>(name, description, defaultValue);
    HyprlandAPI::addConfigValueV2(handle, value);
    return value;
}

} // namespace

void SPluginConfig::registerValues(HANDLE handle) {
    using namespace Config::Values;
    layersEnabled          = addValue<CBoolValue>(handle, "plugin:oblio_glass:layers:enabled", "glass on layers", false);
    layersLiveResample     = addValue<CBoolValue>(handle, "plugin:oblio_glass:layers:live_resample", "layer glass follows what moves behind it", true);
    layersLiveResampleFps  = addValue<CIntValue>(handle, "plugin:oblio_glass:layers:live_resample_fps", "at most this often (0: every frame)", Config::INTEGER{30});
    windowsLiveResample    = addValue<CBoolValue>(handle, "plugin:oblio_glass:windows:live_resample", "window glass follows what moves behind it", true);
    windowsLiveResampleFps = addValue<CIntValue>(handle, "plugin:oblio_glass:windows:live_resample_fps", "at most this often (0: every frame)", Config::INTEGER{30});
    debugTimers            = addValue<CBoolValue>(handle, "plugin:oblio_glass:debug:timers", "record `hyprctl oblio_glass stats`", false);
}
