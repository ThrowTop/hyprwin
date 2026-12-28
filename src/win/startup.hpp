#pragma once

namespace win {

inline constexpr char kStartupTaskArgument[] = "--from-task";

// The scheduled task that starts this program elevated at sign-in, without a UAC prompt.
[[nodiscard]] bool IsStartupEnabled() noexcept;
[[nodiscard]] bool SetStartupEnabled(bool enabled) noexcept;
// Works without elevation, so a manual start needs no UAC prompt either.
[[nodiscard]] bool RunStartupTask() noexcept;

} // namespace win
