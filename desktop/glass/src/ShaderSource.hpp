#pragma once

#include <string_view>

// Fragment shaders, without their first lines: Shaders.cpp puts the version and the constants they
// share with the C++ side (MAX_SHAPES, BLUR_TAP_CAP, ...) in front.
namespace ShaderSource {

inline constexpr std::string_view GLASS = R"GLSL(
// A thick slab of glass: the blurred background, bent along the rim, toned, tinted and lit. It
// covers a window's box, or a layer's shapes with the layer itself drawn over them.

uniform sampler2D tex;     // the blurred background
uniform vec2 texUVOffset;  // box UV -> its UV: it holds the box's surroundings too
uniform vec2 texUVScale;
uniform vec4 screenUV;     // the monitor in box UV (xy min, zw max): samples never leave it
uniform vec2 fullSize;     // the drawn box, px
uniform vec2 invFullSize;
uniform float monitorScale;

uniform int  isLayer;      // 1: layerTex over the glass
uniform int  contentOnly;  // 1: only layerTex, the part of a layer's box with no glass
uniform sampler2D layerTex;
uniform vec2 layerUVOffset;
uniform vec2 layerUVScale;

// The glass: a window's whole box, or the union of shapes (px in the box: xy corner, zw size).
// Corner radii are top-left, top-right, bottom-right, bottom-left.
uniform vec4  windowRadii;
uniform float windowInvBezelPx;
uniform int   shapeCount;       // 0 for a window
uniform vec4  shapeRects[MAX_SHAPES];
uniform vec4  shapeRadii[MAX_SHAPES];
uniform float shapeStrength[MAX_SHAPES]; // 0..1: how materialized each is (bend and presence ramp together)
uniform float shapeBezelPx;     // the bezel's width; 0: shapeBezelFrac of a shape's short side
uniform float shapeBezelFrac;
uniform float roundingPower;    // of the corners: 2 is a circle's
uniform float invRoundingPower;

// The style (Style.hpp)
uniform float refractionStrength;
uniform float refractionMode;         // 0 bulge: pulled in along the edge | 1 concave: the rim shows what lies past it
uniform float refractionFalloff;      // power on the edge curve (1 = as is; higher hugs the rim)
uniform float refractionCornerRadius; // the bend's own corner radius, px; < 0: the shape's
uniform float refractionFlow;
uniform float refractionSpread;
uniform float chromaticAberration;
uniform float lensDistortion;
uniform float noiseStrength;
uniform vec2  noiseOriginPx;          // where the drawn box sits in the layer the noise is laid on
uniform float glassOpacity;
uniform float brightness;
uniform float contrast;
uniform float saturation;
uniform float vibrancy;
uniform float vibrancyDarkness;
uniform float adaptiveDim;
uniform float adaptiveBoost;
uniform vec3  tintColor;
uniform float tintAlpha;
uniform float fresnelStrength;
uniform float fresnelTint;
uniform vec3  fresnelColor;
uniform float fresnelColorAlpha;
uniform float specularStrength;
uniform float specularAngle;
uniform float bevelStrength;
uniform float bevelSize;
uniform float bevelTint;
uniform float bevelAngle;
uniform float bevelShadow;
uniform vec3  bevelColor;
uniform float bevelColorAlpha;
uniform float pointerGlow;            // how much the rim lights up around the pointer
uniform vec2  pointerPx;              // in the box

// How far inside and outside its outline the glass fades (Shapes.hpp GLASS_EDGE_PX holds the outside)
const float EDGE_INNER_PX = 1.5;
const float EDGE_OUTER_PX = 0.5;
const float CONCAVE_REACH_PX   = 60.0;  // logical: the sampled margin holds no more
const float SMALL_SHAPE_BEND   = 0.2;   // the bend left to a shape hardly wider than its rims
const float CHROMATIC_SPREAD   = 0.35;
const float LENS_REACH         = 0.006; // of the short side
const float NOISE_GAIN         = 0.1;
const float FRESNEL_GAIN       = 0.15;
const float SPECULAR_GAIN      = 0.08;
const float INNER_SHADOW_GAIN  = 0.06;
const float BEZEL_MIN_PX       = 1e-4;  // never divided by zero

// The glass of this pixel: the window's, or the nearest shape's (px in the box)
vec2  glassPos;
vec2  glassSize;
vec4  glassRadii;
float invBezelPx;
float strength = 1.0;

in vec2 v_texcoord;
layout(location = 0) out vec4 fragColor;

vec4 sampleBlurred(vec2 wuv) {
    wuv = clamp(wuv, screenUV.xy, screenUV.zw);
    vec2 tuv = wuv * texUVScale + texUVOffset;
    return texture(tex, clamp(tuv, 0.001, 0.999));
}

// Hyprland's contrast curve (gain.glsl): an S around the middle that keeps black and white
vec3 gain(vec3 src, float k) {
    vec3 x = clamp(src, 0.0, 1.0);
    vec3 t = step(0.5, x);
    vec3 y = mix(x, 1.0 - x, t);
    vec3 a = 0.5 * pow(2.0 * y, vec3(k));
    return mix(a, 1.0 - a, t);
}

// hash12 from "Hash without Sine" (Dave Hoskins), for whole pixels
float pixelHash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float lpNorm(vec2 v, float p, float invP) {
    if (p == 2.0) return length(v);
    return pow(pow(abs(v.x), p) + pow(abs(v.y), p), invP);
}

// The radius of the corner p (from the middle, y down) is nearest to.
float pickCornerRadius(vec2 p, vec4 cornerRadii) {
    float top    = p.x < 0.0 ? cornerRadii.x : cornerRadii.y;
    float bottom = p.x < 0.0 ? cornerRadii.w : cornerRadii.z;
    return p.y < 0.0 ? top : bottom;
}

// Signed distance to a rounded box, px; posPx from its corner.
float getRoundedBoxSDF(vec2 posPx, vec2 boxSizePx, vec4 cornerRadii) {
    vec2 p = posPx - boxSizePx * 0.5;
    vec2 halfSize = boxSizePx * 0.5;
    float r = pickCornerRadius(p, cornerRadii);
    float clampedR = min(r, min(halfSize.x, halfSize.y));
    vec2 q = abs(p) - halfSize + clampedR;
    return min(max(q.x, q.y), 0.0) + lpNorm(max(q, 0.0), roundingPower, invRoundingPower) - clampedR;
}

float getCornerSDF(vec2 uv) {
    return getRoundedBoxSDF(uv * fullSize - glassPos, glassSize, glassRadii);
}

// The distance to the edge for everything that fades inward. The plain one has a crease along each
// corner's diagonal, seen as a seam; here the contours are rounded boxes that match the outline at
// the edge and get rounder inward: at depth d the box is inset by d with a corner radius r + d,
//   |a + 2d| = r + d,  a = |p| - halfSize + r   =>   7d^2 + (4(ax+ay) - 2r) d + |a|^2 - r^2 = 0
// in a corner, the straight edge's distance elsewhere. Past depth (h - r) / 2, h the smaller half
// size, the radius outgrows the inset box: from there the distance to the box rounded by h.
float getBevelSDF(vec2 uv) {
    vec2  H = glassSize * 0.5;
    float h = min(H.x, H.y);
    vec2  signedP = uv * fullSize - glassPos - H;
    float r = min(pickCornerRadius(signedP, glassRadii), h);
    vec2  p = abs(signedP);
    vec2  a = p - H + r;
    float d = min(r - a.x, r - a.y);                      // straight-edge depth
    float B = 4.0 * (a.x + a.y) - 2.0 * r;
    float C = dot(a, a) - r * r;
    float disc = B * B - 28.0 * C;
    if (disc >= 0.0) {
        float dc = (-B + sqrt(disc)) / 14.0;
        if (a.x + 2.0 * dc >= 0.0 && a.y + 2.0 * dc >= 0.0)
            d = dc;                                        // in a corner zone: the rounded contour
    }
    vec2 s = p - H + h;
    return -max(d, h - length(max(s, 0.0)) - min(max(s.x, s.y), 0.0));
}

// Smooth edge-following field: points into the glass box, hugging each edge's normal
// away from the corners and blending crease-free through the diagonals.
vec2 edgeDir(vec2 posPx) {   // posPx: from the glass box center
    vec2 halfSize = max(glassSize * 0.5, vec2(0.5)); // a sub-pixel glass box rounds to 0
    vec2 n = abs(posPx) / halfSize;
    vec2 g = sign(posPx) * pow(n, vec2(7.0)) / halfSize;
    float len = length(g);
    return len > 0.0 ? -g / len : vec2(0.0);   // points INTO the box
}

// light direction for a clockwise angle in degrees, 0 = from the top (screen y grows downward)
vec2 lightDir(float angleDeg) {
    float a = radians(angleDeg);
    return vec2(sin(a), -cos(a));
}

// exact outward normal from the SDF gradient; only meaningful right at the edge
vec2 sdfOutwardNormal(vec2 uv) {
    vec2 h = vec2(1.0) / fullSize;
    vec2 grad = vec2(
        getCornerSDF(uv + vec2(h.x, 0.0)) - getCornerSDF(uv - vec2(h.x, 0.0)),
        getCornerSDF(uv + vec2(0.0, h.y)) - getCornerSDF(uv - vec2(0.0, h.y))
    );
    float len = length(grad);
    return len > 0.0 ? grad / len : vec2(0.0, -1.0);
}

float bezelOf(float shortSide) {
    return shapeBezelPx > 0.0 ? min(shapeBezelPx, BEZEL_MAX_FRACTION * shortSide) : shapeBezelFrac * shortSide;
}

void pickGlass(vec2 uv) {
    if (shapeCount == 0) {
        glassPos   = vec2(0.0);
        glassSize  = fullSize;
        glassRadii = windowRadii;
        invBezelPx = windowInvBezelPx;
        return;
    }
    vec2  p = uv * fullSize;
    float best = 1e9;
    int   k = 0;
    for (int i = 0; i < MAX_SHAPES; i++) {
        if (i >= shapeCount) break;
        float d = getRoundedBoxSDF(p - shapeRects[i].xy, shapeRects[i].zw, shapeRadii[i]);
        if (d < best) { best = d; k = i; }
    }
    glassPos   = shapeRects[k].xy;
    glassSize  = max(shapeRects[k].zw, vec2(1.0));
    glassRadii = shapeRadii[k];
    strength   = clamp(shapeStrength[k], 0.0, 1.0);
    invBezelPx = 1.0 / max(bezelOf(min(glassSize.x, glassSize.y)), BEZEL_MIN_PX);
}

void main() {
    vec2 uv = v_texcoord;

    vec4 layerPixel = vec4(0.0); // premultiplied
    if (isLayer == 1 || contentOnly == 1) {
        layerPixel = texture(layerTex, clamp(uv * layerUVScale + layerUVOffset, 0.001, 0.999));
        if (contentOnly == 1) {
            fragColor = layerPixel;
            return;
        }
    }
    pickGlass(uv);

    float cornerSdf   = getCornerSDF(uv);
    float cornerAlpha = 1.0 - smoothstep(-EDGE_INNER_PX, EDGE_OUTER_PX, cornerSdf);
    if (isLayer == 1) {
        if (cornerAlpha < 0.001) {
            fragColor = layerPixel;
            return;
        }
    } else if (cornerSdf > 0.0 || cornerAlpha < 0.001)
        discard;

    vec2  glassUV   = uv * (fullSize / glassSize) - glassPos / glassSize; // 0..1 across the glass
    vec2  posPx     = (glassUV - 0.5) * glassSize;
    float bezelPx   = 1.0 / invBezelPx;
    float shortHalf = 0.5 * min(glassSize.x, glassSize.y);

    // 1 at the edge, fading inward; a layer's pixels just past the edge would go over 1. A
    // superellipse has no closed-form inner distance: it keeps its outline's
    float bevelSdf      = roundingPower == 2.0 ? getBevelSDF(uv) : cornerSdf;
    float edgeProximity = min(exp(bevelSdf * invBezelPx), 1.0);

    // --- Refraction
    // the bend follows the shape: perpendicular to its nearest edge (a long bar bends straight in
    // along its sides, radially only at its round ends), as far as the bezel reaches, and never more
    // than half its short side inward (nor past the sampled margin outward)
    // how roomy the shape is for its rim: 1 from four rims across on. A smaller one (a selection
    // band, a thin bar) bends less, and its bend follows a fully rounded outline: the diagonals
    // from its corners would crease otherwise (an X across a small box). Larger shapes: unchanged
    float rimPx = shapeCount > 0 && shapeBezelPx > 0.0 ? shapeBezelPx : bezelPx;
    float roomy = smoothstep(0.0, 1.0, shortHalf / (2.0 * rimPx));
    float rounded = smoothstep(0.0, 1.0, shortHalf / (3.5 * rimPx));
    float refractionPx = min(refractionStrength * bezelPx,
                             refractionMode > 0.5 ? CONCAVE_REACH_PX * monitorScale : shortHalf) * strength * mix(SMALL_SHAPE_BEND, 1.0, roomy);
    // the refraction's own field: its own corner radius when set; its normal from corners 1.5x
    // rounder, so the bend turns smoothly around them
    vec4  refrRadii = refractionCornerRadius >= 0.0 ? vec4(min(refractionCornerRadius, shortHalf)) : glassRadii;
    vec2  refrLocal = uv * fullSize - glassPos;
    float refrSdf   = bevelSdf;
    if (refractionCornerRadius >= 0.0)
        refrSdf = getRoundedBoxSDF(refrLocal, glassSize, refrRadii);
    vec4 softRadii = min(mix(vec4(shortHalf), refrRadii * 1.5, rounded), vec4(shortHalf));
    vec2 refrGrad  = vec2(getRoundedBoxSDF(refrLocal + vec2(1.0, 0.0), glassSize, softRadii) - getRoundedBoxSDF(refrLocal - vec2(1.0, 0.0), glassSize, softRadii),
                          getRoundedBoxSDF(refrLocal + vec2(0.0, 1.0), glassSize, softRadii) - getRoundedBoxSDF(refrLocal - vec2(0.0, 1.0), glassSize, softRadii));
    vec2 refrOutward = length(refrGrad) > 1e-4 ? normalize(refrGrad) : vec2(0.0);
    float lensFalloff = pow(min(exp(refrSdf * invBezelPx), 1.0), max(refractionFalloff, 0.05));
    if (refractionSpread < 0.999) {
        // rim-only lens: window the exponential tail so the centre stays flat
        float depth = -refrSdf;
        float tailWindow = 1.0 - smoothstep(1.5 * bezelPx, 3.0 * bezelPx, depth);
        lensFalloff = mix(lensFalloff * tailWindow, lensFalloff, refractionSpread);
    }
    // the bend from opposite edges meets along the shape's middle line, where its direction flips:
    // it fades out before there, or a thin shape (a pill, a bar) shows a hard crease down its middle
    lensFalloff *= 1.0 - smoothstep(0.35 * shortHalf, shortHalf, -refrSdf);
    float refractionMag = lensFalloff * refractionPx;
    vec2 dir = -refrOutward;
    // (a traced outline already pulls along each edge's own normal)
    if (refractionFlow > 0.001) {
        // pull along the edges instead of toward the centre
        vec2 mixedDir = mix(dir, edgeDir(posPx), refractionFlow);
        float mixedLen = length(mixedDir);
        dir = mixedLen > 0.0001 ? mixedDir / mixedLen : dir;
    }
    vec2 baseOffset = dir * refractionMag * invFullSize;
    // concave: a hollow lens, the rim shows what lies just past the edge
    if (refractionMode > 0.5)
        baseOffset = refrOutward * sin(lensFalloff * 1.5707963) * refractionPx * invFullSize;

    // blue bends more than red: a fringe along the edge
    float chromaSpread = chromaticAberration * CHROMATIC_SPREAD;
    vec2 offsetR = baseOffset * (1.0 - chromaSpread);
    vec2 offsetG = baseOffset;
    vec2 offsetB = baseOffset * (1.0 + chromaSpread);

    // --- Dome lens: the flat middle magnified a little
    vec2 domeUV = vec2(0.0);
    if (lensDistortion > 0.001) {
        vec2 c = (glassUV - 0.5) * 2.0;
        vec2 dGrad = vec2(
            -4.0 * c.x * (1.0 - c.y * c.y),
            -4.0 * c.y * (1.0 - c.x * c.x)
        );
        float lensFade = 1.0 - edgeProximity;
        domeUV = dGrad * (lensDistortion * (2.0 * shortHalf) * LENS_REACH) * lensFade * invFullSize;
    }

    // --- Background
    vec3 color;
    vec2 uvR = uv + offsetR + domeUV;
    vec2 uvG = uv + offsetG + domeUV;
    vec2 uvB = uv + offsetB + domeUV;

    if (chromaticAberration > 0.001 && edgeProximity > 0.01) {
        color.r = sampleBlurred(uvR).r;
        color.g = sampleBlurred(uvG).g;
        color.b = sampleBlurred(uvB).b;
    } else {
        color = sampleBlurred(uvG).rgb;
    }

    // --- Tone
    float blurredLum = dot(color, vec3(0.2126, 0.7152, 0.0722));

    // Frosted desaturation
    color = mix(vec3(blurredLum), color, saturation);

    // Contrast: Hyprland's blur curve (gain), so its blur and this one agree
    color = gain(color, contrast);

    // Tight smoothstep range maps the blur-compressed luminance (~0.3-0.7)
    // to the full [0,1] adaptive range, creating visible per-region differentiation
    float lumCurve = smoothstep(0.25, 0.55, blurredLum);

    // Dim: multiplicative — effective at darkening bright areas
    color *= brightness * (1.0 - adaptiveDim * lumCurve);

    // Boost: additive lift — multiplicative can't brighten near-black content
    color += vec3(adaptiveBoost * (1.0 - lumCurve) * 0.5);
    // a screen can't show brighter than white (Hyprland's blur clips here too)
    color = clamp(color, 0.0, 1.0);

    // Vibrancy (selective saturation boost scaled by existing saturation)
    float currentLum = dot(color, vec3(0.2126, 0.7152, 0.0722));
    float sat = max(color.r, max(color.g, color.b)) - min(color.r, min(color.g, color.b));
    float darkFactor = 1.0 - vibrancyDarkness * (1.0 - blurredLum);
    color = mix(vec3(currentLum), color, 1.0 + vibrancy * sat * darkFactor);

    // --- Tint
    color = mix(color, tintColor, tintAlpha);

    // grain-free copy for the rim tints, so the grain does not speckle their hue
    vec3 tintSource = color;

    // --- Grain, on the layer's or window's own pixels: it moves with the glass
    if (noiseStrength > 0.001)
        color += (pixelHash(floor(uv * fullSize) + noiseOriginPx) - 0.5) * noiseStrength * NOISE_GAIN;

    // --- Bevel: a thin line along the edge, brightest facing the light
    // the pointer over this glass lights the rim around it
    float pointerNear = pointerGlow > 0.001
        ? pointerGlow * (1.0 - smoothstep(0.0, POINTER_REACH_PX * monitorScale, distance(uv * fullSize, pointerPx))) : 0.0;
    if (bevelStrength > 0.001 || pointerNear > 0.001) {
        float sizePx = max(bevelSize * monitorScale, 1.0);   // logical px, uniform across monitor scales
        float core = 0.25 * sizePx;
        float tail = sizePx;
        float ring = (1.0 - smoothstep(-core, 0.0, cornerSdf)) * smoothstep(-tail, -core, cornerSdf);

        // lit side faces the light, the far side fades out and can be shadowed
        float facing = clamp(dot(sdfOutwardNormal(uv), lightDir(bevelAngle)) * 0.5 + 0.5, 0.0, 1.0);

        vec3 bevelLight = vec3(1.0);
        if (bevelColorAlpha > 0.001) bevelLight = mix(vec3(1.0), bevelColor, bevelColorAlpha);   // a dark colour gives a dark line
        if (bevelTint > 0.001) {
            float maxC = max(max(tintSource.r, tintSource.g), tintSource.b);
            bevelLight = mix(bevelLight, maxC > 0.001 ? tintSource / maxC : vec3(1.0), bevelTint);
        }

        // the fresnel tint below reads the bevelled colour, so bevel the copy too
        float bevelLit = clamp(ring * (facing * bevelStrength + pointerNear), 0.0, 1.0);
        float bevelDark = bevelShadow > 0.001 ? ring * (1.0 - facing) * bevelShadow : 0.0;
        color = mix(mix(color, bevelLight, bevelLit), vec3(0.0), bevelDark);
        tintSource = mix(mix(tintSource, bevelLight, bevelLit), vec3(0.0), bevelDark);
    }

    // --- Rim glow
    if (fresnelStrength > 0.001) {
        float fresnel = edgeProximity * edgeProximity * fresnelStrength * FRESNEL_GAIN;
        vec3 fresnelLight = vec3(1.0);
        if (fresnelColorAlpha > 0.001) fresnelLight = mix(vec3(1.0), fresnelColor, fresnelColorAlpha);   // chosen colour, then the tint below
        if (fresnelTint > 0.001) {
            // rim light in the background's own hue, at full brightness so the gain matches white
            float maxC = max(max(tintSource.r, tintSource.g), tintSource.b);
            fresnelLight = mix(fresnelLight, maxC > 0.001 ? tintSource / maxC : vec3(1.0), fresnelTint);
        }
        color += fresnelLight * fresnel;
    }

    // --- Highlight at the top
    if (specularStrength > 0.001) {
        float specT = max(1.0 - glassUV.y, 0.0);
        if (abs(specularAngle) > 0.001) {
            // the highlight turned toward the light; at angle 0 this is 1 - glassUV.y too
            vec2 L = lightDir(specularAngle);
            specT = clamp(0.5 + dot(glassUV - 0.5, L), 0.0, 1.0);
        }
        float topBias = pow(specT, 2.0);
        float spec = topBias * edgeProximity * edgeProximity * specularStrength * SPECULAR_GAIN;
        color += vec3(1.0, 0.99, 0.97) * spec;
    }

    // --- Shadow at the bottom
    {
        // glassUV.y < 0 just above the glass, where pow() is undefined
        float bottomBias = pow(max(glassUV.y, 0.0), 2.0);
        float shadow = bottomBias * edgeProximity * edgeProximity * INNER_SHADOW_GAIN;
        color *= 1.0 - shadow;
    }

    // float framebuffers (FP16 under wide-gamut cm) store unbounded values and
    // the glass re-samples its own output: unclamped color diverges over frames
    color = clamp(color, 0.0, 1.0);
    float glassA = clamp(glassOpacity * cornerAlpha * strength, 0.0, 1.0);

    if (isLayer == 1) {
        float surfA   = layerPixel.a;
        vec3  surfRGB = surfA > 0.001 ? layerPixel.rgb / surfA : vec3(0.0);
        float compA   = surfA + glassA * (1.0 - surfA);
        vec3  compRGB = compA > 0.001
            ? (surfRGB * surfA + color * glassA * (1.0 - surfA)) / compA
            : vec3(0.0);
        fragColor = vec4(compRGB * compA, compA);
    } else {
        fragColor = vec4(color * glassA, glassA);
    }
}
)GLSL";

