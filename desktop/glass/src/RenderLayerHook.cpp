#include "RenderLayerHook.hpp"
#include "Geometry.hpp"
#include "PassElements.hpp"
#include "GlassLayerSurface.hpp"
#include "GlobalState.hpp"
#include "Notify.hpp"

#include <hyprland/src/desktop/rule/layerRule/LayerRuleApplicator.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/helpers/time/Time.hpp>
#include <hyprland/src/managers/SessionLockManager.hpp>
#include <hyprland/src/render/pass/Pass.hpp>
#include <hyprland/src/render/Renderer.hpp>

#include <dlfcn.h>
#include <memory>
#include <string_view>

namespace {

using FRenderLayer = void (*)(Render::IHyprRenderer*, Render::CRenderContext&, PHLLS, PHLMONITOR, const Time::steady_tp&, bool, bool, bool);

// renderLayer() of Hyprland 0.57: a mangled name carries the whole signature, so a match is
// exactly the function this was written for.
constexpr auto RENDER_LAYER =
    "_ZN6Render13IHyprRenderer11renderLayerERNS_14CRenderContextEN9Hyprutils6Memory14CSharedPointerIN7Desktop4View13CLayerSurfaceEEENS5_IN7Monitor8CMonitorEEERKNSt6chrono10time_"
    "pointINSD_3_V212steady_clockENSD_8durationIlSt5ratioILl1ELl1000000000EEEEEEbbb";
constexpr std::string_view RENDER_LAYER_DEMANGLED =
    "Render::IHyprRenderer::renderLayer(Render::CRenderContext&, Hyprutils::Memory::CSharedPointer<Desktop::View::CLayerSurface>, "
    "Hyprutils::Memory::CSharedPointer<Monitor::CMonitor>, std::chrono::time_point<std::chrono::_V2::steady_clock, "
    "std::chrono::duration<long, std::ratio<1l, 1000000000l> > > const&, bool, bool, bool)";

// dlsym first: findFunctionsByName() runs nm on the Hyprland binary. A symbol of that name from any
// other loaded file is not Hyprland's.
void* findRenderLayer() {
    Dl_info hyprland{}, symbol{};
    void*   address = dlsym(RTLD_DEFAULT, RENDER_LAYER);
    if (address && dladdr(reinterpret_cast<void*>(&HyprlandAPI::findFunctionsByName), &hyprland) && dladdr(address, &symbol) && symbol.dli_fbase == hyprland.dli_fbase)
        return address;
    for (const auto& match : HyprlandAPI::findFunctionsByName(PHANDLE, "renderLayer"))
        if (match.demangled == RENDER_LAYER_DEMANGLED)
            return match.address;
    return nullptr;
}

// While the session is locked a frame offers every layer twice, and Hyprland draws it in one of
// them: glass queued for the other would paint over the lock screen.
bool skippedForLock(const PHLLS& layer, bool lockscreen) {
    const bool aboveLock = layer->m_ruleApplicator->aboveLock().valueOrDefault();
    return lockscreen ? !aboveLock : aboveLock && g_pSessionLockManager && g_pSessionLockManager->isSessionLocked();
}

// The glass to draw under a layer; nullptr for none.
std::shared_ptr<CGlassLayerSurface> glassOf(const Render::CRenderContext& ctx, const PHLLS& layer, bool popups, bool lockscreen) {
    // a snapshot starts empty: the glass would bake black into a closing layer's
    if (popups || !layer || ctx.m_renderingSnapshot || Geometry::isForeignRender(ctx) || skippedForLock(layer, lockscreen))
        return nullptr;
    if (!g_state->config.layersEnabled->value() || !layer->mapped() || layer->alpha().getTotal() < 0.001f)
        return nullptr;
    const auto monitor = layer->m_monitor.lock();
    if (!g_state->findLayerShapes(layer->m_namespace, monitor ? std::string_view(monitor->m_name) : std::string_view{}))
        return nullptr;
    auto& state = g_state->layers[layer.get()];
    if (!state || state->layer() != layer)
        state = std::make_shared<CGlassLayerSurface>(layer);
    return state;
}

// By value, as Hyprland's own: the signature is renderLayer's.
// NOLINTNEXTLINE(performance-unnecessary-value-param)
void hkRenderLayer(Render::IHyprRenderer* renderer, Render::CRenderContext& ctx, PHLLS layer, PHLMONITOR monitor, const Time::steady_tp& now, bool popups,
                   bool lockscreen, bool workspaceScene) {
    const auto original = reinterpret_cast<FRenderLayer>(g_state->renderLayerHook.original());
    const auto state    = glassOf(ctx, layer, popups, lockscreen);
    if (!state) {
        original(renderer, ctx, layer, monitor, now, popups, lockscreen, workspaceScene);
        return;
    }
    const float alpha = layer->alpha().getTotal();
    g_pHyprRenderer->currentPass(ctx).add(makeUnique<CGlassLayerSampleElement>(state));
    original(renderer, ctx, layer, monitor, now, popups, lockscreen, workspaceScene);
    g_pHyprRenderer->currentPass(ctx).add(makeUnique<CGlassLayerCompositeElement>(state, alpha));
    state->damageIfMoved();
}

} // namespace

CRenderLayerHook::~CRenderLayerHook() {
    remove();
}

void CRenderLayerHook::install() {
    void* const address = findRenderLayer();
    if (address)
        m_hook = HyprlandAPI::createFunctionHook(PHANDLE, address, reinterpret_cast<void*>(hkRenderLayer));
    // only hook() tells that another plugin holds the address
    if (m_hook && !m_hook->hook())
        remove();
    if (!m_hook)
        notify(ENotice::Warning, address ? "could not hook renderLayer (another plugin?): no glass on layers" : "renderLayer not found: no glass on layers");
}

void CRenderLayerHook::remove() {
    if (m_hook)
        HyprlandAPI::removeFunctionHook(PHANDLE, m_hook);
    m_hook = nullptr;
}
