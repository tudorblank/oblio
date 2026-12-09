#include "GlassDecoration.hpp"
#include "BackgroundDamageObserver.hpp"
#include "Diagnostics.hpp"
#include "Geometry.hpp"
#include "GlassRenderer.hpp"
#include "GlobalState.hpp"
#include "PassElements.hpp"
#include "WindowGlass.hpp"

#include <hyprland/src/desktop/rule/windowRule/WindowRuleApplicator.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/render/Renderer.hpp>

#include <ranges>

CGlassDecoration::~CGlassDecoration() {
    setNoBlur(false);
}

SDecorationPositioningInfo CGlassDecoration::getPositioningInfo() {
    SDecorationPositioningInfo info;
    info.priority       = 10000;
    info.policy         = DECORATION_POSITION_ABSOLUTE;
    info.desiredExtents = {{0, 0}, {0, 0}};
    return info;
}

bool CGlassDecoration::glassed() const {
    return WindowGlass::styleOf(window()).has_value();
}

const SStyle& CGlassDecoration::style() const {
    const auto owner = window();
    return m_style.get(g_state->styles, g_state->stylesEpoch, WindowGlass::styleOf(owner).value_or(std::string_view{}));
}

void CGlassDecoration::setNoBlur(bool on) {
    const auto owner = window();
    if (on == m_noBlurSet || !owner || !owner->m_ruleApplicator)
        return;
    m_noBlurSet = on;
    if (on)
        owner->m_ruleApplicator->noBlur().set(true, Desktop::Types::PRIORITY_SET_PROP);
    else
        owner->m_ruleApplicator->noBlur().unset(Desktop::Types::PRIORITY_SET_PROP);
    damageEntire();
}

void CGlassDecoration::onFullscreenChanged() {
    // the window's rules ran again, and may have dropped the property
    m_noBlurSet = false;
    damageEntire();
}

// ── Its place in the frame ───────────────────────────────────────────────────

// NOLINTNEXTLINE(performance-unnecessary-value-param)
void CGlassDecoration::draw(Render::CRenderContext& ctx, PHLMONITOR, float const&, const Render::SWindowRenderPresentation&) {
    if (!g_state)
        return;
    setNoBlur(glassed());
    if (!m_noBlurSet || Geometry::isForeignRender(ctx))
        return;
    queue(ctx);

    // a slide moves what is behind it, and Hyprland damages the window without our padding
    const auto owner = window();
    if (owner && !Geometry::isPinned(owner) && owner->m_workspace && owner->m_workspace->m_renderOffset->isBeingAnimated())
        damageEntire();
}

void CGlassDecoration::queue(Render::CRenderContext& ctx) {
    // a copy that will not be drawn
    if (g_state->dedupe.guard)
        return;
    uint64_t serial = 0;
    if (!ctx.m_renderingSnapshot && ctx.m_data.projectionType == Render::RPT_MONITOR) {
        serial         = g_state->frameSerial;
        m_queuedIndex  = m_queuedSerial == serial ? m_queuedIndex + 1 : 0;
        m_queuedSerial = serial;
    }
    // Hyprland draws a transformed window (wobble, motion blur) in a pass of its own, over nothing:
    // the glass goes into the one around it
    auto* const pass = g_state->dedupe.windowPass;
    (pass ? *pass : g_pHyprRenderer->currentPass(ctx)).add(makeUnique<CGlassWindowElement>(dynamicPointerCast<CGlassDecoration>(self()), serial, m_queuedIndex));
}

// ── What changes it ──────────────────────────────────────────────────────────

