#pragma once

#include <hyprland/src/plugins/PluginAPI.hpp>

// Hyprland's renderLayer(), hooked: draws the glass of layers that have shapes. Unhooked with it.
class CRenderLayerHook {
  public:
    CRenderLayerHook() = default;
    ~CRenderLayerHook();

    CRenderLayerHook(const CRenderLayerHook&)            = delete;
    CRenderLayerHook& operator=(const CRenderLayerHook&) = delete;

    // Tells the user when there is nothing to hook or another plugin holds it.
    void install();
    void remove();

    [[nodiscard]] bool active() const { return m_hook; }
    // what it was hooked for, as it was
    [[nodiscard]] void* original() const { return m_hook->m_original; }

  private:
    CFunctionHook* m_hook = nullptr; // Hyprland's
};
