#include "GlassRenderer.hpp"
#include "BuiltInPresets.hpp"
#include "Diagnostics.hpp"
#include "Globals.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <GLES3/gl32.h>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowEffectsController.hpp>
#include <hyprland/src/helpers/math/Math.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/pass/TexPassElement.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprutils/utils/ScopeGuard.hpp>

namespace GlassRenderer {

static void uploadThemeUniforms(const SResolveContext& ctx, const SGlassProgram& program) {
    const auto& uniforms    = program.uniforms;
    const auto& glassShader = program.shader;
    const auto& defaults = ctx.isDark ? DARK_THEME_DEFAULTS : LIGHT_THEME_DEFAULTS;

    glassShader->setUniformFloat(SHADER_BRIGHTNESS, resolvePresetFloat(ctx, &SPresetValues::brightness, &SOverridableConfig::brightness, defaults.brightness));
    glassShader->setUniformFloat(SHADER_CONTRAST,   resolvePresetFloat(ctx, &SPresetValues::contrast, &SOverridableConfig::contrast, defaults.contrast));
    glUniform1f(uniforms.saturation,                 resolvePresetFloat(ctx, &SPresetValues::saturation, &SOverridableConfig::saturation, defaults.saturation));
    glassShader->setUniformFloat(SHADER_VIBRANCY,   resolvePresetFloat(ctx, &SPresetValues::vibrancy, &SOverridableConfig::vibrancy, defaults.vibrancy));
    glUniform1f(uniforms.vibrancyDarkness,           resolvePresetFloat(ctx, &SPresetValues::vibrancyDarkness, &SOverridableConfig::vibrancyDarkness, defaults.vibrancyDarkness));

    glUniform1f(uniforms.adaptiveDim,   resolvePresetFloat(ctx, &SPresetValues::adaptiveDim, &SOverridableConfig::adaptiveDim, defaults.adaptiveDim));
    glUniform1f(uniforms.adaptiveBoost, resolvePresetFloat(ctx, &SPresetValues::adaptiveBoost, &SOverridableConfig::adaptiveBoost, defaults.adaptiveBoost));
}

CBox SSampleMap::toSample(const CBox& framebufferBox) const {
    return CBox{(framebufferBox.x - srcX0) * scaleX, (framebufferBox.y - srcY0) * scaleY,
                framebufferBox.width * scaleX, framebufferBox.height * scaleY};
}

SSampleMap sampleMapFor(const CBox& box, const Vector2D& framebufferSize, int downscale) {
    // Only the part of the box on the framebuffer has pixels to sample. The box's size is
    // the client's choice and can exceed any texture size the GPU accepts. A non-finite
    // coordinate lands on a bound, never in an int conversion.
    const auto bounded = [](double value, double low, double high) { return value > low ? std::min(value, high) : low; };
    const double left   = bounded(box.x, 0.0, framebufferSize.x);
    const double top    = bounded(box.y, 0.0, framebufferSize.y);
    const double right  = bounded(box.x + box.width, left, framebufferSize.x);
    const double bottom = bounded(box.y + box.height, top, framebufferSize.y);
    // The size never follows the position, or a box crossing an edge would reallocate its
    // sample every frame: the box moved inside the framebuffer, padded.
    const double width  = bounded(box.width, 0.0, framebufferSize.x);
    const double height = bounded(box.height, 0.0, framebufferSize.y);

    SSampleMap map;
    map.fullWidth  = static_cast<int>(width) + 2 * SAMPLE_PADDING_PX;
    map.fullHeight = static_cast<int>(height) + 2 * SAMPLE_PADDING_PX;
    map.srcX0      = static_cast<int>(bounded(box.x, 0.0, framebufferSize.x - width)) - SAMPLE_PADDING_PX;
    map.srcY0      = static_cast<int>(bounded(box.y, 0.0, framebufferSize.y - height)) - SAMPLE_PADDING_PX;
    map.srcX1      = map.srcX0 + map.fullWidth;
    map.srcY1      = map.srcY0 + map.fullHeight;
    map.readX0     = std::max(map.srcX0, static_cast<int>(left) - SAMPLE_PADDING_PX);
    map.readY0     = std::max(map.srcY0, static_cast<int>(top) - SAMPLE_PADDING_PX);
    map.readX1     = std::min(map.srcX1, static_cast<int>(right) + SAMPLE_PADDING_PX);
    map.readY1     = std::min(map.srcY1, static_cast<int>(bottom) + SAMPLE_PADDING_PX);

    // Reduced resolution when blur is strong enough to hide it.
    // Weak blur at half-res shows pixelation.
    map.width  = std::max(1, map.fullWidth / downscale);
    map.height = std::max(1, map.fullHeight / downscale);
    map.scaleX = static_cast<float>(map.width) / map.fullWidth;
    map.scaleY = static_cast<float>(map.height) / map.fullHeight;

    // the glass quad still spans the whole box
    map.uvScale  = {box.width / map.fullWidth, box.height / map.fullHeight};
    map.uvOffset = {(box.x - map.srcX0) / map.fullWidth, (box.y - map.srcY0) / map.fullHeight};
    return map;
}

bool damageCoversBox(const CBox& box, const SP<Render::IFramebuffer>& framebuffer, const CRegion& damage) {
    if (!framebuffer)
        return false;

    // Hyprland clips element damage to the monitor, and what a blit reads beyond the
    // framebuffer is cleared padding: neither can be missing from the damage.
    const double x1 = std::max(box.x, 0.0);
    const double y1 = std::max(box.y, 0.0);
    const double x2 = std::min(box.x + box.w, framebuffer->m_size.x);
    const double y2 = std::min(box.y + box.h, framebuffer->m_size.y);
    if (x2 <= x1 || y2 <= y1)
        return true;

    return CRegion(CBox{x1, y1, x2 - x1, y2 - y1}).subtract(damage).empty();
}

bool sampleRegionCovered(const CBox& box, const SP<Render::IFramebuffer>& source, const CRegion& damage) {
    if (!source)
        return false;

    // The exact source rect the blit reads.
    const auto map = sampleMapFor(box, source->m_size, 1);
    return damageCoversBox(CBox{static_cast<double>(map.readX0), static_cast<double>(map.readY0), static_cast<double>(map.readX1 - map.readX0),
                                static_cast<double>(map.readY1 - map.readY0)},
                           source, damage);
}

SFoldedBlur foldBlurPasses(float radius, int iterations) noexcept {
    const float totalRadius      = radius * std::sqrt(static_cast<float>(iterations));
    const float cappedRatio      = totalRadius / BLUR_SHADER_TAP_CAP;
    const int   foldedIterations = std::max(1, static_cast<int>(std::ceil(cappedRatio * cappedRatio)));

    if (foldedIterations >= iterations)
        return {radius, iterations};

    return {totalRadius / std::sqrt(static_cast<float>(foldedIterations)), foldedIterations};
}

SFoldedBlur splitBlurPasses(float radius, int iterations, bool fold) noexcept {
    const float total  = radius * std::sqrt(static_cast<float>(iterations));
    const float ratio  = total / BLUR_SHADER_TAP_CAP;
    const int   needed = std::min(BLUR_MAX_ITERATIONS, static_cast<int>(std::ceil(ratio * ratio)));
    if (needed > iterations)
        return {total / std::sqrt(static_cast<float>(needed)), needed};
    return fold ? foldBlurPasses(radius, iterations) : SFoldedBlur{radius, iterations};
}

SBlurPlan planBlur(const SResolveContext& context) noexcept {
    const float strength  = resolvePresetFloat(context, &SPresetValues::blurStrength, &SOverridableConfig::blurStrength);
    const int   downscale = strength >= BLUR_DOWNSCALE_THRESHOLD ? BLUR_DOWNSCALE_MAX : 1;
    const int   presetN   = std::clamp(static_cast<int>(resolvePresetInt(context, &SPresetValues::blurIterations, &SOverridableConfig::blurIterations)), 1, 5);
    const bool  fold      = context.config.blurFold && **context.config.blurFold;
    const auto  passes    = splitBlurPasses(strength * 12.0f / downscale, presetN, fold);
    return {downscale, passes.radius, passes.iterations};
}

void sampleBackground(Render::CRenderContext& ctx, SP<Render::IFramebuffer>& sampleFramebuffer,
                       SP<Render::IFramebuffer> sourceFramebuffer, CBox box, SSampleMap& outMap, int downscale) {
    if (!sourceFramebuffer)
        return;

    Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::SampleBackground);