inline constexpr std::string_view BLUR = R"GLSL(

uniform sampler2D tex;
uniform vec2 direction; // (1.0/width, 0.0) for horizontal, (0.0, 1.0/height) for vertical
uniform float blurRadius; // kernel radius in pixels

in vec2 v_texcoord;
layout(location = 0) out vec4 fragColor;

void main() {
    // the radius covers 3 sigma
    float sigma = max(blurRadius / 3.0, 0.001);
    float invSigma2 = -0.5 / (sigma * sigma);

    int samples = min(int(ceil(blurRadius)), BLUR_TAP_CAP);

    // Center tap, clamped: an out-of-range texel from a float framebuffer would otherwise dominate the kernel
    float w0 = 1.0;
    vec4 result = clamp(texture(tex, v_texcoord), 0.0, 1.0) * w0;
    float totalWeight = w0;

    // two neighbouring texels a fetch: bilinear filtering averages them by their weights
    for (int i = 1; i <= samples; i += 2) {
        float x1 = float(i);
        float x2 = float(i + 1);
        float w1 = exp(x1 * x1 * invSigma2);
        float w2 = (i + 1 <= samples) ? exp(x2 * x2 * invSigma2) : 0.0;
        float wSum = w1 + w2;
        if (wSum < 0.0001) continue;

        // Offset biased toward the heavier weight
        float offset = (x1 * w1 + x2 * w2) / wSum;

        result += clamp(texture(tex, v_texcoord + direction * offset), 0.0, 1.0) * wSum;
        result += clamp(texture(tex, v_texcoord - direction * offset), 0.0, 1.0) * wSum;
        totalWeight += 2.0 * wSum;
    }

    fragColor = result / totalWeight;
}
)GLSL";

} // namespace ShaderSource
