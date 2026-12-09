#include "GlassRenderer.hpp"
#include "Diagnostics.hpp"
#include "GlobalState.hpp"

#include <algorithm>
#include <cmath>
#include <hyprland/src/helpers/math/Math.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/render/gl/GLFramebuffer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>

using Render::GL::g_pHyprOpenGL;

namespace GlassRenderer {

namespace {

// the unit the layer's texture is bound to; the sample's is 0
constexpr int LAYER_TEXTURE_UNIT = 1;

// the projection of the blur passes: a quad over the whole target
constexpr std::array<float, 9> FULLSCREEN_PROJECTION = {
     2.0f,  0.0f, 0.0f,
     0.0f,  2.0f, 0.0f,
    -1.0f, -1.0f, 1.0f,
};

// Off, whatever Hyprland's tracker believes: it skips the GL call when it already thinks so.
void disableTest(GLenum test) {
    g_pHyprOpenGL->setCapStatus(static_cast<int>(test), false);
    glDisable(test);
}

// 0xRRGGBBAA
std::array<float, 4> unpackColor(int64_t color) {
    const auto channel = [rgba = static_cast<uint64_t>(color)](unsigned shift) { return static_cast<float>((rgba >> shift) & 0xFFU) / 255.0f; };
    return {channel(24), channel(16), channel(8), channel(0)};
}

void setColor(GLint rgb, GLint alpha, int64_t color) {
    const auto c = unpackColor(color);
    glUniform3f(rgb, c[0], c[1], c[2]);
    glUniform1f(alpha, c[3]);
}

void setVec2(GLint location, const Vector2D& v) {
    glUniform2f(location, static_cast<float>(v.x), static_cast<float>(v.y));
}

// The part of the box the frame redraws: no pixel outside it reaches the screen.
CBox damagedPart(Render::CRenderContext& ctx, const CBox& box) {
    return ctx.m_data.damage.copy().intersect(box).getExtents();
}

void drawQuad(Render::CRenderContext& ctx, const SP<CShader>& shader, const CBox& box) {
    glBindVertexArray(shader->getUniformLocation(SHADER_SHADER_VAO));
    const CBox damaged = damagedPart(ctx, box);
    g_pHyprOpenGL->scissor(ctx, damaged.empty() ? box : damaged, ctx.m_data.transformDamage);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    g_pHyprOpenGL->scissor(ctx, nullptr);
}

void bindLayerTexture(const SGlassUniforms& uniforms, const CBox& box, const SLayerTexture& layer) {
    g_pHyprOpenGL->setActiveTexture(GL_TEXTURE0 + LAYER_TEXTURE_UNIT);
    glBindTexture(GL_TEXTURE_2D, layer.id);
    g_pHyprOpenGL->setActiveTexture(GL_TEXTURE0);
    glUniform1i(uniforms.layerTex, LAYER_TEXTURE_UNIT);
    setVec2(uniforms.layerUVOffset, {box.x / layer.size.x, box.y / layer.size.y});
    setVec2(uniforms.layerUVScale, {box.w / layer.size.x, box.h / layer.size.y});
}

// The glass program bound on the target with the quad's projection; nullptr when either is missing.
SP<CShader> beginGlass(Render::CRenderContext& ctx, const SP<Render::IFramebuffer>& target, const CBox& box) {
    const auto  targetId = fbId(target);
    const auto& program  = g_state->shaders.glass();
    if (!targetId || !g_state->shaders.ready())
        return nullptr;

    // No transform: the pass is drawn unrotated, as Hyprland's own elements project their boxes.
    Mat3x3 projection = g_pHyprRenderer->projectBoxToTarget(ctx, box);
    projection.transpose();

    g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *targetId);
    g_pHyprOpenGL->useShader(program.shader);
    program.shader->setUniformMatrix3fv(SHADER_PROJ, 1, GL_FALSE, projection.getMatrix());
    return program.shader;
}

// Everything but the shape: the style, the sample, the monitor.
void setGlassUniforms(Render::CRenderContext& ctx, const SP<CShader>& shader, const SGlassUniforms& u, const SGlassDraw& draw) {
    const auto& style   = draw.style;
    const auto& box     = draw.box;
    const auto  monitor = ctx.m_data.pMonitor.lock();
    const float scale   = monitor && monitor->m_scale > 0.0f ? monitor->m_scale : 1.0f;

    if (monitor)
        Diagnostics::add(Diagnostics::ECounter::GlassPixels, monitor->m_id, static_cast<uint64_t>(box.w * box.h));

    g_pHyprOpenGL->setActiveTexture(GL_TEXTURE0);
    draw.sample->getTexture()->bind();
    shader->setUniformInt(SHADER_TEX, 0);
    shader->setUniformFloat2(SHADER_FULL_SIZE, static_cast<float>(box.w), static_cast<float>(box.h));
    glUniform2f(u.invFullSize, 1.0f / static_cast<float>(box.w), 1.0f / static_cast<float>(box.h));
    setVec2(u.texUVOffset, draw.sampleMap.uvOffset);
    setVec2(u.texUVScale, draw.sampleMap.uvScale);

    // inf * 0 at a square corner would give NaN offsets
    glUniform1f(u.refractionStrength, std::isfinite(style.refractionStrength) ? style.refractionStrength : 0.0f);
    glUniform1f(u.refractionMode, style.refractionMode);
    glUniform1f(u.refractionFalloff, style.refractionFalloff);
    glUniform1f(u.refractionFlow, style.refractionFlow);
    glUniform1f(u.refractionSpread, style.refractionSpread);
    // negative: the shape's own corners
    glUniform1f(u.refractionCornerRadius, style.refractionCornerRadius >= 0.0f ? style.refractionCornerRadius * scale : -1.0f);
    glUniform1f(u.chromaticAberration, style.chromaticAberration);
    glUniform1f(u.lensDistortion, style.lensDistortion);
    glUniform1f(u.noiseStrength, style.noiseStrength);
    glUniform1f(u.glassOpacity, style.glassOpacity * draw.alpha);
    glUniform1f(u.fresnelStrength, style.fresnelStrength);
    glUniform1f(u.fresnelTint, style.fresnelTint);
    glUniform1f(u.specularStrength, style.specularStrength);
    glUniform1f(u.specularAngle, style.specularAngle);
    glUniform1f(u.bevelStrength, style.bevelStrength);
    glUniform1f(u.bevelSize, style.bevelSize);
    glUniform1f(u.bevelTint, style.bevelTint);
    glUniform1f(u.bevelAngle, style.bevelAngle);
    glUniform1f(u.bevelShadow, style.bevelShadow);
    shader->setUniformFloat(SHADER_BRIGHTNESS, style.brightness);
    shader->setUniformFloat(SHADER_CONTRAST, style.contrast);
    shader->setUniformFloat(SHADER_VIBRANCY, style.vibrancy);
    glUniform1f(u.saturation, style.saturation);
    glUniform1f(u.vibrancyDarkness, style.vibrancyDarkness);
    glUniform1f(u.adaptiveDim, style.adaptiveDim);
    glUniform1f(u.adaptiveBoost, style.adaptiveBoost);
    setColor(u.tintColor, u.tintAlpha, style.tintColor);
    setColor(u.fresnelColor, u.fresnelColorAlpha, style.fresnelColor);
    setColor(u.bevelColor, u.bevelColorAlpha, style.bevelColor);

    // logical px in the style are framebuffer px in the shader
    glUniform1f(u.monitorScale, scale);
    glUniform1f(u.pointerGlow, style.pointerGlow);
    if (monitor) {
        setVec2(u.pointerPx, (g_pInputManager->getMouseCoordsInternal() - monitor->m_position) * scale - box.pos());
        // the monitor in this box's UV, half a pixel in: refraction never samples past its edges
        const double w = std::max(box.w, 1.0), h = std::max(box.h, 1.0);
        glUniform4f(u.screenUV, static_cast<float>((0.5 - box.x) / w), static_cast<float>((0.5 - box.y) / h),
                    static_cast<float>((monitor->m_pixelSize.x - 0.5 - box.x) / w), static_cast<float>((monitor->m_pixelSize.y - 0.5 - box.y) / h));
    } else
        glUniform4f(u.screenUV, -1e3f, -1e3f, 1e3f, 1e3f);
}

float monitorScaleOf(Render::CRenderContext& ctx) {
    const auto monitor = ctx.m_data.pMonitor.lock();
    return monitor && monitor->m_scale > 0.0f ? monitor->m_scale : 1.0f;
}

// a rounding_power window rule bypasses Hyprland's [2, 10] clamp; <= 0 is NaN in the shape's outline
void setRoundingPower(const SP<CShader>& shader, const SGlassUniforms& u, float power) {
    const float safe = std::max(power, 1.0f);
    shader->setUniformFloat(SHADER_ROUNDING_POWER, safe);
    glUniform1f(u.invRoundingPower, 1.0f / safe);
}

bool canDraw(const SGlassDraw& draw) {
    return draw.sample && draw.sample->getTexture() && draw.target;
}

} // namespace

