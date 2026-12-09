# GLASS: Oblio's glass engine (research, 2026-11-26)

Research notes (in the repo since 2026-12-03). The plugin as it is now: section 11e
(slimmed in AUDIT.md Phase 4; 11c/11d are history). Goal: a glass material for Oblio's Styles (the
"Glass" option that is greyed out today) that looks better than anything on Linux: real
refraction at the edges, a quiet frosted centre, light that moves on the rim, colour that bends
apart only a little and only when it should, and glass that "materializes" instead of fading.

Contents
1. What the target looks like (Apple's rules)
2. The optics, as maths we can put in a shader
3. What exists, and what each one teaches
4. Comparison
5. Where the engine can live (architecture options) and the recommendation
6. The shader we should write (pipeline + GLSL sketch)
7. Making it dynamic
8. How it plugs into Styles
9. Performance plan
10. Risks and open questions
11. Plan, step by step
12. Sources

---------------------------------------------------------------------------------------------------

## 1. The target: Apple's Liquid Glass rules (WWDC25 "Meet Liquid Glass", session 219)

Apple gives no numbers (no blur radius, IOR or opacity); everything below is behaviour.

Optics
- **Lensing, not scattering.** "Where as previous materials scattered light, this new set of
  materials dynamically bends, shapes, and concentrates light in real time." The look is defined
  by lensing: the centre stays clear-ish, the shape is read from how its edges bend what's behind.
- **Highlights follow geometry and move.** Light sources "shine on the material producing highlights
  that respond to geometry"; on interactions "these lights move in space, causing light to travel
  around the material, defining its silhouette."
- **Size changes the material.** Bigger glass: "deeper, richer shadows, more pronounced lensing and
  refraction effects, and a softer scattering of light."
- **Illuminates from within on interaction.** "Starting right under your fingertips, the glow spreads
  throughout the element and onto any Liquid Glass elements nearby."
- **Tint is coloured glass,** mapped to the brightness of what's under it, not a flat overlay.

Adaptivity (the "Regular" variant)
- Each layer "continuously adapts based on what's behind it"; shadows get stronger over text, weaker
  over light flat backgrounds.
- Small elements (bars) can flip light/dark with the background; **big ones (menus, sidebars) do not
  flip** ("transitions like these would be distracting"); glyphs on top flip with the glass.
- Colourful content nearby "subtly spill[s] onto its surface", into the shadow too.
- An unfocused window's glass "visually recedes".

Variants
- **Regular**: adaptive, works anywhere. **Clear**: permanently more transparent, not adaptive,
  needs a **dimming layer** behind its content; only over media, with bold content on top. Never mix.

Shape, layering, motion
- Concentric with the rounded corners around it; rounded floating forms.
- Glass is for the navigation layer floating over content. **Never glass on glass**: things on top of
  glass use fills/vibrancy, not another glass.
- **Materialize, don't fade**: "objects materialize in and out by gradually modulating the light
  bending and lensing". This is the single most important motion rule for us.
- Morphing between states; gel-like flexibility that follows the interaction; resting state is quiet,
  comes alive on touch.

Accessibility
- Reduced transparency = frostier; increased contrast = black/white with a contrasting border;
  reduced motion = less intense, no elastic motion. (We get these almost for free from Styles.)

What that means for Oblio
- The **edge** carries the look (refraction band + rim light); the **centre** is calm frosted blur.
- Motion: lensing ramps in/out; light moves on interaction (pointer, open/close); aberration only
  when something moves.
- Menus/settings are "big": adapt tone, don't flip. Bar/dock pills are "small".

---------------------------------------------------------------------------------------------------

## 2. The optics as maths

### 2.1 Model (kube.io's simplification; everyone serious uses a variant of it)
- One refraction event at the top surface, Snell: n1 sin θ1 = n2 sin θ2, air n1 = 1, glass **n2 = 1.5**.
- Rays come straight down (orthographic), glass lies flat on the background, no gap.
- So each pixel's sample offset depends only on **distance from the edge** (and the edge normal for
  direction): compute it along one radius and reuse it everywhere.

### 2.2 Shape: signed distance field (SDF)
Rounded box, per-corner radius, optional superellipse corner (hyprglass/myglass):

    q = abs(p) - half + r
    sd = min(max(q.x, q.y), 0) + lpNorm(max(q, 0), power) - r     // power 2 = circle, ~4 = squircle

- `sd < 0` inside, in **pixels** (do everything in pixels, not UV: KWin Glass and Better Blur DX do
  UV offsets and get skewed refraction on non-square shapes).
- **Normal** = normalized gradient of the SDF. Kyant's trick: take the gradient of an SDF with a
  **1.5x larger corner radius** → smoother bend direction around corners. hyprglass's `getBevelSDF`
  (closed-form contour lines, no creases) is the fancy alternative for power 2.
- Square corners need `squareBoxNormal` (0xdilo) or diagonal seams appear.

