#pragma once

#include "Config.hpp"
#include "Diagnostics.hpp"
#include "GlassLayerSurface.hpp"
#include "RenderLayerHook.hpp"
#include "Shaders.hpp"
#include "Shapes.hpp"
#include "Style.hpp"

#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/SharedDefs.hpp>
#include <hyprutils/signal/Listener.hpp>
#include <hyprutils/utils/ScopeGuard.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

class CGlassDecoration;

// Everything the plugin holds: made in PLUGIN_INIT, gone after PLUGIN_EXIT.
struct SGlobalState {
    using Listener = Hyprutils::Signal::CHyprSignalListener;

    SPluginConfig       config;
    CShaders            shaders;
    CRenderLayerHook    renderLayerHook;
    Diagnostics::SState diagnostics;

    // `versionCheck` in `hyprctl oblio_glass status`: match, unknown or skipped
    std::string_view versionCheck = "unknown";
    // reportRenderError() speaks once
    bool             renderErrorReported = false;

    std::vector<Listener> listeners;

    // --- What the shell asked for (LuaApi.cpp)

    // og.style: the styles in use, and the ones the config reload going on has declared, which
    // replace them when it is done. stylesEpoch changes when a name is added or dropped (CStyleHandle).
    StyleMap styles;
    StyleMap pendingStyles;
    uint64_t stylesEpoch = 1;
    // a config reload that failed before it ran any og.* call keeps the styles there are
    bool     calledThisReload = false;

    // og.shapes: layer namespace -> monitor name ("": every monitor without its own) -> its shapes
    StringMap<StringMap<SLayerShapes>> layerShapes;

    // --- What has glass

    std::vector<WP<CGlassDecoration>>                                                     decorations;
    // shared: a pass element keeps its layer's state to the end of the frame
    std::unordered_map<Desktop::View::CLayerSurface*, std::shared_ptr<CGlassLayerSurface>> layers;

    // --- What is behind it

    struct SMonitorState {
        // Changes when what is drawn on the monitor does: a sample taken at another one is stale.
        // Never the same for two monitors, nor for one that went and came back.
        uint64_t generation = 0;
        // The windows on it, hashed in drawing order: this frame's so far, and the last frame's
        size_t hash     = 0;
        size_t lastHash = 0;
        // What a glassed layer is drawn into before its composite: one after another, never nested
        SP<Render::IFramebuffer> layerFramebuffer;
    };
    std::unordered_map<MONITORID, SMonitorState> monitors;

    SMonitorState& monitorState(MONITORID id);
    void           sceneChanged(const PHLMONITOR& monitor);
    // every sample is stale: a style changed, a monitor's mode or scale did
    void           allScenesChanged();
    void           forgetMonitor(const PHLMONITOR& monitor);

    // the blur's second framebuffer: one draw after another shares it
    SP<Render::IFramebuffer> blurFramebuffer;

    // Surface commits (BackgroundDamageObserver.cpp)
    struct SWatchedSurface {
        Listener commit;
        Listener destroy;
    };
    std::vector<Listener>                                       observerListeners;
    std::unordered_map<WP<CWLSurfaceResource>, SWatchedSurface> watchedSurfaces;
    // Hyprland's timer list holds it too: to be removed there
    SP<CEventLoopTimer>                                         deferredResampleTimer;

    Vector2D lastPointer{-1e9, -1e9};

    // --- This monitor frame

    // one per monitor frame; 0 is for renders that are not one (snapshots, screencopy)
    uint64_t                                   frameSerial = 0;
    // in the monitor's hash already: Hyprland draws some windows twice
    std::vector<const Desktop::View::CWindow*> hashedWindows;

    // Hyprland draws a floating window over a fullscreen one twice; a glassed one's first copy is
    // drawn into `sink`, which nothing draws (WindowGlass.cpp).
    struct SDedupe {
        // before guard: which must end its redirect into it first
        Render::CRenderPass                        sink;
        UP<Hyprutils::Utils::CScopeGuard>          guard;
        std::vector<const Desktop::View::CWindow*> dropped;
        // the pass the window is drawn in, before Hyprland redirects a transformed one into its own
        Render::CRenderPass*                       windowPass    = nullptr;
        bool                                       sawFullscreen = false;

        // one workspace
        void resetEpoch() {
            guard.reset();
            sink.clear();
            sawFullscreen = false;
        }
        // one monitor frame: a window may lose one copy in all its workspaces' passes
        void reset() {
            resetEpoch();
            dropped.clear();
            windowPass = nullptr;
        }
    } dedupe;

    // The shapes of a layer on a monitor: its own monitor's first, then the every-monitor ones.
    [[nodiscard]] const SLayerShapes* findLayerShapes(std::string_view ns, std::string_view monitor) const;

  private:
    uint64_t m_lastGeneration = 0;
};

// Set by Hyprland's loader, once, for as long as the plugin is loaded.
inline HANDLE                        PHANDLE = nullptr;
// Null in a paused copy: a working one never draws, listens or answers without it.
inline std::unique_ptr<SGlobalState> g_state;

// Something a frame could not clean up, told once.
void reportRenderError(std::string_view what);

inline constexpr std::string_view PLUGIN_NAME        = "oblio-glass";
inline constexpr std::string_view PLUGIN_DESCRIPTION = "Oblio's glass for windows and the shell";
inline constexpr std::string_view PLUGIN_AUTHOR      = "Oblio, based on hyprglass by Hyprnux";
#ifndef OBLIO_GLASS_VERSION
#define OBLIO_GLASS_VERSION "dev"
#endif
inline constexpr std::string_view PLUGIN_VERSION     = OBLIO_GLASS_VERSION;
