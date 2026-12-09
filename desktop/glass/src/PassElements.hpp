#pragma once

#include <hyprland/src/helpers/memory/Memory.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>
#include <hyprutils/math/Box.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

class CGlassDecoration;
class CGlassLayerSurface;

// The plugin's elements in Hyprland's render pass. They may be simplified away like any other: one
// whose padded box misses the frame's damage has nothing to show.
class CGlassElement : public IPassElement {
  public:
    [[nodiscard]] bool needsLiveBlur(Render::CRenderContext&) override { return false; }
    [[nodiscard]] bool needsPrecomputeBlur(Render::CRenderContext&) override { return false; }
    [[nodiscard]] ePassElementType type() override { return EK_CUSTOM; }
};

// A window's glass, under it.
class CGlassWindowElement : public CGlassElement {
  public:
    // serial 0: not the monitor's own frame. Of a frame's copies only the last queued one draws.
    CGlassWindowElement(WP<CGlassDecoration> decoration, uint64_t serial, uint32_t index) : m_decoration(std::move(decoration)), m_serial(serial), m_index(index) {}

    std::vector<UP<IPassElement>>     draw(Render::CRenderContext& ctx) override;
    void                              discard(Render::CRenderContext& ctx) override;
    // Only for a frame that takes a new sample: what is under it must be drawn again, all of it.
    // Hyprland aborts on an element that needs live blur and has no bounding box: never both.
    [[nodiscard]] bool                needsLiveBlur(Render::CRenderContext& ctx) override;
    [[nodiscard]] std::optional<CBox> boundingBox(Render::CRenderContext& ctx) override;
    [[nodiscard]] const char*         passName() override { return "CGlassWindowElement"; }

  private:
    WP<CGlassDecoration> m_decoration;
    uint64_t             m_serial;
    uint32_t             m_index;
};

// Before a glassed layer: samples what is behind it, and sends the layer into a texture.
class CGlassLayerSampleElement : public CGlassElement {
  public:
    explicit CGlassLayerSampleElement(std::shared_ptr<CGlassLayerSurface> layer) : m_layer(std::move(layer)) {}

    std::vector<UP<IPassElement>>     draw(Render::CRenderContext& ctx) override;
    [[nodiscard]] bool                needsLiveBlur(Render::CRenderContext& ctx) override; // as CGlassWindowElement's
    [[nodiscard]] std::optional<CBox> boundingBox(Render::CRenderContext& ctx) override;
    [[nodiscard]] const char*         passName() override { return "CGlassLayerSampleElement"; }

  private:
    std::shared_ptr<CGlassLayerSurface> m_layer;
};

// After it: draws its glass, with that texture over it.
class CGlassLayerCompositeElement : public CGlassElement {
  public:
    CGlassLayerCompositeElement(std::shared_ptr<CGlassLayerSurface> layer, float alpha) : m_layer(std::move(layer)), m_alpha(alpha) {}

    std::vector<UP<IPassElement>>     draw(Render::CRenderContext& ctx) override;
    void                              discard(Render::CRenderContext& ctx) override;
    [[nodiscard]] std::optional<CBox> boundingBox(Render::CRenderContext& ctx) override;
    [[nodiscard]] const char*         passName() override { return "CGlassLayerCompositeElement"; }

  private:
    std::shared_ptr<CGlassLayerSurface> m_layer;
    float                               m_alpha;
};

// The last element of a frame: no layer may leave the pass drawing into its texture.
class CGlassRedirectGuard : public CGlassElement {
  public:
    std::vector<UP<IPassElement>> draw(Render::CRenderContext& ctx) override;
    void                          discard(Render::CRenderContext& ctx) override;
    [[nodiscard]] const char*     passName() override { return "CGlassRedirectGuard"; }
};

inline constexpr std::array GLASS_ELEMENTS = {"CGlassWindowElement", "CGlassLayerSampleElement", "CGlassLayerCompositeElement", "CGlassRedirectGuard"};
