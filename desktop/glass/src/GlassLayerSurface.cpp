#include "GlassLayerSurface.hpp"
#include "BackgroundDamageObserver.hpp"
#include "Diagnostics.hpp"
#include "GlassRenderer.hpp"
#include "Globals.hpp"
#include "LayerGeometry.hpp"
#include "WorkspaceAnimation.hpp"

#include <algorithm>
#include <cmath>
#include <GLES3/gl32.h>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>

CGlassLayerSurface::CGlassLayerSurface(PHLLS layerSurface) : m_layerSurface(layerSurface) {}

std::optional<CBox> CGlassLayerSurface::globalBox() const {
    const auto layerSurface = m_layerSurface.lock();
    if (!layerSurface)
        return std::nullopt;

    return CBox{layerSurface->position(Desktop::View::IGeometric::GEOMETRIC_CURRENT),
                layerSurface->size(Desktop::View::IGeometric::GEOMETRIC_CURRENT)};
}

bool CGlassLayerSurface::contentMapped() const {
    const auto layerSurface = m_layerSurface.lock();
    return layerSurface && layerSurface->mapped();
}

bool CGlassLayerSurface::contentAnimating() const {
    const auto layerSurface = m_layerSurface.lock();
    if (!layerSurface)
        return false;

    return layerSurface->positionAnimation()->isBeingAnimated() || layerSurface->sizeAnimation()->isBeingAnimated() ||
        layerSurface->alpha()[Desktop::View::LS_ALPHA_FADE]->isBeingAnimated();
}

std::optional<CBox> CGlassLayerSurface::pixelBox(PHLMONITOR monitor) const {
    const auto box = globalBox();
    if (!box)
        return std::nullopt;
    return LayerGeometry::toMonitorPixelBox(*box, monitor);
}

std::optional<CBox> CGlassLayerSurface::paddedLogicalBox(PHLMONITOR monitor) const {
    return LayerGeometry::toPaddedLogicalBox(pixelBox(monitor), monitor, GlassRenderer::SAMPLE_PADDING_PX);
}

// A shape's rect in the layer's pixel box: box-local, whole px (full = the whole box).
static std::optional<std::array<float, 4>> shapePixelRect(const SGlassShape& shape, const CBox& box, double scale) {
    const float w = shape.full ? static_cast<float>(box.w) : static_cast<float>(shape.w * scale);
    const float h = shape.full ? static_cast<float>(box.h) : static_cast<float>(shape.h * scale);
    if (!(w > 0.0f && h > 0.0f))
        return std::nullopt;
    if (shape.full)
        return std::array<float, 4>{0.0f, 0.0f, w, h};
    return std::array<float, 4>{static_cast<float>(std::round(shape.x * scale)), static_cast<float>(std::round(shape.y * scale)), std::round(w), std::round(h)};
}

std::optional<CBox> CGlassLayerSurface::glassPixelBox(PHLMONITOR monitor) const {
    const auto  box  = pixelBox(monitor);
    const auto* list = shapes();
    if (!box || !list || !monitor)
        return std::nullopt;

    double x0 = box->w, y0 = box->h, x1 = 0.0, y1 = 0.0;
    int    count = 0;
    for (const auto& shape : *list) {
        if (count >= GlassRenderer::MAX_SHAPES)
            break;
        const auto rect = shapePixelRect(shape, *box, monitor->m_scale);
        if (!rect)
            continue;
        count++;
        x0 = std::min(x0, static_cast<double>((*rect)[0]));
        y0 = std::min(y0, static_cast<double>((*rect)[1]));
        x1 = std::max(x1, static_cast<double>((*rect)[0] + (*rect)[2]));
        y1 = std::max(y1, static_cast<double>((*rect)[1] + (*rect)[3]));
    }
    // The antialiased edge reaches GLASS_EDGE_PX past a shape. The corner stays an even number of
    // px from the layer's, so a half-resolution sample keeps the grid a whole-box one had.
    x0 = std::max(0.0, std::floor((x0 - GlassRenderer::GLASS_EDGE_PX) / 2.0) * 2.0);
    y0 = std::max(0.0, std::floor((y0 - GlassRenderer::GLASS_EDGE_PX) / 2.0) * 2.0);
    x1 = std::min(box->w, x1 + GlassRenderer::GLASS_EDGE_PX);
    y1 = std::min(box->h, y1 + GlassRenderer::GLASS_EDGE_PX);
    if (!(x1 > x0 && y1 > y0))
        return std::nullopt;
    return CBox{box->x + x0, box->y + y0, x1 - x0, y1 - y0};
}

