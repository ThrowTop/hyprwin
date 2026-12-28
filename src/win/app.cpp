#include "win/app.hpp"

#include <system_error>

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include "win/startup.hpp"

namespace win {
namespace {

    // One value per copy of the program, named after its folder.
    constexpr wchar_t kConfigFoldersKey[] = L"Software\\HyprWin\\ConfigFolders";

    bool IsRunningAsAdmin() noexcept {
        BOOL isAdmin = FALSE;
        SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
        PSID adminGroup = nullptr;

        if (AllocateAndInitializeSid(
              &ntAuthority,
              2,
              SECURITY_BUILTIN_DOMAIN_RID,
              DOMAIN_ALIAS_RID_ADMINS,
              0,
              0,
              0,
              0,
              0,
              0,
              &adminGroup)) {
            CheckTokenMembership(nullptr, adminGroup, &isAdmin);
            FreeSid(adminGroup);
        }

        return isAdmin != FALSE;
    }

} // namespace

SingleInstance::SingleInstance(HANDLE mutex) noexcept : m_mutex(mutex), m_error(GetLastError()) {}

SingleInstance::~SingleInstance() {
    if (m_mutex) {
        CloseHandle(m_mutex);
    }
}

SingleInstance SingleInstance::Create(const wchar_t* name) noexcept {
    return SingleInstance(CreateMutexW(nullptr, FALSE, name));
}

bool SingleInstance::IsValid() const noexcept {
    return m_mutex != nullptr;
}

bool SingleInstance::AlreadyRunning() const noexcept {
    return m_error == ERROR_ALREADY_EXISTS;
}

DWORD SingleInstance::Error() const noexcept {
    return m_error;
}

bool SetProcessIdentity(const wchar_t* appId) noexcept {
    return SUCCEEDED(SetCurrentProcessExplicitAppUserModelID(appId));
}

bool SetPerMonitorDpiAwareness() noexcept {
    if (SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
        return true;
    }
    return SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE) != FALSE;
}

void DisableProcessThrottling() noexcept {
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    state.StateMask = 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
}

std::filesystem::path GetModulePath() {
    std::wstring path(MAX_PATH, L'\0');
    while (true) {
        const DWORD len = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (len == 0) {
            return {};
        }
        if (len < static_cast<DWORD>(path.size())) {
            path.resize(len);
            break;
        }
        path.resize(path.size() * 2);
    }
    return std::filesystem::path(path);
}

std::filesystem::path GetModuleDirectory() {
    return GetModulePath().parent_path();
}

bool IsInstalled() {
    std::error_code error;
    return std::filesystem::exists(GetModuleDirectory() / L"unins000.exe", error);
}

std::filesystem::path GetDataDirectory() {
    if (!IsInstalled()) {
        return GetModuleDirectory();
    }
    PWSTR app_data = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &app_data);
    std::filesystem::path directory = SUCCEEDED(hr) ? std::filesystem::path(app_data) / L"HyprWin" : GetModuleDirectory();
    CoTaskMemFree(app_data);
    return directory;
}

std::filesystem::path GetConfigDirectory() {
    const std::wstring name = GetModuleDirectory().wstring();
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kConfigFoldersKey, name.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS) {
        std::wstring value(size / sizeof(wchar_t), L'\0');
        if (RegGetValueW(HKEY_CURRENT_USER, kConfigFoldersKey, name.c_str(), RRF_RT_REG_SZ, nullptr, value.data(), &size) == ERROR_SUCCESS) {
            return std::filesystem::path(value.c_str());
        }
    }
    return GetDataDirectory();
}

bool SetConfigDirectory(const std::filesystem::path& directory) {
    const std::wstring name = GetModuleDirectory().wstring();
    if (directory == GetDataDirectory()) {
        const LSTATUS status = RegDeleteKeyValueW(HKEY_CURRENT_USER, kConfigFoldersKey, name.c_str());
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
    }
    const std::wstring& value = directory.native();
    return RegSetKeyValueW(HKEY_CURRENT_USER, kConfigFoldersKey, name.c_str(), REG_SZ, value.c_str(), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool EnsureRunAsAdminAndExitIfNot(bool from_task) noexcept {
    if (IsRunningAsAdmin()) {
        return true;
    }

    // The task starts without elevation when the user is no administrator: running it again would never end.
    if (!from_task && RunStartupTask()) {
        return false;
    }

    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) {
        return false;
    }

    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.lpVerb = L"runas";
    info.lpFile = path;
    info.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&info)) {
        MessageBoxW(nullptr, L"Elevation failed.", L"HyprWin", MB_OK | MB_ICONERROR);
    }
    return false;
}

DWORD GetProcessId(HWND hwnd) noexcept {
    DWORD pid = 0;
    if (IsWindow(hwnd)) {
        GetWindowThreadProcessId(hwnd, &pid);
    }
    return pid;
}

std::wstring GetProcessPathByPid(DWORD pid) {
    if (pid == 0) {
        return {};
    }

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) {
        return {};
    }

    wchar_t buffer[MAX_PATH]{};
    DWORD size = MAX_PATH;
    std::wstring path;
    if (QueryFullProcessImageNameW(process, 0, buffer, &size) != FALSE) {
        path.assign(buffer, size);
    }
    CloseHandle(process);
    return path;
}

std::wstring GetProcessNameByPid(DWORD pid) {
    const std::wstring path = GetProcessPathByPid(pid);
    const std::size_t separator = path.find_last_of(L'\\');
    return separator == std::wstring::npos ? path : path.substr(separator + 1);
}

std::wstring GetProcessPath(HWND hwnd) {
    return GetProcessPathByPid(GetProcessId(hwnd));
}

std::wstring GetProcessName(HWND hwnd) {
    return GetProcessNameByPid(GetProcessId(hwnd));
}

bool KillWindowProcess(HWND hwnd) noexcept {
    const DWORD pid = GetProcessId(hwnd);
    if (pid == 0) {
        return false;
    }

    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!process) {
        return false;
    }

    const bool ok = TerminateProcess(process, 1) != FALSE;
    CloseHandle(process);
    return ok;
}

} // namespace win
