#pragma once

#include <windows.h>

namespace update {

enum class Result : int {
    UpToDate,
    Installed,
    Unreachable,
    DownloadFailed,
    ExtractFailed,
    InstallFailed,
};

// Runs Install() in a second, short-lived HyprWin, so neither the network libraries
// nor their threads stay in this one. It answers with WM_TRAY_UPDATE to reply_window.
bool StartHelper(HWND reply_window, bool manual) noexcept;

// Replaces the program files if GitHub has a newer release. A loaded file can be
// renamed but not overwritten, so the running HyprWin keeps the old ones until it restarts.
Result Install() noexcept;

void RemoveOldFiles() noexcept;
bool StartNewProcess() noexcept;

} // namespace update
