#include "GlassLayerSurface.hpp"
#include "BackgroundDamageObserver.hpp"
#include "Diagnostics.hpp"
#include "Geometry.hpp"
#include "GlassRenderer.hpp"
#include "GlobalState.hpp"

#include <array>
#include <GLES3/gl32.h>
#include <hyprland/src/render/OpenGL.hpp>

using Render::GL::g_pHyprOpenGL;

CGlassLayerSurface::~CGlassLayerSurface() {
    // what it drew last is drawn again without it
    if (const CBox box{m_lastPosition, m_lastSize}; g_pHyprRenderer && Geometry::drawable(box))
        g_pHyprRenderer->damageBox(box.copy().expand(GlassRenderer::SAMPLE_PADDING_PX));
}

// ── What the shell asked for ─────────────────────────────────────────────────

const SLayerShapes* CGlassLayerSurface::layerShapes() const {
    const auto ls = layer();
    if (!ls)
        return nullptr;
    const auto monitor = ls->m_monitor.lock();
    return g_state->findLayerShapes(ls->m_namespace, monitor ? std::string_view(monitor->m_name) : std::string_view{});
}

const std::vector<SGlassShape>* CGlassLayerSurface::shapes() const {
    const auto* entry = layerShapes();
    return entry ? &entry->shapes : nullptr;
}

const SStyle& CGlassLayerSurface::style() const {
    const auto* entry = layerShapes();
    return m_style.get(g_state->styles, g_state->stylesEpoch, entry ? std::string_view(entry->style) : std::string_view{});
}

// ── Where it is ──────────────────────────────────────────────────────────────

std::optional<CBox> CGlassLayerSurface::globalBox() const {
    const auto ls = layer();
    if (!ls)
        return std::nullopt;
    using Desktop::View::IGeometric;
    return CBox{ls->position(IGeometric::GEOMETRIC_CURRENT), ls->size(IGeometric::GEOMETRIC_CURRENT)};
}

std::optional<CBox> CGlassLayerSurface::glassBox(const PHLMONITOR& monitor) const {
    const auto  box  = globalBox();
    const auto* list = shapes();
    if (!box || !list || !monitor)
        return std::nullopt;
    const auto pixels = Geometry::toMonitorPixels(*box, monitor);
    return pixels ? shapesPixelBox(*list, *pixels, monitor->m_scale) : std::nullopt;
}

std::optional<CBox> CGlassLayerSurface::sampleBox(const PHLMONITOR& monitor) const {
    const auto box   = globalBox();
    const auto glass = glassBox(monitor);
    const auto layer = box && monitor ? Geometry::toMonitorPixels(*box, monitor) : std::nullopt;
    return glass && layer ? std::optional{sampleGridBox(*glass, *layer)} : std::nullopt;
}

std::optional<CBox> CGlassLayerSurface::paddedBox(const PHLMONITOR& monitor) const {
    const auto box = globalBox();
    return box ? Geometry::toPaddedLogical(Geometry::toMonitorPixels(*box, monitor), monitor, GlassRenderer::SAMPLE_PADDING_PX) : std::nullopt;
}

std::optional<CBox> CGlassLayerSurface::paddedSampleBox(const PHLMONITOR& monitor) const {
    return Geometry::toPaddedLogical(sampleBox(monitor), monitor, GlassRenderer::SAMPLE_PADDING_PX);
}

bool CGlassLayerSurface::animating() const {
    const auto ls = layer();
    return ls && (ls->positionAnimation()->isBeingAnimated() || ls->sizeAnimation()->isBeingAnimated() || ls->alpha()[Desktop::View::LS_ALPHA_FADE]->isBeingAnimated());
}

bool CGlassLayerSurface::ownsSurface(const SP<CWLSurfaceResource>& surface) const {
    const auto ls       = layer();
    const auto root     = ls ? ls->wlSurface() : nullptr;
    const auto resource = root ? root->resource() : nullptr;
    return resource && surface && resource->findFirstPreorder([&surface](const SP<CWLSurfaceResource>& candidate) { return candidate == surface; });
}

// ── What changes it ──────────────────────────────────────────────────────────

void CGlassLayerSurface::damageSampleRegion() {
    const auto ls      = layer();
    const auto monitor = ls ? ls->m_monitor.lock() : nullptr;
    if (const auto box = paddedSampleBox(monitor))
        g_pHyprRenderer->damageBox(box->copy().translate(monitor->m_position));
}