    const auto map = sampleMapFor(box, sourceFramebuffer->m_size, downscale);

    // Full-res source pixels this call blits, before any downscale — what the
    // GPU actually reads off the source framebuffer, not the (possibly
    // half-res) destination the sample FBO ends up holding.
    if (const auto monitor = ctx.m_data.pMonitor.lock())
        Diagnostics::recordSampledPixels(monitor->m_id, static_cast<double>(map.readX1 - map.readX0) * static_cast<double>(map.readY1 - map.readY0));

    int sampleWidth  = map.width;
    int sampleHeight = map.height;

    if (!sampleFramebuffer)
        sampleFramebuffer = g_pHyprRenderer->createFB("oblio_glass-sample");

    // the format follows the monitor framebuffer, which changes with cm/bitdepth
    if (sampleFramebuffer->m_size.x != sampleWidth || sampleFramebuffer->m_size.y != sampleHeight ||
        sampleFramebuffer->m_drmFormat != sourceFramebuffer->m_drmFormat)
        sampleFramebuffer->alloc(sampleWidth, sampleHeight, sourceFramebuffer->m_drmFormat);

    int srcX0 = map.readX0;
    int srcX1 = map.readX1;
    int srcY0 = map.readY0;
    int srcY1 = map.readY1;

    // Clamp source coordinates to framebuffer bounds to avoid reading black/undefined pixels
    int framebufferWidth  = static_cast<int>(sourceFramebuffer->m_size.x);
    int framebufferHeight = static_cast<int>(sourceFramebuffer->m_size.y);

