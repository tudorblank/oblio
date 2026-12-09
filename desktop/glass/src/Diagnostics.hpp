#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

#include <GLES3/gl32.h>
#include <GLES2/gl2ext.h>
#include <hyprland/src/ipc/s1/S1.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/SharedDefs.hpp>

// `hyprctl oblio_glass status`, and `stats`: per-monitor counters and GPU stage timers, recorded only
// with plugin:oblio_glass:debug:timers on.
namespace Diagnostics {

enum class ECounter : uint8_t {
    Frames,
    WindowDraws,
    WindowCacheHits,
    WindowCacheMisses,
    WindowDeferred, // not enough damage to sample yet: next frame
    WindowDiscarded, // dropped by the render pass before it drew
    LayerDraws,
    LayerCacheHits,
    LayerCacheMisses,
    LayerDeferred,
    BlurPasses,
    SampledPixels,
    GlassPixels,
    Count,
};

// A layer's two stages cover what it calls of the others: GL has one GL_TIME_ELAPSED query open at
// a time, so a bracket inside another records nothing.
enum class EStage : uint8_t {
    SampleBackground,
    BlurBackground,
    ApplyGlassEffect,
    LayerSample,
    LayerComposite,
    Count,
};

inline constexpr size_t COUNTERS = static_cast<size_t>(ECounter::Count);
inline constexpr size_t STAGES   = static_cast<size_t>(EStage::Count);

struct SMonitorStats {
    std::array<uint64_t, COUNTERS> counters{};
    std::array<uint64_t, STAGES>   stageNanoseconds{};
};

// A stage's timer queries: a result is ready some frames later, read without waiting for it. Room for
// every layer of a few frames: a bracket without a free one goes missing from the averages.
struct SQueryRing {
    static constexpr size_t     SIZE = 48;
    std::array<GLuint, SIZE>    queries{};
    std::array<bool, SIZE>      pending{};
    std::array<MONITORID, SIZE> monitor{}; // the monitor it timed
};

struct SState {
    std::unordered_map<MONITORID, SMonitorStats> monitors;
    std::array<SQueryRing, STAGES>               rings{};
    bool                                         queryOpen        = false;
    bool                                         extensionChecked = false;
    PFNGLGETQUERYOBJECTUI64VEXTPROC              getQueryResult   = nullptr; // set when the GPU has timers
    SP<IPC::Socket1::SCommand>                   command;
};

void add(ECounter counter, MONITORID monitor, uint64_t amount = 1);

void registerCommand();
// Takes the command away and frees the queries; Hyprland's GL context must be current.
void shutdown();

// Times a stage for the life of the object.
class CScopedStageTimer {
  public:
    CScopedStageTimer(Render::CRenderContext& ctx, EStage stage);
    ~CScopedStageTimer();

    CScopedStageTimer(const CScopedStageTimer&)            = delete;
    CScopedStageTimer& operator=(const CScopedStageTimer&) = delete;

  private:
    SQueryRing* m_ring = nullptr; // set while timing
    size_t      m_slot = 0;
};

} // namespace Diagnostics
