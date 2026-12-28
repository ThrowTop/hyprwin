#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include <windows.h>

namespace win {

bool SetClipboardText(std::wstring_view text, HWND owner = nullptr) noexcept;
void ShowMessageBoxAsync(std::wstring text, std::wstring title, UINT flags) noexcept;
// Empty when the user cancels.
[[nodiscard]] std::filesystem::path PickFolder(const wchar_t* title, const std::filesystem::path& current);

} // namespace win