std::optional<CBox> CGlassLayerSurface::paddedLogicalGlassBox(PHLMONITOR monitor) const {
    return LayerGeometry::toPaddedLogicalBox(glassPixelBox(monitor), monitor, GlassRenderer::SAMPLE_PADDING_PX);
}

bool CGlassLayerSurface::ownsContentSurface(const SP<CWLSurfaceResource>& surface) const {
    const auto layerSurface = m_layerSurface.lock();
    const auto root         = layerSurface ? layerSurface->wlSurface() : nullptr;
    const auto resource     = root ? root->resource() : nullptr;
    if (!resource || !surface)
        return false;

    return resource->findFirstPreorder([&surface](SP<CWLSurfaceResource> candidate) { return candidate == surface; }) != nullptr;
}

CGlassLayerSurface::~CGlassLayerSurface() {
    // Damage the area where glass was last drawn so the compositor
    // re-renders it without the glass effect (prevents ghost artifacts).
    if (g_pHyprRenderer && m_lastSize.x > 0 && m_lastSize.y > 0 &&
        std::isfinite(m_lastPosition.x) && std::isfinite(m_lastPosition.y) &&
        std::isfinite(m_lastSize.x) && std::isfinite(m_lastSize.y)) {
        auto box = CBox{m_lastPosition, m_lastSize};
        box.expand(GlassRenderer::SAMPLE_PADDING_PX).noNegativeSize();
        if (box.w > 0.0 && box.h > 0.0)
            g_pHyprRenderer->damageBox(box);
    }
}

const SStyle& CGlassLayerSurface::style() const {
    const auto* entry = layerShapes();
    return m_style.get(g_pGlobalState->styles, g_pGlobalState->stylesEpoch, entry ? std::string_view(entry->style) : std::string_view{});
}

bool CGlassLayerSurface::liveResampleEnabled() const {
    const auto& value = g_pGlobalState->config.layersLiveResample;
    return value && *value && **value;
}

PHLLS CGlassLayerSurface::getLayerSurface() const {
    return m_layerSurface.lock();
}

const SLayerShapes* CGlassLayerSurface::layerShapes() const {
    const auto layer = m_layerSurface.lock();
    if (!layer)
        return nullptr;
    const auto monitor = layer->m_monitor.lock();
    return g_pGlobalState->findLayerShapes(layer->m_namespace, monitor ? std::string_view(monitor->m_name) : std::string_view{});
}

const std::vector<SGlassShape>* CGlassLayerSurface::shapes() const {
    const auto* entry = layerShapes();
    return entry && !entry->shapes.empty() ? &entry->shapes : nullptr;
}

void CGlassLayerSurface::damageIfMoved() {
    const auto layerSurface = m_layerSurface.lock();
    const auto box          = globalBox();
    if (!layerSurface || !box)
        return;

    const auto currentPosition = box->pos();
    const auto currentSize     = box->size();
    if (currentSize.x <= 0.0 || currentSize.y <= 0.0 ||
        !std::isfinite(currentPosition.x) || !std::isfinite(currentPosition.y) ||
        !std::isfinite(currentSize.x) || !std::isfinite(currentSize.y))
        return;

    const bool isAnimating = contentAnimating() || !contentMapped();

    const bool moved = currentPosition != m_lastPosition || currentSize != m_lastSize;

    if (moved || isAnimating) {
        m_lastPosition  = currentPosition;
        m_lastSize      = currentSize;

        damageSampleRegion();

        if (const auto monitor = layerSurface->m_monitor.lock())
            g_pGlobalState->bumpSceneGeneration(monitor);
    } else if (const auto& config = g_pGlobalState->config;
               config.layersForceLiveResample && **config.layersForceLiveResample) {
        // keep frames flowing so the forced per-frame resample actually runs
        damageSampleRegion();
    }
}

