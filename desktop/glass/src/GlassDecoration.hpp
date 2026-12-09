#pragma once

#include "ResampleGate.hpp"
#include "SampleMap.hpp"
#include "Style.hpp"

#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/render/decorations/IHyprWindowDecoration.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/SharedDefs.hpp>

// The glass of one window: one tagged oblio_glass:<style> has it (WindowGlass.cpp).
class CGlassDecoration final : public IHyprWindowDecoration {
  public:
    explicit CGlassDecoration(const PHLWINDOW& window) : IHyprWindowDecoration(window) {}
    ~CGlassDecoration() override;

    [[nodiscard]] SDecorationPositioningInfo getPositioningInfo() override;
    void                                     onPositioningReply(const SDecorationPositioningReply&) override {}
    void                                     draw(Render::CRenderContext& ctx, PHLMONITOR monitor, float const& alpha, const Render::SWindowRenderPresentation&) override;
    [[nodiscard]] eDecorationType            getDecorationType() override { return DECORATION_CUSTOM; }
    void                                     updateWindow(PHLWINDOW window) override;
    void                                     damageEntire() override;
    [[nodiscard]] eDecorationLayer           getDecorationLayer() override { return DECORATION_LAYER_BOTTOM; }
    [[nodiscard]] uint64_t                   getDecorationFlags() override { return DECORATION_NON_SOLID; }
    [[nodiscard]] std::string                getDisplayName() override { return "Oblio glass"; }

    [[nodiscard]] PHLWINDOW     window() const { return owningWindow(); }
    [[nodiscard]] bool          glassed() const;
    // The style its tag names; DEFAULT_STYLE for a name there is no style of.
    [[nodiscard]] const SStyle& style() const;

    // Queues its element in the pass; from draw(), and for a fullscreen window, which Hyprland
    // draws without its decorations.
    void queue(Render::CRenderContext& ctx);
    void onFullscreenChanged();

    // What its element asks for:
    // Hyprland draws a floating window over a fullscreen one twice: only the last copy's element counts.
    [[nodiscard]] bool isLastQueued(uint64_t serial, uint32_t index) const { return serial == 0 || (serial == m_queuedSerial && index == m_queuedIndex); }
    // The cached sample is missing or stale; `box` is the window's, in framebuffer px.
    [[nodiscard]] bool wantsSample(const Render::CRenderContext& ctx, const PHLMONITOR& monitor, const CBox& box) const;
    void               render(Render::CRenderContext& ctx);

    // What is behind it changed: a new sample in the next frame, at most windows:live_resample_fps a second.
    void markBackgroundDirty();
    void flushHeldMark();

  private:
    SP<Render::IFramebuffer>  m_sample;
    GlassRenderer::SSampleMap m_sampleMap;
    uint64_t                  m_sampledGeneration = 0; // the monitor's (SMonitorState)
    bool                      m_hasSample         = false;
    bool                      m_backgroundDirty   = false;
    CResampleGate             m_gate;

    // as updateWindow() last saw it
    Vector2D m_lastPosition;
    Vector2D m_lastSize;

    bool m_noBlurSet = false;

    uint64_t m_queuedSerial = 0;
    uint32_t m_queuedIndex  = 0;

    mutable CStyleHandle m_style;

    // Glass takes the place of Hyprland's blur, which would draw its own, cached without the glass,
    // over it: the window's noblur property is set while it is glassed.
    void setNoBlur(bool on);
    // m_sample is fit to draw: kept as it is or taken anew. False: nothing to draw this frame.
    [[nodiscard]] bool refreshSample(Render::CRenderContext& ctx, const PHLMONITOR& monitor, const CBox& box);
};
