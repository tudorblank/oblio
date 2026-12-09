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

bool CGlassLayerSurface::resolveThemeIsDark() const {
    try {
        const auto& config = g_pGlobalState->config;
        const auto theme = readStringConfig(config.defaultTheme);
        if (!theme.empty())
            return theme != "light";
    } catch (...) {}

    return true;
}

std::string CGlassLayerSurface::resolvePresetName() const {
    // shaped by the shell: its style for them wins
    if (shapes()) {
        const auto layer = m_layerSurface.lock();
        const auto& styles  = g_pGlobalState->layerShapeStyle;
        const auto  monitor = layer->m_monitor.lock();
        auto        it      = monitor ? styles.find(shapesKey(layer->m_namespace, monitor->m_name)) : styles.end();
        if (it == styles.end())
            it = styles.find(layer->m_namespace);
        if (it != styles.end())
            return it->second;
    }
    try {
        if (const auto preset = readStringConfig(g_pGlobalState->config.layersPreset); !preset.empty())
            return std::string(preset);

        // Fall back to global default preset
        const auto defaultPreset = readStringConfig(g_pGlobalState->config.defaultPreset);
        if (!defaultPreset.empty())
            return std::string(defaultPreset);
    } catch (...) {}

    return "default";
}

bool CGlassLayerSurface::liveResampleEnabled() const {
    const auto& value = g_pGlobalState->config.layersLiveResample;
    return value && *value && **value;
}

PHLLS CGlassLayerSurface::getLayerSurface() const {
    return m_layerSurface.lock();
}

const std::vector<SGlassShape>* CGlassLayerSurface::shapes() const {
    const auto layer = m_layerSurface.lock();
    if (!layer)
        return nullptr;
    const auto& shapes  = g_pGlobalState->layerShapes;
    const auto  monitor = layer->m_monitor.lock();
    auto        it      = monitor ? shapes.find(shapesKey(layer->m_namespace, monitor->m_name)) : shapes.end();
    if (it == shapes.end())
        it = shapes.find(layer->m_namespace);
    return it == shapes.end() || it->second.empty() ? nullptr : &it->second;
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
    auto       glassBox     = globalBox();
    if (!layerSurface || !glassBox)
        return;

    const auto monitor = layerSurface->m_monitor.lock();
    const float scale = monitor ? monitor->m_scale : 1.0f;
    auto& box = *glassBox;
    box.expand(GlassRenderer::SAMPLE_PADDING_PX / scale).noNegativeSize();
    if (box.w > 0.0 && box.h > 0.0 &&
        std::isfinite(box.x) && std::isfinite(box.y) && std::isfinite(box.w) && std::isfinite(box.h))
        g_pHyprRenderer->damageBox(box);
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

    return !m_hasCachedSample ||
           g_pGlobalState->getSceneGeneration(monitor) != m_lastSceneGeneration ||
           isAnimating || m_backgroundDirty || forceLive;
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
    if (!layerBox)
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

    const CBox sampleBox     = *layerBox;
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

        const bool isDark                     = resolveThemeIsDark();
        const std::string preset              = resolvePresetName();
        const SResolveContext resolveContext  = {preset, isDark, g_pGlobalState->config, g_pGlobalState->customPresets};

        const auto blur = GlassRenderer::planBlur(resolveContext);

        GlassRenderer::sampleBackground(ctx, m_sampleFramebuffer, source, sampleBox, m_sampleMap, blur.downscale);

        GlassRenderer::blurBackground(ctx, m_sampleFramebuffer, blur.radius, blur.iterations, source);

        m_hasCachedSample      = true;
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

    auto& tempTarget = m_tempFramebuffer;
    if (!tempTarget)
        tempTarget = g_pHyprRenderer->createFB("oblio_glass-layer-temp");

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

    const CBox box = *layerBox;

    const bool isDark                     = resolveThemeIsDark();
    const std::string preset              = resolvePresetName();
    const SResolveContext resolveContext  = {preset, isDark, g_pGlobalState->config, g_pGlobalState->customPresets};

    constexpr float cornerRadius  = 0.0f;
    constexpr float roundingPower = 2.0f;

    // Use the temp FBO's rendered alpha as a mask: glass only where the surface
    // has visible content (alpha > 0). The temp FBO is in monitor coordinates,
    // so we map from the glass quad UV to monitor UV.
    const auto& tempTarget = m_tempFramebuffer;
    if (!tempTarget)
        return;
    int monitorWidth  = static_cast<int>(tempTarget->m_size.x);
    int monitorHeight = static_cast<int>(tempTarget->m_size.y);

    GlassRenderer::SMaskInfo maskInfo{
        .textureId = tempTarget->getTexture()->m_texID,
        .target    = GL_TEXTURE_2D,
        .uvOffset  = {box.x / monitorWidth, box.y / monitorHeight},
        .uvScale   = {box.w / monitorWidth, box.h / monitorHeight},
    };

    // Shapes ignore the layer's alpha; the threshold and coverage are only passed through.
    const auto  setting = [](Config::FLOAT* const* pointer, float fallback) {
        return pointer && *pointer && std::isfinite(**pointer) && **pointer >= 0.0f ? static_cast<float>(**pointer) : fallback;
    };
    const float maskThreshold = setting(g_pGlobalState->config.layersMaskThreshold, 0.001f);
    maskInfo.maskMode         = 0;
    maskInfo.alphaThreshold   = maskThreshold * std::clamp(alpha, 0.0f, 1.0f);
    const float coverage      = std::clamp(setting(g_pGlobalState->config.layersMaskFeather, 0.0f), 0.0f, std::max(0.0f, 1.0f - maskThreshold));
    maskInfo.coverage         = coverage * std::clamp(alpha, 0.0f, 1.0f);

    const auto* shellShapes = shapes();
    if (shellShapes) {
        const double scale = monitor->m_scale;
        for (const auto& shape : *shellShapes) {
            if (maskInfo.shapeCount >= GlassRenderer::MAX_SHAPES)
                break;
            const float w = shape.full ? box.w : shape.w * scale, h = shape.full ? box.h : shape.h * scale;
            if (!(w > 0.0f && h > 0.0f))
                continue;
            const float maxRadius = std::min(w, h) / 2.0f;
            auto& rect  = maskInfo.shapeRects[maskInfo.shapeCount];
            auto& radii = maskInfo.shapeRadii[maskInfo.shapeCount];
            rect = shape.full ? std::array<float, 4>{0.0f, 0.0f, w, h}
                              : std::array<float, 4>{static_cast<float>(std::round(shape.x * scale)), static_cast<float>(std::round(shape.y * scale)), std::round(w), std::round(h)};
            for (size_t i = 0; i < 4; i++)
                radii[i] = shape.radii[i] < 0.0f ? maxRadius : std::min(shape.radii[i] * static_cast<float>(scale), maxRadius);
            maskInfo.shapeStrength[maskInfo.shapeCount] = shape.strength;
            maskInfo.shapeCount++;
        }
    }

    // The glass shader composites both the glass effect and the surface content
    // in a single pass: glass behind, surface on top, using the temp FBO alpha.
    GlassRenderer::applyGlassEffect(ctx,
                                     m_sampleFramebuffer, target,
                                     box, alpha,
                                     std::array<float, 4>{cornerRadius, cornerRadius, cornerRadius, cornerRadius},
                                     roundingPower, m_sampleMap, resolveContext,
                                     &maskInfo);
}