std::optional<GLuint> fbId(const SP<Render::IFramebuffer>& framebuffer) {
    auto* const gl = dynamic_cast<Render::GL::CGLFramebuffer*>(framebuffer.get());
    if (!gl)
        return std::nullopt;
    return gl->getFBID();
}

bool sampleRegionCovered(const CBox& box, const SP<Render::IFramebuffer>& source, const CRegion& damage) {
    if (!source)
        return false;
    // The exact source rect the blit reads, on the framebuffer: past its edge nothing is read.
    const CBox read = sampleMapFor(box, source->m_size, 1).readBox().intersection(CBox{{}, source->m_size});
    return read.empty() || CRegion(read).subtract(damage).empty();
}

bool sampleBackground(Render::CRenderContext& ctx, SP<Render::IFramebuffer>& sample, const SP<Render::IFramebuffer>& source, const CBox& box, int downscale,
                      SSampleMap& map) {
    if (!source)
        return false;

    const Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::SampleBackground);

    const auto plan = sampleMapFor(box, source->m_size, downscale);
    if (const auto monitor = ctx.m_data.pMonitor.lock())
        Diagnostics::add(Diagnostics::ECounter::SampledPixels, monitor->m_id, static_cast<uint64_t>(plan.readBox().w * plan.readBox().h));

    if (!sample)
        sample = g_pHyprRenderer->createFB("oblio_glass-sample");
    // the format follows the monitor framebuffer, which changes with cm/bitdepth
    if (sample->m_size.x != plan.width || sample->m_size.y != plan.height || sample->m_drmFormat != source->m_drmFormat)
        sample->alloc(plan.width, plan.height, source->m_drmFormat);

    const auto sampleId = fbId(sample);
    const auto sourceId = fbId(source);
    if (!sampleId || !sourceId)
        return false;
    map = plan;

    // the read part's place in the sample
    int        srcX0 = plan.readX0, srcY0 = plan.readY0, srcX1 = plan.readX1, srcY1 = plan.readY1;
    int        dstX0 = static_cast<int>(static_cast<float>(srcX0 - plan.srcX0) * plan.scaleX);
    int        dstY0 = static_cast<int>(static_cast<float>(srcY0 - plan.srcY0) * plan.scaleY);
    int        dstX1 = plan.width - static_cast<int>(static_cast<float>(plan.srcX1 - srcX1) * plan.scaleX);
    int        dstY1 = plan.height - static_cast<int>(static_cast<float>(plan.srcY1 - srcY1) * plan.scaleY);
    const bool partial = dstX0 > 0 || dstY0 > 0 || dstX1 < plan.width || dstY1 < plan.height;

    // only what is on the framebuffer
    const int  sourceWidth = static_cast<int>(source->m_size.x), sourceHeight = static_cast<int>(source->m_size.y);
    const bool clamped = srcX0 < 0 || srcY0 < 0 || srcX1 > sourceWidth || srcY1 > sourceHeight;
    if (srcX0 < 0) {
        dstX0 += static_cast<int>(static_cast<float>(-srcX0) * plan.scaleX);
        srcX0 = 0;
    }
    if (srcY0 < 0) {
        dstY0 += static_cast<int>(static_cast<float>(-srcY0) * plan.scaleY);
        srcY0 = 0;
    }
    if (srcX1 > sourceWidth) {
        dstX1 -= static_cast<int>(static_cast<float>(srcX1 - sourceWidth) * plan.scaleX);
        srcX1 = sourceWidth;
    }
    if (srcY1 > sourceHeight) {
        dstY1 -= static_cast<int>(static_cast<float>(srcY1 - sourceHeight) * plan.scaleY);
        srcY1 = sourceHeight;
    }

    // the pass scissors each element to its damage, which would clip the blit
    disableTest(GL_SCISSOR_TEST);

    // the blit leaves part of the sample unwritten: never uninitialized memory there
    if (partial || clamped) {
        g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *sampleId);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    g_pHyprOpenGL->bindFramebuffer(GL_READ_FRAMEBUFFER, *sourceId);
    g_pHyprOpenGL->bindFramebuffer(GL_DRAW_FRAMEBUFFER, *sampleId);
    glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, GL_COLOR_BUFFER_BIT, GL_LINEAR);

    // Past the monitor's edge the sample repeats its last row and column (Hyprland's blur clamps
    // the same way): left black, a strong blur near the edge would pull it in.
    if ((!partial && !clamped) || dstX0 >= dstX1 || dstY0 >= dstY1)
        return true;
    g_pHyprOpenGL->bindFramebuffer(GL_READ_FRAMEBUFFER, *sampleId);
    const auto stretch = [](int x0, int y0, int x1, int y1, int toX0, int toY0, int toX1, int toY1) {
        if (toX0 < toX1 && toY0 < toY1)
            glBlitFramebuffer(x0, y0, x1, y1, toX0, toY0, toX1, toY1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    };
    stretch(dstX0, dstY0, dstX0 + 1, dstY1, 0, dstY0, dstX0, dstY1);
    stretch(dstX1 - 1, dstY0, dstX1, dstY1, dstX1, dstY0, plan.width, dstY1);
    stretch(0, dstY0, plan.width, dstY0 + 1, 0, 0, plan.width, dstY0);
    stretch(0, dstY1 - 1, plan.width, dstY1, 0, dstY1, plan.width, plan.height);
    g_pHyprOpenGL->bindFramebuffer(GL_READ_FRAMEBUFFER, *sourceId);
    return true;
}

