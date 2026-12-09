#include "Diagnostics.hpp"
#include "GlobalState.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <string_view>

#include <EGL/egl.h>
#include <hyprland/src/helpers/MiscFunctions.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/state/MonitorState.hpp>

namespace Diagnostics {

namespace {

// Hyprland's own MONITOR_INVALID
constexpr MONITORID NO_MONITOR = -1;

constexpr std::array<std::string_view, STAGES> STAGE_NAMES = {
    "sample_background", "blur_background", "apply_glass_effect", "layer_sample", "layer_composite",
};

// Columns of `stats`, in ECounter's order, the two pixel counts in megapixels.
constexpr std::array<std::string_view, COUNTERS> COUNTER_NAMES = {
    "frames", "win_draws", "win_hit", "win_miss", "win_defer", "win_disc", "layer_draws", "layer_hit", "layer_miss", "layer_defer", "blur_pass",
    "sampled_mpx", "glass_mpx",
};

bool recording() {
    return g_state && g_state->config.debugTimers->value();
}

bool timersAvailable() {
    auto& state = g_state->diagnostics;
    if (!state.extensionChecked) {
        state.extensionChecked = true;
        const auto* extensions = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
        if (extensions && std::string_view(extensions).contains("GL_EXT_disjoint_timer_query"))
            state.getQueryResult = reinterpret_cast<PFNGLGETQUERYOBJECTUI64VEXTPROC>(eglGetProcAddress("glGetQueryObjectui64vEXT"));
    }
    return state.getQueryResult != nullptr;
}

// Adds a stage's finished queries to its totals.
void drain(size_t stage) {
    auto& state = g_state->diagnostics;
    auto& ring  = state.rings[stage];
    for (size_t i = 0; i < SQueryRing::SIZE; i++) {
        if (!ring.pending[i])
            continue;
        GLuint available = GL_FALSE;
        glGetQueryObjectuiv(ring.queries[i], GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available)
            continue;
        GLuint64 elapsed = 0;
        state.getQueryResult(ring.queries[i], GL_QUERY_RESULT, &elapsed);
        state.monitors[ring.monitor[i]].stageNanoseconds[stage] += elapsed;
        ring.pending[i] = false;
    }
}

std::string monitorLabel(MONITORID id) {
    for (const auto& monitor : State::monitorState()->monitors())
        if (monitor && monitor->m_id == id)
            return monitor->m_name;
    return std::format("monitor {}", id);
}

double valueOf(const SMonitorStats& stats, size_t counter) {
    const auto value = static_cast<double>(stats.counters[counter]);
    const bool pixels = counter == static_cast<size_t>(ECounter::SampledPixels) || counter == static_cast<size_t>(ECounter::GlassPixels);
    return pixels ? value / 1e6 : value;
}

double valueOf(const SMonitorStats& stats, ECounter counter) {
    return valueOf(stats, static_cast<size_t>(counter));
}

std::string formatStats() {
    if (!recording())
        return "oblio_glass: stats are off: hl.config({ plugin = { oblio_glass = { debug = { timers = true } } } })\n";
    const bool timers = timersAvailable();
    if (timers)
        for (size_t i = 0; i < STAGES; i++)
            drain(i);

    std::string out = std::format("oblio_glass stats{}\n  {:<14}", timers ? "" : " (no GPU timers on this driver)", "monitor");
    for (const auto& name : COUNTER_NAMES)
        out += std::format(" {:>11}", name);
    out += '\n';

    for (const auto& [id, stats] : g_state->diagnostics.monitors) {
        out += std::format("  {:<14}", monitorLabel(id));
        for (size_t i = 0; i < COUNTERS; i++)
            out += std::format(" {:>11.{}f}", valueOf(stats, i), i >= static_cast<size_t>(ECounter::SampledPixels) ? 2 : 0);
        out += '\n';
        const double frames = valueOf(stats, ECounter::Frames);
        if (frames <= 0)
            continue;
        out += std::format("  {:<14} per frame: {:.2f} win draws, {:.2f} layer draws, {:.2f} blur passes, {:.3f} sampled mpx, {:.3f} glass mpx\n", "",
                           valueOf(stats, ECounter::WindowDraws) / frames, valueOf(stats, ECounter::LayerDraws) / frames,
                           valueOf(stats, ECounter::BlurPasses) / frames, valueOf(stats, ECounter::SampledPixels) / frames,
                           valueOf(stats, ECounter::GlassPixels) / frames);
        if (!timers)
            continue;
        out += std::format("  {:<14} stage timers (avg microseconds/frame):", "");
        for (size_t i = 0; i < STAGES; i++)
            out += std::format(" {}={:.2f}", STAGE_NAMES[i], static_cast<double>(stats.stageNanoseconds[i]) / frames / 1e3);
        out += '\n';
    }
    return out;
}

// Of `hyprctl -j oblio_glass status` and the Lua functions: the shell talks to this one only
// (services/Glass.qml). Bump both when a field or a function changes meaning or goes.
constexpr int STATUS_SCHEMA = 3;

std::string formatStatus(bool json) {
    const bool             failed        = g_state->shaders.failed();
    const std::string_view shaders       = failed ? "failed" : g_state->shaders.ready() ? "ready" : "pending";
    const bool             layersEnabled = g_state->config.layersEnabled->value();
    // why there is none; empty when there is
    const std::string_view windows = failed ? "shaders_failed" : "";
    const std::string_view layers  = !layersEnabled ? "disabled" : !g_state->renderLayerHook.active() ? "hook_missing" : windows;
    const bool             active  = windows.empty() || layers.empty();

    if (json) {
        const auto feature = [](bool enabled, std::string_view reason) {
            return std::format(R"({{"enabled": {}, "active": {}, "reason": {}}})", enabled, reason.empty(),
                               reason.empty() ? "null" : std::format("\"{}\"", reason));
        };
        return std::format("{{\n  \"schema\": {}, \"version\": \"{}\", \"versionCheck\": \"{}\", \"active\": {}, \"shaders\": \"{}\", \"styles\": {},\n"
                           "  \"features\": {{\n    \"windows\": {},\n    \"layers\": {}\n  }}\n}}\n",
                           STATUS_SCHEMA, escapeJSONStrings(std::string(PLUGIN_VERSION)), g_state->versionCheck, active, shaders, g_state->styles.size(),
                           feature(true, windows), feature(layersEnabled, layers));
    }

    const auto feature = [](std::string_view reason) {
        std::string text{reason.empty() ? "on" : reason == "disabled" ? "off" : reason};
        std::ranges::replace(text, '_', ' ');
        return text;
    };
    size_t shaped = 0;
    for (const auto& [ns, monitors] : g_state->layerShapes)
        shaped += monitors.size();
    return std::format("oblio_glass {}: {}\n  version check: {}\n  shaders: {}\n  windows: {}   layers: {}\n  held: {} glassed windows, {} layers, {} shape lists, {} "
                       "styles, {} monitors\n",
                       PLUGIN_VERSION, active ? "active" : "inactive", g_state->versionCheck, shaders, feature(windows), feature(layers), g_state->decorations.size(),
                       g_state->layers.size(), shaped, g_state->styles.size(), g_state->monitors.size());
}

IPC::Socket1::SResponse handleCommand(const IPC::Socket1::SRequest& request) {
    constexpr std::string_view NAME = "oblio_glass";
    std::string_view           what{request.command};
    if (what.starts_with(NAME))
        what.remove_prefix(NAME.size());
    while (what.starts_with(' '))
        what.remove_prefix(1);

    if (what == "status")
        return formatStatus(request.format == IPC::Socket1::eOutputFormat::FORMAT_JSON);
    if (what == "stats")
        return formatStats();
    if (what == "stats reset") {
        g_state->diagnostics.monitors.clear();
        return "oblio_glass: counters reset\n";
    }
    return "oblio_glass: usage: hyprctl [-j] oblio_glass status | hyprctl oblio_glass stats [reset]\n";
}

} // namespace

void add(ECounter counter, MONITORID monitor, uint64_t amount) {
    if (recording())
        g_state->diagnostics.monitors[monitor].counters[static_cast<size_t>(counter)] += amount;
}

void registerCommand() {
    g_state->diagnostics.command = HyprlandAPI::registerHyprCtlCommand(
        PHANDLE, IPC::Socket1::SCommand{.name = "oblio_glass", .match = IPC::Socket1::COMMAND_MATCH_PREFIX, .handler = handleCommand});
}

void shutdown() {
    auto& state = g_state->diagnostics;
    if (state.command)
        HyprlandAPI::unregisterHyprCtlCommand(PHANDLE, state.command);
    state.command.reset();
    for (auto& ring : state.rings)
        glDeleteQueries(static_cast<GLsizei>(ring.queries.size()), ring.queries.data()); // skips the ones never made
    state.rings = {};
}

CScopedStageTimer::CScopedStageTimer(Render::CRenderContext& ctx, EStage stage) {
    if (!recording() || !timersAvailable() || g_state->diagnostics.queryOpen)
        return;
    const auto index = static_cast<size_t>(stage);
    drain(index);
    auto&       ring = g_state->diagnostics.rings[index];
    const auto* free = std::ranges::find(ring.pending, false);
    if (free == ring.pending.end())
        return; // never wait for the GPU
    m_slot = static_cast<size_t>(free - ring.pending.begin());

    const auto monitor   = ctx.m_data.pMonitor.lock();
    ring.monitor[m_slot] = monitor ? monitor->m_id : NO_MONITOR;
    if (ring.queries[m_slot] == 0)
        glGenQueries(1, &ring.queries[m_slot]);
    glBeginQuery(GL_TIME_ELAPSED_EXT, ring.queries[m_slot]);
    m_ring                         = &ring;
    g_state->diagnostics.queryOpen = true;
}

CScopedStageTimer::~CScopedStageTimer() {
    if (!m_ring)
        return;
    glEndQuery(GL_TIME_ELAPSED_EXT);
    m_ring->pending[m_slot]        = true;
    g_state->diagnostics.queryOpen = false;
}

} // namespace Diagnostics
