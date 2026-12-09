#include "PluginConfig.hpp"
#include "Globals.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/config/ConfigManager.hpp>
#include <hyprland/src/config/lua/ConfigManager.hpp>
#include <hyprland/src/config/values/ConfigValues.hpp>
#include <hyprland/src/helpers/Color.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/debug/log/Logger.hpp>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

// ── Config registration ──────────────────────────────────────────────────────

namespace {

template <typename T, typename Default>
static void addConfigValue(HANDLE handle, const char* name, Default defaultValue) {
    HyprlandAPI::addConfigValueV2(handle,
        Config::Values::makeConfigValue<T>(name, "", defaultValue, Config::Values::valueOptions_t<T>{}));
}

} // namespace

static int handleLuaConfig(lua_State* L);
static int handleLuaShapes(lua_State* L);
static int handleLuaStyle(lua_State* L);
static int handleLuaUnstyle(lua_State* L);

// Far beyond any monitor, but small enough that scaled sums and squares in the
// shader and the box maths stay finite.
constexpr double SHAPE_LIMIT_PX = 16384.0;

// Any negative radius means a capsule.
static float clampShapeRadius(double value) {
    return value < 0.0 ? -1.0f : static_cast<float>(std::min(value, SHAPE_LIMIT_PX));
}

std::optional<EDebugMode> parseDebugMode(std::string_view value) {
    if (value == "off")          return EDebugMode::OFF;
    if (value == "hints_only")   return EDebugMode::HINTS_ONLY;
    if (value == "gl_work_only") return EDebugMode::GL_WORK_ONLY;
    return std::nullopt;
}

EDebugMode currentDebugMode() {
    if (!g_pGlobalState)
        return EDebugMode::OFF;
    return parseDebugMode(readStringConfig(g_pGlobalState->config.debugMode)).value_or(EDebugMode::OFF);
}

void registerConfig(HANDLE handle) {
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::MANAGE_WINDOW_BLUR, true);
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::SKIP_OPAQUE_WINDOWS, true);
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::BLUR_FOLD, true);

    // Performance diagnostics
    addConfigValue<Config::Values::String>(handle, ConfigKeys::DEBUG_MODE, Config::STRING{"off"});
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::DEBUG_TIMERS, false);

    // Layer surface support
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::LAYERS_ENABLED, false);
    addConfigValue<Config::Values::Float>(handle, ConfigKeys::LAYERS_MASK_THRESHOLD, Config::FLOAT{0.001});
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::LAYERS_LIVE_RESAMPLE, true);
    addConfigValue<Config::Values::Int>(handle, ConfigKeys::LAYERS_LIVE_RESAMPLE_FPS, Config::INTEGER{30});
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::LAYERS_FORCE_LIVE_RESAMPLE, false);
    addConfigValue<Config::Values::Float>(handle, ConfigKeys::LAYERS_MASK_FEATHER, Config::FLOAT{0.0});


    // Window background cache
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::WINDOWS_BACKGROUND_CACHE, true);
    addConfigValue<Config::Values::Bool>(handle, ConfigKeys::WINDOWS_LIVE_RESAMPLE, true);
    addConfigValue<Config::Values::Int>(handle, ConfigKeys::WINDOWS_LIVE_RESAMPLE_FPS, Config::INTEGER{30});

    // Lua callbacks
    HyprlandAPI::addLuaFunction(handle, "oblio_glass", "config", handleLuaConfig);
    HyprlandAPI::addLuaFunction(handle, "oblio_glass", "shapes", handleLuaShapes);
    HyprlandAPI::addLuaFunction(handle, "oblio_glass", "style", handleLuaStyle);
    HyprlandAPI::addLuaFunction(handle, "oblio_glass", "unstyle", handleLuaUnstyle);
}

// ── Config pointer initialization ────────────────────────────────────────────

template <typename T>
static auto* getStaticPtr(HANDLE /*handle*/, const char* key) {
    return reinterpret_cast<T* const*>(Config::mgr()->getConfigValue(key).dataptr);
}