    // Scale destination adjustments proportionally for the downscaled FBO
    const float xScale = map.scaleX;
    const float yScale = map.scaleY;

    // Destination coords in downscaled FBO space: the read part's place in the sample
    int dstX0 = static_cast<int>((srcX0 - map.srcX0) * xScale), dstY0 = static_cast<int>((srcY0 - map.srcY0) * yScale);
    int dstX1 = sampleWidth - static_cast<int>((map.srcX1 - srcX1) * xScale);
    int dstY1 = sampleHeight - static_cast<int>((map.srcY1 - srcY1) * yScale);

    // Tracks whether the destination rect is smaller than the full FBO,
    // which is the only case that can leave uninitialized texels after the blit.
    bool destinationClamped = dstX0 > 0 || dstY0 > 0 || dstX1 < sampleWidth || dstY1 < sampleHeight;

    if (srcX0 < 0) { dstX0 += static_cast<int>(-srcX0 * xScale); srcX0 = 0; destinationClamped = true; }
    if (srcY0 < 0) { dstY0 += static_cast<int>(-srcY0 * yScale); srcY0 = 0; destinationClamped = true; }
    if (srcX1 > framebufferWidth)  { dstX1 -= static_cast<int>((srcX1 - framebufferWidth) * xScale);  srcX1 = framebufferWidth; destinationClamped = true; }
    if (srcY1 > framebufferHeight) { dstY1 -= static_cast<int>((srcY1 - framebufferHeight) * yScale); srcY1 = framebufferHeight; destinationClamped = true; }

    const auto sampleId = fbId(sampleFramebuffer);
    const auto sourceId = fbId(sourceFramebuffer);
    if (!sampleId || !sourceId)
        return;

    outMap = map;

    // The render pass scissors each element to its damage region.
    // That scissor state leaks here and clips glBlitFramebuffer on the
    // DRAW framebuffer, causing partial writes and stale noise artifacts.
    g_pHyprOpenGL->setCapStatus(GL_SCISSOR_TEST, false);
    // the tracker skips glDisable when it believes the test is already off
    if (glIsEnabled(GL_SCISSOR_TEST)) {
        glDisable(GL_SCISSOR_TEST);
        Diagnostics::recordStateDesync("scissor on before the background blit");
    }

    // Clear the sample FBO before blitting only when the blit destination
    // doesn't cover the whole FBO. Clamped regions (near monitor edges)
    // would otherwise leave uninitialized GPU memory (pink artifacts) outside
    // the blit; a full-rect blit overwrites every texel, so the clear is redundant.
    if (destinationClamped) {
        g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *sampleId);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    g_pHyprOpenGL->bindFramebuffer(GL_READ_FRAMEBUFFER, *sourceId);
    g_pHyprOpenGL->bindFramebuffer(GL_DRAW_FRAMEBUFFER, *sampleId);
    glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1,
                      dstX0, dstY0, dstX1, dstY1,
                      GL_COLOR_BUFFER_BIT, GL_LINEAR);

    // Past the monitor's edge the sample repeats its last row and column (Hyprland's blur
    // clamps the same way): left black, a strong blur near the edge would pull it in.
    if (!destinationClamped || dstX0 >= dstX1 || dstY0 >= dstY1)
        return;
    g_pHyprOpenGL->bindFramebuffer(GL_READ_FRAMEBUFFER, *sampleId);
    const auto stretch = [](int x0, int y0, int x1, int y1, int toX0, int toY0, int toX1, int toY1) {
        if (toX0 < toX1 && toY0 < toY1)
            glBlitFramebuffer(x0, y0, x1, y1, toX0, toY0, toX1, toY1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    };
    stretch(dstX0, dstY0, dstX0 + 1, dstY1, 0, dstY0, dstX0, dstY1);
    stretch(dstX1 - 1, dstY0, dstX1, dstY1, dstX1, dstY0, sampleWidth, dstY1);
    stretch(0, dstY0, sampleWidth, dstY0 + 1, 0, 0, sampleWidth, dstY0);
    stretch(0, dstY1 - 1, sampleWidth, dstY1, 0, dstY1, sampleWidth, sampleHeight);
    // the bindings the blit above leaves, as callers expect
    g_pHyprOpenGL->bindFramebuffer(GL_READ_FRAMEBUFFER, *sourceId);
}

