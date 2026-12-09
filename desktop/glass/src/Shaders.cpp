#include "Shaders.hpp"
#include "BlurPlan.hpp"
#include "GlassRenderer.hpp"
#include "Notify.hpp"
#include "SampleMap.hpp"
#include "ShaderSource.hpp"
#include "Shapes.hpp"

#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include <hyprland/src/render/OpenGL.hpp>

namespace {

// A complete fragment shader: the version line, and the constants its C++ side decides.
std::string fragmentSource(std::string_view body) {
    return std::format("#version 300 es\nprecision highp float;\n"
                       "#define MAX_SHAPES {}\n#define BLUR_TAP_CAP {}\n#define POINTER_REACH_PX {:.1f}\n#define BEZEL_MAX_FRACTION {:.2f}\n{}",
                       MAX_SHAPES, GlassRenderer::BLUR_TAP_CAP, GlassRenderer::POINTER_REACH_PX, GlassRenderer::BEZEL_MAX_FRACTION, body);
}

bool compile(const SP<CShader>& shader, std::string_view body) {
    return shader->createProgram(Render::GL::g_pHyprOpenGL->m_shaders->TEXVERTSRC, fragmentSource(body), true);
}

void locateUniforms(GLuint program, SGlassUniforms& uniforms) {
    static constexpr std::array NAMES = {
        std::pair{"texUVOffset", &SGlassUniforms::texUVOffset},
        std::pair{"texUVScale", &SGlassUniforms::texUVScale},
        std::pair{"screenUV", &SGlassUniforms::screenUV},
        std::pair{"invFullSize", &SGlassUniforms::invFullSize},
        std::pair{"monitorScale", &SGlassUniforms::monitorScale},
        std::pair{"isLayer", &SGlassUniforms::isLayer},
        std::pair{"contentOnly", &SGlassUniforms::contentOnly},
        std::pair{"layerTex", &SGlassUniforms::layerTex},
        std::pair{"layerUVOffset", &SGlassUniforms::layerUVOffset},
        std::pair{"layerUVScale", &SGlassUniforms::layerUVScale},
        std::pair{"windowRadii", &SGlassUniforms::windowRadii},
        std::pair{"windowInvBezelPx", &SGlassUniforms::windowInvBezelPx},
        std::pair{"shapeCount", &SGlassUniforms::shapeCount},
        std::pair{"shapeRects[0]", &SGlassUniforms::shapeRects},
        std::pair{"shapeRadii[0]", &SGlassUniforms::shapeRadii},
        std::pair{"shapeStrength[0]", &SGlassUniforms::shapeStrength},
        std::pair{"shapeBezelPx", &SGlassUniforms::shapeBezelPx},
        std::pair{"shapeBezelFrac", &SGlassUniforms::shapeBezelFrac},
        std::pair{"invRoundingPower", &SGlassUniforms::invRoundingPower},
        std::pair{"refractionStrength", &SGlassUniforms::refractionStrength},
        std::pair{"refractionMode", &SGlassUniforms::refractionMode},
        std::pair{"refractionFalloff", &SGlassUniforms::refractionFalloff},
        std::pair{"refractionCornerRadius", &SGlassUniforms::refractionCornerRadius},
        std::pair{"refractionFlow", &SGlassUniforms::refractionFlow},
        std::pair{"refractionSpread", &SGlassUniforms::refractionSpread},
        std::pair{"chromaticAberration", &SGlassUniforms::chromaticAberration},
        std::pair{"lensDistortion", &SGlassUniforms::lensDistortion},
        std::pair{"noiseStrength", &SGlassUniforms::noiseStrength},
        std::pair{"noiseOriginPx", &SGlassUniforms::noiseOriginPx},
        std::pair{"glassOpacity", &SGlassUniforms::glassOpacity},
        std::pair{"saturation", &SGlassUniforms::saturation},
        std::pair{"vibrancyDarkness", &SGlassUniforms::vibrancyDarkness},
        std::pair{"adaptiveDim", &SGlassUniforms::adaptiveDim},
        std::pair{"adaptiveBoost", &SGlassUniforms::adaptiveBoost},
        std::pair{"tintColor", &SGlassUniforms::tintColor},
        std::pair{"tintAlpha", &SGlassUniforms::tintAlpha},
        std::pair{"fresnelStrength", &SGlassUniforms::fresnelStrength},
        std::pair{"fresnelTint", &SGlassUniforms::fresnelTint},
        std::pair{"fresnelColor", &SGlassUniforms::fresnelColor},
        std::pair{"fresnelColorAlpha", &SGlassUniforms::fresnelColorAlpha},
        std::pair{"specularStrength", &SGlassUniforms::specularStrength},
        std::pair{"specularAngle", &SGlassUniforms::specularAngle},
        std::pair{"bevelStrength", &SGlassUniforms::bevelStrength},
        std::pair{"bevelSize", &SGlassUniforms::bevelSize},
        std::pair{"bevelTint", &SGlassUniforms::bevelTint},
        std::pair{"bevelAngle", &SGlassUniforms::bevelAngle},
        std::pair{"bevelShadow", &SGlassUniforms::bevelShadow},
        std::pair{"bevelColor", &SGlassUniforms::bevelColor},
        std::pair{"bevelColorAlpha", &SGlassUniforms::bevelColorAlpha},
        std::pair{"pointerGlow", &SGlassUniforms::pointerGlow},
        std::pair{"pointerPx", &SGlassUniforms::pointerPx},
    };
    for (const auto& [name, member] : NAMES)
        uniforms.*member = glGetUniformLocation(program, name);
}

} // namespace

void CShaders::init() {
    if (m_state != EState::Pending)
        return;
    if (!compile(m_glass.shader, ShaderSource::GLASS) || !compile(m_blur.shader, ShaderSource::BLUR)) {
        m_state = EState::Failed;
        notify(ENotice::Error, "a shader does not compile: no glass until the plugin is loaded again");
        return;
    }
    locateUniforms(m_glass.shader->program(), m_glass.uniforms);
    m_blur.direction = glGetUniformLocation(m_blur.shader->program(), "direction");
    m_blur.radius    = glGetUniformLocation(m_blur.shader->program(), "blurRadius");
    m_state          = EState::Ready;
}

void CShaders::destroy() noexcept {
    m_glass.shader->destroy();
    m_blur.shader->destroy();
    m_state = EState::Pending;
}