static StringConfigPtr getStringPtr(HANDLE /*handle*/, const char* key) {
    const auto value = Config::mgr()->getConfigValue(key);
    return {.dataptr = value.dataptr, .type = value.type};
}

static BoolConfigPtr getBoolPtr(HANDLE /*handle*/, const char* key) {
    const auto value = Config::mgr()->getConfigValue(key);
    return {.dataptr = value.dataptr, .type = value.type};
}

void initConfigPointers(HANDLE handle, SPluginConfig& config) {
    config.manageWindowBlur  = getStaticPtr<Config::BOOL>(handle, ConfigKeys::MANAGE_WINDOW_BLUR);
    config.skipOpaqueWindows = getStaticPtr<Config::BOOL>(handle, ConfigKeys::SKIP_OPAQUE_WINDOWS);
    config.blurFold          = getStaticPtr<Config::BOOL>(handle, ConfigKeys::BLUR_FOLD);

    config.debugMode   = getStringPtr(handle, ConfigKeys::DEBUG_MODE);
    config.debugTimers = getStaticPtr<Config::BOOL>(handle, ConfigKeys::DEBUG_TIMERS);

    config.layersEnabled           = getStaticPtr<Config::BOOL>(handle, ConfigKeys::LAYERS_ENABLED);
    config.layersMaskThreshold     = getStaticPtr<Config::FLOAT>(handle, ConfigKeys::LAYERS_MASK_THRESHOLD);
    config.layersLiveResample      = getStaticPtr<Config::BOOL>(handle, ConfigKeys::LAYERS_LIVE_RESAMPLE);
    config.layersLiveResampleFps   = getStaticPtr<Config::INTEGER>(handle, ConfigKeys::LAYERS_LIVE_RESAMPLE_FPS);
    config.layersForceLiveResample = getStaticPtr<Config::BOOL>(handle, ConfigKeys::LAYERS_FORCE_LIVE_RESAMPLE);
    config.layersMaskFeather       = getStaticPtr<Config::FLOAT>(handle, ConfigKeys::LAYERS_MASK_FEATHER);


    config.windowsBackgroundCache = getStaticPtr<Config::BOOL>(handle, ConfigKeys::WINDOWS_BACKGROUND_CACHE);
    config.windowsLiveResample    = getStaticPtr<Config::BOOL>(handle, ConfigKeys::WINDOWS_LIVE_RESAMPLE);
    config.windowsLiveResampleFps = getStaticPtr<Config::INTEGER>(handle, ConfigKeys::WINDOWS_LIVE_RESAMPLE_FPS);
}

// ── Styles ───────────────────────────────────────────────────────────────────

// Set by every oblio_glass.* call, cleared before each reload.
static bool s_oblioGlassCalledThisReload = false;

// A reload that fails its syntax check emits config.reloaded without resetting the config values
// or running any oblio_glass.* call: committing the empty pending lists would wipe what the last good
// reload set. A reload that ran the user's calls commits them even if it ended in an error, as
// the values it applied stay applied.
static bool keepCommittedState() {
    return !s_oblioGlassCalledThisReload && !Config::mgr()->configVerifPassed();
}

void commitPendingStyles() {
    if (!g_pGlobalState) return;
    auto& state = *g_pGlobalState;
    if (keepCommittedState())
        return;
    if (state.styles != state.pendingStyles) {
        state.styles = std::move(state.pendingStyles);
        state.stylesEpoch++;
        for (const auto& monitor : State::monitorState()->monitors()) {
            state.bumpSceneGeneration(monitor);
            g_pHyprRenderer->damageMonitor(monitor);
        }
    }
    state.pendingStyles.clear();
}

// ── Lua config handler ──────────────────────────────────────────────────────
// oblio_glass.config({...}) forwards to a single hl.config({ plugin = { oblio_glass = ... } }).
// Keys are validated first so unknown options are reported with the user's file and line instead of '[C]'.
// Lua errors longjmp, so they are raised only while no C++ object lives in our frames.

