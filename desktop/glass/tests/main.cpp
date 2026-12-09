// The parts of oblio-glass that need no Hyprland (make test).

#include "../src/BlurPlan.hpp"
#include "../src/HyprlandIdentity.hpp"
#include "../src/ResampleGate.hpp"
#include "../src/SampleMap.hpp"
#include "../src/Shapes.hpp"
#include "../src/Style.hpp"

#include <cstdio>
#include <iterator>
#include <source_location>

namespace {

int failures = 0;

void check(bool ok, std::string_view what, std::source_location at = std::source_location::current()) {
    if (ok)
        return;
    failures++;
    std::fprintf(stderr, "%s:%u: %.*s\n", at.file_name(), at.line(), static_cast<int>(what.size()), what.data());
}
#define CHECK(expression) check((expression), #expression)

[[nodiscard]] bool near(double a, double b, double by = 1e-4) {
    return std::abs(a - b) <= by;
}

using Values = std::vector<std::pair<std::string_view, double>>;

[[nodiscard]] Values completeStyle() {
    Values values;
    for (const auto& field : STYLE_FIELDS)
        values.emplace_back(field.key, 1.0);
    return values;
}

[[nodiscard]] Values styleWith(std::string_view key, double value) {
    auto values = completeStyle();
    for (auto& [k, v] : values)
        if (k == key)
            v = value;
    return values;
}

[[nodiscard]] std::string refusal(const Values& values) {
    const auto style = parseStyle(values);
    return style ? "" : style.error();
}

void styles() {
    // every field of SStyle is in the table: each key moves one field, and no two the same
    for (const auto& field : STYLE_FIELDS) {
        const auto style = parseStyle(styleWith(field.key, 2.0));
        const auto ones  = parseStyle(completeStyle());
        CHECK(style && ones);
        if (!style || !ones)
            continue;
        int moved = 0;
        for (const auto& other : STYLE_FIELDS)
            moved += std::visit([&](auto member) { return (*style).*member != (*ones).*member ? 1 : 0; }, other.member);
        check(moved == 1, field.key);
    }
    // all members are 8 bytes or 4: a field missing from the table leaves the sizes unequal
    size_t bytes = 0;
    for (const auto& field : STYLE_FIELDS)
        bytes += std::visit([](auto member) { return sizeof(DEFAULT_STYLE.*member); }, field.member);
    CHECK(bytes <= sizeof(SStyle) && sizeof(SStyle) - bytes < STYLE_FIELDS.size() * sizeof(float));

    CHECK(styleField("tint_color") && !styleField("inherits") && !styleField(""));
    CHECK(refusal(completeStyle()).empty());
    CHECK(refusal({}) == "missing 'blur_strength'");
    auto values = completeStyle();
    values.emplace_back("dark", 1.0);
    CHECK(refusal(values) == "unknown field 'dark'");
    values.back().first = "contrast";
    CHECK(refusal(values) == "'contrast' given twice");
    CHECK(!refusal(styleWith("contrast", std::nan(""))).empty());
    CHECK(!refusal(styleWith("contrast", HUGE_VAL)).empty());
    CHECK(!refusal(styleWith("contrast", 1e300)).empty());
    for (const double bad : {0.0, 1.5, 6.0, -1.0, 1e30})
        check(!refusal(styleWith("blur_iterations", bad)).empty(), "blur_iterations out of range");
    for (const double bad : {-1.0, 0.5, 4294967296.0})
        check(!refusal(styleWith("tint_color", bad)).empty(), "tint_color out of range");
    const auto colour = parseStyle(styleWith("tint_color", 4294967295.0));
    CHECK(colour && colour->tintColor == 0xffffffff);

    // a kept style: the entry itself while the set of styles stays, then the default, then the new one
    StyleMap     map;
    CStyleHandle handle;
    map["a"].contrast = 2.0f;
    CHECK(handle.get(map, 1, "a").contrast == 2.0f);
    map["a"].contrast = 3.0f;
    CHECK(handle.get(map, 1, "a").contrast == 3.0f);
    CHECK(handle.get(map, 1, "b") == DEFAULT_STYLE);
    map["b"].contrast = 4.0f;
    CHECK(handle.get(map, 2, "b").contrast == 4.0f);
    map.clear();
    CHECK(handle.get(map, 3, "b") == DEFAULT_STYLE);
}

void blur() {
    using namespace GlassRenderer;
    SStyle style;
    style.blurStrength   = 0.2f;
    style.blurIterations = 2;
    CHECK(planBlur(style).downscale == 1);
    style.blurStrength = 1.0f;
    CHECK(planBlur(style).downscale == 2);
    for (float strength = 0.0f; strength <= 20.0f; strength += 0.25f)
        for (int asked = 1; asked <= BLUR_ITERATIONS_LIMIT; asked++) {
            style.blurStrength   = strength;
            style.blurIterations = asked;
            const auto  plan = planBlur(style);
            const float total = strength * BLUR_RADIUS_PER_STRENGTH / static_cast<float>(plan.downscale) * std::sqrt(static_cast<float>(asked));
            CHECK(plan.passes >= 1 && plan.passes <= BLUR_MAX_PASSES);
            CHECK(near(plan.radius * std::sqrt(static_cast<float>(plan.passes)), total, 1e-2)); // the same blur
            CHECK(plan.radius <= BLUR_TAP_CAP + 1e-3 || plan.passes == BLUR_MAX_PASSES);         // nothing cut off
            CHECK(plan.passes <= asked || total > BLUR_TAP_CAP * std::sqrt(static_cast<float>(asked)) - 1e-2);
        }
    CHECK(splitBlurPasses(INFINITY, 2).count == BLUR_MAX_PASSES);
    style.blurIterations = -3;
    CHECK(planBlur(style).passes == 1 || planBlur(style).radius <= BLUR_TAP_CAP);
}

void samples() {
    using namespace GlassRenderer;
    const Vector2D screen{1920, 1080};
    const CBox     inside{300, 200, 400, 100};
    const auto     map = sampleMapFor(inside, screen, 2);
    CHECK(map.fullWidth == 400 + 2 * SAMPLE_PADDING_PX && map.fullHeight == 100 + 2 * SAMPLE_PADDING_PX);
    CHECK(map.srcX0 == 300 - SAMPLE_PADDING_PX && map.srcY0 == 200 - SAMPLE_PADDING_PX);
    CHECK(map.width == map.fullWidth / 2 && near(map.scaleX, 0.5));
    // the box's corners land on themselves
    CHECK(near(map.uvOffset.x * map.fullWidth + map.srcX0, 300) && near((map.uvOffset.y + map.uvScale.y) * map.fullHeight + map.srcY0, 300));
    const auto part = map.forBox({350, 220, 10, 10});
    CHECK(near(part.uvOffset.x * part.fullWidth + part.srcX0, 350) && near(part.uvScale.x * part.fullWidth, 10));
    CHECK(part.srcX0 == map.srcX0);

    // the size never follows the position; what is read stays inside the sample
    for (double x = -600; x <= 2200; x += 37)
        for (double y = -300; y <= 1300; y += 41) {
            const auto moved = sampleMapFor({x, y, 400, 100}, screen, 2);
            CHECK(moved.width == map.width && moved.height == map.height);
            CHECK(moved.readX0 >= moved.srcX0 && moved.readX1 <= moved.srcX1 && moved.readY0 >= moved.srcY0 && moved.readY1 <= moved.srcY1);
        }
    // a box no framebuffer can hold, and broken numbers
    const auto huge = sampleMapFor({-1e9, -1e9, 2e9, 2e9}, screen, 1);
    CHECK(huge.fullWidth == 1920 + 2 * SAMPLE_PADDING_PX && huge.fullHeight == 1080 + 2 * SAMPLE_PADDING_PX);
    const double nan = std::nan("");
    const auto   bad = sampleMapFor({nan, nan, nan, nan}, screen, 2);
    CHECK(bad.width >= 1 && bad.fullWidth == 2 * SAMPLE_PADDING_PX);
    const auto infinite = sampleMapFor({0, 0, HUGE_VAL, HUGE_VAL}, screen, 2);
    CHECK(infinite.fullWidth == 1920 + 2 * SAMPLE_PADDING_PX);

    CHECK(near(bezelFraction(0.1f, 0.0f, 2.0f, 100.0f), 0.1));
    CHECK(near(bezelFraction(0.1f, 10.0f, 2.0f, 100.0f), 0.2));
    CHECK(near(bezelFraction(0.1f, 10.0f, 0.0f, 100.0f), 0.1));
    CHECK(near(bezelFraction(0.1f, 500.0f, 1.0f, 100.0f), BEZEL_MAX_FRACTION));
    CHECK(near(bezelFraction(0.1f, 10.0f, 1.0f, 0.0f), 0.1));
}

void shapes() {
    SGlassShape shape{.x = 10.4f, .y = 20.0f, .w = 100.0f, .h = 40.0f, .radii = {-1.0f, 8.0f, 500.0f, 0.0f}};
    const auto  rect = shapePixelRect(shape, 1.5);
    CHECK(rect && (*rect)[0] == 16.0f && (*rect)[1] == 30.0f && (*rect)[2] == 150.0f && (*rect)[3] == 60.0f);
    if (rect) {
        const auto radii = shapePixelRadii(shape, *rect, 1.5);
        CHECK(radii[0] == 30.0f && radii[1] == 12.0f && radii[2] == 30.0f && radii[3] == 0.0f);
    }
    shape.w = 0;
    CHECK(!shapePixelRect(shape, 1.0));
    CHECK(clampShapeRadius(-0.5) == -1.0f && clampShapeRadius(1e9) == static_cast<float>(SHAPE_LIMIT_PX) && clampShapeRadius(0) == 0.0f);

    const Hyprutils::Math::CBox layer{100, 50, 1000, 500};
    const SGlassShape           one{.x = 101, .y = 51, .w = 50, .h = 20, .radii = {}};
    const auto                  box = shapesPixelBox({one, {.x = 400, .y = 300, .w = 10, .h = 10, .radii = {}}, shape}, layer, 1.0);
    CHECK(box && box->x == 100 + 98 && box->y == 50 + 48 && box->x + box->w == 100 + 412 && box->y + box->h == 50 + 312);
    CHECK(box && std::fmod(box->x - layer.x, 2.0) == 0.0);
    CHECK(!shapesPixelBox({}, layer, 1.0) && !shapesPixelBox({shape}, layer, 1.0));
    // past the layer: cut to it, or nothing left
    const auto cut = shapesPixelBox({{.x = -50, .y = -50, .w = 5000, .h = 5000, .radii = {}}}, layer, 1.0);
    CHECK(cut && cut->x == layer.x && cut->y == layer.y && cut->w == layer.w && cut->h == layer.h);
    CHECK(!shapesPixelBox({{.x = -80, .y = 10, .w = 50, .h = 50, .radii = {}}}, layer, 1.0));
    CHECK(!shapesPixelBox({{.x = 2000, .y = 10, .w = 50, .h = 50, .radii = {}}}, layer, 1.0));
    // sampled on a grid: a card that moves keeps its sample's box, one that grows past a line doesn't
    const Hyprutils::Math::CBox big{101, 51, 999, 499};
    const auto                  grid = sampleGridBox({101 + 70, 51 + 40, 100, 50}, big);
    CHECK(grid.x == 101 + 64 && grid.y == 51 + 32 && grid.w == 128 && grid.h == 64);
    for (int moved = 0; moved <= 20; moved++)
        CHECK(sampleGridBox({101.0 + 70 + moved, 51 + 40, 100, 50}, big) == grid);
    CHECK(sampleGridBox({101.0 + 70 + 24, 51 + 40, 100, 50}, big).w == 160);
    CHECK(sampleGridBox(big, big) == big); // never past the layer
    // only as many as the shader draws
    std::vector<SGlassShape> many(MAX_SHAPES, one);
    many.push_back({.x = 800, .y = 400, .w = 10, .h = 10, .radii = {}});
    CHECK(shapesPixelBox(many, layer, 1.0) == shapesPixelBox({one}, layer, 1.0));
}

void tags() {
    CHECK(!glassTagStyle({}) && !glassTagStyle({"other", "oblio_glass"}));
    CHECK(glassTagStyle({"a", "oblio_glass:style-x"}) == "style-x");
    CHECK(glassTagStyle({"oblio_glass:style-x*"}) == "style-x"); // set by a rule
    CHECK(glassTagStyle({"oblio_glass:"}) == "");
}

void gate() {
    using namespace std::chrono_literals;
    CResampleGate                    gate;
    const CResampleGate::Time        start{1h};
    CHECK(gate.pass(start, 10));
    CHECK(!gate.pass(start + 30ms, 10) && gate.heldUntil() == start + 100ms);
    CHECK(!gate.pass(start + 99ms, 10) && gate.heldUntil() == start + 100ms);
    CHECK(gate.pass(start + 100ms, 10) && !gate.heldUntil());
    CHECK(!gate.pass(start + 110ms, 10));
    gate.dropHeld();
    CHECK(!gate.heldUntil());
    CHECK(!gate.pass(start + 120ms, 10) && gate.pass(start + 121ms, 0) && !gate.heldUntil()); // no limit
}

void identity() {
    using namespace HyprlandIdentity;
    const std::string a(40, 'a'), b(40, 'b');
    CHECK(compare("v1", a, "v1", a) == EVerdict::Match);
    CHECK(compare("v1", a, "v1", b) == EVerdict::Mismatch); // the commit decides
    CHECK(compare("v1", "", "v1", b) == EVerdict::Match && compare("v1", "", "v1-2-gabc", "") == EVerdict::Mismatch);
    CHECK(compare("unknown", "", "v1", b) == EVerdict::Unknown && compare("", "", "", "") == EVerdict::Unknown);
    CHECK(describe("v1", a) == "v1 (aaaaaaaaaaaa)" && describe("", a) == "aaaaaaaaaaaa" && describe("unknown", "x") == "unknown");
    const auto built = dependencySuffix("abc_aq_0.15_hu_0.14_hg_0.5_hc_0.1_hlg_0.6"), running = dependencySuffix("def_aq_0.16_hu_0.14_hg_0.5_hc_0.1_hlg_0.7");
    CHECK(dependencyVersion(built, "_hg_") == "0.5" && dependencyVersion(built, "_hlg_") == "0.6");
    CHECK(dependencyDifferences(built, running) == "aquamarine 0.15 -> 0.16, hyprlang 0.6 -> 0.7");
    CHECK(dependencyDifferences(built, built).empty());
}

} // namespace

int main() {
    styles();
    blur();
    samples();
    shapes();
    tags();
    gate();
    identity();
    if (failures)
        std::fprintf(stderr, "%d checks failed\n", failures);
    else
        std::puts("oblio-glass: all checks passed");
    return failures ? 1 : 0;
}