void blurBackground(Render::CRenderContext& ctx, SP<Render::IFramebuffer> sampleFramebuffer, float radius,
                     int iterations, SP<Render::IFramebuffer> callerFramebuffer,
                     SP<Render::IFramebuffer>* temporaryFramebuffer) {
    auto& shaderManager = g_pGlobalState->shaderManager;
    if (!sampleFramebuffer || !callerFramebuffer || radius <= 0.0f || iterations <= 0 || !shaderManager.isInitialized())
        return;

    Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::BlurBackground);

    // Two ping-pong passes (horizontal, vertical) per iteration.
    if (const auto monitor = ctx.m_data.pMonitor.lock())
        Diagnostics::recordBlurPasses(monitor->m_id, static_cast<uint64_t>(iterations) * 2);

    int width  = static_cast<int>(sampleFramebuffer->m_size.x);
    int height = static_cast<int>(sampleFramebuffer->m_size.y);

    auto& blurTempFramebuffer = temporaryFramebuffer ? *temporaryFramebuffer : g_pGlobalState->blurTempFramebuffer;
    if (!blurTempFramebuffer)
        blurTempFramebuffer = g_pHyprRenderer->createFB("oblio_glass-blur-temp");

    if (blurTempFramebuffer->m_size.x != width || blurTempFramebuffer->m_size.y != height ||
        blurTempFramebuffer->m_drmFormat != sampleFramebuffer->m_drmFormat)
        blurTempFramebuffer->alloc(width, height, sampleFramebuffer->m_drmFormat);

    // Hyprland aborts on a framebuffer it cannot complete instead of failing here: what keeps
    // this allocation possible is the bounded sample size (sampleMapFor()).
    if (!blurTempFramebuffer->isAllocated() || !blurTempFramebuffer->getTexture() || !sampleFramebuffer->getTexture())
        return;

    const auto tempId   = fbId(blurTempFramebuffer);
    const auto sampleId = fbId(sampleFramebuffer);
    const auto callerId = fbId(callerFramebuffer);
    if (!tempId || !sampleId || !callerId)
        return;

    // Fullscreen quad projection: maps VAO positions [0,1] to clip space [-1,1]
    static constexpr std::array<float, 9> FULLSCREEN_PROJECTION = {
        2.0f, 0.0f, 0.0f,
        0.0f, 2.0f, 0.0f,
       -1.0f,-1.0f, 1.0f,
    };

    const auto& blurUniforms = shaderManager.blurUniforms;

    // Each pass overwrites its whole target: blending would mix in the temp FBO's
    // previous contents, a leaked scissor or stencil would leave texels unwritten.
    g_pHyprRenderer->blend(false);
    if (glIsEnabled(GL_SCISSOR_TEST)) {
        glDisable(GL_SCISSOR_TEST);
        Diagnostics::recordStateDesync("scissor on before the blur passes");
    }
    g_pHyprOpenGL->setCapStatus(GL_STENCIL_TEST, false);
    if (glIsEnabled(GL_STENCIL_TEST)) {
        glDisable(GL_STENCIL_TEST);
        Diagnostics::recordStateDesync("stencil on before the blur passes");
    }

    auto shader = g_pHyprOpenGL->useShader(shaderManager.blurShader);
    shader->setUniformMatrix3fv(SHADER_PROJ, 1, GL_FALSE, FULLSCREEN_PROJECTION);
    shader->setUniformInt(SHADER_TEX, 0);
    glUniform1f(blurUniforms.radius, radius);
    glBindVertexArray(shader->getUniformLocation(SHADER_SHADER_VAO));
    g_pHyprOpenGL->setViewport(0, 0, width, height);
    g_pHyprOpenGL->setActiveTexture(GL_TEXTURE0);

    // Ping-pong at full resolution: sampleFramebuffer ↔ blurTempFramebuffer
    for (int iteration = 0; iteration < iterations; iteration++) {
        // Horizontal pass: sampleFramebuffer → blurTempFramebuffer
        g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *tempId);
        sampleFramebuffer->getTexture()->bind();
        glUniform2f(blurUniforms.direction, 1.0f / width, 0.0f);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        // Vertical pass: blurTempFramebuffer → sampleFramebuffer
        g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *sampleId);
        blurTempFramebuffer->getTexture()->bind();
        glUniform2f(blurUniforms.direction, 0.0f, 1.0f / height);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    // Restore caller's GL state without querying (avoids pipeline stalls).
    // The viewport must match the re-bound framebuffer's own size.
    g_pHyprRenderer->blend(true); // Hyprland's state at every element boundary
    g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *callerId);
    glBindVertexArray(0);
    g_pHyprOpenGL->setViewport(0, 0,
        static_cast<int>(callerFramebuffer->m_size.x),
        static_cast<int>(callerFramebuffer->m_size.y));
}

