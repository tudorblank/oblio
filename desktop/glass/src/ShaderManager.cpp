#include "ShaderManager.hpp"
#include "Globals.hpp"
#include "Shaders.hpp"

#include <GLES3/gl32.h>
#include <hyprland/src/helpers/Color.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/OpenGL.hpp>

// A missing source fails the program like a compile error does; its caller reports it.
std::optional<std::string_view> CShaderManager::shaderSource(const char* fileName) {
    const auto it = SHADERS.find(fileName);
    if (it == SHADERS.end())
        return std::nullopt;
    return it->second;
}

bool CShaderManager::compileGlassProgram(SGlassProgram& glass) {
    const auto source = shaderSource("liquidglass.frag");
    if (!source || !glass.shader->createProgram(g_pHyprOpenGL->m_shaders->TEXVERTSRC, std::string(*source), true))
        return false;

    const auto program       = glass.shader->program();
    auto&      glassUniforms = glass.uniforms;

    glassUniforms.refractionStrength  = glGetUniformLocation(program, "refractionStrength");
    glassUniforms.noiseStrength       = glGetUniformLocation(program, "noiseStrength");
    glassUniforms.chromaticAberration = glGetUniformLocation(program, "chromaticAberration");
    glassUniforms.fresnelStrength     = glGetUniformLocation(program, "fresnelStrength");
    glassUniforms.specularStrength    = glGetUniformLocation(program, "specularStrength");
    glassUniforms.glassOpacity        = glGetUniformLocation(program, "glassOpacity");
    glassUniforms.edgeThickness       = glGetUniformLocation(program, "edgeThickness");
    glassUniforms.invBezelWidthPx     = glGetUniformLocation(program, "uInvBezelWidthPx");
    glassUniforms.texUVOffset         = glGetUniformLocation(program, "texUVOffset");
    glassUniforms.texUVScale          = glGetUniformLocation(program, "texUVScale");
    glassUniforms.tintColor           = glGetUniformLocation(program, "tintColor");
    glassUniforms.tintAlpha           = glGetUniformLocation(program, "tintAlpha");
    glassUniforms.lensDistortion      = glGetUniformLocation(program, "lensDistortion");
    glassUniforms.lensMaxPx           = glGetUniformLocation(program, "uLensMaxPx");
    glassUniforms.saturation          = glGetUniformLocation(program, "saturation");
    glassUniforms.vibrancyDarkness    = glGetUniformLocation(program, "vibrancyDarkness");
    glassUniforms.adaptiveDim         = glGetUniformLocation(program, "adaptiveDim");
    glassUniforms.adaptiveBoost       = glGetUniformLocation(program, "adaptiveBoost");
    glassUniforms.refractionFlow      = glGetUniformLocation(program, "refractionFlow");
    glassUniforms.refractionMode      = glGetUniformLocation(program, "refractionMode");
    glassUniforms.refractionFalloff   = glGetUniformLocation(program, "refractionFalloff");
    glassUniforms.refractionCornerRadius = glGetUniformLocation(program, "refractionCornerRadius");
    glassUniforms.refractionSpread    = glGetUniformLocation(program, "refractionSpread");
    glassUniforms.fresnelTint         = glGetUniformLocation(program, "fresnelTint");
    glassUniforms.bevelStrength       = glGetUniformLocation(program, "bevelStrength");
    glassUniforms.bevelSize           = glGetUniformLocation(program, "bevelSize");
    glassUniforms.monitorScale        = glGetUniformLocation(program, "monitorScale");
    glassUniforms.fresnelColor        = glGetUniformLocation(program, "fresnelColor");
    glassUniforms.fresnelColorAlpha   = glGetUniformLocation(program, "fresnelColorAlpha");
    glassUniforms.bevelColor          = glGetUniformLocation(program, "bevelColor");
    glassUniforms.bevelColorAlpha     = glGetUniformLocation(program, "bevelColorAlpha");
    glassUniforms.bevelTint           = glGetUniformLocation(program, "bevelTint");
    glassUniforms.bevelAngle          = glGetUniformLocation(program, "bevelAngle");
    glassUniforms.bevelShadow         = glGetUniformLocation(program, "bevelShadow");
    glassUniforms.specularAngle       = glGetUniformLocation(program, "specularAngle");
    glassUniforms.invFullSize         = glGetUniformLocation(program, "invFullSize");
    glassUniforms.invRoundingPower    = glGetUniformLocation(program, "invRoundingPower");
    glassUniforms.radii               = glGetUniformLocation(program, "uRadii");
    glassUniforms.maskTex             = glGetUniformLocation(program, "maskTex");
    glassUniforms.useMask             = glGetUniformLocation(program, "useMask");
    glassUniforms.maskUVOffset        = glGetUniformLocation(program, "maskUVOffset");
    glassUniforms.maskUVScale         = glGetUniformLocation(program, "maskUVScale");
    glassUniforms.maskAlphaThreshold  = glGetUniformLocation(program, "maskAlphaThreshold");
    glassUniforms.maskCoverage        = glGetUniformLocation(program, "maskCoverage");
    glassUniforms.maskMode            = glGetUniformLocation(program, "maskMode");
    glassUniforms.regionRectCount     = glGetUniformLocation(program, "regionRectCount");
    glassUniforms.regionRects         = glGetUniformLocation(program, "regionRects[0]");
    if (glassUniforms.regionRects == -1)
        glassUniforms.regionRects = glGetUniformLocation(program, "regionRects");
    glassUniforms.sampleUVOffset      = glGetUniformLocation(program, "sampleUVOffset");
    glassUniforms.sampleUVScale       = glGetUniformLocation(program, "sampleUVScale");
    glassUniforms.glassBoxOffsetPx    = glGetUniformLocation(program, "uGlassBoxOffsetPx");
    glassUniforms.glassBoxSizePx      = glGetUniformLocation(program, "uGlassBoxSizePx");
    glassUniforms.glassUVScale        = glGetUniformLocation(program, "uGlassUVScale");
    glassUniforms.glassUVOffset       = glGetUniformLocation(program, "uGlassUVOffset");
    glassUniforms.shapeCount          = glGetUniformLocation(program, "shapeCount");
    glassUniforms.shapeRects          = glGetUniformLocation(program, "shapeRects[0]");
    glassUniforms.shapeRadii          = glGetUniformLocation(program, "shapeRadii[0]");
    glassUniforms.shapeStrength       = glGetUniformLocation(program, "shapeStrength[0]");
    glassUniforms.pointerPx           = glGetUniformLocation(program, "pointerPx");
    glassUniforms.screenUV            = glGetUniformLocation(program, "screenUV");
    glassUniforms.pointerGlow         = glGetUniformLocation(program, "pointerGlow");
    glassUniforms.shapeBezelPx        = glGetUniformLocation(program, "shapeBezelPx");
    glassUniforms.shapeBezelFrac      = glGetUniformLocation(program, "shapeBezelFrac");

    return true;
}