void CGlassLayerSurface::damageSampleRegion() {
    const auto layerSurface = m_layerSurface.lock();
    const auto monitor      = layerSurface ? layerSurface->m_monitor.lock() : nullptr;
    auto       box          = paddedLogicalGlassBox(monitor);
    if (!box)
        return;
    box->translate(monitor->m_position);
    g_pHyprRenderer->damageBox(*box);
}

void CGlassLayerSurface::markBackgroundDirty() {
    if (m_backgroundDirty)
        return;

    const auto& config = g_pGlobalState->config;
    const int64_t fps = config.layersLiveResampleFps ? **config.layersLiveResampleFps : 0;
    const auto now = std::chrono::steady_clock::now();
    if (fps > 0) {
        const auto interval = std::chrono::nanoseconds(1'000'000'000 / fps);
        if (now - m_lastDirtyMark < interval) {
            m_deferredResampleAt = m_lastDirtyMark + interval;
            BackgroundDamageObserver::deferResample(*m_deferredResampleAt);
            return;
        }
    }
    m_deferredResampleAt.reset();
    m_lastDirtyMark = now;

    m_backgroundDirty = true;
    // damage the full sample region: outside the committed area the framebuffer
    // still holds our previous glass output, which must not be re-sampled
    damageSampleRegion();
}

void CGlassLayerSurface::flushDeferredResample(std::chrono::steady_clock::time_point now) {
    if (!m_deferredResampleAt)
        return;

    if (now < *m_deferredResampleAt) {
        BackgroundDamageObserver::deferResample(*m_deferredResampleAt);
        return;
    }

    m_deferredResampleAt.reset();
    markBackgroundDirty();
}

bool CGlassLayerSurface::wantsBackgroundResample(PHLMONITOR monitor) const {
    const auto layerSurface = m_layerSurface.lock();
    if (!layerSurface)
        return true;

    // A workspace slide or fade moves the whole scene behind us without changing
    // any window's own geometry, so no window decoration update reports it.
    const bool isAnimating = contentAnimating() || WorkspaceAnimation::anyWorkspaceAnimating(monitor);
    const auto& config    = g_pGlobalState->config;
    const bool  forceLive = config.layersForceLiveResample && **config.layersForceLiveResample;

    if (!m_hasCachedSample || g_pGlobalState->getSceneGeneration(monitor) != m_lastSceneGeneration || isAnimating || m_backgroundDirty || forceLive)
        return true;

    // shapes that grew past the sampled box need a new sample; inside it the cached one still fits
    const auto glassBox = glassPixelBox(monitor);
    return !glassBox || glassBox->x < m_sampledBox.x || glassBox->y < m_sampledBox.y ||
        glassBox->x + glassBox->w > m_sampledBox.x + m_sampledBox.w || glassBox->y + glassBox->h > m_sampledBox.y + m_sampledBox.h;
}

void CGlassLayerSurface::sampleAndRedirect(Render::CRenderContext& ctx, PHLMONITOR monitor, float) {
    auto& shaderManager = g_pGlobalState->shaderManager;
    shaderManager.initializeIfNeeded();

    if (!shaderManager.isInitialized())
        return;

    const auto layerSurface = m_layerSurface.lock();
    if (!layerSurface)
        return;

    auto source = ctx.m_data.currentFB;
    if (!source)
        return;

    auto layerBox = pixelBox(monitor);
    auto glassBox = glassPixelBox(monitor);
    if (!layerBox || !glassBox)
        return;

    // Brackets everything below, including the conditional resample and the
    // temp-FBO redirect/clear that always runs: GL forbids a concurrent
    // GL_TIME_ELAPSED query, so on a cache miss the SampleBackground/
    // BlurBackground brackets those calls open underneath this one just no-op.
    Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::LayerSample);
    const MONITORID monitorId = monitor ? monitor->m_id : -1; // -1 mirrors Hyprland's own MONITOR_INVALID

    // Decide whether we need to re-sample and re-blur the background.
    // When only the layer surface content changed (e.g. waybar clock tick)
    // but no window moved behind us, we reuse the cached blurred background.
    // This skips the most expensive GPU work (blit + 6 blur passes).
    const uint64_t currentGeneration = g_pGlobalState->getSceneGeneration(monitor);
    const bool     backgroundChanged = wantsBackgroundResample(monitor);

    const CBox sampleBox     = *glassBox;
    const bool sampleCovered = !backgroundChanged || GlassRenderer::sampleRegionCovered(sampleBox, source, ctx.m_data.damage);

    if (!contentMapped()) {
        // During fade-out, re-sampling captures stale pixels. Reuse cached sample.
        if (!m_hasCachedSample)
            return;
        Diagnostics::recordLayerCacheHit(monitorId);
    } else if (!sampleCovered) {
        // the work buffer is cleared outside this frame's damage: sampling now would
        // cache black. Without a cache, no redirect: compositeAndRestore() bails.
        m_backgroundDirty = true;
        damageSampleRegion();
        Diagnostics::recordLayerDeferredResample(monitorId);
        if (!m_hasCachedSample)
            return;
    } else if (backgroundChanged) {
        Diagnostics::recordLayerCacheMiss(monitorId);

        const auto blur = GlassRenderer::planBlur(style(), blurFold());

        GlassRenderer::sampleBackground(ctx, m_sampleFramebuffer, source, sampleBox, m_sampleMap, blur.downscale);

        GlassRenderer::blurBackground(ctx, m_sampleFramebuffer, blur.radius, blur.iterations, source);

        m_hasCachedSample      = true;
        m_sampledBox           = sampleBox;
        m_lastSceneGeneration  = currentGeneration;
        m_backgroundDirty      = false;
    } else {
        // background unchanged, reuse cached blur — skip 7 GPU operations
        Diagnostics::recordLayerCacheHit(monitorId);
    }

    // Redirect surface rendering to a temp FBO cleared to transparent.
    // The original renderLayer (called between pre/post elements) will render
    // the surface into this FBO. compositeAndRestore uses its alpha as a mask.
    // Size from the source FB, which is what the surface is drawn into.
    int monitorWidth  = static_cast<int>(source->m_size.x);
    int monitorHeight = static_cast<int>(source->m_size.y);

    // In FP16/HDR mode, the source FB uses RGBA16F which has full alpha precision.
    // Use the source format to avoid clipping HDR color values.
    // In SDR mode, force ARGB8888 because monitor FBOs (XRGB2101010 etc.) have
    // limited/no alpha, which would quantize mask values and break the discard.
    DRMFormat tempFormat = (monitor->useFP16()) ? source->m_drmFormat : DRM_FORMAT_ARGB8888;

    auto& tempTarget = g_pGlobalState->layerTempFramebuffers[monitor->m_id];
    if (!tempTarget)
        tempTarget = g_pHyprRenderer->createFB("oblio_glass-layer-temp");
    m_tempFramebuffer = tempTarget;

    if (tempTarget->m_size.x != monitorWidth || tempTarget->m_size.y != monitorHeight || tempTarget->m_drmFormat != tempFormat)
        tempTarget->alloc(monitorWidth, monitorHeight, tempFormat);

    const auto tempId = GlassRenderer::fbId(tempTarget);
    if (!tempId || !GlassRenderer::fbId(source))
        return;

    m_savedCurrentFB = source;

    ctx.m_data.currentFB = tempTarget;
    g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *tempId);

    // Unpadded: the composite quad only ever reads the layer box (never
    // padded), so the SAMPLE_PADDING_PX-expanded part of a padded clear is never sampled.
    CBox clearBox = layerBox->intersection(CBox{0.0, 0.0, static_cast<double>(monitorWidth), static_cast<double>(monitorHeight)}).noNegativeSize().round();

    if (std::isfinite(clearBox.x) && std::isfinite(clearBox.y) && std::isfinite(clearBox.w) && std::isfinite(clearBox.h) &&
        clearBox.w > 0.0 && clearBox.h > 0.0) {
        g_pHyprOpenGL->scissor(ctx, clearBox, false);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        g_pHyprOpenGL->scissor(ctx, nullptr);
    }

    m_redirectedThisFrame = true;
}

