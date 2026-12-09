#include "GlobalState.hpp"
#include "Notify.hpp"

#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/state/MonitorState.hpp>

#include <algorithm>
#include <format>

SGlobalState::SMonitorState& SGlobalState::monitorState(MONITORID id) {
    const auto [it, made] = monitors.try_emplace(id);
    if (made)
        it->second.generation = ++m_lastGeneration;
    return it->second;
}

void SGlobalState::sceneChanged(const PHLMONITOR& monitor) {
    if (monitor)
        monitorState(monitor->m_id).generation = ++m_lastGeneration;
}

void SGlobalState::allScenesChanged() {
    for (const auto& monitor : State::monitorState()->monitors()) {
        sceneChanged(monitor);
        g_pHyprRenderer->damageMonitor(monitor);
    }
}

void SGlobalState::forgetMonitor(const PHLMONITOR& monitor) {
    if (!monitor)
        return;
    Render::GL::g_pHyprOpenGL->makeEGLCurrent(); // it holds a framebuffer
    monitors.erase(monitor->m_id);
    diagnostics.monitors.erase(monitor->m_id);
    for (auto& [ns, byMonitor] : layerShapes)
        byMonitor.erase(monitor->m_name);
    std::erase_if(layerShapes, [](const auto& entry) { return entry.second.empty(); });
}

const SLayerShapes* SGlobalState::findLayerShapes(std::string_view ns, std::string_view monitor) const {
    const auto it = layerShapes.find(ns);
    if (it == layerShapes.end())
        return nullptr;
    auto entry = it->second.find(monitor);
    if (entry == it->second.end())
        entry = it->second.find(std::string_view{});
    return entry == it->second.end() ? nullptr : &entry->second;
}

void reportRenderError(std::string_view what) {
    if (!g_state || g_state->renderErrorReported)
        return;
    g_state->renderErrorReported = true;
    notify(ENotice::Error, std::string(what));
}
