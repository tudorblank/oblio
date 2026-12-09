#pragma once

#include "GlassRenderer.hpp"
#include "PluginConfig.hpp"

#include <chrono>
#include <optional>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/render/Framebuffer.hpp>

// Glass of one layer surface, drawn inside the shapes the shell sent for it (og.shapes).
class CGlassLayerSurface {
  public:
    explicit CGlassLayerSurface(PHLLS layerSurface);
    ~CGlassLayerSurface();

    // The glass box in global-logical coordinates, the family BackgroundDamageObserver's
    // damagedBox uses. Nullopt: the layer is gone.
    [[nodiscard]] std::optional<CBox> globalBox() const;

    // globalBox() in monitor-local framebuffer pixels: the box every sample, mask and
    // composite of this state is computed in.
    [[nodiscard]] std::optional<CBox> pixelBox(PHLMONITOR monitor) const;

    // pixelBox() padded in monitor-local logical coordinates: the composite element's boundingBox().
    [[nodiscard]] std::optional<CBox> paddedLogicalBox(PHLMONITOR monitor) const;

    // The part of pixelBox() the glass is sampled and drawn over: the shapes' union, a little
    // wider for their antialiased edges. Nullopt without shapes.
    [[nodiscard]] std::optional<CBox> glassPixelBox(PHLMONITOR monitor) const;
    // glassPixelBox() padded in monitor-local logical coordinates: the sample element's boundingBox().
    [[nodiscard]] std::optional<CBox> paddedLogicalGlassBox(PHLMONITOR monitor) const;

    // The surface draws what this glass shows on top (the layer's surface tree),
    // so its commits are content, not background.
    [[nodiscard]] bool ownsContentSurface(const SP<CWLSurfaceResource>& surface) const;

    // Phase 1 (pre-surface): sample+blur background, redirect currentFB → temp FBO
    void sampleAndRedirect(Render::CRenderContext& ctx, PHLMONITOR monitor, float alpha);

    // The cached sample is missing or stale, so sampleAndRedirect() takes a new one.
    // CGlassLayerPassElement::needsLiveBlur() asks the same question before the draw:
    // both must get the same answer, so neither keeps a copy of the conditions.
    [[nodiscard]] bool wantsBackgroundResample(PHLMONITOR monitor) const;

    // Phase 2 (post-surface): restore currentFB, apply glass masked by temp FBO, blit surface
    void compositeAndRestore(Render::CRenderContext& ctx, PHLMONITOR monitor, float alpha);
    // A redirect no composite undid (the layer gone in between): undoRedirect() restores currentFB
    // when it is still this layer's temp FBO, dropRedirect() forgets it. Both true when there was one.
    bool undoRedirect(Render::CRenderContext& ctx, const PHLMONITOR& monitor);
    bool dropRedirect();

    void damageIfMoved();

    // Content below committed damage in our sample region — resample next frame
    void markBackgroundDirty();

    // Applies a mark markBackgroundDirty() owed under the rate limit once its
    // deadline passed, or re-arms the shared timer for it.
    void flushDeferredResample(std::chrono::steady_clock::time_point now);

    // The area whose commits are this glass's background: the padded glass box, global logical
    // px, as of the last frame it was drawn (shapes that change are drawn the same frame).
    [[nodiscard]] const std::optional<CBox>& watchBox() const { return m_watchBox; }

    [[nodiscard]] PHLLS getLayerSurface() const;

    // The shell's shapes for this layer (og.shapes), nullptr for none
    [[nodiscard]] const std::vector<SGlassShape>* shapes() const;
    // The style they are drawn in (DEFAULT_STYLE for none or an unknown name)
    [[nodiscard]] const SStyle& style() const;

  private:
    PHLLSREF                  m_layerSurface;
    SP<Render::IFramebuffer>  m_sampleFramebuffer;
    SP<Render::IFramebuffer>  m_tempFramebuffer; // the monitor's shared one, while redirected
    GlassRenderer::SSampleMap m_sampleMap;
    // The glass box the cached sample was taken for: a glass box inside it reuses the sample.
    CBox                      m_sampledBox;
    std::optional<CBox>       m_watchBox;
    bool                      m_hasCachedSample = false;
    bool                      m_backgroundDirty = false;

    // markBackgroundDirty() rate limit (layers.live_resample_fps): when the last mark landed.
    std::chrono::steady_clock::time_point m_lastDirtyMark{};
    // A mark the rate limit held back: the last change of a burst must still land.
    std::optional<std::chrono::steady_clock::time_point> m_deferredResampleAt;

    // Set at the end of sampleAndRedirect() when currentFB was actually redirected
    // to the temp FBO this frame, cleared by compositeAndRestore() after it reads it.
    // Guards against compositing against a stale temp FBO when the render pass
    // discarded the pre-surface element (see disableSimplification() in
    // GlassLayerPassElement.cpp).
    bool m_redirectedThisFrame = false;

    void damageSampleRegion();

    // Last globalBox() position/size, to detect movement and expand damage
    Vector2D m_lastPosition;
    Vector2D m_lastSize;

    // Scene generation at last blur — skip re-sampling when only the layer
    // surface content changed (e.g. clock tick) but the background didn't.
    uint64_t m_lastSceneGeneration = 0;

    // Saved currentFB pointer, restored in compositeAndRestore
    SP<Render::IFramebuffer> m_savedCurrentFB;

    [[nodiscard]] bool contentMapped() const;
    // The layer's position, size or fade is animating.
    [[nodiscard]] bool contentAnimating() const;

    [[nodiscard]] const SLayerShapes* layerShapes() const;

    mutable CStyleHandle m_style;
};
