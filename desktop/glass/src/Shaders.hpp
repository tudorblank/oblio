#pragma once

#include <cstdint>
#include <GLES3/gl32.h>
#include <hyprland/src/helpers/memory/Memory.hpp>
#include <hyprland/src/render/Shader.hpp>

// The uniforms Hyprland's CShader does not know, named as in ShaderSource.hpp.
struct SGlassUniforms {
    GLint texUVOffset = -1;
    GLint texUVScale = -1;
    GLint screenUV = -1;
    GLint invFullSize = -1;
    GLint monitorScale = -1;
    GLint isLayer = -1;
    GLint contentOnly = -1;
    GLint layerTex = -1;
    GLint layerUVOffset = -1;
    GLint layerUVScale = -1;
    GLint windowRadii = -1;
    GLint windowInvBezelPx = -1;
    GLint shapeCount = -1;
    GLint shapeRects = -1;
    GLint shapeRadii = -1;
    GLint shapeStrength = -1;
    GLint shapeBezelPx = -1;
    GLint shapeBezelFrac = -1;
    GLint invRoundingPower = -1;
    GLint refractionStrength = -1;
    GLint refractionMode = -1;
    GLint refractionFalloff = -1;
    GLint refractionCornerRadius = -1;
    GLint refractionFlow = -1;
    GLint refractionSpread = -1;
    GLint chromaticAberration = -1;
    GLint lensDistortion = -1;
    GLint noiseStrength = -1;
    GLint noiseOriginPx = -1;
    GLint glassOpacity = -1;
    GLint saturation = -1;
    GLint vibrancyDarkness = -1;
    GLint adaptiveDim = -1;
    GLint adaptiveBoost = -1;
    GLint tintColor = -1;
    GLint tintAlpha = -1;
    GLint fresnelStrength = -1;
    GLint fresnelTint = -1;
    GLint fresnelColor = -1;
    GLint fresnelColorAlpha = -1;
    GLint specularStrength = -1;
    GLint specularAngle = -1;
    GLint bevelStrength = -1;
    GLint bevelSize = -1;
    GLint bevelTint = -1;
    GLint bevelAngle = -1;
    GLint bevelShadow = -1;
    GLint bevelColor = -1;
    GLint bevelColorAlpha = -1;
    GLint pointerGlow = -1;
    GLint pointerPx = -1;
};

struct SGlassProgram {
    SP<CShader>    shader = makeShared<CShader>();
    SGlassUniforms uniforms;
};

struct SBlurProgram {
    SP<CShader> shader    = makeShared<CShader>();
    GLint       direction = -1;
    GLint       radius    = -1;
};

// The plugin's GL programs.
class CShaders {
  public:
    // Compiles them once; a failure is told once and never retried, or every frame would stall.
    void init();
    // Hyprland's GL context must be current.
    void destroy() noexcept;

    [[nodiscard]] bool ready() const noexcept { return m_state == EState::Ready; }
    [[nodiscard]] bool failed() const noexcept { return m_state == EState::Failed; }

    // Only once ready().
    [[nodiscard]] const SGlassProgram& glass() const noexcept { return m_glass; }
    [[nodiscard]] const SBlurProgram&  blur() const noexcept { return m_blur; }

  private:
    enum class EState : uint8_t {
        Pending,
        Ready,
        Failed,
    };

    EState        m_state = EState::Pending;
    SGlassProgram m_glass;
    SBlurProgram  m_blur;
};
