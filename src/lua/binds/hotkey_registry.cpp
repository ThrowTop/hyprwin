#include "lua/binds/hotkey_registry.hpp"

#include <format>

namespace lua {

void HotkeyRegistry::Clear(lua_State* state) noexcept {
    for (const auto& [id, ref] : m_refs) {
        UnregisterHotKey(nullptr, id);
        luaL_unref(state, LUA_REGISTRYINDEX, ref);
    }
    m_refs.clear();
}

bool HotkeyRegistry::Add(lua_State* state, const Hotkey& hotkey, int functionIndex, std::string& error) {
    const int id = Id(hotkey);
    const auto existing = m_refs.find(id);
    if (existing == m_refs.end() && RegisterHotKey(nullptr, id, hotkey.modifiers | MOD_NOREPEAT, hotkey.vk) == FALSE) {
        const DWORD code = GetLastError();
        error = code == ERROR_HOTKEY_ALREADY_REGISTERED ? "already registered by another program" : std::format("RegisterHotKey failed with error {}", code);
        return false;
    }

    lua_pushvalue(state, functionIndex);
    const int ref = luaL_ref(state, LUA_REGISTRYINDEX);
    if (existing != m_refs.end()) {
        luaL_unref(state, LUA_REGISTRYINDEX, existing->second);
        existing->second = ref;
    } else {
        m_refs.emplace(id, ref);
    }
    return true;
}

int HotkeyRegistry::Find(int id) const noexcept {
    const auto it = m_refs.find(id);
    return it == m_refs.end() ? LUA_NOREF : it->second;
}

} // namespace lua