bool CShaderManager::compileBlurShader() {
    const auto source = shaderSource("gaussianblur.frag");
    if (!source || !blurShader->createProgram(
            g_pHyprOpenGL->m_shaders->TEXVERTSRC,
            std::string(*source),
            true
        )) {
        HyprlandAPI::addNotification(PHANDLE,
            std::format("[{}] Failed to compile blur shader, glass is off until the plugin is reloaded", PLUGIN_NAME),
            CHyprColor{1.0, 0.2, 0.2, 1.0}, 5000);
        return false;
    }

    const auto program = blurShader->program();

    blurUniforms.direction = glGetUniformLocation(program, "direction");
    blurUniforms.radius    = glGetUniformLocation(program, "blurRadius");

    return true;
}

void CShaderManager::initializeIfNeeded() {
    if (m_initialized || m_compileFailed)
        return;

    if (!compileGlassProgram(m_glass)) {
        HyprlandAPI::addNotification(PHANDLE,
            std::format("[{}] Failed to compile glass shader, glass is off until the plugin is reloaded", PLUGIN_NAME),
            CHyprColor{1.0, 0.2, 0.2, 1.0}, 5000);
        m_compileFailed = true;
        return;
    }

    m_initialized   = compileBlurShader();
    m_compileFailed = !m_initialized;
}

void CShaderManager::destroy() noexcept {
    m_glass.shader->destroy();
    m_glass.uniforms = {};
    blurShader->destroy();
    m_initialized   = false;
    m_compileFailed = false;
}