void blurBackground(Render::CRenderContext& ctx, const SP<Render::IFramebuffer>& sample, const SBlurPlan& blur, const SP<Render::IFramebuffer>& caller) {
    if (!sample || !caller || blur.radius <= 0.0f || !g_state->shaders.ready())
        return;

    const Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::BlurBackground);
    if (const auto monitor = ctx.m_data.pMonitor.lock())
        Diagnostics::add(Diagnostics::ECounter::BlurPasses, monitor->m_id, static_cast<uint64_t>(blur.passes) * 2);

    const int width = static_cast<int>(sample->m_size.x), height = static_cast<int>(sample->m_size.y);

    auto& temp = g_state->blurFramebuffer;
    if (!temp)
        temp = g_pHyprRenderer->createFB("oblio_glass-blur-temp");
    if (temp->m_size != sample->m_size || temp->m_drmFormat != sample->m_drmFormat)
        temp->alloc(width, height, sample->m_drmFormat);
    // Hyprland aborts on a framebuffer it cannot complete instead of failing here: what keeps
    // this allocation possible is the bounded sample size (sampleMapFor()).
    if (!temp->isAllocated() || !temp->getTexture() || !sample->getTexture())
        return;

    const auto tempId   = fbId(temp);
    const auto sampleId = fbId(sample);
    const auto callerId = fbId(caller);
    if (!tempId || !sampleId || !callerId)
        return;

    // Each pass overwrites its whole target: blending would mix in the temp framebuffer's
    // previous contents, a scissor or stencil test would leave texels unwritten.
    g_pHyprRenderer->blend(false);
    disableTest(GL_SCISSOR_TEST);
    disableTest(GL_STENCIL_TEST);

    const auto& program = g_state->shaders.blur();
    const auto& shader  = program.shader;
    g_pHyprOpenGL->useShader(shader);
    shader->setUniformMatrix3fv(SHADER_PROJ, 1, GL_FALSE, FULLSCREEN_PROJECTION);
    shader->setUniformInt(SHADER_TEX, 0);
    glUniform1f(program.radius, blur.radius);
    glBindVertexArray(shader->getUniformLocation(SHADER_SHADER_VAO));
    g_pHyprOpenGL->setViewport(0, 0, width, height);
    g_pHyprOpenGL->setActiveTexture(GL_TEXTURE0);

    for (int pass = 0; pass < blur.passes; pass++) {
        g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *tempId);
        sample->getTexture()->bind();
        glUniform2f(program.direction, 1.0f / static_cast<float>(width), 0.0f);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *sampleId);
        temp->getTexture()->bind();
        glUniform2f(program.direction, 0.0f, 1.0f / static_cast<float>(height));
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    g_pHyprRenderer->blend(true); // Hyprland's state at every element boundary
    g_pHyprOpenGL->bindFramebuffer(GL_FRAMEBUFFER, *callerId);
    glBindVertexArray(0);
    g_pHyprOpenGL->setViewport(0, 0, static_cast<int>(caller->m_size.x), static_cast<int>(caller->m_size.y));
}

