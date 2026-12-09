#include "LuaApi.hpp"
#include "GlassLayerSurface.hpp"
#include "GlobalState.hpp"
#include "Shapes.hpp"
#include "Style.hpp"

#include <hyprland/src/config/ConfigManager.hpp>
#include <hyprland/src/config/lua/ConfigManager.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/state/MonitorState.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

// Lua runs these only while the plugin is loaded: g_state is there.

namespace {

// They answer true, or false and what was wrong, which is logged too. Never a Lua error, which jumps
// over our destructors, nor Hyprland's error list, whose banner outlives the error.
int luaResult(lua_State* L, std::string_view function, const std::string& error) {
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

// og.style(id, { every STYLE_FIELDS key = a number }): adds or replaces a style, at once. A restyle
// that changes nothing invalidates nothing. settings.lua declares the styles again on each reload,
// which then keeps exactly those.
int handleLuaStyle(lua_State* L) {
    g_state->calledThisReload = true;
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
            const auto* const      field = styleField(key);
            if (!field)
                error = std::format("unknown field '{}'", key);
            else if (!lua_isnumber(L, -1))
                error = std::format("'{}' is not a number", key);
            else
                fields.emplace_back(field->key, lua_tonumber(L, -1));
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

    auto& state = *g_state;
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
    state.allScenesChanged();
    return luaResult(L, "style", "");
}

// og.unstyle(id): the style is gone; glass that named it draws in DEFAULT_STYLE until it names another.
int handleLuaUnstyle(lua_State* L) {
    g_state->calledThisReload = true;
    if (lua_gettop(L) != 1 || lua_type(L, 1) != LUA_TSTRING)
        return luaResult(L, "unstyle", "expected og.unstyle(id)");
    auto&            state = *g_state;
    const std::string_view id = lua_tostring(L, 1);
    if (const auto it = state.pendingStyles.find(id); it != state.pendingStyles.end())
        state.pendingStyles.erase(it);
    const auto it = state.styles.find(id);
    if (it == state.styles.end())
        return luaResult(L, "unstyle", std::format("no style '{}'", id));
    state.styles.erase(it);
    state.stylesEpoch++;
    state.allScenesChanged();
    return luaResult(L, "unstyle", "");
}

// One shape: { x =, y =, w =, h =, radius = r | { tl, tr, br, bl }, strength = 0..1 }, layer-local
// logical px (a negative radius: a capsule).
std::string readShape(lua_State* L, int t, SGlassShape& shape) {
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
int handleLuaShapes(lua_State* L) {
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

    std::vector<SGlassShape> shapes;
    std::string              warning;
    if (!remove) {
        const auto count = static_cast<lua_Integer>(lua_rawlen(L, 3));
        for (lua_Integer i = 1; i <= count; i++) {
            if (static_cast<int>(shapes.size()) >= MAX_SHAPES) {
                warning = std::format("{} shapes for '{}', the first {} drawn", count, ns, MAX_SHAPES);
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

    auto& byNamespace = g_state->layerShapes;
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
    for (const auto& [_, state] : g_state->layers) {
        const auto layer = state ? state->layer() : nullptr;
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

} // namespace

void LuaApi::registerFunctions() {
    const auto add = [](const char* name, int (*function)(lua_State*)) { HyprlandAPI::addLuaFunction(PHANDLE, "oblio_glass", name, function); };
    add("style", handleLuaStyle);
    add("unstyle", handleLuaUnstyle);
    add("shapes", handleLuaShapes);
}

void LuaApi::beginReload() {
    g_state->pendingStyles.clear();
    g_state->calledThisReload = false;
}

void LuaApi::endReload() {
    auto& state = *g_state;
    // A config that failed its syntax check ran nothing: the styles stay. One that failed after
    // its og.* calls keeps what they set, as it keeps its other values.
    if (!state.calledThisReload && !Config::mgr()->configVerifPassed())
        return;
    if (state.styles != state.pendingStyles) {
        state.styles = std::exchange(state.pendingStyles, {});
        state.stylesEpoch++;
        state.allScenesChanged();
    }
    state.pendingStyles.clear();
}
