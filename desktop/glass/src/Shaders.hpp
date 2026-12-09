#pragma once

#include <unordered_map>
#include <string>

inline const std::unordered_map<std::string, const char*> SHADERS = {
    {"liquidglass.frag", R"GLSL(
#version 300 es
precision highp float;

/*
 * Apple-style Liquid Glass Fragment Shader — Thick-glass refraction model
 *
 * The window is modeled as a thick convex glass slab:
 *   - Center: flat surface → clean frosted blur, no distortion
 *   - Edges: curved surface → refraction pulls in content from beyond
 *     the window boundary, creating natural color bleeding
 *
 * Rendering layers:
 * 1. Edge refraction via smooth outward direction (optionally along the edges,
 *    optionally rim-only) + exponential proximity
 * 2. Chromatic aberration (per-channel refraction scale)
 * 3. Edge raw-texture blend for vivid color pickup
 * 4. Subtle center dome lens magnification
 * 5. Frosted tint (brightness boost + desaturation)
 * 6. Configurable color tint overlay, then frosted grain
 * 7. Bevel (thin lit line at the edge)
 * 8. Fresnel edge glow (white or tinted by the background)
 * 9. Specular highlight (top)
 * 10. Inner shadow (bottom rim)
 */

uniform sampler2D tex;
uniform vec2 fullSize;
uniform vec2 invFullSize;      // = 1.0 / fullSize, hoisted out of the per-pixel divisions below
uniform vec4 uRadii;            // per-corner radius: top-left, top-right, bottom-right, bottom-left
uniform vec2 texUVOffset;      // box UV -> sample texture UV: the texture holds the box's part on screen, padded
uniform vec2 texUVScale;

uniform float refractionStrength;
uniform float noiseStrength;
uniform float chromaticAberration;
uniform float fresnelStrength;
uniform float specularStrength;
uniform float glassOpacity;
uniform float edgeThickness;
uniform float uInvBezelWidthPx; // = 1.0 / (edgeThickness * minDim), hoisted per-draw (minDim: the glass box's smaller side)
uniform vec3 tintColor;
uniform float tintAlpha;
uniform float lensDistortion;
uniform float uLensMaxPx;       // = lensDistortion * minDim * 0.006, hoisted per-draw
uniform float brightness;
uniform float contrast;
uniform float saturation;
uniform float vibrancy;
uniform float vibrancyDarkness;
uniform float adaptiveDim;
uniform float adaptiveBoost;
uniform float roundingPower;
uniform float invRoundingPower; // = 1.0 / roundingPower, hoisted per-draw
uniform float refractionFlow;
uniform float refractionMode;         // 0 bulge: pulled in along the edge | 1 concave: toward the centre, a magnifier rim
uniform float refractionFalloff;      // power on the edge curve (1 = as is; higher hugs the rim)
uniform float refractionCornerRadius; // the refraction's own corner radius (framebuffer px), < 0: the shape's
uniform vec4  screenUV;               // the monitor in box UV (xy min, zw max): samples never leave it
uniform float refractionSpread;
uniform float fresnelTint;
uniform float bevelStrength;
uniform float bevelSize;
uniform float monitorScale;
uniform vec3 fresnelColor;
uniform float fresnelColorAlpha;
uniform vec3 bevelColor;
uniform float bevelColorAlpha;
uniform float bevelTint;
uniform float bevelAngle;
uniform float bevelShadow;
uniform float specularAngle;

uniform sampler2D maskTex;
uniform int useMask;
uniform vec2 maskUVOffset;
uniform vec2 maskUVScale;
uniform float maskAlphaThreshold;
uniform float maskCoverage;    // alpha mask: glass fades in over this alpha range above the threshold (0 = hard mask)
uniform int maskMode;          // 0 = alpha threshold, 1 = protocol region
uniform int regionRectCount;   // 0..64
uniform vec4 regionRects[64];  // box-local pixels: xy = offset from box top-left, zw = size

// The glass shape: the outline, bezel, lens, refraction centre and lighting
// all follow this sub-rect of the drawn box. Smaller than the drawn box only
// for subsurface items (e.g. a capsule pill inside a wider hit-test area) and
// layers with a fixed shape. Box-local pixels, same space as regionRects.
// Windows and other layers pass offset (0,0) and size == fullSize.
uniform vec2 uGlassBoxOffsetPx;
uniform vec2 uGlassBoxSizePx;
// glassUV = uv * glassUVScale - glassUVOffset: 0..1 across the glass box.
// = fullSize / glassBoxSizePx and glassBoxOffsetPx / glassBoxSizePx, hoisted
// per-draw; exactly (1,1) and (0,0) when the glass box is the whole box, so
// glassUV == uv bit for bit for windows and layers.
uniform vec2 uGlassUVScale;
uniform vec2 uGlassUVOffset;

// Oblio's shapes: when shapeCount > 0 the glass is the union of these rounded boxes (box-local
// pixels: xy offset, zw size; radii per corner), sent by the shell for its layer. Inside them the
// layer gets glass whatever its alpha (a full-screen scrim or a faint fill gets none outside);
// each fragment takes its nearest shape as the glass box, so every island has its own bezel.
uniform int   shapeCount;
uniform vec4  shapeRects[16];
uniform vec4  shapeRadii[16];
uniform float shapeStrength[16]; // 0..1: how materialized each shape's glass is (lensing and presence ramp together)
uniform vec2  pointerPx;         // the pointer, box-local px (the compositor's cursor)
uniform float pointerGlow;       // how much the rim lights up around the pointer (0 = not at all)
uniform float shapeBezelPx;   // edge_thickness_px in framebuffer px; 0: shapeBezelFrac of each shape's short side
uniform float shapeBezelFrac;

// The glass box of this fragment: the uniforms above, or its nearest shape (pickShape())
vec4  radii;
float invBezelWidthPx;
float lensMaxPx;
vec2  glassBoxOffsetPx;
vec2  glassBoxSizePx;
vec2  glassUVScale;
vec2  glassUVOffset;
float strength = 1.0;

// Maps this fragment's own box UV into the sample texture's normalized space
// before toTexUV(). Identity (offset 0, scale 1) unless the sample
// texture covers a smaller area than this box — PROTOCOL_REGION layers only,
// where the background is only ever sampled/blurred inside the blur region's
// bounding box (see GlassRenderer::sampleBackground callers in GlassLayerSurface.cpp).
uniform vec2 sampleUVOffset;
uniform vec2 sampleUVScale;





in vec2 v_texcoord;
layout(location = 0) out vec4 fragColor;

// ============================================================================
// TEXTURE SAMPLING (window UV -> padded texture UV)
// ============================================================================

// Box UV -> sample-texture-local UV (undoes sampleUVOffset/uvScale's
// shrink before the padding remap below sees it).
vec2 toSampleBoxUV(vec2 wuv) {
    return (wuv - sampleUVOffset) / sampleUVScale;
}

vec2 toTexUV(vec2 wuv) {
    return wuv * texUVScale + texUVOffset;
}

vec4 sampleBlurred(vec2 wuv) {
    // off the monitor there's nothing sampled (black): stay on it
    wuv = clamp(wuv, screenUV.xy, screenUV.zw);
    vec2 tuv = toTexUV(toSampleBoxUV(wuv));
    return texture(tex, clamp(tuv, 0.001, 0.999));
}

// hash12 from "Hash without Sine" (Dave Hoskins), tuned for integer pixel coordinates
// Hyprland's contrast curve (gain.glsl): an S around the middle that keeps black and white
vec3 gain(vec3 src, float k) {
    vec3 x = clamp(src, 0.0, 1.0);
    vec3 t = step(0.5, x);
    vec3 y = mix(x, 1.0 - x, t);
    vec3 a = 0.5 * pow(2.0 * y, vec3(k));
    return mix(a, 1.0 - a, t);
}

float pixelHash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

// ============================================================================
// SDF
// ============================================================================

float lpNorm(vec2 v, float p, float invP) {
    // Exact identity: pow(x^2+y^2, 0.5) == length(v) when p == 2.0 (the
    // Hyprland default). Native sqrt is a single correctly-rounded hardware
    // op vs. two pow()s (exp2/log2-based) + a third pow() for the outer root.
    if (p == 2.0) return length(v);
    return pow(pow(abs(v.x), p) + pow(abs(v.y), p), invP);
}

// Quadrant lookup for the per-corner radius. p is measured from the box
// center (as getRoundedBoxSDF/getBevelSDF compute it below): negative y is
// the top half (v_texcoord grows downward — see the specular highlight's
// 1.0 - glassUV.y), negative x is the left half. cornerRadii is (top-left,
// top-right, bottom-right, bottom-left).
float pickCornerRadius(vec2 p, vec4 cornerRadii) {
    float top    = p.x < 0.0 ? cornerRadii.x : cornerRadii.y;
    float bottom = p.x < 0.0 ? cornerRadii.w : cornerRadii.z;
    return p.y < 0.0 ? top : bottom;
}

// posPx/boxSizePx: pixel-space position relative to (and size of) the box the
// SDF is measured against — the glass box (see glassBoxOffsetPx/SizePx above),
// not necessarily the fragment's full drawn box.
float getRoundedBoxSDF(vec2 posPx, vec2 boxSizePx, vec4 cornerRadii) {
    vec2 p = posPx - boxSizePx * 0.5;
    vec2 halfSize = boxSizePx * 0.5;
    float r = pickCornerRadius(p, cornerRadii);
    float clampedR = min(r, min(halfSize.x, halfSize.y));
    vec2 q = abs(p) - halfSize + clampedR;
    return min(max(q.x, q.y), 0.0) + lpNorm(max(q, 0.0), roundingPower, invRoundingPower) - clampedR;
}

float getCornerSDF(vec2 uv) {
    vec2 boxLocalPx = uv * fullSize - glassBoxOffsetPx;
    return getRoundedBoxSDF(boxLocalPx, glassBoxSizePx, radii);
}

// Edge distance for the bevel, crease-free. Inside the window, getCornerSDF is
// max(q.x, q.y) - r: the distance to whichever edge is nearer. That has a crease
// along each corner's 45-degree diagonal, so the edge refraction (and anything
// else driven by edgeProximity) shows a straight seam in all four corners.
//
// Here the contour lines are rounded rectangles that match the window outline
// exactly at the edge (depth 0) and get rounder going inward: at depth d the box
// is inset by d and its corner radius is r + d. The radius only grows, so the
// top and side bevels always blend round the corner. Per pixel the depth is a
// closed-form quadratic in the corner zone:
//   |a + 2d| = r + d,  a = |p| - halfSize + r   =>   7d^2 + (4(ax+ay) - 2r) d + |a|^2 - r^2 = 0
// and the plain straight-edge distance elsewhere. Past depth (h - r) / 2, with h
// the smaller half-size, the radius would outgrow the inset box: from there the
// contours are stadiums, i.e. the plain distance to the box rounded by h (so a
// capsule gets its exact distance everywhere).
float getBevelSDF(vec2 uv) {
    vec2  H = glassBoxSizePx * 0.5;
    float h = min(H.x, H.y);
    vec2  signedP = uv * fullSize - glassBoxOffsetPx - H;
    float r = min(pickCornerRadius(signedP, radii), h);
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

// ============================================================================
// REFRACTION DIRECTION
// Pixel-space direction toward the glass box center — perfectly smooth everywhere,
// no SDF gradient needed (optional edge-following blend below). On straight edges the perpendicular pixel distance
// dominates, giving approximately edge-normal direction. At corners it
// naturally follows the diagonal.
// ============================================================================

vec2 refractionDir(vec2 glassUV) {
    vec2 toCenterPx = (vec2(0.5) - glassUV) * glassBoxSizePx;
    float len = length(toCenterPx);
    return len > 0.1 ? toCenterPx / len : vec2(0.0);
}

// Smooth edge-following field: points into the glass box, hugging each edge's normal
// away from the corners and blending crease-free through the diagonals.
vec2 edgeDir(vec2 posPx) {   // posPx: from the glass box center
    vec2 halfSize = max(glassBoxSizePx * 0.5, vec2(0.5)); // a sub-pixel glass box rounds to 0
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


// ============================================================================
// MAIN — Thick-glass refraction model
// ============================================================================

void pickShape(vec2 uv) {
    vec2  p = uv * fullSize;
    float best = 1e9;
    int   k = 0;
    for (int i = 0; i < 16; i++) {
        if (i >= shapeCount) break;
        float d = getRoundedBoxSDF(p - shapeRects[i].xy, shapeRects[i].zw, shapeRadii[i]);
        if (d < best) { best = d; k = i; }
    }
    glassBoxOffsetPx = shapeRects[k].xy;
    glassBoxSizePx   = max(shapeRects[k].zw, vec2(1.0));
    radii            = shapeRadii[k];
    strength         = clamp(shapeStrength[k], 0.0, 1.0);
    glassUVScale     = fullSize / glassBoxSizePx;
    glassUVOffset    = glassBoxOffsetPx / glassBoxSizePx;
    float shortSide  = min(glassBoxSizePx.x, glassBoxSizePx.y);
    float bezel      = shapeBezelPx > 0.0 ? min(shapeBezelPx, 0.5 * shortSide) : shapeBezelFrac * shortSide;
    invBezelWidthPx  = 1.0 / max(bezel, 1e-4);
    lensMaxPx        = lensDistortion * shortSide * 0.006;
}

void main() {
    vec2 uv = v_texcoord;

    radii            = uRadii;
    invBezelWidthPx  = uInvBezelWidthPx;
    lensMaxPx        = uLensMaxPx;
    glassBoxOffsetPx = uGlassBoxOffsetPx;
    glassBoxSizePx   = uGlassBoxSizePx;
    glassUVScale     = uGlassUVScale;
    glassUVOffset    = uGlassUVOffset;
    if (shapeCount > 0) pickShape(uv);

    // Layers only: sample the temp FBO to get the rendered surface pixel.
    // Glass only covers visible content: layer pixels under the mask threshold get none.
    // For windows, hasMask is false and this block is skipped entirely.
    vec4 surfacePixel = vec4(0.0);
    float maskRamp = 1.0;
    bool hasMask = (useMask == 1);
    if (hasMask) {
        vec2 maskUV = uv * maskUVScale + maskUVOffset;
        surfacePixel = texture(maskTex, clamp(maskUV, 0.001, 0.999));

        if (maskMode == 1) {
            vec2 pixelPos = uv * fullSize;
            bool insideRegion = false;
            for (int i = 0; i < regionRectCount; i++) {
                vec4 r = regionRects[i];
                if (pixelPos.x >= r.x && pixelPos.y >= r.y &&
                    pixelPos.x <= r.x + r.z && pixelPos.y <= r.y + r.w) {
                    insideRegion = true;
                    break;
                }
            }
            if (!insideRegion) { fragColor = surfacePixel; return; } // premultiplied, output as-is
        } else if (shapeCount == 0) {
            // Below the threshold the content gets no glass but is still drawn
            // (shadows, faint fills), like outside a region.
            if (surfacePixel.a < maskAlphaThreshold) { fragColor = surfacePixel; return; } // premultiplied, output as-is
            // Antialiased edges get proportionally less glass, so rounded corners fade
            // out instead of ending on a hard, stepped edge. Not smoothstep(): it is undefined
            // when threshold + coverage rounds to threshold in float.
            if (maskCoverage > 0.0) {
                float t = clamp((surfacePixel.a - maskAlphaThreshold) / maskCoverage, 0.0, 1.0);
                maskRamp = t * t * (3.0 - 2.0 * t);
            }
        }
    }

    float cornerSdf    = getCornerSDF(uv);
    float cornerAlpha  = 1.0 - smoothstep(-1.5, 0.5, cornerSdf);

    if (hasMask) {
        // Layers and subsurface items: the glass box (glassBoxOffsetPx/SizePx) can be
        // smaller than the drawn box/region — e.g. a capsule glass shape inside a
        // rectangular blur region, or a layer's fixed shape. Outside it, fall back to the
        // plain surface pixel instead of dropping it (a hard discard here would
        // silently delete client content, like an icon, that simply isn't under
        // the glass). cornerAlpha fades smoothly across the boundary (the same
        // curve already used for glassA below), so this is an antialiased
        // "glass * coverage, surface over" blend, not a hard cutover — the
        // actual blend happens in the hasMask composite at the bottom of main().
        if (cornerAlpha < 0.001) {
            fragColor = surfacePixel;
            return;
        }
    } else {
        // Windows: no surface pixel to fall back to outside the glass shape.
        if (cornerSdf > 0.0) discard;
        if (cornerAlpha < 0.001) discard;
    }

    // Position within the glass box: everything shaped by the glass (bezel, lens,
    // refraction centre, lighting) follows it, not the drawn box.
    vec2 glassUV = uv * glassUVScale - glassUVOffset;
    float minDim = min(glassBoxSizePx.x, glassBoxSizePx.y);
    float bezelWidthPx = 1.0 / invBezelWidthPx; // the glass box's own bezel (a shape's, with shapes)

    // ========================================
    // EDGE PROXIMITY + DIRECTION
    // edgeProximity: 1.0 at boundary, exponential decay inward
    // inwardDir: pixel-space direction toward center (smooth everywhere)
    // Clamped to 1.0: cornerSdf can be positive here (a layer or item glass box
    // can be smaller than fullSize, so fragments just outside it still reach
    // this code with cornerAlpha > 0.001), and exp() of a positive value would
    // otherwise overshoot every effect that scales off edgeProximity.
    // ========================================
    // crease-free bevel distance, so the edge has no seam along the corner diagonals;
    // it assumes circular corners, so a superellipse outline keeps the exact SDF
    float bevelSdf = roundingPower == 2.0 ? getBevelSDF(uv) : cornerSdf;
    float edgeProximity = min(exp(bevelSdf * invBezelWidthPx), 1.0);
    vec2 inwardDir = refractionDir(glassUV);
    vec2 posPx = (glassUV - 0.5) * glassBoxSizePx; // pixel-space position for the edge-flow direction below

    // ========================================
    // EDGE REFRACTION
    // Offset sampling UV inward (toward center) at edges — like looking
    // through the curved thick edge of a glass slab. This compresses
    // and distorts what's already behind the window, without reaching
    // beyond the window boundary.
    // ========================================
    // the bend follows the shape: perpendicular to its nearest edge (a long bar bends straight in
    // along its sides, radially only at its round ends), as far as the bezel reaches, and never more
    // than half its short side inward (nor past the sampled margin outward)
    float shortHalf = 0.5 * min(glassBoxSizePx.x, glassBoxSizePx.y);
    // how roomy the shape is for its rim: 1 from four rims across on. A smaller one (a selection
    // band, a thin bar) bends less, and its bend follows a fully rounded outline: the diagonals
    // from its corners would crease otherwise (an X across a small box). Larger shapes: unchanged
    float rimPx = shapeBezelPx > 0.0 ? shapeBezelPx : bezelWidthPx;
    float roomy = smoothstep(0.0, 1.0, shortHalf / (2.0 * rimPx));
    float rounded = smoothstep(0.0, 1.0, shortHalf / (3.5 * rimPx));
    float refractionPx = min(refractionStrength * bezelWidthPx,
                             refractionMode > 0.5 ? 60.0 * monitorScale : shortHalf) * strength * mix(0.2, 1.0, roomy);
    // the refraction's own field: its own corner radius when set; its normal from corners 1.5x
    // rounder, so the bend turns smoothly around them
    vec4  refrRadii = refractionCornerRadius >= 0.0 ? vec4(min(refractionCornerRadius, shortHalf)) : radii;
    vec2  refrLocal = uv * fullSize - glassBoxOffsetPx;
    float refrSdf   = bevelSdf;
    if (refractionCornerRadius >= 0.0)
        refrSdf = getRoundedBoxSDF(refrLocal, glassBoxSizePx, refrRadii);
    vec4 softRadii = min(mix(vec4(shortHalf), refrRadii * 1.5, rounded), vec4(shortHalf));
    vec2 refrGrad  = vec2(getRoundedBoxSDF(refrLocal + vec2(1.0, 0.0), glassBoxSizePx, softRadii) - getRoundedBoxSDF(refrLocal - vec2(1.0, 0.0), glassBoxSizePx, softRadii),
                          getRoundedBoxSDF(refrLocal + vec2(0.0, 1.0), glassBoxSizePx, softRadii) - getRoundedBoxSDF(refrLocal - vec2(0.0, 1.0), glassBoxSizePx, softRadii));
    vec2 refrOutward = length(refrGrad) > 1e-4 ? normalize(refrGrad) : vec2(0.0);
    float lensFalloff = pow(min(exp(refrSdf * invBezelWidthPx), 1.0), max(refractionFalloff, 0.05));
    if (refractionSpread < 0.999) {
        // rim-only lens: window the exponential tail so the centre stays flat
        float depth = -refrSdf;
        float tailWindow = 1.0 - smoothstep(1.5 * bezelWidthPx, 3.0 * bezelWidthPx, depth);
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

    // ========================================
    // CHROMATIC ABERRATION — per-channel refraction scale
    // Blue refracts more than red → natural spectral fringing at edges.
    // ========================================
    float chromaSpread = chromaticAberration * 0.35;
    vec2 offsetR = baseOffset * (1.0 - chromaSpread);
    vec2 offsetG = baseOffset;
    vec2 offsetB = baseOffset * (1.0 + chromaSpread);

    // ========================================
    // CENTER DOME LENS (subtle magnification in the flat interior)
    // Fades near edges so it doesn't interfere with edge refraction.
    // ========================================
    vec2 domeUV = vec2(0.0);
    if (lensDistortion > 0.001) {
        vec2 c = (glassUV - 0.5) * 2.0;
        vec2 dGrad = vec2(
            -4.0 * c.x * (1.0 - c.y * c.y),
            -4.0 * c.y * (1.0 - c.x * c.x)
        );
        float lensFade = 1.0 - edgeProximity;
        domeUV = dGrad * lensMaxPx * lensFade * invFullSize;
    }

    // ========================================
    // BACKGROUND SAMPLING (frosted blur only)
    // Nearby color influence comes naturally from the Gaussian blur
    // kernel crossing the window boundary — no explicit raw sampling.
    // ========================================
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


    // ========================================
    // FROSTED TINT (per-theme tone mapping)
    // ========================================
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

    // ========================================
    // COLOR TINT OVERLAY
    // ========================================
    color = mix(color, tintColor, tintAlpha);


    // grain-free copy for the rim tints, so the grain does not speckle their hue
    vec3 tintSource = color;

    // ========================================
    // FROSTED GRAIN
    // Hashed on box-local pixels so the grain moves with the glass and keeps
    // its size on any window; after the tint so the tint does not fade it.
    // ========================================
    if (noiseStrength > 0.001)
        color += (pixelHash(floor(uv * fullSize)) - 0.5) * noiseStrength * 0.1;

    // ========================================
    // BEVEL — thin lit line hugging the edge, brightest on the side facing the light
    // ========================================
    // the pointer over this glass lights the rim around it
    float pointerNear = pointerGlow > 0.001
        ? pointerGlow * (1.0 - smoothstep(0.0, 140.0 * monitorScale, distance(uv * fullSize, pointerPx))) : 0.0;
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

    // ========================================
    // FRESNEL RIM GLOW (edge zone)
    // ========================================
    if (fresnelStrength > 0.001) {
        float fresnel = edgeProximity * edgeProximity * fresnelStrength * 0.15;
        vec3 fresnelLight = vec3(1.0);
        if (fresnelColorAlpha > 0.001) fresnelLight = mix(vec3(1.0), fresnelColor, fresnelColorAlpha);   // chosen colour, then the tint below
        if (fresnelTint > 0.001) {
            // rim light in the background's own hue, at full brightness so the gain matches white
            float maxC = max(max(tintSource.r, tintSource.g), tintSource.b);
            fresnelLight = mix(fresnelLight, maxC > 0.001 ? tintSource / maxC : vec3(1.0), fresnelTint);
        }
        color += fresnelLight * fresnel;
    }

    // ========================================
    // SPECULAR — subtle top highlight (edge zone)
    // ========================================
    if (specularStrength > 0.001) {
        float specT = max(1.0 - glassUV.y, 0.0);
        if (abs(specularAngle) > 0.001) {
            // rotate the highlight gradient toward the light: at angle 0, lightDir gives
            // (0,-1) and dot(glassUV-0.5, L) = 0.5-glassUV.y, so 0.5+dot(...) reduces to 1-glassUV.y exactly
            vec2 L = lightDir(specularAngle);
            specT = clamp(0.5 + dot(glassUV - 0.5, L), 0.0, 1.0);
        }
        float topBias = pow(specT, 2.0);
        float spec = topBias * edgeProximity * edgeProximity * specularStrength * 0.08;
        color += vec3(1.0, 0.99, 0.97) * spec;
    }

    // ========================================
    // INNER SHADOW (bottom rim)
    // ========================================
    {
        // max(): item fragments just above the glass box have glassUV.y < 0, where pow() is undefined
        float bottomBias = pow(max(glassUV.y, 0.0), 2.0);
        float shadow = bottomBias * edgeProximity * edgeProximity * 0.06;
        color *= 1.0 - shadow;
    }


    // float framebuffers (FP16 under wide-gamut cm) store unbounded values and
    // the glass re-samples its own output: unclamped color diverges over frames
    color = clamp(color, 0.0, 1.0);
    float glassA = clamp(glassOpacity * cornerAlpha * maskRamp * strength, 0.0, 1.0);

    if (hasMask) {
        // Layers only: composite the rendered surface over the glass effect
        // in a single pass. surfacePixel is premultiplied alpha from Hyprland's
        // surface rendering, so we unpremultiply before the 'over' blend.
        float surfA = surfacePixel.a;
        vec3 surfRGB = surfA > 0.001 ? surfacePixel.rgb / surfA : vec3(0.0);

        float compA = surfA + glassA * (1.0 - surfA);
        vec3 compRGB = compA > 0.001
            ? (surfRGB * surfA + color * glassA * (1.0 - surfA)) / compA
            : vec3(0.0);

        // Hyprland's compositor expects premultiplied alpha (blend GL_ONE, GL_ONE_MINUS_SRC_ALPHA).
        fragColor = vec4(compRGB * compA, compA);
    } else {
        // Windows: output the glass effect alone, surface is rendered separately by Hyprland.
        // Premultiplied: without this, a fading window's glass keeps full RGB contribution
        // because the GL_ONE source factor adds raw color regardless of alpha.
        fragColor = vec4(color * glassA, glassA);
    }
}
)GLSL"},

    {"gaussianblur.frag", R"GLSL(
#version 300 es
precision highp float;

uniform sampler2D tex;
uniform vec2 direction; // (1.0/width, 0.0) for horizontal, (0.0, 1.0/height) for vertical
uniform float blurRadius; // kernel radius in pixels

in vec2 v_texcoord;
layout(location = 0) out vec4 fragColor;

void main() {
    // Compute sigma from radius (covers ~3 sigma)
    float sigma = max(blurRadius / 3.0, 0.001);
    float invSigma2 = -0.5 / (sigma * sigma);

    int samples = min(int(ceil(blurRadius)), 32);

    // Center tap, clamped: an out-of-range texel from a float framebuffer would otherwise dominate the kernel
    float w0 = 1.0;
    vec4 result = clamp(texture(tex, v_texcoord), 0.0, 1.0) * w0;
    float totalWeight = w0;

    // Linear sampling: pair adjacent taps (i, i+1) into a single bilinear fetch.
    // The interpolated offset between two texels yields their weighted average
    // in one texture() call, halving the total tap count.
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
)GLSL"},
};
