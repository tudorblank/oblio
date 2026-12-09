#pragma once

#include "ResampleGate.hpp"
#include "SampleMap.hpp"
#include "Shapes.hpp"
#include "Style.hpp"

#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/Renderer.hpp>

#include <optional>
#include <vector>

// The glass of one layer, drawn inside the shapes the shell sent for it (og.shapes). Two pass
// elements draw it: sampleAndRedirect() before the layer, endRedirect() and composite() after it.
class CGlassLayerSurface {
  public:
    explicit CGlassLayerSurface(const PHLLS& layer) : m_layer(layer) {}
    ~CGlassLayerSurface();

    CGlassLayerSurface(const CGlassLayerSurface&)            = delete;
    CGlassLayerSurface& operator=(const CGlassLayerSurface&) = delete;

    [[nodiscard]] PHLLS                           layer() const { return m_layer.lock(); }
    // nullptr without any
    [[nodiscard]] const std::vector<SGlassShape>* shapes() const;
    // DEFAULT_STYLE for a name there is no style of
    [[nodiscard]] const SStyle&                   style() const;

    // The layer, global logical px; none once it is gone.
    [[nodiscard]] std::optional<CBox> globalBox() const;
    // What its glass is drawn over, framebuffer px: the shapes' box, or none.
    [[nodiscard]] std::optional<CBox> glassBox(const PHLMONITOR& monitor) const;
    // What it is sampled over: that box on a grid (sampleGridBox).
    [[nodiscard]] std::optional<CBox> sampleBox(const PHLMONITOR& monitor) const;
    // The layer and what is sampled for it, padded, as pass elements' bounding boxes.
    [[nodiscard]] std::optional<CBox> paddedBox(const PHLMONITOR& monitor) const;
    [[nodiscard]] std::optional<CBox> paddedSampleBox(const PHLMONITOR& monitor) const;

    // The cached sample is missing or stale. needsLiveBlur() and sampleAndRedirect() must get the
    // same answer in a frame.
    [[nodiscard]] bool wantsSample(const PHLMONITOR& monitor) const;

    void sampleAndRedirect(Render::CRenderContext& ctx);
    // True when the pass was still drawing into this layer's texture: it no longer is.
    bool endRedirect(Render::CRenderContext& ctx);
    // Forgets a redirect someone else ended; true when there was one.
    bool dropRedirect();
    void composite(Render::CRenderContext& ctx, float alpha);

    void damageIfMoved();
    // New shapes: drawn again, and sampled when they left what was.
    void onShapesChanged();

    // What is behind it changed: a new sample in the next frame, at most layers:live_resample_fps a second.
    void                                      markBackgroundDirty();
    void                                      flushHeldMark();
    // Whose commits are its background: the padded sample box, global logical px, as last drawn.
    [[nodiscard]] const std::optional<CBox>&  watchBox() const { return m_watchBox; }
    // A commit of the layer's own surfaces is not.
    [[nodiscard]] bool                        ownsSurface(const SP<CWLSurfaceResource>& surface) const;

  private:
    PHLLSREF                  m_layer;
    SP<Render::IFramebuffer>  m_sample;
    GlassRenderer::SSampleMap m_sampleMap;
    CBox                      m_sampledBox;            // the box it was taken over: glass inside it needs no other
    uint64_t                  m_sampledGeneration = 0; // the monitor's (SMonitorState)
    bool                      m_hasSample         = false;
    bool                      m_backgroundDirty   = false;
    CResampleGate             m_gate;
    std::optional<CBox>       m_watchBox;

    // the monitor's shared framebuffer and what it stands in for, while the layer is drawn into it
    SP<Render::IFramebuffer> m_layerFramebuffer;
    SP<Render::IFramebuffer> m_redirectedFrom;

    // globalBox() as last drawn
    Vector2D m_lastPosition;
    Vector2D m_lastSize;

    mutable CStyleHandle m_style;

    [[nodiscard]] const SLayerShapes* layerShapes() const;
    [[nodiscard]] bool                animating() const;
    // m_sample is fit to draw: kept as it is or taken anew. False: nothing to draw this frame.
    [[nodiscard]] bool                refreshSample(Render::CRenderContext& ctx, const PHLMONITOR& monitor, const CBox& box);
    void                              damageSampleRegion();
};