bool CGlassLayerSurface::undoRedirect(Render::CRenderContext& ctx, const PHLMONITOR&) {
    if (!m_savedCurrentFB || !ctx.m_data.currentFB || ctx.m_data.currentFB != m_tempFramebuffer)
        return false;
    ctx.m_data.currentFB = m_savedCurrentFB;
    if (const auto savedId = GlassRenderer::fbId(m_savedCurrentFB))
        g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *savedId);
    m_savedCurrentFB.reset();
    m_redirectedThisFrame = false;
    return true;
}

bool CGlassLayerSurface::dropRedirect() {
    const bool open = m_savedCurrentFB || m_redirectedThisFrame;
    m_savedCurrentFB.reset();
    m_redirectedThisFrame = false;
    return open;
}

void CGlassLayerSurface::compositeAndRestore(Render::CRenderContext& ctx, PHLMONITOR monitor, float alpha) {
    // Restore the original currentFB before compositing
    if (m_savedCurrentFB) {
        ctx.m_data.currentFB = m_savedCurrentFB;
        if (const auto savedId = GlassRenderer::fbId(m_savedCurrentFB))
            g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *savedId);
        m_savedCurrentFB.reset();
    }

    // The render pass can discard the pre-surface element without discarding
    // this one (its bounding box is evaluated first, against a superset of the
    // damage the pre-surface element sees — see disableSimplification() in
    // GlassLayerPassElement.cpp). Without this flag we'd mask/composite against
    // whatever the temp FBO held from an earlier frame.
    if (!m_redirectedThisFrame)
        return;
    m_redirectedThisFrame = false;

    auto& shaderManager = g_pGlobalState->shaderManager;
    if (!shaderManager.isInitialized() || !m_hasCachedSample)
        return;

    const auto layerSurface = m_layerSurface.lock();
    if (!layerSurface)
        return;

    auto target = ctx.m_data.currentFB;
    if (!target)
        return;

    auto layerBox = pixelBox(monitor);
    if (!layerBox)
        return;

    // Brackets mask setup + the applyGlassEffect call below; that call's own
    // ApplyGlassEffect bracket sees this one already open and no-ops instead
    // of nesting (GL forbids concurrent GL_TIME_ELAPSED queries).
    Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::LayerComposite);
    if (monitor)
        Diagnostics::recordLayerGlassDraw(monitor->m_id);

    const auto glassBox = glassPixelBox(monitor);
    if (!glassBox)
        return;
    const CBox box = *glassBox;

    const SStyle& glassStyle = style();

    constexpr float cornerRadius  = 0.0f;
    constexpr float roundingPower = 2.0f;

    // Use the temp FBO's rendered alpha as a mask: glass only where the surface
    // has visible content (alpha > 0). The temp FBO is in monitor coordinates,
    // so we map from the glass quad UV to monitor UV.
    const auto& tempTarget = m_tempFramebuffer;
    if (!tempTarget)
        return;
    const double monitorWidth  = tempTarget->m_size.x;
    const double monitorHeight = tempTarget->m_size.y;

    const auto maskFor = [&](const CBox& drawn) {
        return GlassRenderer::SMaskInfo{
            .textureId = tempTarget->getTexture()->m_texID,
            .target    = GL_TEXTURE_2D,
            .uvOffset  = {drawn.x / monitorWidth, drawn.y / monitorHeight},
            .uvScale   = {drawn.w / monitorWidth, drawn.h / monitorHeight},
        };
    };
    const auto noRadii = std::array<float, 4>{cornerRadius, cornerRadius, cornerRadius, cornerRadius};

    // the rest of the layer box: its own pixels only, no sample read
    const CBox layer = *layerBox;
    const CBox strips[] = {
        {layer.x, layer.y, layer.w, box.y - layer.y},
        {layer.x, box.y + box.h, layer.w, layer.y + layer.h - (box.y + box.h)},
        {layer.x, box.y, box.x - layer.x, box.h},
        {box.x + box.w, box.y, layer.x + layer.w - (box.x + box.w), box.h},
    };
    for (const auto& strip : strips) {
        if (!(strip.w > 0.0 && strip.h > 0.0))
            continue;
        auto content        = maskFor(strip);
        content.contentOnly = true;
        GlassRenderer::applyGlassEffect(ctx, m_sampleFramebuffer, target, strip, alpha, noRadii, roundingPower, m_sampleMap, glassStyle, &content);
    }

    auto maskInfo          = maskFor(box);
    maskInfo.noiseOriginPx = {box.x - layer.x, box.y - layer.y};

    // Shapes ignore the layer's alpha; the threshold and coverage are only passed through.
    const auto  setting = [](Config::FLOAT* const* pointer, float fallback) {
        return pointer && *pointer && std::isfinite(**pointer) && **pointer >= 0.0f ? static_cast<float>(**pointer) : fallback;
    };
    const float maskThreshold = setting(g_pGlobalState->config.layersMaskThreshold, 0.001f);
    maskInfo.alphaThreshold   = maskThreshold * std::clamp(alpha, 0.0f, 1.0f);
    const float coverage      = std::clamp(setting(g_pGlobalState->config.layersMaskFeather, 0.0f), 0.0f, std::max(0.0f, 1.0f - maskThreshold));
    maskInfo.coverage         = coverage * std::clamp(alpha, 0.0f, 1.0f);

    // shapes are sent in the layer box; the quad starts at the glass box
    const auto* shellShapes = shapes();
    if (shellShapes) {
        const double scale = monitor->m_scale;
        const auto   dx = static_cast<float>(box.x - layer.x), dy = static_cast<float>(box.y - layer.y);
        for (const auto& shape : *shellShapes) {
            if (maskInfo.shapeCount >= GlassRenderer::MAX_SHAPES)
                break;
            const auto rect = shapePixelRect(shape, layer, scale);
            if (!rect)
                continue;
            const float maxRadius = std::min((*rect)[2], (*rect)[3]) / 2.0f;
            maskInfo.shapeRects[maskInfo.shapeCount] = {(*rect)[0] - dx, (*rect)[1] - dy, (*rect)[2], (*rect)[3]};
            auto& radii = maskInfo.shapeRadii[maskInfo.shapeCount];
            for (size_t i = 0; i < 4; i++)
                radii[i] = shape.radii[i] < 0.0f ? maxRadius : std::min(shape.radii[i] * static_cast<float>(scale), maxRadius);
            maskInfo.shapeStrength[maskInfo.shapeCount] = shape.strength;
            maskInfo.shapeCount++;
        }
    }

    // the cached sample may be larger than this box: map the quad into it
    GlassRenderer::SSampleMap sampleMap = m_sampleMap;
    sampleMap.uvScale  = {box.w / sampleMap.fullWidth, box.h / sampleMap.fullHeight};
    sampleMap.uvOffset = {(box.x - sampleMap.srcX0) / sampleMap.fullWidth, (box.y - sampleMap.srcY0) / sampleMap.fullHeight};

    // The glass shader composites both the glass effect and the surface content
    // in a single pass: glass behind, surface on top, using the temp FBO alpha.
    GlassRenderer::applyGlassEffect(ctx, m_sampleFramebuffer, target, box, alpha, noRadii, roundingPower, sampleMap, glassStyle, &maskInfo);
}