void applyGlassEffect(Render::CRenderContext& ctx,
                       SP<Render::IFramebuffer> sampleFramebuffer, SP<Render::IFramebuffer> targetFramebuffer,
                       const CBox& box,
                       float alpha, const std::array<float, 4>& radii, float roundingPower,
                       const SSampleMap& sampleMap, const SResolveContext& resolveContext,
                       const SMaskInfo* mask) {
    if (!sampleFramebuffer || !targetFramebuffer)
        return;
    const auto targetId = fbId(targetFramebuffer);
    if (!targetId)
        return;

    Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::ApplyGlassEffect);

    if (const auto monitor = ctx.m_data.pMonitor.lock())
        Diagnostics::recordGlassPixels(monitor->m_id, box.w * box.h);

    const auto& program  = g_pGlobalState->shaderManager.glassProgram();
    const auto& uniforms = program.uniforms;

    // No transform: the pass is drawn unrotated, as Hyprland's own elements project their boxes.
    Mat3x3 glMatrix = g_pHyprRenderer->projectBoxToTarget(ctx, box);
    auto texture    = sampleFramebuffer->getTexture();

    glMatrix.transpose();

    g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *targetId);
    g_pHyprOpenGL->setActiveTexture(GL_TEXTURE0);
    texture->bind();

    // Layers only: bind the temp FBO texture (rendered surface) on texture unit 1.
    // The shader samples it to mask glass to visible content and composite surface on top.
    // Windows pass mask=nullptr so this block is skipped.
    if (mask && mask->textureId != 0) {
        g_pHyprOpenGL->setActiveTexture(GL_TEXTURE1);
        glBindTexture(mask->target, mask->textureId);
        g_pHyprOpenGL->setActiveTexture(GL_TEXTURE0);
    }

    auto shader = g_pHyprOpenGL->useShader(program.shader);

    shader->setUniformMatrix3fv(SHADER_PROJ, 1, GL_FALSE, glMatrix.getMatrix());
    shader->setUniformInt(SHADER_TEX, 0);

    const auto fullSize = Vector2D(box.width, box.height);
    shader->setUniformFloat2(SHADER_FULL_SIZE,
        static_cast<float>(fullSize.x), static_cast<float>(fullSize.y));

    // a rounding_power window rule bypasses Hyprland's [2, 10] clamp; <= 0 is NaN in the SDF
    const float safeRoundingPower = std::max(roundingPower, 1.0f);

    // The glass shape within the drawn box (see SMaskInfo::glassBoxSizePx): only
    // shaped layers set one; the sentinel (negative) means the whole box.
    // Bezel, lens and refraction are sized and centred on it, not on the drawn box.
    Vector2D glassBoxOffsetPx{0.0, 0.0};
    Vector2D glassBoxSizePx = fullSize;
    if (mask && mask->glassBoxSizePx.x >= 0.0 && mask->glassBoxSizePx.y >= 0.0) {
        glassBoxOffsetPx = mask->glassBoxOffsetPx;
        glassBoxSizePx   = mask->glassBoxSizePx;
    }
    glUniform2f(uniforms.glassBoxOffsetPx, static_cast<float>(glassBoxOffsetPx.x), static_cast<float>(glassBoxOffsetPx.y));
    glUniform2f(uniforms.glassBoxSizePx, static_cast<float>(glassBoxSizePx.x), static_cast<float>(glassBoxSizePx.y));
    // x / x is exactly 1 and 0 / x exactly 0, so the whole-box case maps uv to itself bit for bit
    glUniform2f(uniforms.glassUVScale,
        static_cast<float>(glassBoxSizePx.x > 0.0 ? fullSize.x / glassBoxSizePx.x : 1.0),
        static_cast<float>(glassBoxSizePx.y > 0.0 ? fullSize.y / glassBoxSizePx.y : 1.0));
    glUniform2f(uniforms.glassUVOffset,
        static_cast<float>(glassBoxSizePx.x > 0.0 ? glassBoxOffsetPx.x / glassBoxSizePx.x : 0.0),
        static_cast<float>(glassBoxSizePx.y > 0.0 ? glassBoxOffsetPx.y / glassBoxSizePx.y : 0.0));

    // Reciprocals computed once per draw instead of once per pixel in the shader.
    const float minDimensionPx = static_cast<float>(std::min(glassBoxSizePx.x, glassBoxSizePx.y));
    glUniform2f(uniforms.invFullSize,
        1.0f / static_cast<float>(fullSize.x), 1.0f / static_cast<float>(fullSize.y));
    glUniform1f(uniforms.invRoundingPower, 1.0f / safeRoundingPower);

    const auto  monitor            = ctx.m_data.pMonitor.lock();
    const float monitorScale       = monitor && monitor->m_scale > 0.0f ? monitor->m_scale : 1.0f;
    const float edgeThicknessValue = effectiveEdgeThickness(
        resolvePresetFloat(resolveContext, &SPresetValues::edgeThickness, &SOverridableConfig::edgeThickness),
        resolvePresetFloat(resolveContext, &SPresetValues::edgeThicknessPx, &SOverridableConfig::edgeThicknessPx),
        monitorScale, minDimensionPx);
    const float lensDistortionValue = resolvePresetFloat(resolveContext, &SPresetValues::lensDistortion, &SOverridableConfig::lensDistortion);
    // Epsilon guard matches the shader's own degenerate-size behaviour (bezelWidthPx == 0 would divide by zero).
    glUniform1f(uniforms.invBezelWidthPx, 1.0f / std::max(edgeThicknessValue * minDimensionPx, 1e-4f));
    glUniform1f(uniforms.lensMaxPx, lensDistortionValue * minDimensionPx * 0.006f);

    // inf * 0 at a square lens corner would give NaN offsets
    const float refractionStrengthValue = resolvePresetFloat(
        resolveContext, &SPresetValues::refractionStrength, &SOverridableConfig::refractionStrength, GlobalDefaults::REFRACTION_STRENGTH);
    glUniform1f(uniforms.refractionStrength,  std::isfinite(refractionStrengthValue) ? refractionStrengthValue : 0.0f);
    glUniform1f(uniforms.noiseStrength,       resolvePresetFloat(resolveContext, &SPresetValues::noiseStrength, &SOverridableConfig::noiseStrength));
    glUniform1f(uniforms.chromaticAberration, resolvePresetFloat(resolveContext, &SPresetValues::chromaticAberration, &SOverridableConfig::chromaticAberration));
    glUniform1f(uniforms.fresnelStrength,     resolvePresetFloat(resolveContext, &SPresetValues::fresnelStrength, &SOverridableConfig::fresnelStrength));
    glUniform1f(uniforms.specularStrength,    resolvePresetFloat(resolveContext, &SPresetValues::specularStrength, &SOverridableConfig::specularStrength));
    glUniform1f(uniforms.specularAngle,       resolvePresetFloat(resolveContext, &SPresetValues::specularAngle, &SOverridableConfig::specularAngle));
    glUniform1f(uniforms.glassOpacity,        resolvePresetFloat(resolveContext, &SPresetValues::glassOpacity, &SOverridableConfig::glassOpacity, GlobalDefaults::GLASS_OPACITY) * alpha);
    glUniform1f(uniforms.edgeThickness,       edgeThicknessValue);
    glUniform1f(uniforms.lensDistortion,      lensDistortionValue);
    glUniform1f(uniforms.refractionFlow,      resolvePresetFloat(resolveContext, &SPresetValues::refractionFlow, &SOverridableConfig::refractionFlow));
    glUniform1f(uniforms.refractionMode,      resolvePresetOnlyFloat(resolveContext, &SPresetValues::refractionMode, 0.0f));
    glUniform1f(uniforms.pointerGlow,         resolvePresetOnlyFloat(resolveContext, &SPresetValues::pointerGlow, 0.0f));
    if (monitor) {
        const Vector2D pointer = (g_pInputManager->getMouseCoordsInternal() - monitor->m_position) * monitorScale;
        glUniform2f(uniforms.pointerPx, static_cast<float>(pointer.x - box.x), static_cast<float>(pointer.y - box.y));
        // the monitor in this box's UV, half a pixel in: refraction never samples past its edges
        const double w = std::max(box.w, 1.0), h = std::max(box.h, 1.0);
        glUniform4f(uniforms.screenUV, static_cast<float>((0.5 - box.x) / w), static_cast<float>((0.5 - box.y) / h),
                    static_cast<float>((monitor->m_pixelSize.x - 0.5 - box.x) / w), static_cast<float>((monitor->m_pixelSize.y - 0.5 - box.y) / h));
    } else {
        glUniform4f(uniforms.screenUV, -1e3f, -1e3f, 1e3f, 1e3f);
    }
    glUniform1f(uniforms.refractionFalloff,   resolvePresetOnlyFloat(resolveContext, &SPresetValues::refractionFalloff, 1.0f));
    // unset (sentinel, negative) = the shape's own corners; px are scaled to the framebuffer
    const float cornerPx = resolvePresetOnlyFloat(resolveContext, &SPresetValues::refractionCornerRadius, -1.0f);
    glUniform1f(uniforms.refractionCornerRadius, cornerPx >= 0.0f ? cornerPx * monitorScale : -1.0f);
    glUniform1f(uniforms.refractionSpread,    resolvePresetFloat(resolveContext, &SPresetValues::refractionSpread, &SOverridableConfig::refractionSpread));
    glUniform1f(uniforms.fresnelTint,         resolvePresetFloat(resolveContext, &SPresetValues::fresnelTint, &SOverridableConfig::fresnelTint));
    glUniform1f(uniforms.bevelStrength,       resolvePresetFloat(resolveContext, &SPresetValues::bevelStrength, &SOverridableConfig::bevelStrength));
    glUniform1f(uniforms.bevelSize,           resolvePresetFloat(resolveContext, &SPresetValues::bevelSize, &SOverridableConfig::bevelSize));
    glUniform1f(uniforms.bevelTint,           resolvePresetFloat(resolveContext, &SPresetValues::bevelTint, &SOverridableConfig::bevelTint));
    glUniform1f(uniforms.bevelAngle,          resolvePresetFloat(resolveContext, &SPresetValues::bevelAngle, &SOverridableConfig::bevelAngle));
    glUniform1f(uniforms.bevelShadow,         resolvePresetFloat(resolveContext, &SPresetValues::bevelShadow, &SOverridableConfig::bevelShadow));

    // bevel width is defined in logical px; scale it to framebuffer px per monitor
    glUniform1f(uniforms.monitorScale, monitorScale);

    uploadThemeUniforms(resolveContext, program);

    const int64_t tintColorValue = resolvePresetInt(resolveContext, &SPresetValues::tintColor, &SOverridableConfig::tintColor, GlobalDefaults::TINT_COLOR);
    glUniform3f(uniforms.tintColor,
        static_cast<float>((tintColorValue >> 24) & 0xFF) / 255.0f,
        static_cast<float>((tintColorValue >> 16) & 0xFF) / 255.0f,
        static_cast<float>((tintColorValue >> 8) & 0xFF) / 255.0f);
    glUniform1f(uniforms.tintAlpha,
        static_cast<float>(tintColorValue & 0xFF) / 255.0f);

    const int64_t fresnelColorValue = resolvePresetInt(resolveContext, &SPresetValues::fresnelColor, &SOverridableConfig::fresnelColor);
    glUniform3f(uniforms.fresnelColor,
        static_cast<float>((fresnelColorValue >> 24) & 0xFF) / 255.0f,
        static_cast<float>((fresnelColorValue >> 16) & 0xFF) / 255.0f,
        static_cast<float>((fresnelColorValue >> 8) & 0xFF) / 255.0f);
    glUniform1f(uniforms.fresnelColorAlpha,
        static_cast<float>(fresnelColorValue & 0xFF) / 255.0f);

    const int64_t bevelColorValue = resolvePresetInt(resolveContext, &SPresetValues::bevelColor, &SOverridableConfig::bevelColor);
    glUniform3f(uniforms.bevelColor,
        static_cast<float>((bevelColorValue >> 24) & 0xFF) / 255.0f,
        static_cast<float>((bevelColorValue >> 16) & 0xFF) / 255.0f,
        static_cast<float>((bevelColorValue >> 8) & 0xFF) / 255.0f);
    glUniform1f(uniforms.bevelColorAlpha,
        static_cast<float>(bevelColorValue & 0xFF) / 255.0f);

    glUniform2f(uniforms.texUVOffset, static_cast<float>(sampleMap.uvOffset.x), static_cast<float>(sampleMap.uvOffset.y));
    glUniform2f(uniforms.texUVScale, static_cast<float>(sampleMap.uvScale.x), static_cast<float>(sampleMap.uvScale.y));

    // Layers only: enable mask and provide UV mapping from the glass quad into
    // the monitor-sized temp FBO. Windows use useMask=0 (no masking).
    if (mask && mask->textureId != 0) {
        glUniform1i(uniforms.useMask, 1);
        glUniform1i(uniforms.maskTex, 1);
        glUniform2f(uniforms.maskUVOffset,
            static_cast<float>(mask->uvOffset.x),
            static_cast<float>(mask->uvOffset.y));
        glUniform2f(uniforms.maskUVScale,
            static_cast<float>(mask->uvScale.x),
            static_cast<float>(mask->uvScale.y));
        glUniform1f(uniforms.maskAlphaThreshold, mask->alphaThreshold);
        glUniform1f(uniforms.maskCoverage, mask->coverage);
        glUniform1i(uniforms.maskMode, mask->maskMode);
        glUniform1i(uniforms.regionRectCount, mask->regionRectCount);
        if (mask->regionRectCount > 0)
            glUniform4fv(uniforms.regionRects, mask->regionRectCount,
                         reinterpret_cast<const float*>(mask->regionRects.data()));
        glUniform2f(uniforms.sampleUVOffset,
            static_cast<float>(mask->sampleUVOffset.x), static_cast<float>(mask->sampleUVOffset.y));
        glUniform2f(uniforms.sampleUVScale,
            static_cast<float>(mask->sampleUVScale.x), static_cast<float>(mask->sampleUVScale.y));
        glUniform1i(uniforms.shapeCount, mask->shapeCount);
        if (mask->shapeCount > 0) {
            glUniform4fv(uniforms.shapeRects, mask->shapeCount, mask->shapeRects[0].data());
            glUniform4fv(uniforms.shapeRadii, mask->shapeCount, mask->shapeRadii[0].data());
            glUniform1fv(uniforms.shapeStrength, mask->shapeCount, mask->shapeStrength.data());
            const float edgePx = resolvePresetFloat(resolveContext, &SPresetValues::edgeThicknessPx, &SOverridableConfig::edgeThicknessPx);
            const float edgeFr = resolvePresetFloat(resolveContext, &SPresetValues::edgeThickness, &SOverridableConfig::edgeThickness);
            glUniform1f(uniforms.shapeBezelPx, edgePx > 0.0f ? edgePx * monitorScale : 0.0f);
            glUniform1f(uniforms.shapeBezelFrac, edgeFr);
        }
    } else {
        glUniform1i(uniforms.shapeCount, 0);
        glUniform1i(uniforms.useMask, 0);
        glUniform1f(uniforms.maskAlphaThreshold, 0.001f);
        glUniform1f(uniforms.maskCoverage, 0.0f);
        glUniform1i(uniforms.maskMode, 0);
        glUniform1i(uniforms.regionRectCount, 0);
        // Windows, and layers outside PROTOCOL_REGION, always sample the same
        // box they draw — identity, since this shader program's uniforms
        // persist across draws that don't set them (a prior region-mode
        // layer's non-identity value would otherwise leak into this draw).
        glUniform2f(uniforms.sampleUVOffset, 0.0f, 0.0f);
        glUniform2f(uniforms.sampleUVScale, 1.0f, 1.0f);
    }

    glUniform4f(uniforms.radii, radii[0], radii[1], radii[2], radii[3]);
    shader->setUniformFloat(SHADER_ROUNDING_POWER, safeRoundingPower);

    glBindVertexArray(shader->getUniformLocation(SHADER_SHADER_VAO));

    // Only finalDamage is copied to the screen, and elementDamage (which finalDamage is a
    // subset of) already covers every pixel we're visible at, so scissoring to the damage
    // clips no pixel that would otherwise reach the screen.
    CBox damageExtents = ctx.m_data.damage.copy().intersect(box).getExtents();
    g_pHyprOpenGL->scissor(ctx, damageExtents.w > 0 && damageExtents.h > 0 ? damageExtents : box, ctx.m_data.transformDamage);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    g_pHyprOpenGL->scissor(ctx, nullptr);
}

} // namespace GlassRenderer
