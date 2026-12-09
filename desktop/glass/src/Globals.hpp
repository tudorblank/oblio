#pragma once

#include "Contour.hpp"
#include "GlassLayerSurface.hpp"
#include "Hash.hpp"
#include "PluginConfig.hpp"
#include "ShaderManager.hpp"

#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/SharedDefs.hpp>
#include <hyprutils/signal/Listener.hpp>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class CGlassDecoration;

struct SGlobalState {
    // Event listeners are owned here so PLUGIN_EXIT unregisters them. Static
    // listeners outlived the plugin and fired after unload -> SEGV on reload.
    std::vector<Hyprutils::Signal::CHyprSignalListener> listeners;

    // These WPs wrap the UP<IHyprWindowDecoration> Hyprland owns: dereference with
    // .get() only, lock() asserts on a unique-owned pointer and terminates.
    std::vector<WP<CGlassDecoration>> decorations;
    CShaderManager                    shaderManager;
    SPluginConfig                     config;

    // og.shapes(ns, {...}), live: a namespace with shapes is glassed inside them only
    std::unordered_map<std::string, std::vector<SGlassShape>> layerShapes;
    // og.shapes(ns, shapes, style): the preset (an og.style) those shapes are drawn in
    std::unordered_map<std::string, std::string> layerShapeStyle;

    // User-defined presets (populated by oblio_glass.preset() calls, swapped in on config.reloaded)
    std::unordered_map<std::string, SCustomPreset> customPresets;

    // Shared blur temp framebuffer (reused across all decorations since they render sequentially)
    SP<Render::IFramebuffer> blurTempFramebuffer;

    // Layer surface glass state, one per tracked layer, keyed by the raw pointer.
    // shared_ptr so CGlassLayerPassElement can hold a copy that survives map erasure mid-frame.
    std::unordered_map<Desktop::View::CLayerSurface*, std::shared_ptr<CGlassLayerSurface>> layerSurfaces;

    // hg.layer() whitelist (empty or containing LAYER_NAMESPACE_WILDCARD = match all when layers enabled)
    std::unordered_set<std::string> layerNamespaceFilter;
    // hg.layer(..., { exclude = true }) blacklist (always excluded, takes priority over whitelist)
    std::unordered_set<std::string> layerNamespaceExclude;
    // hg.layer() settings per namespace
    std::unordered_map<std::string, SLayerNamespaceSettings> layerNamespaceSettings;

    // Contour (layers.mask_mode = "contour"): the render targets every layer's field build
    // shares, and whether the GPU can do it at all. Once the GPU or the shaders turn out not
    // to be up to it, every layer draws as with mask_mode = "alpha" until the plugin is reloaded.
    Contour::SScratch   contourScratch;
    std::optional<bool> contourGpuSupported;
    bool                contourUnavailable = false;

    // Per-monitor generation counter, incremented when the scene behind layers
    // changes on that monitor. Layer surfaces compare to their cached value to
    // skip redundant blur work. Per-monitor avoids cross-monitor feedback loops
    // where re-sampling on an idle monitor captures its own stale glass output.
    // Keyed by MONITORID rather than CMonitor* so a stale entry can never alias a
    // reallocated monitor object.
    std::unordered_map<MONITORID, uint64_t> sceneGeneration;

    uint64_t getSceneGeneration(const PHLMONITOR& mon) const {
        if (!mon)
            return 0;
        auto it = sceneGeneration.find(mon->m_id);
        return it != sceneGeneration.end() ? it->second : 0;
    }
    void bumpSceneGeneration(const PHLMONITOR& mon) {
        if (mon)
            sceneGeneration[mon->m_id]++;
    }

    // Render-order fingerprint: a per-monitor running hash folded from the
    // monitor's fade-outs and every glass-eligible window's identity/geometry/alpha
    // in z-order, compared frame to frame to catch stacking/membership changes
    // (e.g. a window closing behind a cached glass surface) that no other event
    // bumps scene generation for.
    struct SRenderFingerprint {
        size_t runningHash = 0;
        size_t lastHash    = 0;
    };
    std::unordered_map<MONITORID, SRenderFingerprint> renderFingerprints;