// The Lua manager is the only config manager, and these callbacks run from its Lua state.
static Config::Lua::CConfigManager& luaConfigManager() {
    return static_cast<Config::Lua::CConfigManager&>(*Config::mgr());
}

// "file:line" of the user's code calling the running oblio_glass.* function (stack level 1), empty when unknown.
static std::string callerLocation(lua_State* L) {
    lua_Debug ar{};
    if (!lua_getstack(L, 1, &ar) || !lua_getinfo(L, "Sl", &ar) || ar.currentline <= 0)
        return {};

    // A file chunk is named "@path"; a hyprctl eval chunk is named by its whole code, which short_src truncates
    const char* source = ar.source && *ar.source == '@' ? ar.source + 1 : ar.short_src;
    return std::format("{}:{}", source, ar.currentline);
}

// For oblio_glass.preset and oblio_glass.layer, whose C++ objects a Lua error would unwind past:
// the message goes to the error list `hyprctl configerrors` shows and the call carries on.
static void reportLuaError(lua_State* L, std::string_view function, const std::string& message) {
    const std::string where = callerLocation(L);
    luaConfigManager().addError(std::format("{}{}oblio_glass.{}: {}", where, where.empty() ? "" : ": ", function, message));
}

struct SLuaConfigContext {
    lua_State*                                       L;
    Config::Lua::CConfigManager&                     luaMgr;
    std::string                                      where;
    std::vector<std::pair<std::string, std::string>> applied; // {option path, dotted key}

    void report(const std::string& msg) const {
        luaMgr.addError(where.empty() ? "oblio_glass.config: " + msg : where + ": oblio_glass.config: " + msg);
    }
};

// Copies the known options of the table at srcIdx into the table at dstIdx (absolute indices).
static void copyValidatedTable(SLuaConfigContext& ctx, int srcIdx, int dstIdx, const std::string& dottedPrefix, int depth = 0) {
    lua_State* L = ctx.L;
    // options are at most three levels deep; the cap also ends self-referencing tables
    if (depth > 4 || !lua_checkstack(L, 5)) {
        ctx.report(dottedPrefix.empty() ? std::string{"nesting too deep"} : std::format("nesting too deep in '{}'", dottedPrefix));
        return;
    }

    lua_pushnil(L);
    while (lua_next(L, srcIdx) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING) {
            ctx.report(dottedPrefix.empty() ? std::string{"ignoring non-string key"} : std::format("ignoring non-string key in '{}'", dottedPrefix));
            lua_pop(L, 1);
            continue;
        }

        // same normalisation as Hyprland's luaConfigValueName
        std::string key = lua_tostring(L, -2);
        std::replace(key.begin(), key.end(), ':', '.');
        std::replace(key.begin(), key.end(), '-', '_');
        const std::string dotted = dottedPrefix.empty() ? key : dottedPrefix + "." + key;

        std::string optionPath = "plugin:oblio_glass:" + dotted;
        std::replace(optionPath.begin(), optionPath.end(), '.', ':');
        const bool known = Config::mgr()->getConfigValue(optionPath).dataptr != nullptr;
        const bool table = lua_istable(L, -1);

        if (!known) {
            if (table) {
                lua_newtable(L);
                const int subDst = lua_gettop(L);
                copyValidatedTable(ctx, subDst - 1, subDst, dotted, depth + 1);
                lua_setfield(L, dstIdx, key.c_str());
            } else {
                ctx.report(std::format("unknown option '{}'", dotted));
            }
        } else if (table) {
            ctx.report(std::format("option '{}' expects a value, not a table", dotted));
        } else {
            lua_pushvalue(L, -1);
            lua_setfield(L, dstIdx, key.c_str());
            ctx.applied.emplace_back(std::move(optionPath), dotted);
        }
        lua_pop(L, 1);
    }
}