void CGlassLayerSurface::damageIfMoved() {
    const auto ls  = layer();
    const auto box = globalBox();
    if (!ls || !box || !Geometry::drawable(*box))
        return;
    if (box->pos() == m_lastPosition && box->size() == m_lastSize && ls->mapped() && !animating())
        return;
    m_lastPosition = box->pos();
    m_lastSize     = box->size();
    damageSampleRegion();
    g_state->sceneChanged(ls->m_monitor.lock());
}

void CGlassLayerSurface::onShapesChanged() {
    const auto ls  = layer();
    const auto box = globalBox();
    if (!ls || !box)
        return;
    g_pHyprRenderer->damageBox(*box);
    if (wantsSample(ls->m_monitor.lock()))
        damageSampleRegion();
}

void CGlassLayerSurface::markBackgroundDirty() {
    if (m_backgroundDirty)
        return;
    if (!m_gate.pass(std::chrono::steady_clock::now(), g_state->config.layersLiveResampleFps->value())) {
        if (const auto& held = m_gate.heldUntil())
            BackgroundDamageObserver::deferResample(*held);
        return;
    }
    m_backgroundDirty = true;
    // all that is sampled: outside the commit's damage there is still our own glass
    damageSampleRegion();
}

void CGlassLayerSurface::flushHeldMark() {
    if (m_gate.heldUntil())
        markBackgroundDirty(); // still early: held again
}

// ── Drawing ──────────────────────────────────────────────────────────────────

bool CGlassLayerSurface::wantsSample(const PHLMONITOR& monitor) const {
    if (!monitor || !layer())
        return true;
    if (!m_hasSample || m_backgroundDirty || m_sampledGeneration != g_state->monitorState(monitor->m_id).generation || animating() ||
        Geometry::anyWorkspaceAnimating(monitor))
        return true;
    const auto box = glassBox(monitor);
    return !box || box->x < m_sampledBox.x || box->y < m_sampledBox.y || box->x + box->w > m_sampledBox.x + m_sampledBox.w ||
        box->y + box->h > m_sampledBox.y + m_sampledBox.h;
}

bool CGlassLayerSurface::refreshSample(Render::CRenderContext& ctx, const PHLMONITOR& monitor, const CBox& box) {
    using enum Diagnostics::ECounter;
    const bool wanted = wantsSample(monitor);
    // a layer fading out would sample what it faded over
    if (!wanted || !layer()->mapped()) {
        if (m_hasSample)
            Diagnostics::add(LayerCacheHits, monitor->m_id);
        return m_hasSample;
    }
    const auto source = ctx.m_data.currentFB;
    if (!GlassRenderer::sampleRegionCovered(box, source, ctx.m_data.damage)) {
        // the framebuffer holds nothing of this frame outside its damage: all of it next frame
        m_backgroundDirty = true;
        damageSampleRegion();
        Diagnostics::add(LayerDeferred, monitor->m_id);
        return m_hasSample;
    }
    Diagnostics::add(LayerCacheMisses, monitor->m_id);
    const auto blur = GlassRenderer::planBlur(style());
    GlassRenderer::sampleBackground(ctx, m_sample, source, box, blur.downscale, m_sampleMap);
    GlassRenderer::blurBackground(ctx, m_sample, blur, source);
    m_hasSample         = true;
    m_backgroundDirty   = false;
    m_sampledBox        = box;
    m_sampledGeneration = g_state->monitorState(monitor->m_id).generation;
    return true;
}

