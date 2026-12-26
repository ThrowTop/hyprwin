#pragma once

#include <string>
#include <unordered_map>

#include <lua.hpp>
#include <windows.h>

namespace lua {

struct Hotkey {
    UINT vk = 0;
    UINT modifiers = 0; // MOD_SHIFT, MOD_CONTROL, MOD_ALT
};

// RegisterHotKey binds a hotkey to the calling thread, so every member must run on KB-D.
class HotkeyRegistry {
  public:
    HotkeyRegistry() = default;
    ~HotkeyRegistry() = default;

    HotkeyRegistry(const HotkeyRegistry&) = delete;
    HotkeyRegistry& operator=(const HotkeyRegistry&) = delete;

    void Clear(lua_State* state) noexcept;
    bool Add(lua_State* state, const Hotkey& hotkey, int functionIndex, std::string& error);
    [[nodiscard]] int Find(int id) const noexcept;

    // The id is the combination itself. A WM_HOTKEY still queued across a reload
    // can therefore never run the callback of a different key.
    [[nodiscard]] static constexpr int Id(const Hotkey& hotkey) noexcept {
        return static_cast<int>((hotkey.modifiers << 8) | hotkey.vk);
    }
    [[nodiscard]] static constexpr Hotkey FromId(int id) noexcept {
        return {.vk = static_cast<UINT>(id) & 0xFF, .modifiers = static_cast<UINT>(id) >> 8};
    }

  private:
    std::unordered_map<int, int> m_refs;
};

} // namespace lua
