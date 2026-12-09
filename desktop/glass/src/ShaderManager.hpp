#pragma once


#include <GLES3/gl32.h>
#include <hyprland/src/render/Shader.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

struct SGlassUniforms {
    GLint refractionStrength = -1;
    GLint noiseStrength = -1;
    GLint chromaticAberration = -1;
    GLint fresnelStrength = -1;
    GLint specularStrength = -1;
    GLint glassOpacity = -1;
    GLint edgeThickness = -1;
    GLint invBezelWidthPx = -1;
    GLint texUVOffset = -1;
    GLint texUVScale = -1;
    GLint tintColor = -1;
    GLint tintAlpha = -1;
    GLint lensDistortion = -1;
    GLint lensMaxPx = -1;
    GLint saturation = -1;
    GLint vibrancyDarkness = -1;
    GLint adaptiveDim = -1;
    GLint adaptiveBoost = -1;
    GLint refractionFlow = -1;
    GLint refractionMode = -1;
    GLint refractionFalloff = -1;
    GLint refractionCornerRadius = -1;
    GLint refractionSpread = -1;
    GLint fresnelTint = -1;
    GLint bevelStrength = -1;
    GLint bevelSize = -1;
    GLint monitorScale = -1;
    GLint fresnelColor = -1;
    GLint fresnelColorAlpha = -1;
    GLint bevelColor = -1;
    GLint bevelColorAlpha = -1;
    GLint bevelTint = -1;
    GLint bevelAngle = -1;
    GLint bevelShadow = -1;
    GLint specularAngle = -1;
    GLint invFullSize = -1;
    GLint invRoundingPower = -1;
    GLint radii = -1; // per-corner radius: top-left, top-right, bottom-right, bottom-left

    // Layers only: temp FBO surface mask for content-aware glass
    GLint maskTex = -1;
    GLint useMask = -1;
    GLint maskUVOffset = -1;
    GLint maskUVScale = -1;
    GLint maskAlphaThreshold = -1;
    GLint maskCoverage = -1;
    GLint maskMode = -1;
    GLint regionRectCount = -1;
    GLint regionRects = -1;
    GLint shapeCount = -1;
    GLint shapeRects = -1;
    GLint shapeRadii = -1;
    GLint shapeStrength = -1;
    GLint pointerPx = -1;
    GLint screenUV = -1;
    GLint pointerGlow = -1;
    GLint shapeBezelPx = -1;
    GLint shapeBezelFrac = -1;
    GLint sampleUVOffset = -1;
    GLint sampleUVScale = -1;

    // The glass shape's sub-rect of the drawn box (smaller only for subsurface
    // items), in box-local pixels, and its UV mapping (see Shaders.hpp).
    GLint glassBoxOffsetPx = -1;
    GLint glassBoxSizePx = -1;
    GLint glassUVScale = -1;
    GLint glassUVOffset = -1;

};

struct SBlurUniforms {
    GLint direction = -1;
    GLint radius    = -1;
};

struct SGlassProgram {
    SP<CShader>    shader = makeShared<CShader>();
    SGlassUniforms uniforms;
};

class CShaderManager {
  public:
    [[nodiscard]] bool isInitialized() const noexcept { return m_initialized; }
    // The glass program or the blur program failed to compile. Not retried before the
    // plugin is reloaded: every attempt would stall the frame and notify again.
    [[nodiscard]] bool compileFailed() const noexcept { return m_compileFailed; }

    void initializeIfNeeded();
    void destroy() noexcept;

    // Only call once isInitialized().
    [[nodiscard]] SGlassProgram& glassProgram() { return m_glass; }

    SP<CShader>    blurShader = makeShared<CShader>();
    SBlurUniforms  blurUniforms;

  private:
    bool m_initialized = false;
    bool m_compileFailed = false;

    SGlassProgram m_glass;

    [[nodiscard]] static std::optional<std::string_view> shaderSource(const char* fileName);
    [[nodiscard]] static bool compileGlassProgram(SGlassProgram& program);
    [[nodiscard]] bool compileBlurShader();
};