void drawGlass(Render::CRenderContext& ctx, const SGlassDraw& draw, const SWindowGlass& window) {
    if (!canDraw(draw))
        return;
    const Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::ApplyGlassEffect);
    const auto                           shader = beginGlass(ctx, draw.target, draw.box);
    if (!shader)
        return;

    const auto& u         = g_state->shaders.glass().uniforms;
    const float shortSide = static_cast<float>(std::min(draw.box.w, draw.box.h));
    const float fraction  = bezelFraction(draw.style.edgeThickness, draw.style.edgeThicknessPx, monitorScaleOf(ctx), shortSide);
    setGlassUniforms(ctx, shader, u, draw);
    setRoundingPower(shader, u, window.roundingPower);
    glUniform1i(u.isLayer, 0);
    glUniform1i(u.contentOnly, 0);
    glUniform2f(u.noiseOriginPx, 0.0f, 0.0f);
    glUniform1i(u.shapeCount, 0);
    glUniform4f(u.windowRadii, window.radii[0], window.radii[1], window.radii[2], window.radii[3]);
    // the shader would divide by a bezel of no width
    glUniform1f(u.windowInvBezelPx, 1.0f / std::max(fraction * shortSide, 1e-4f));
    drawQuad(ctx, shader, draw.box);
}

void drawGlass(Render::CRenderContext& ctx, const SGlassDraw& draw, const SLayerGlass& layer) {
    if (!canDraw(draw) || layer.count <= 0)
        return;
    const Diagnostics::CScopedStageTimer stageTimer(ctx, Diagnostics::EStage::ApplyGlassEffect);
    const auto                           shader = beginGlass(ctx, draw.target, draw.box);
    if (!shader)
        return;

    const auto& u = g_state->shaders.glass().uniforms;
    bindLayerTexture(u, draw.box, layer.layer);
    setGlassUniforms(ctx, shader, u, draw);
    setRoundingPower(shader, u, 2.0f);
    glUniform1i(u.isLayer, 1);
    glUniform1i(u.contentOnly, 0);
    setVec2(u.noiseOriginPx, layer.noiseOrigin);
    glUniform1i(u.shapeCount, layer.count);
    glUniform4fv(u.shapeRects, layer.count, layer.rects[0].data());
    glUniform4fv(u.shapeRadii, layer.count, layer.radii[0].data());
    glUniform1fv(u.shapeStrength, layer.count, layer.strength.data());
    glUniform1f(u.shapeBezelPx, std::max(draw.style.edgeThicknessPx, 0.0f) * monitorScaleOf(ctx));
    glUniform1f(u.shapeBezelFrac, draw.style.edgeThickness);
    drawQuad(ctx, shader, draw.box);
}

void drawLayerContent(Render::CRenderContext& ctx, const SP<Render::IFramebuffer>& target, const CBox& box, const SLayerTexture& layer) {
    if (damagedPart(ctx, box).empty())
        return;
    const auto shader = beginGlass(ctx, target, box);
    if (!shader)
        return;
    const auto& u = g_state->shaders.glass().uniforms;
    bindLayerTexture(u, box, layer);
    glUniform1i(u.contentOnly, 1);
    drawQuad(ctx, shader, box);
}

} // namespace GlassRenderer
