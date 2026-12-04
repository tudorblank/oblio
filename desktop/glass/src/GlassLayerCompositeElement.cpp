#include "GlassLayerCompositeElement.hpp"
#include "GlassLayerSurface.hpp"
#include "GlassRenderer.hpp"
#include "Globals.hpp"
#include "RenderGuards.hpp"

CGlassLayerCompositeElement::CGlassLayerCompositeElement(const SGlassLayerCompositeData& data)
    : m_data(data) {}

void CGlassLayerCompositeElement::drawGlass(Render::CRenderContext& ctx) {
    if (!m_data.layerState)
        return;
    if (m_data.layerState->getLayerSurface())
        m_data.layerState->compositeAndRestore(ctx, ctx.m_data.pMonitor.lock(), m_data.alpha, m_data.maskSource);
    else if (!m_data.layerState->undoRedirect(ctx, ctx.m_data.pMonitor.lock()))
        m_data.layerState->dropRedirect();
}

void CGlassLayerCompositeElement::discard(Render::CRenderContext& ctx) {
    RenderGuards::contain("layer glass composite discard", [&] {
        if (m_data.layerState && !m_data.layerState->undoRedirect(ctx, ctx.m_data.pMonitor.lock()))
            m_data.layerState->dropRedirect();
    });
    IPassElement::discard(ctx);
}

static void settleAllRedirects(Render::CRenderContext& ctx) {
    if (!g_pGlobalState)
        return;
    const auto monitor = ctx.m_data.pMonitor.lock();
    bool       left    = false;
    // redirects can nest (a later layer redirected from an earlier one's temp FBO): unwind innermost first
    for (bool undone = true; undone;) {
        undone = false;
        for (const auto& [key, state] : g_pGlobalState->layerSurfaces)
            if (state && state->undoRedirect(ctx, monitor))
                undone = left = true;
    }
    for (const auto& [key, state] : g_pGlobalState->layerSurfaces)
        if (state && state->dropRedirect())
            left = true;
    if (left)
        RenderGuards::reportRenderError("layer glass", "a redirect was still open at the end of the frame");
}

std::vector<UP<IPassElement>> CGlassLayerRedirectGuard::draw(Render::CRenderContext& ctx) {
    RenderGuards::contain("layer glass end of frame", [&] { settleAllRedirects(ctx); });
    return {};
}

void CGlassLayerRedirectGuard::discard(Render::CRenderContext& ctx) {
    RenderGuards::contain("layer glass end of frame", [&] { settleAllRedirects(ctx); });
    IPassElement::discard(ctx);
}

std::vector<UP<IPassElement>> CGlassLayerCompositeElement::draw(Render::CRenderContext& ctx) {
    RenderGuards::contain("layer glass composite", [&] { drawGlass(ctx); });
    return {};
}

std::optional<CBox> CGlassLayerCompositeElement::boundingBox(Render::CRenderContext& ctx) {
    if (!m_data.layerState)
        return std::nullopt;

    // Same helper as CGlassLayerPassElement::boundingBox(), so the pre- and
    // post-surface elements never disagree about the glass box.
    return m_data.layerState->paddedLogicalBox(ctx.m_data.pMonitor.lock());
}

bool CGlassLayerCompositeElement::needsLiveBlur(Render::CRenderContext&) {
    // Always false: Hyprland's CRenderPass::render() asserts a bounding box
    // for any element reporting live blur ("No bounding box for an element
    // with live blur is illegal", Pass.cpp), and this element's boundingBox()
    // can be nullopt (e.g. layer torn down mid-frame).
    return false;
}

bool CGlassLayerCompositeElement::needsPrecomputeBlur(Render::CRenderContext&) {
    return false;
}