// Stack on entry: [T, ..., hl, config]. Returns true with [T, ..., hl], or false with the error message on top.
static bool forwardLuaConfig(lua_State* L) {
    SLuaConfigContext ctx{.L = L, .luaMgr = luaConfigManager(), .where = callerLocation(L), .applied = {}};

    lua_newtable(L); // root
    lua_newtable(L); // plugin
    lua_newtable(L); // oblio_glass
    copyValidatedTable(ctx, 1, lua_gettop(L), "");
    lua_setfield(L, -2, "oblio_glass");
    lua_setfield(L, -2, "plugin");

    const std::string errorsBefore = ctx.luaMgr.getErrors();
    if (lua_pcall(L, 1, 0, 0) != LUA_OK)
        return false;

    // hl.config reports type and range errors itself; only look for silent no-ops while the config file is parsed.
    if (!ctx.luaMgr.isDynamicParse() && ctx.luaMgr.getErrors() == errorsBefore) {
        for (const auto& [optionPath, dotted] : ctx.applied) {
            if (!Config::mgr()->getConfigValue(optionPath).setByUser)
                ctx.report(std::format("option '{}' was not applied", dotted));
        }
    }
    return true;
}

static int handleLuaConfig(lua_State* L) {
    s_oblioGlassCalledThisReload = true;

    if (lua_gettop(L) < 1 || !lua_istable(L, 1))
        return luaL_error(L, "oblio_glass.config: expected a table");

    lua_getglobal(L, "hl");
    if (!lua_istable(L, -1))
        return luaL_error(L, "oblio_glass.config: hl.config is not available");
    lua_getfield(L, -1, "config");
    if (!lua_isfunction(L, -1))
        return luaL_error(L, "oblio_glass.config: hl.config is not available");

    if (!forwardLuaConfig(L))
        return lua_error(L);
    lua_pop(L, 1); // hl
    return 0;
}

// ── Lua preset handler ──────────────────────────────────────────────────────

static std::optional<double> luaFiniteNumber(lua_State* L, int index) {
    if (lua_isnumber(L, index)) {
        const double value = lua_tonumber(L, index);
        if (std::isfinite(value))
            return value;
    }
    return std::nullopt;
}

// Live calls (og.style, og.unstyle, og.shapes) answer true, or false and what was wrong, which they
// also log. Never Hyprland's config error list: its banner outlives the error.
static int luaResult(lua_State* L, std::string_view function, const std::string& error) {
    if (error.empty()) {
        lua_pushboolean(L, 1);
        return 1;
    }
    const std::string message = std::format("oblio_glass.{}: {}", function, error);
    Log::logger->log(Log::ERR, "oblio_glass", message);
    lua_pushboolean(L, 0);
    lua_pushstring(L, message.c_str());
    return 2;
}

// Cached samples were blurred with the old look: take new ones.
static void invalidateAllGlass() {
    for (const auto& monitor : State::monitorState()->monitors()) {
        g_pGlobalState->bumpSceneGeneration(monitor);
        g_pHyprRenderer->damageMonitor(monitor);
    }
}

// og.style(id, { every STYLE_FIELDS key = a number }): adds or replaces a style, at once. A restyle
// that changes nothing invalidates nothing. settings.lua declares the styles again on each reload,
// which then keeps exactly those.
static int handleLuaStyle(lua_State* L) {
    s_oblioGlassCalledThisReload = true;
    if (lua_gettop(L) != 2 || lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2))
        return luaResult(L, "style", "expected og.style(id, { field = number, ... })");
    const std::string id = lua_tostring(L, 1);
    if (id.empty())
        return luaResult(L, "style", "the id is empty");

    std::vector<std::pair<std::string_view, double>> fields;
    fields.reserve(STYLE_FIELDS.size());
    std::string error;
    lua_pushnil(L);
    while (lua_next(L, 2) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING) {
            error = "a key is not a string";
        } else {
            const std::string_view key = lua_tostring(L, -2);
            const auto             name = std::ranges::find(STYLE_FIELDS, key);
            if (name == STYLE_FIELDS.end())
                error = std::format("unknown field '{}'", key);
            else if (!lua_isnumber(L, -1))
                error = std::format("'{}' is not a number", key);
            else
                fields.emplace_back(*name, lua_tonumber(L, -1));
        }
        lua_pop(L, 1);
        if (!error.empty()) {
            lua_pop(L, 1);
            break;
        }
    }
    if (!error.empty())
        return luaResult(L, "style", std::format("'{}': {}", id, error));
    const auto style = parseStyle(fields);
    if (!style)
        return luaResult(L, "style", std::format("'{}': {}", id, style.error()));
    if (!g_pGlobalState)
        return luaResult(L, "style", "not loaded");

    auto& state = *g_pGlobalState;
    state.pendingStyles.insert_or_assign(id, *style);
    const auto it = state.styles.find(id);
    if (it != state.styles.end() && it->second == *style)
        return luaResult(L, "style", "");
    if (it != state.styles.end())
        it->second = *style; // handles point at it: they see the new values
    else {
        state.styles.emplace(id, *style);
        state.stylesEpoch++;
    }
    invalidateAllGlass();
    return luaResult(L, "style", "");
}