void CGlassLayerSurface::sampleAndRedirect(Render::CRenderContext& ctx) {
    const auto ls      = layer();
    const auto monitor = ctx.m_data.pMonitor.lock();
    const auto source  = ctx.m_data.currentFB;
    if (!ls || !monitor || !source || !g_state->shaders.ready())
        return;
    const auto global = globalBox();
    if (!global)
        return;
    const auto box    = Geometry::toMonitorPixels(*global, monitor);
    const auto sample = sampleBox(monitor);
    m_watchBox        = paddedSampleBox(monitor);
    if (m_watchBox)
        m_watchBox->translate(monitor->m_position);
    if (!box || !sample)
        return;

    const Diagnostics::CScopedStageTimer timer(ctx, Diagnostics::EStage::LayerSample);
    if (!refreshSample(ctx, monitor, *sample))
        return;

    // FP16 (HDR) keeps its range; else 8 bits of alpha, which the monitor's own format may not have
    const DRMFormat format = monitor->useFP16() ? source->m_drmFormat : DRM_FORMAT_ARGB8888;
    auto&           target = g_state->monitorState(monitor->m_id).layerFramebuffer;
    if (!target)
        target = g_pHyprRenderer->createFB("oblio_glass-layer");
    if (target->m_size != source->m_size || target->m_drmFormat != format)
        target->alloc(static_cast<int>(source->m_size.x), static_cast<int>(source->m_size.y), format);
    const auto targetId = GlassRenderer::fbId(target);
    if (!targetId || !GlassRenderer::fbId(source))
        return;

    m_layerFramebuffer   = target;
    m_redirectedFrom     = source;
    ctx.m_data.currentFB = target;
    g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *targetId);
    const CBox cleared = box->intersection(CBox{Vector2D{}, source->m_size}).noNegativeSize().round();
    if (Geometry::drawable(cleared)) {
        g_pHyprOpenGL->scissor(ctx, cleared, false);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        g_pHyprOpenGL->scissor(ctx, nullptr);
    }
}

bool CGlassLayerSurface::endRedirect(Render::CRenderContext& ctx) {
    if (!m_redirectedFrom || ctx.m_data.currentFB != m_layerFramebuffer)
        return false;
    ctx.m_data.currentFB = m_redirectedFrom;
    if (const auto id = GlassRenderer::fbId(m_redirectedFrom))
        g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *id);
    m_redirectedFrom.reset();
    return true;
}

bool CGlassLayerSurface::dropRedirect() {
    const bool open = m_redirectedFrom != nullptr;
    m_redirectedFrom.reset();
    return open;
}

void CGlassLayerSurface::composite(Render::CRenderContext& ctx, float alpha) {
    const auto monitor = ctx.m_data.pMonitor.lock();
    const auto target  = ctx.m_data.currentFB;
    const auto global  = globalBox();
    const auto layerPx = global ? Geometry::toMonitorPixels(*global, monitor) : std::nullopt;
    const auto glassPx = glassBox(monitor);
    if (!target || !layerPx || !glassPx || !m_hasSample || !m_layerFramebuffer)
        return;

    const Diagnostics::CScopedStageTimer timer(ctx, Diagnostics::EStage::LayerComposite);
    Diagnostics::add(Diagnostics::ECounter::LayerDraws, monitor->m_id);

    const CBox&              box     = *layerPx;
    const CBox&              glass   = *glassPx;
    const auto               texture = GlassRenderer::SLayerTexture{.id = m_layerFramebuffer->getTexture()->m_texID, .size = m_layerFramebuffer->m_size};
    // the layer around its glass
    const std::array<CBox, 4> around = {{
        {box.x, box.y, box.w, glass.y - box.y},
        {box.x, glass.y + glass.h, box.w, box.y + box.h - (glass.y + glass.h)},
        {box.x, glass.y, glass.x - box.x, glass.h},
        {glass.x + glass.w, glass.y, box.x + box.w - (glass.x + glass.w), glass.h},
    }};
    for (const auto& strip : around)
        if (strip.w > 0.0 && strip.h > 0.0)
            GlassRenderer::drawLayerContent(ctx, target, strip, texture);

    GlassRenderer::SLayerGlass drawn{.layer = texture, .noiseOrigin = glass.pos() - box.pos()};
    for (const auto& shape : *shapes()) {
        if (drawn.count >= MAX_SHAPES)
            break;
        const auto rect = shapePixelRect(shape, monitor->m_scale);
        if (!rect)
            continue;
        const auto i = static_cast<size_t>(drawn.count++);
        // from the layer's corner to the drawn box's
        drawn.rects[i]    = {(*rect)[0] - static_cast<float>(drawn.noiseOrigin.x), (*rect)[1] - static_cast<float>(drawn.noiseOrigin.y), (*rect)[2], (*rect)[3]};
        drawn.radii[i]    = shapePixelRadii(shape, *rect, monitor->m_scale);
        drawn.strength[i] = shape.strength;
    }
    GlassRenderer::drawGlass(ctx, {.sample = m_sample, .sampleMap = m_sampleMap.forBox(glass), .target = target, .box = glass, .alpha = alpha, .style = style()}, drawn);
}