### 2.3 Height profile across the bezel (t = depth / bezelWidth, 0 at rim, 1 inside)
- Convex circle: `h = sqrt(1 - (1-t)^2)`: harsh transition into the flat centre.
- **Convex squircle (Apple's look)**: `h = (1 - (1-t)^4)^(1/4)`: soft transition, smooth when stretched,
  bezel looks optically thinner than it is. Slope: `h' = (1-t)^3 * (1-(1-t)^4)^(-3/4)`.
- Concave `1 - convex`, Lip `mix(convex, concave, smootherstep(t))` (Apple's switch). Concave pushes
  rays outside the shape (needs sampling beyond the edge).
- Kyant/Android: `circleMap(x) = 1 - sqrt(1 - x^2)` on the band only; early out (no refraction)
  deeper than the band: cheap and right.

### 2.4 Refraction offset (the shlok-shinde fork's Snell version, the most physical one found)

    slope  = squircleSlope(t) * thickness / bezel
    θi     = atan(slope)
    θr     = asin(sin(θi) / ior)
    h      = squircleHeight(t) * thickness
    shift  = h * tan(θi - θr)                 // px, applied along the inward normal

- `thickness = strength * bezel * materialize` → materialize (0..1) ramps the lensing exactly like
  Apple's "modulating the light bending".
- hyprglass "lens edge": `refract(vec2(0,-1), n, 1/ior)`, run = surface * ray.x/-ray.y,
  **soft cap with tanh** (`cap * tanh(gain*run/cap)`) so extreme settings never tear.
- Cheaper non-physical ones (fine for comparison): KWin/BBDX `pow(clamp(1+d/E),n)`, hyprglass
  `exp(sd/bezel)`, 0xdilo `1-sqrt(1-x^2)`.

### 2.5 Chromatic aberration (dispersion)
- Physical: refract R, G, B with slightly different IOR (`ior ± k*aberration`, k ≈ 0.02-0.12).
- Kyant does 7 spectral bands weighted into RGB and scales by `x*y/(hw*hh)`: fringes flip by quadrant,
  none on the axes. Beautiful but 7 fetches.
- Rule from every good source: **small (≤ ~0.01 UV), only in the refraction band, and best gated on
  motion/press.** Always-on fringing is the #1 "fake" tell.

### 2.6 Light: rim, specular, fresnel, inner shadow
- **Rim line**: a 1-2 px band at `sd ≈ 0`, lit by `dot(outwardNormal, L)`; L from an angle, or
  **from the pointer** (KWin Glass fork, BBDX+). Fades with `exp(sd / width)`.
- **macOS 26 "Tahoe" rim colour** (shlok-shinde fork): `rimC = 1.45*luma(src) + 0.05 + 3*(src - luma)`:
  the rim takes the colour of what's behind it, boosted. This is what makes it read as glass, not
  a white border (Kyant: "a plain border looks like plastic").
- **Specular**: `pow(max(dot(n, L), 0), k)` along the rim, additive, alpha 0.2-0.5, k 6-28.
  hyprglass: top-biased `pow(1-y, 2) * edge^2 * 0.08` (cheap, looks like overhead light).
- **Fresnel/edge sheen**: `edge^2 * strength * 0.15` (hyprglass), white toward backdrop hue.
- **Inner shadow** at the bottom: `pow(y, 2) * edge^2 * 0.06` gives volume.
- Hyprland's own glassFinish: `emboss = dot(normal, LIGHT)`, `color *= 1 + emboss*roughness*0.12`.

### 2.7 Tone, tint, adaptivity
- Saturation boost after blur (blur greys things): 1.1-1.5x (Kyant 1.5, rdev 140%, BBDX 150%).
- **Adaptive tone by backdrop luminance** (hyprglass): dark theme dims bright backdrops
  (`adaptiveDim * smoothstep(.25,.55,lum)`), light theme lifts dark ones; fork: pull toward a ceiling
  0.30 (dark) / floor 0.74 (light). This is Apple's "Regular" adaptivity in two lines.
- **Tint as absorption** (Hyprland acrylic): `T = exp(-tint.a * thickness)`,
  `color = color*T + tint.rgb*(1-T)`: thicker rim absorbs more → edges get the tint, centre stays clear.
- Clarity (acrylic): `mix(blurred, sharp, clarity * fresnelish)`: lets some sharp detail through.
- Grain/dither: tiny hash noise kills banding in dark blurs (hyprglass `hash12 * 0.1 * strength`).

### 2.8 Blur
- Dual Kawase (KWin, Hyprland): 4-tap down / 8-tap up, 1-4 levels, offsets table
  `{1,2,10},{2,3,20},{2,5,50},{3,8,150}` (minOffset, maxOffset, expand). Cheap, the standard.
- Separable Gaussian on a half-res copy, ping-pong, paired bilinear taps (hyprglass/myglass).
- Blur **before** lensing; pad the sample by the blur radius (+ max refraction) so edges never clamp.

---------------------------------------------------------------------------------------------------

## 3. What exists, and what each teaches

### KWin "Glass" (4v3ngR/kwin-effects-glass, GPL-3; forks AndyKaslana, Nael-Nathanael)
- Fork of Plasma's blur → dual Kawase + upsample with saturation compensation, then a final pass:
  extra 8-tap blur inside, refraction on the blurred texture, tint, rim, outline, oklab saturation.
- Two refraction paths: basic (SDF gradient normal, `0.4*concave*strength`, RGB fringing ±0.3) and
  "physically based" (`refract()` with ior = 1 + strength, bevel intensity, **body refraction**,
  corner weighting).
- Rim/glow: per-quadrant specular colours, point lights on the rim, glow from backdrop (oklab).
- AndyKaslana fork: squircle corners, **cursor-following rim light**, widget border light, fixes for
  scaled/animated windows.
- Takeaways: body refraction + corner weighting are nice; per-quadrant specular is a good "lit from
  top-left" cheat. Avoid: UV-space offsets (skew), huge option surface, code in flux.

### KDE Better Blur DX (xarblu, GPL-2+) and DX+ (slynobody, GPL-3)
- Dual Kawase (5-tap down, 8-tap up), noise 256x256 dither, colour matrix (sat/contrast/brightness).
- Refraction as a separate pass: **Bulge** (SDF-normal offset) and **Concave** (pull toward centre with
  `sin(pow(edge,n)*π/2)`); per-channel scale for fringing; mirror repeat mode at the borders.
  32 texture fetches per fragment.
- DX+ = same refraction + **border highlight** `exp(-inside*3/band)` with **mouse proximity boost**;
  shipped look: weak blur, concave refraction strength 7, edge 80 px, normal pow 9, fringing 12,
  highlight colour (216,203,209) 4 px.
- Takeaways: concave mode is a different, also-pretty look (magnifier rim); the mouse-boosted
  highlight is the cheapest "alive" trick. Avoid: UV skew, fetch-heavy resample.

### Hyprland 0.57 native blur variants (hyprwm PR #15661, merged 2026-08-22; live here: variant = 0)
- `decoration:blur:variant`: kawase, frost, ripple, drops, water, fluid_jar, prism, heat_shimmer,
  **acrylic** ("similar to liquid glass"), aurora, haze.
- **Global only**: no per-window/per-layer variant (rules only turn blur on/off).
- Acrylic shader is good reference: superellipse SDF, bulb band with smootherstep, inward refraction
  capped by available travel, per-channel aberration, **clarity** (sharp vs blurred mix, needs an
  unblurred copy), **Beer-Lambert tint**, rim highlight + shadow attenuated by luma. Author's own
  words: "the defaults are a bit meh".
- Takeaway: confirms the recipe and gives us safe-travel clamping + absorption tint; can't be our
  engine (global, one look).

### hyprglass (hyprnux, BSD-3; branch hyprland-0.57 pinned to 0.57.2): the most complete
- Windows: a **window decoration** at the bottom layer that queues its own render-pass element
  (draws before the window, samples `currentFB` with a padded blit, blurs, runs the glass shader,
  premultiplied output).
- **Layers**: hooks `renderLayer` (pre element samples + redirects the layer into a temp FBO,
  original renders, post element composites glass **masked by the layer's own alpha**) and
  `CRenderPass::add` for popups/subsurfaces. Mask modes: ext-background-effect region, alpha
  threshold, contour field. Per-namespace config (`hg.layer("quickshell:bar", {...})`).
- **Background cache**: resample only on move/resize, scene change, workspace animation; live
  resample capped at 30 fps; half-res sample for strong blur; idle desktop ≈ no extra GPU.
- Shader: superellipse SDF, crease-free bevel SDF, exp edge falloff, refraction toward centre (+ flow
  along edges), RGB spread, **centre dome lens**, adaptive tone, vibrancy, tint, grain, bevel,
  fresnel, specular, inner shadow, focus light, frost; optional lens edge with `refract()` + tanh cap.
- Presets incl. "pomme" (its Apple look): blur 1.0, refraction 2.0, flow 1.0, no aberration,
  fresnel 0.1, specular 0.4, bevel 0.5, edge 0.024.
- **shlok-shinde "nothing-liquid" fork**: squircle bezel + exact Snell (the maths in 2.4), body lens,
  Tahoe rim colour, **press glow** (touch light spreading), shape-from-alpha **coverage field**
  (each pill/card gets its own bezel from a blurred alpha mask), genie warp.
- Takeaways: this is the architecture to copy (decoration + renderLayer hook + alpha mask + cache),
  and the fork's optics are the best maths found. Caveat: hooks into Hyprland internals break on
  updates (it degrades: layer glass off + notification).

### Other Hyprland plugins
- **0xdilo/hyprland-liquid-glass** (MIT): cleanest code; refraction along the **SDF normal** through a
  circular profile, dispersion along the normal; layers = whole rectangle (no alpha mask); no cache;
  `#define private public` hack.
- **Sidharth7082/myglass** (BSD-3, 0.56.2): hyprglass-like (temp-FBO alpha mask for layers,
  premultiplied, cache, presets); refraction toward centre (slab approximation).
- **eq-desktop/hyprliquidglass-plugin** (MIT): weakest (radial UV refraction, diagonal-only blur,
  "fresnel" is not fresnel, no layers, old API). Don't use.

### Web / Android
- **kube.io** (SVG): the clearest explanation of the physics (profiles, Snell, displacement maps);
  demo values: specular opacity 0.2-0.5, specular angle -60°, refraction 0.7-1.0.
- **Kyant AndroidLiquidGlass (AGSL, Apache-2)**: band-only refraction with early out, 1.5x gradient
  radius, 7-band dispersion, `pow(|dot(grad, L)|, falloff)` highlight (both sides, or one with step),
  recipes (bar: blur 8dp, lens 24/24; dialog: sat 1.5, blur 16, lens 24/48). Tint < 35-50%.
- **Sorrell** (SkSL): squircle n=4, 3-IOR dispersion `ior ± 0.02*d`, rim `pow(edge, 2.5)*0.4`.
- **rdev/liquid-glass-react**: elasticity (pill stretches toward the pointer ≤ ~5%), highlight angle
  follows the pointer, overLight mode (darker + stronger shadow over bright backdrops).
- **html-in-canvas**: pointer dome, noise "liquidity", ripple; fun, not a material.

---------------------------------------------------------------------------------------------------

## 4. Comparison

| | Where it runs | Backdrop it sees | Layers (our bar/dock/menus) | Refraction | Per-surface params | Cost control | Fragility |
|---|---|---|---|---|---|---|---|
| KWin Glass / BBDX | KWin effect | everything | n/a (KDE) | SDF normal, UV skew | per type | none special | rebuild per KWin |
| Hyprland acrylic | Hyprland core | everything | blur on/off by rule | good, capped | **global only** | none | none (core) |
| hyprglass (+fork) | Hyprland plugin | everything (padded) | **yes, alpha-masked, per namespace** | best (fork: Snell squircle) | presets per window/layer | **cache, half-res** | hooks internals |
| 0xdilo | Hyprland plugin | everything | rectangle only | SDF normal (good) | global | none | hooks + private hack |
| Quickshell shader (idea) | our shell | **only what the shell draws** | yes | anything | yes | ours | none |

---------------------------------------------------------------------------------------------------

## 5. Where Oblio's engine can live

### A. Oblio's own Hyprland plugin ("oblio-glass")  ← recommended
- Compositor-side, like hyprglass: sees real windows behind the bar/menus, the only way to get true
  glass over apps.
- Headers are installed here (`/usr/include/hyprland`, `hyprland.pc`); no hyprpm needed: we build it
  as an `[oblio]` package against the exact `hyprland` version (CI already builds packages; pin
  `depends=('hyprland=0.57.2')` style and rebuild on every Hyprland bump, like KWin effects do).
- Architecture to copy (hyprglass, BSD-3 → compatible with our GPL-3): window decoration at the bottom
  layer for app windows; `renderLayer` pre/post hook with a temp FBO + alpha mask for layers;
  popup/subsurface via `CRenderPass::add`; background cache; padded half-res sample.
- **Better than hyprglass for us: the shell knows its exact shapes.** Instead of deriving a mask from
  alpha, the shell sends the plugin each glass shape (rect, per-corner radius, corner power, style)
  per layer namespace. Exact SDF, perfect bezels per island/pill/card, zero guessing. Alpha mask
  stays as a fallback for anything else (and for app windows: their rounded rect is known to Hyprland).
- Config/IPC fits what we have: Styles already writes named Hyprland rules + live `Hyprland.dispatch`.
  The plugin registers Lua functions (`hl.plugin.oblio_glass.style(...)`, `.shapes(ns, {...})`), the
  shell calls them live and settings.lua replays them on reload.
- Cost: C++ code tied to Hyprland internals; breaks on Hyprland updates until rebuilt/adjusted. We own
  the distro and the repo, so this is manageable (and it's exactly what CachyOS users do with hyprpm).

### B. Use hyprglass as-is (or its fork) with Oblio presets
- Fastest to a good result; same compositor-side quality; BSD-3.
- But: third-party moving target, huge option surface, its own config model (presets/tags) parallel to
  Styles, hooks it maintains not us. Good as a **reference and a benchmark**, maybe a first prototype.

### C. Shell-side (Quickshell ShaderEffect)
- A layer surface can't read what's behind it on Wayland. It could only refract **the wallpaper** (we
  draw it) or a screencopy (includes our own layers → feedback, latency, cost).
- Needs `qsb` (qt6-shadertools, not installed) for Qt 6 shaders.
- Useful for: in-shell previews (Styles card sample, ShapePicker), and glass **inside** our own
  surfaces (e.g. a glass pill over the dock's own content). Not the engine.

### D. Hyprland's native acrylic variant
- Zero code, but global: every blurred surface gets the same look. Could be a stopgap "Glass" =
  acrylic for all blur styles. Doesn't meet "ridiculous".

**Recommendation:** A, built with B as the reference/benchmark (prototype our presets in hyprglass
first to calibrate the look on this machine, then write oblio-glass with only what we need). C later
for previews.

---------------------------------------------------------------------------------------------------

## 6. The shader to write

Pipeline per glass shape (layer pass or window decoration):
1. **Sample**: blit the backdrop under the shape's bounds + padding (max refraction + blur radius)
   from the current framebuffer into a sample FBO; half-res when blur is strong. Cache it while the
   scene under it is unchanged.
2. **Blur**: dual Kawase on the sample (levels/offset from the style's blur strength), keep the sharp
   copy only if clarity > 0.
3. **Glass pass** (one fragment shader, pixel space, premultiplied out):

```glsl
// p: pixel relative to the shape centre; half, radii, power: the shape; m: materialize 0..1
float sd    = sdBox(p, half, radius(p), power);          // < 0 inside
if (sd > aa) discard;
float depth = -sd;
vec2  n     = normalize(gradSdBox(p, half, 1.5 * radius(p), power));   // outward, smoothed
float bezel = min(style.bezel, 0.5 * min(half.x, half.y));
float t     = clamp(depth / bezel, 0.0, 1.0);

// refraction (Snell through a squircle bezel), only inside the band
vec2 off[3] = { vec2(0), vec2(0), vec2(0) };
if (t < 1.0) {
    float thick = style.refraction * bezel * m;
    for (int c = 0; c < 3; c++) {
        float ior = 1.5 + (float(c) - 1.0) * style.dispersion * motion;   // R < G < B
        off[c] = -n * capSoft(refractShiftPx(t, thick, bezel, ior), bezel);
    }
}
// body lens: a very soft dome over the whole shape (centre slightly magnified)
vec2 dome = -(p / half) * style.lens * m * (0.45 + 0.55 * clamp(0.5 * dot(p/half, p/half), 0., 1.));

vec3 col = vec3(texB(uv(p + off[0] + dome)).r,
                texB(uv(p + off[1] + dome)).g,
                texB(uv(p + off[2] + dome)).b);
col = mix(col, texSharp(uv(p + off[1] + dome)).rgb, style.clarity * (1.0 - t * 0.16));

// tone: saturation, adaptive dim/lift toward a target by backdrop luminance (Regular adaptivity)
float lum = luma(col);
col = mix(vec3(lum), col, style.saturation);
col = adapt(col, lum, theme.dark ? 0.30 : 0.74, style.adaptive);
// tint as absorption: thicker edge absorbs more
float T = exp(-style.tint.a * mix(0.34, 1.0, 1.0 - t));
col = col * T + style.tint.rgb * (1.0 - T);

// light
float edge  = exp(sd / max(bezel, 1.0));                            // 1 at rim → 0 inside
vec2  L     = lightDir(pointer, p);                                 // angle, or toward the pointer
float face  = clamp(dot(n, L) * 0.5 + 0.5, 0.0, 1.0);
vec3  rimC  = max(vec3(1.45 * lum + 0.05) + 3.0 * (col - vec3(lum)), 0.0);   // Tahoe rim colour
float line  = 1.0 - smoothstep(0.0, 1.5 * scale, depth);            // 1-1.5 px rim
col = mix(col, rimC, line * face * style.rim * m);
col += vec3(1.0, 0.99, 0.97) * pow(face, 8.0) * edge * edge * style.specular * m;
col *= 1.0 - pow(max(-n.y, 0.0), 2.0) * edge * edge * 0.06;          // inner shadow, bottom
col += (hash12(gl_FragCoord.xy) - 0.5) * style.grain;               // dither

float a = (1.0 - smoothstep(-aa, aa, sd)) * style.opacity;
fragColor = vec4(col * a, a);
```

- `refractShiftPx` / `squircleHeight` / `squircleSlope` as in 2.4; `capSoft(x, cap) = cap*tanh(x/cap)`.
- `motion` (0..1) gates dispersion: velocity of the surface / pointer, materialize ramps, press.
- Everything in **pixels**, then converted to the sample texture's UV once.
- Corners: per-corner radii + superellipse power so islands, pills, cards and concentric corners match.
- Fetch count: 3 blurred + 1 sharp (+3 if dispersion), cheap; the blur dominates.

---------------------------------------------------------------------------------------------------

## 7. Making it dynamic (the "ridiculous" part)

- **Materialize**: `m` animates 0→1 on open (lensing/bezel/thickness ramp in, no fade), 1→0 on close.
  The shell drives it per shape (popovers, dock previews, settings, notifications).
- **Pointer light**: rim/specular light direction follows the pointer near the glass (BBDX+ mouse
  highlight, AndyKaslana cursor rim); far away it rests at the style's angle.
- **Press glow** (hyprglass fork): on click inside a pill, a radial glow spreads from the press point
  and fades; spills onto nearby glass of the same layer.
- **Dispersion only in motion**: dock magnify, islands sliding, menus opening, windows moving.
- **Gel**: shell-side scale/stretch toward the pointer ≤ 3-5 % (rdev's elasticity numbers), and
  shapes morphing (a popover growing out of its bar pill) with the SDF interpolated.
- **Adaptive tone** each frame from the backdrop's average luminance (cheap: a 1x1 mip of the sample).
- **Focus**: unfocused app glass recedes (lower lens/rim), like Apple.

---------------------------------------------------------------------------------------------------

## 8. How it plugs into Styles

- Material `glass` becomes selectable. A glass style gets: blur strength (**now truly per style**:
  the plugin blurs each shape itself), refraction, bezel width, lens, dispersion, rim, specular,
  clarity, adaptive tone, tint (glass absorbs the tint, so tint finally works on apps too, as
  absorption over their backdrop; app content itself stays untouched).
- Styles.qml already turns every target into one named Hyprland rule. For glass targets it would also
  emit plugin calls (layer namespace → style params; app class → style params), live and in
  settings.lua. Shapes come from the surfaces themselves (Surface.qml knows its rect/radius/edge;
  popovers/cards know theirs) through one shell service that batches them to the plugin.
- Blur strength row in the style card stops being "shared" for glass styles.
- Fallback when the plugin isn't loaded (version mismatch after a Hyprland update): glass styles
  render as blur, and the card says why.

---------------------------------------------------------------------------------------------------

## 9. Performance plan (laptop: Vega iGPU drives the screen, 165 Hz)

- Cache the blurred backdrop per shape; resample only when what's under it changed (hyprglass's
  scene-generation + damage approach) and cap live resamples (30-60 fps) while things move.
- Half-res sample + dual Kawase; separate passes only when parameters need them (clarity).
- Bar/dock: one sample per layer, all shapes of that layer share it.
- Skip refraction math deeper than the bezel (early out), skip dispersion when `motion = 0`.
- Measure: GPU time per frame with the bar + dock + a menu open, idle and while dragging a window,
  on the iGPU, target < 1 ms idle, < 3 ms busy; compare against Hyprland's kawase blur today.
- Never wake the NVIDIA dGPU (renders on the iGPU like everything else in Hyprland).

---------------------------------------------------------------------------------------------------

## 10. Risks and open questions

- Hyprland internals change between releases: render pass API, renderLayer signature, decoration API.
  Mitigation: build against exact headers in CI, version guard (load paused + shell fallback on
  mismatch), keep hooks minimal (decoration API for windows is public; layer hook is the fragile one).
- Does Hyprland 0.57 still need a function hook for layers, or can a layer rule/`ext-background-effect`
  region carry the shape? (Quickshell 0.3.2 has no background-effect type; check Hyprland's
  protocol support and whether a pass element can be queued for a layer without hooking.)
- Our shell's surfaces are full-edge layer windows (EdgePanel spans the edge, Popover is full-screen):
  the alpha-mask approach would see the whole surface; explicit shapes avoid that (another reason for
  the shapes channel).
- `ignore_alpha` + our own blur rules must be turned off for glass targets (glass replaces blur).
- Damage: refraction pulls pixels from outside the shape's box, so damage must be expanded by the
  padding (hyprglass's boundingBox/needsLiveBlur contract: Hyprland aborts if they disagree).
- Licences: hyprglass/myglass BSD-3, 0xdilo MIT, Kyant Apache-2, KWin forks GPL. Oblio is GPL-3:
  borrowing is fine, keep notices for copied code.
- The minimize Genie flies a screencopy of the window: glass windows would fly without glass (fine)
  but should end on a materialize.

---------------------------------------------------------------------------------------------------

## 11. Plan

1. **Calibrate the look** (1 session): build hyprglass 0.57 branch locally (not installed system-wide),
   load it in this session with `hyprctl plugin load`, put it on the bar/dock namespaces, try "pomme"
   and the fork's tahoe presets, screenshot over busy/dark/bright wallpapers. Decide our defaults.
2. **oblio-glass skeleton**: plugin that loads, version guard, registers the Lua API, draws a solid
   test colour behind a given layer namespace's shapes (proves the hook + shapes channel).
3. **Sampling + blur + cache** (dual Kawase, padded half-res, scene-change resample).
4. **Glass shader** (section 6), uniforms from the style; materialize.
5. **Shell side**: Styles "glass" material + params UI; shapes service (Surface, Popover, previews,
   notifications, settings); materialize animations.
6. **Dynamic light**: pointer light, press glow, motion-gated dispersion, adaptive tone.
7. **App windows**: glass behind translucent app windows (decoration path) per style.
8. **Package**: `base/packages/oblio-glass` (or desktop/packages), CI build against the pinned Hyprland,
   setup installs it, oblio-update keeps it in step.
9. **Measure & tune** (section 9), docs.

---------------------------------------------------------------------------------------------------

## 11b. Calibration results (2026-11-26, hyprglass v1.2.0 on Hyprland 0.57.2, nested)

Harness: `.local-dev/nested/glass-shot.sh VARIANT` boots a nested Hyprland with `base.lua` +
`variants/VARIANT.lua`, renders on a headless output GLASS (a hidden nested window gets no frames
from the host, so it must be headless), runs the real shell + a stripes backdrop + a see-through
window, screenshots to `shots/VARIANT.png`, kills only its own pid. `ACT="settings open"` opens a
shell panel in the nested shell only (qs ipc with WAYLAND_DISPLAY = the nested display). Built
plugin: `.local-dev/hyprglass/hyprglass.so` (35 s build against /usr/include/hyprland).

Findings
- One renderer does both: the app window and the shell's bar/dock/settings islands got glass in the
  same frame. Contour mask found each island's real rounded shape (rim follows the pill).
- `pomme` (hyprglass's Apple look) is close to the target: subtle edge bending, lit rim, calm centre.
- At high strength the refraction reads past the sampled area: the bar's lower half went black.
  Clamp the bend to the available travel (like Hyprland acrylic's `min(refraction, travel)`).
- Our Surface tint (style opacity) still draws over the glass and flattens it: with glass the tint
  must move into the shader (absorption), the surface draws no fill.
- Alpha-derived shapes FAIL on our full-screen surfaces: Settings (full-screen scrim) glassed the whole
  screen; Popover is full-screen too. **Explicit shapes from the shell are required, not optional.**
- `hg.layer(...)` changes don't apply to an already-open layer (read when the layer maps): live tuning
  must go through presets/config re-read, or our own engine must re-read per frame.
- No crash or config error in any run; the host session was never touched.

Decision: fork hyprglass (BSD-3) into oblio-glass rather than write from zero: its window
decoration + layer hook + cache are proven on 0.57.2. Changes: explicit shapes channel per layer
namespace (rect, radii, power, style, materialize), style params pushed live from Styles.qml, shader
from section 6 (squircle Snell bezel, clamped travel, absorption tint, Tahoe rim, motion-gated
dispersion), drop what we don't use (presets/themes/tags machinery).

## 11c. oblio-glass fork (2026-11-26)

- Source: `desktop/glass/` (hyprglass v1.2.0, branch hyprland-0.57, BSD-3 kept in LICENSE). Renamed
  throughout: plugin "oblio-glass", Lua `hl.plugin.oblio_glass` (og), keys plugin:oblio_glass:*,
  tags oblio_glass_*, env OBLIO_GLASS_*, protocol oblio_glass_item_v1. `make` → oblio-glass.so (34 s).
- **og.shapes(ns, {{x,y,w,h,radius}}, style)**: live. Shader: box uniforms renamed u*, the old names
  are per-fragment globals; pickShape() takes the nearest shape (min SDF) as the glass box, so each
  island has its own bezel; inside shapes glass whatever the layer alpha (threshold skipped), outside
  the surface pixel as-is. Layer: shapes win over contour/fixed shape; shaped ns is always glassed.
- **og.style(name, {...})**: og.preset + written into the live preset table (og.preset/og.layer only
  apply at config reload: that's why live hg.layer did nothing in calibration). Shapes' 3rd arg =
  the layer's style.
- Proven in the harness: Settings card glassed alone (full-screen scrim untouched), bar islands each
  their own capsule, a runtime og.style turned the bar red/strong instantly.
- Not yet: loading it in the host session, shell-side shapes service, Styles "Glass" material,
  build/install via setup, version guard UX, our shader optics (section 6).

## 11d. Integrated (2026-11-26)

Plugin additions since 11c: shapes `full = true` (whole layer, rofi), per-shape `strength`
(materialize: scales glass presence and refraction; the shell passes the card's effective opacity),
per-monitor key ns@monitor, layers only when shaped/listed, og.style bumps scene generation (cached
blur resamples). Shell: Glass service + GlassShape on EdgePanel body (radii per shape/edge), bar
islands, Popover, ColorPicker, DockPreviews, toast NotificationCards (not compact ones: no glass on
glass), Settings card. Styles: Glass material, per-style blur (0..3) and refraction (%), app tags.
setup builds the plugin; modules/glass.lua loads it. Harness: GLASS_SHELL (repo shell) + GLASS_HOME
(isolated config/state), RELOAD=1, EVAL=..., ACT=... . Tested in harness: integration, reload with the
plugin loaded (no crash, glass kept via settings.lua), live blur change, Settings card. Live: loaded
via hyprctl reload, Default=glass shown on bar/dock, restored.
Next: our own optics (section 6), legibility (adaptive tint over bright backdrops), auto-rebuild on
Hyprland update, popover/menu materialize timing, attached-shape fillets (now plain corners).

## 11e. Slimmed (Phase 4, 2026-12-09)

The plugin today; where 11c/11d differ, this is right. 13,354 lines became 4,797 (tests included).

**Gone:** the item protocol and its helper library, subsurface/popup glass, x-ray, frost, contour glass, focus
light, the lens edge, self-sampling, mask modes, shader variants, theme overrides and preset inheritance, `og.layer`,
`og.preset`, `og.config`, the per-window switches. A layer gets glass only through the shapes the shell sends.

**The Lua API** (desktop/glass/README.md): `og.style(id, {34 fields, all of them})`, `og.unstyle(id)`,
`og.shapes(namespace, monitor, shapes, styleId)`; a window by the tag `oblio_glass:<styleId>`. A refused call
answers false + why and is logged, never a Lua error: those end in Hyprland's red banner. settings.lua declares the
styles on every reload and the plugin keeps exactly those. Settings: `hl.config({ plugin = { oblio_glass = ... } })`.

**How a layer is drawn.** A pass element before it samples what is behind its glass and turns its drawing into one
framebuffer per monitor; one after it draws the glass with the layer on top. Only the box around the shapes
(+ 120 px for blur and refraction) is sampled, blurred and shaded; the rest of the layer is copied as it is. The
sample is kept until something behind it changes (a commit under it, a window's place, size or opacity, a restyle,
glass under it resampling) and, for windows, at most 30 times a second.

**Where things are** (desktop/glass/src): `main` start and stop, `GlobalState` the one state object (made in init,
destroyed in exit), `LuaApi`, `Config`, `RenderLayerHook` (the only function hook, removed by its destructor),
`PassElements`, `GlassLayerSurface` (a layer), `WindowGlass` + `GlassDecoration` (windows),
`BackgroundDamageObserver` (what changed behind), `GlassRenderer` + `Shaders` + `ShaderSource` (GL),
`Diagnostics` (`hyprctl oblio_glass status`; `stats` only with `debug.timers`), `LoadGuard` (pauses in any Hyprland
it was not built for). `Style`, `Shapes`, `BlurPlan`, `SampleMap`, `ResampleGate`, `HyprlandIdentity` include no
Hyprland: `make test` runs their tests, plain and with ASan/UBSan.

**Facts** (tested in the nested session):
- Hyprland logs nothing by default: `hl.config({ debug = { disable_logs = false } })`, then `hyprctl rollinglog`.
- `force_renderer_reload` does not resample the glass; a workspace switch does.
- A monitor that goes takes its shapes with it; the shell sends them again when it comes back.
- unload + load + reload, 8 times with a glassed window and Settings open: no crash, the same picture after.
- The shell and the plugin change together: `STATUS_SCHEMA` (Diagnostics.cpp) and `Glass.schema` (Glass.qml). A shell
  that finds another schema draws blur until the next login; glass.lua switches an older plugin's drawing off.
- The stage timers kept 3 results per stage and lost the rest with several layers on screen: numbers from before
  (MEASUREMENTS "Before Phase 4") are too low, unevenly. 48 now.
- Any damage Hyprland has consumed before the commit reaches us counts as the whole surface: a full-screen overlay that
  animates makes every glass layer on that monitor resample each frame. Not fixed: only layers above the one that
  committed need it.

**Sample box (2026-12-09).** A layer is sampled over its glass box out to a 32 px grid on the layer (`sampleGridBox`), never
the glass box itself: its size would change with every step of a moving card, and the half-resolution blur would shimmer.

## 12. Sources

Apple
- WWDC25 "Meet Liquid Glass" (session 219, transcript): https://developer.apple.com/videos/play/wwdc2025/219/
- HIG Materials (body not fetched): https://developer.apple.com/design/human-interface-guidelines/materials

KDE / KWin
- https://github.com/4v3ngR/kwin-effects-glass (blur.cpp, blur.kcfg, shaders/glass, rim, snells-glass, downsample, upsample, onscreen_rounded)
- https://github.com/AndyKaslana/kwin-effects-glass (README, CHANGELOG)
- https://github.com/Nael-Nathanael/kwin-effects-glass, https://github.com/Nael-Nathanael/plasma-liquid-glass
- https://github.com/xarblu/kwin-effects-better-blur-dx (refraction_core.frag, refraction_pass.cpp, blur.cpp, blur.kcfg)
- https://github.com/slynobody/kwin-effects-better-blur-dx-plus (defaults, refraction_core.frag, mesh_refraction.frag)

Hyprland
- https://wiki.hypr.land/configuring/core/config-options/ (decoration:blur, variants)
- https://github.com/hyprwm/Hyprland/pull/15661 (acrylicfinish.frag, glassFinish.glsl)
- https://github.com/hyprnux/hyprglass (branch hyprland-0.57: Shaders.hpp, GlassPassElement.cpp, GlassRenderer.cpp, GlassDecoration.cpp, BuiltInPresets.hpp, main.cpp)
- https://github.com/shlok-shinde/hyprglass (branch nothing-liquid: Shaders.hpp)
- https://github.com/0xdilo/hyprland-liquid-glass, https://github.com/Sidharth7082/myglass, https://github.com/eq-desktop/hyprliquidglass-plugin

Concept / web / Android
- https://kube.io/blog/liquid-glass-css-svg/
- https://www.sorrell.info/blog/liquid-glass-lens-effect
- https://github.com/sitong-zhang/apple-liquid-glass-guide (incl. Kyant AndroidLiquidGlass Shaders.kt)
- https://github.com/rdev/liquid-glass-react
- https://html-in-canvas.dev/liquid-glass-effect/

Facts checked on this machine
- Hyprland 0.57.2 (commit 11cbc6c), `decoration:blur:variant` present (0 = kawase); headers in
  /usr/include/hyprland + /usr/share/pkgconfig/hyprland.pc; no hyprpm; no qsb (qt6-shadertools);
  Quickshell 0.3.2 has no background-effect type; GPUs: Vega iGPU (screen) + RTX 3050 Ti (PRIME).