// og.unstyle(id): the style is gone; glass that named it draws in DEFAULT_STYLE until it names another.
static int handleLuaUnstyle(lua_State* L) {
    s_oblioGlassCalledThisReload = true;
    if (lua_gettop(L) != 1 || lua_type(L, 1) != LUA_TSTRING)
        return luaResult(L, "unstyle", "expected og.unstyle(id)");
    if (!g_pGlobalState)
        return luaResult(L, "unstyle", "not loaded");
    auto&            state = *g_pGlobalState;
    const std::string_view id = lua_tostring(L, 1);
    if (const auto it = state.pendingStyles.find(id); it != state.pendingStyles.end())
        state.pendingStyles.erase(it);
    const auto it = state.styles.find(id);
    if (it == state.styles.end())
        return luaResult(L, "unstyle", std::format("no style '{}'", id));
    state.styles.erase(it);
    state.stylesEpoch++;
    invalidateAllGlass();
    return luaResult(L, "unstyle", "");
}

// One shape: { x =, y =, w =, h =, radius = r | { tl, tr, br, bl }, strength = 0..1 }, layer-local
// logical px (a negative radius: a capsule).
static std::string readShape(lua_State* L, int t, SGlassShape& shape) {
    const auto number = [&](const char* key, float& out) -> std::string {
        lua_getfield(L, t, key);
        const bool ok = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
        if (ok)
            out = static_cast<float>(std::clamp(lua_tonumber(L, -1), -SHAPE_LIMIT_PX, SHAPE_LIMIT_PX));
        lua_pop(L, 1);
        return ok ? std::string{} : std::format("'{}' is not a finite number", key);
    };
    for (const auto& [key, out] : {std::pair<const char*, float*>{"x", &shape.x}, {"y", &shape.y}, {"w", &shape.w}, {"h", &shape.h}, {"strength", &shape.strength}})
        if (auto error = number(key, *out); !error.empty())
            return error;
    shape.strength = std::clamp(shape.strength, 0.0f, 1.0f);

    std::string error;
    lua_getfield(L, t, "radius");
    if (lua_istable(L, -1)) {
        const int r = lua_gettop(L);
        for (int c = 0; c < 4 && error.empty(); c++) {
            lua_rawgeti(L, r, c + 1);
            if (lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)))
                shape.radii[c] = clampShapeRadius(lua_tonumber(L, -1));
            else
                error = "'radius' must be a number or { tl, tr, br, bl }";
            lua_pop(L, 1);
        }
    } else if (lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1))) {
        shape.radii.fill(clampShapeRadius(lua_tonumber(L, -1)));
    } else {
        error = "'radius' must be a number or { tl, tr, br, bl }";
    }
    lua_pop(L, 1);
    return error;
}