    // Surface-commit observation driving the layer live resample: the
    // subscriptions that discover surfaces, and one commit/destroy pair per
    // watched surface. Owned here for the same reason as `listeners`: PLUGIN_EXIT
    // must drop them before render teardown.
    struct SWatchedSurface {
        Hyprutils::Signal::CHyprSignalListener commit;
        Hyprutils::Signal::CHyprSignalListener destroy;
    };
    std::vector<Hyprutils::Signal::CHyprSignalListener>         observerListeners;
    std::unordered_map<WP<CWLSurfaceResource>, SWatchedSurface> watchedSurfaces;

    // Mirrors anySelfSampleConfigured(), refreshed with the observer. Read on every
    // watched commit, so it must stay a plain bool and not a config walk.
    bool selfSampleConfigured = false;

    // Bumped on RENDER_BEGIN, so one value per monitor frame. 0 is reserved for
    // renders we do not manage (snapshots, screencopy, overview framebuffers).
    uint64_t frameSerial = 0;

    // Hyprland renders a floating window that is allowed over fullscreen more
    // than once per frame. The redundant copy is redirected into this pass,
    // which is dropped instead of rendered.
    // sink before guard: members destruct in reverse declaration order, and the
    // guard must point m_currentPass away from sink before sink dies.
    struct SDedupeState {
        Render::CRenderPass                  sink;
        UP<Hyprutils::Utils::CScopeGuard>    guard;
        std::vector<Desktop::View::CWindow*> dropped; // identity only, never dereferenced
        // currentPass() at RENDER_PRE_WINDOW, before Hyprland redirects a transformed
        // window into its own pass: window glass goes here (see queueGlassPass)
        Render::CRenderPass*                 windowPass    = nullptr;
        bool                                 sawFullscreen = false;

        // one workspace pass
        void resetEpoch() {
            guard.reset();
            sink.clear();
            sawFullscreen = false;
        }

        // one monitor frame: `dropped` outlives the epoch, a window is rendered
        // by the pass of another visible workspace too and may only lose one copy
        void reset() {
            resetEpoch();
            dropped.clear();
            windowPass = nullptr;
        }
    } dedupe;

    // Pending re-enable of Hyprland shadows after a config reload (see main.cpp)
    UP<SEventLoopDoLaterLock> shadowFixLock;
    // One timer for every resample the live_resample_fps limit deferred (see
    // BackgroundDamageObserver). Hyprland's timer list holds its own reference,
    // so it must be removed from it, not just dropped, before the plugin unloads.
    SP<CEventLoopTimer> deferredResampleTimer;
    // X-ray: per-monitor copy of the frame as it stood before any window was
    // drawn, kept by CGlassSnapshotElement (see GlassSnapshotElement.hpp).
    struct SBackgroundSnapshot {
        SP<Render::IFramebuffer> framebuffer;
        // Framebuffer pixels that still hold this monitor's current background:
        // cut by each frame's damage at RENDER_BEGIN, refilled by each copy.
        CRegion valid;
        // Counted per monitor, so frames rendered on another monitor never age
        // this one's snapshot.
        uint64_t monitorFrames    = 0;
        uint64_t lastRequestFrame = 0;
        uint64_t queuedFrame      = 0;
    };
    std::unordered_map<MONITORID, SBackgroundSnapshot> backgroundSnapshots;

    // renderLayer hook
    CFunctionHook* renderLayerHook = nullptr;

    // `versionCheck` in `hyprctl oblio_glass status`: match, unknown or skipped
    std::string_view versionCheck = "unknown";
};

using Render::GL::g_pHyprOpenGL;

inline HANDLE                        PHANDLE = nullptr;
inline std::unique_ptr<SGlobalState> g_pGlobalState;

// Decoration registered for this window, or nullptr. Borrowed, never owned.
CGlassDecoration* glassDecorationFor(const PHLWINDOW& window);

// Turns Hyprland shadows back on if window glass is in use and they are off.
void scheduleShadowsForWindowGlass();

inline constexpr std::string_view PLUGIN_NAME        = "oblio-glass";
inline constexpr std::string_view PLUGIN_DESCRIPTION = "Oblio's glass for windows and the shell";
inline constexpr std::string_view PLUGIN_AUTHOR      = "Oblio, based on hyprglass by Hyprnux";
#ifndef OBLIO_GLASS_VERSION
#define OBLIO_GLASS_VERSION "dev"
#endif
inline constexpr std::string_view PLUGIN_VERSION     = OBLIO_GLASS_VERSION;
