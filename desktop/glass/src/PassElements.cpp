#include "PassElements.hpp"
#include "Diagnostics.hpp"
#include "Geometry.hpp"
#include "GlassDecoration.hpp"
#include "GlassLayerSurface.hpp"
#include "GlassRenderer.hpp"
#include "GlobalState.hpp"

#include <ranges>

// ── A window ─────────────────────────────────────────────────────────────────

std::vector<UP<IPassElement>> CGlassWindowElement::draw(Render::CRenderContext& ctx) {
    if (const auto decoration = m_decoration.lock(); g_state && decoration && decoration->isLastQueued(m_serial, m_index))
        decoration->render(ctx);
    return {};
}

std::optional<CBox> CGlassWindowElement::boundingBox(Render::CRenderContext& ctx) {
    const auto decoration = m_decoration.lock();
    const auto monitor    = ctx.m_data.pMonitor.lock();
    if (!decoration)
        return std::nullopt;
    return Geometry::toPaddedLogical(Geometry::windowPixelBox(decoration->window(), monitor), monitor, GlassRenderer::SAMPLE_PADDING_PX);
}

bool CGlassWindowElement::needsLiveBlur(Render::CRenderContext& ctx) {
    if (!g_state || !boundingBox(ctx))
        return false;
    const auto decoration = m_decoration.lock();
    const auto monitor    = ctx.m_data.pMonitor.lock();
    const auto box        = Geometry::windowPixelBox(decoration->window(), monitor);
    return box && decoration->wantsSample(ctx, monitor, *box);
}

void CGlassWindowElement::discard(Render::CRenderContext& ctx) {
    if (const auto monitor = ctx.m_data.pMonitor.lock())
        Diagnostics::add(Diagnostics::ECounter::WindowDiscarded, monitor->m_id);
    IPassElement::discard(ctx);
}

// ── A layer ──────────────────────────────────────────────────────────────────

std::vector<UP<IPassElement>> CGlassLayerSampleElement::draw(Render::CRenderContext& ctx) {
    if (g_state)
        m_layer->sampleAndRedirect(ctx);
    return {};
}

std::optional<CBox> CGlassLayerSampleElement::boundingBox(Render::CRenderContext& ctx) {
    return g_state ? m_layer->paddedSampleBox(ctx.m_data.pMonitor.lock()) : std::nullopt;
}

bool CGlassLayerSampleElement::needsLiveBlur(Render::CRenderContext& ctx) {
    return boundingBox(ctx) && m_layer->wantsSample(ctx.m_data.pMonitor.lock());
}

std::vector<UP<IPassElement>> CGlassLayerCompositeElement::draw(Render::CRenderContext& ctx) {
    if (!m_layer->endRedirect(ctx))
        m_layer->dropRedirect();
    else if (g_state)
        m_layer->composite(ctx, m_alpha);
    return {};
}

void CGlassLayerCompositeElement::discard(Render::CRenderContext& ctx) {
    if (!m_layer->endRedirect(ctx))
        m_layer->dropRedirect();
    IPassElement::discard(ctx);
}

std::optional<CBox> CGlassLayerCompositeElement::boundingBox(Render::CRenderContext& ctx) {
    return m_layer->paddedBox(ctx.m_data.pMonitor.lock());
}

// ── The end of a frame ───────────────────────────────────────────────────────

static void endAllRedirects(Render::CRenderContext& ctx) {
    if (!g_state)
        return;
    bool open = false;
    // a layer may be redirected from another's texture: innermost first
    for (bool ended = true; ended;) {
        ended = false;
        for (const auto& state : g_state->layers | std::views::values)
            if (state->endRedirect(ctx))
                ended = open = true;
    }
    for (const auto& state : g_state->layers | std::views::values)
        open |= state->dropRedirect();
    if (open)
        reportRenderError("layer glass was still open at the end of the frame");
}

std::vector<UP<IPassElement>> CGlassRedirectGuard::draw(Render::CRenderContext& ctx) {
    endAllRedirects(ctx);
    return {};
}

void CGlassRedirectGuard::discard(Render::CRenderContext& ctx) {
    endAllRedirects(ctx);
    IPassElement::discard(ctx);
}