// og.shapes(ns, monitor, { shape, ... }, styleId): the layer's glass on that monitor ("" or nil: on
// every monitor without its own), drawn in that style; replaces what was sent before, live.
// og.shapes(ns, monitor): no glass there any more. Shapes with no area are skipped; past
// MAX_SHAPES the rest are dropped and the call answers false.
static int handleLuaShapes(lua_State* L) {
    const int args = lua_gettop(L);
    if (args < 1 || lua_type(L, 1) != LUA_TSTRING)
        return luaResult(L, "shapes", "expected og.shapes(namespace, monitor, shapes, styleId)");
    if (args >= 2 && !lua_isnil(L, 2) && lua_type(L, 2) != LUA_TSTRING)
        return luaResult(L, "shapes", "the monitor must be a name, \"\" or nil");
    const std::string ns          = lua_tostring(L, 1);
    const std::string monitorName = args >= 2 && lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
    const bool        remove      = args < 3 || lua_isnil(L, 3);
    if (!remove && (!lua_istable(L, 3) || args < 4 || lua_type(L, 4) != LUA_TSTRING))
        return luaResult(L, "shapes", "expected og.shapes(namespace, monitor, { shapes }, styleId) or og.shapes(namespace, monitor)");
    if (!g_pGlobalState)
        return luaResult(L, "shapes", "not loaded");

    std::vector<SGlassShape> shapes;
    std::string              warning;
    if (!remove) {
        const auto count = static_cast<lua_Integer>(lua_rawlen(L, 3));
        for (lua_Integer i = 1; i <= count; i++) {
            if (static_cast<int>(shapes.size()) >= GlassRenderer::MAX_SHAPES) {
                warning = std::format("{} shapes for '{}', the first {} drawn", count, ns, GlassRenderer::MAX_SHAPES);
                break;
            }
            lua_rawgeti(L, 3, i);
            SGlassShape shape;
            std::string error = lua_istable(L, -1) ? readShape(L, lua_gettop(L), shape) : std::string("not a table");
            lua_pop(L, 1);
            if (!error.empty())
                return luaResult(L, "shapes", std::format("shape {} of '{}': {}", i, ns, error));
            if (shape.w > 0 && shape.h > 0)
                shapes.push_back(shape);
        }
    }

    auto& byNamespace = g_pGlobalState->layerShapes;
    if (!shapes.empty()) {
        auto& entry  = byNamespace[ns][monitorName];
        entry.shapes = std::move(shapes);
        entry.style  = lua_tostring(L, 4);
    } else if (const auto it = byNamespace.find(ns); it != byNamespace.end()) {
        it->second.erase(monitorName);
        if (it->second.empty())
            byNamespace.erase(it);
    }

    // repaint only the layers these shapes belong to (they come every frame while the shell
    // animates); a layer drawn with glass for the first time has no state yet: whole monitors then
    bool damaged = false;
    for (const auto& [_, state] : g_pGlobalState->layerSurfaces) {
        const auto layer = state ? state->getLayerSurface() : nullptr;
        if (!layer || layer->m_namespace != ns)
            continue;
        if (const auto monitor = layer->m_monitor.lock(); !monitorName.empty() && (!monitor || monitor->m_name != monitorName))
            continue;
        if (const auto box = state->globalBox()) {
            g_pHyprRenderer->damageBox(*box);
            damaged = true;
        }
    }
    if (!damaged)
        for (const auto& monitor : State::monitorState()->monitors())
            g_pHyprRenderer->damageMonitor(monitor);
    return luaResult(L, "shapes", warning);
}

void beginConfigReload() {
    if (g_pGlobalState)
        g_pGlobalState->pendingStyles.clear();
    s_oblioGlassCalledThisReload = false;
}

void validateConfig() {
    if (!g_pGlobalState) return;

    const auto& config = g_pGlobalState->config;

    const auto debugMode = readStringConfig(config.debugMode);
    if (!parseDebugMode(debugMode)) {
        HyprlandAPI::addNotificationV2(PHANDLE, {
            {"text", std::string("[oblio_glass] Invalid debug.mode '") + std::string(debugMode) + "', expected 'off', 'hints_only', or 'gl_work_only'. Falling back to 'off'."},
            {"time", (uint64_t)5000},
            {"color", CHyprColor{1.0, 0.8, 0.2, 1.0}},
        });
    }
}