// Not the window asked for: another plugin may draw ours through a handle of its own.
// NOLINTNEXTLINE(performance-unnecessary-value-param)
void CGlassDecoration::updateWindow(PHLWINDOW) {
    // in a frame, the window may stand somewhere only for that picture
    if (g_pHyprRenderer->context().active() || !g_state || !glassed())
        return;
    damageEntire();

    const auto owner   = window();
    const auto monitor = owner->m_monitor.lock();
    if (!monitor)
        return;
    const auto position = owner->position(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
    const auto size     = owner->size(Desktop::View::IGeometric::GEOMETRIC_CURRENT);
    if (position == m_lastPosition && size == m_lastSize)
        return;
    m_lastPosition = position;
    m_lastSize     = size;

    // on a workspace not drawn it is behind nothing; one sliding or fading still is drawn
    const auto workspace = owner->m_workspace;
    if (workspace && !workspace->visible() && !workspace->m_forceRendering && !workspace->m_renderOffset->isBeingAnimated() && !workspace->m_alpha->isBeingAnimated() &&
        !Geometry::isPinned(owner))
        return;
    g_state->sceneChanged(monitor);
}

void CGlassDecoration::damageEntire() {
    // with its padding: what is sampled there must be drawn too
    if (const auto box = Geometry::windowGlobalBox(window(), GlassRenderer::SAMPLE_PADDING_PX))
        g_pHyprRenderer->damageBox(*box);
}

void CGlassDecoration::markBackgroundDirty() {
    if (m_backgroundDirty)
        return;
    if (!m_gate.pass(std::chrono::steady_clock::now(), g_state->config.windowsLiveResampleFps->value())) {
        if (const auto& held = m_gate.heldUntil())
            BackgroundDamageObserver::deferResample(*held);
        return;
    }
    m_backgroundDirty = true;
    // all that is sampled: outside the commit's damage there is still our own glass
    damageEntire();
}

void CGlassDecoration::flushHeldMark() {
    if (m_gate.heldUntil())
        markBackgroundDirty(); // still early: held again
}

// ── Drawing ──────────────────────────────────────────────────────────────────

bool CGlassDecoration::wantsSample(const Render::CRenderContext& ctx, const PHLMONITOR& monitor, const CBox& box) const {
    const auto owner  = window();
    const auto source = ctx.m_data.currentFB;
    if (!monitor || !owner || !source || !m_hasSample || !m_sample || m_backgroundDirty)
        return true;
    // updateWindow() tells only the start of an animation
    if (m_sampledGeneration != g_state->monitorState(monitor->m_id).generation || owner->positionAnimation()->isBeingAnimated() || owner->sizeAnimation()->isBeingAnimated() ||
        Geometry::anyWorkspaceAnimating(monitor))
        return true;
    // the sample a new one would be: a scale, blur or format change
    const auto map = GlassRenderer::sampleMapFor(box, source->m_size, GlassRenderer::planBlur(style()).downscale);
    return m_sample->m_size != Vector2D(map.width, map.height) || m_sample->m_drmFormat != source->m_drmFormat;
}

bool CGlassDecoration::refreshSample(Render::CRenderContext& ctx, const PHLMONITOR& monitor, const CBox& box) {
    using enum Diagnostics::ECounter;
    if (!wantsSample(ctx, monitor, box)) {
        Diagnostics::add(WindowCacheHits, monitor->m_id);
        return true;
    }
    const auto source = ctx.m_data.currentFB;
    if (!GlassRenderer::sampleRegionCovered(box, source, ctx.m_data.damage)) {
        // the framebuffer holds nothing of this frame outside its damage: all of it next frame
        damageEntire();
        Diagnostics::add(WindowDeferred, monitor->m_id);
        return m_hasSample;
    }
    Diagnostics::add(WindowCacheMisses, monitor->m_id);
    const auto blur = GlassRenderer::planBlur(style());
    GlassRenderer::sampleBackground(ctx, m_sample, source, box, blur.downscale, m_sampleMap);
    GlassRenderer::blurBackground(ctx, m_sample, blur, source);
    m_hasSample         = true;
    m_backgroundDirty   = false;
    m_sampledGeneration = g_state->monitorState(monitor->m_id).generation;

    // a layer's glass over this one shows it
    if (const auto global = Geometry::windowGlobalBox(window(), 0.0f))
        for (const auto& layer : g_state->layers | std::views::values)
            if (layer->watchBox() && layer->watchBox()->overlaps(*global))
                layer->markBackgroundDirty();
    return true;
}

void CGlassDecoration::render(Render::CRenderContext& ctx) {
    const auto owner   = window();
    const auto monitor = ctx.m_data.pMonitor.lock();
    const auto target  = ctx.m_data.currentFB;
    const auto box     = Geometry::windowPixelBox(owner, monitor);
    if (!box || !target || !g_state->shaders.ready() || Geometry::isForeignRender(ctx))
        return;
    if (!refreshSample(ctx, monitor, *box))
        return;
    Diagnostics::add(Diagnostics::ECounter::WindowDraws, monitor->m_id);

    // Hyprland draws a fullscreen window's corners square
    const bool  square = Fullscreen::controller()->getFullscreenModes(owner).internal == Fullscreen::FSMODE_FULLSCREEN;
    const float radius = square ? 0.0f : owner->presentation().rounding() * monitor->m_scale;
    // It fades with the window, but not with a dim inactive one or an opacity rule: those show more of it.
    float alpha = owner->presentation().alpha().getTotalWithout(Desktop::View::WINDOW_ALPHA_ACTIVE);
    if (const auto workspace = owner->m_workspace; workspace && !Geometry::isPinned(owner))
        alpha *= workspace->m_alpha->value();

    GlassRenderer::drawGlass(ctx, {.sample = m_sample, .sampleMap = m_sampleMap, .target = target, .box = *box, .alpha = alpha, .style = style()},
                             GlassRenderer::SWindowGlass{.radii = {radius, radius, radius, radius}, .roundingPower = owner->presentation().roundingPower()});
}
