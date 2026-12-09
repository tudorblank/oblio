#pragma once

// hl.plugin.oblio_glass.{style, unstyle, shapes}
namespace LuaApi {

void registerFunctions();

// Around a config reload: the styles it declares replace the ones there were.
void beginReload();
void endReload();

} // namespace LuaApi
