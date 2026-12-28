#include "update/update.hpp"

#include <algorithm>
#include <array>
#include <cwchar>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include <winhttp.h>
#include <wrl/wrappers/corewrappers.h>

#include "util/strings.hpp"
#include "version.hpp"
#include "win/app.hpp"

namespace update {
namespace {

    namespace fs = std::filesystem;
    using Version = std::array<int, 3>;

    constexpr wchar_t kHost[] = L"github.com";
    constexpr wchar_t kRepository[] = L"/ThrowTop/hyprwin/releases";
    constexpr wchar_t kMutexName[] = L"Local\\hyprwin-update";
    constexpr wchar_t kArchiveName[] = L"hyprwin.zip";
    constexpr DWORD kExtractTimeoutMs = 60'000;
    // AppId in installer/hyprwin.iss, with Inno Setup's suffix.
    constexpr wchar_t kUninstallKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{46938C77-FEAE-4616-A87E-3A9942F8975C}_is1";

    struct InternetTraits {
        using Type = HINTERNET;
        static bool Close(Type handle) noexcept {
            return WinHttpCloseHandle(handle) != FALSE;
        }
        static Type GetInvalidValue() noexcept {
            return nullptr;
        }
    };
    using Internet = Microsoft::WRL::Wrappers::HandleT<InternetTraits>;

    struct Request {
        Internet session;
        Internet connection;
        Internet request;
    };

    class UpdateLock {
      public:
        explicit UpdateLock(DWORD timeout) noexcept : m_mutex(CreateMutexW(nullptr, FALSE, kMutexName)) {
            const DWORD wait = WaitForSingleObject(m_mutex.Get(), timeout);
            m_owned = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        }
        ~UpdateLock() {
            if (m_owned) {
                ReleaseMutex(m_mutex.Get());
            }
        }
        UpdateLock(const UpdateLock&) = delete;
        UpdateLock& operator=(const UpdateLock&) = delete;

        [[nodiscard]] bool Owned() const noexcept {
            return m_owned;
        }

      private:
        Microsoft::WRL::Wrappers::HandleT<Microsoft::WRL::Wrappers::HandleTraits::HANDLENullTraits> m_mutex;
        bool m_owned = false;
    };

    // Beside the program: a loaded file can only be renamed within its own volume.
    fs::path WorkDirectory() {
        return win::GetModuleDirectory() / L".hyprwin-update";
    }

    bool Send(Request& http, const std::wstring& path, bool follow_redirects) {
        http.session.Attach(WinHttpOpen(L"HyprWin", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0));
        if (!http.session.IsValid()) {
            return false;
        }
        WinHttpSetTimeouts(http.session.Get(), 15'000, 15'000, 30'000, 30'000);
        http.connection.Attach(WinHttpConnect(http.session.Get(), kHost, INTERNET_DEFAULT_HTTPS_PORT, 0));
        if (!http.connection.IsValid()) {
            return false;
        }
        http.request.Attach(
          WinHttpOpenRequest(http.connection.Get(), L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        if (!http.request.IsValid()) {
            return false;
        }
        DWORD disabled = WINHTTP_DISABLE_REDIRECTS;
        if (!follow_redirects && !WinHttpSetOption(http.request.Get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled))) {
            return false;
        }
        return WinHttpSendRequest(http.request.Get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(http.request.Get(), nullptr);
    }

    DWORD NumberHeader(const Request& http, DWORD header) {
        DWORD value = 0;
        DWORD size = sizeof(value);
        WinHttpQueryHeaders(http.request.Get(), header | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &value, &size, WINHTTP_NO_HEADER_INDEX);
        return value;
    }

    // releases/latest redirects to releases/tag/v<version>.
    bool QueryLatest(Version& version) {
        Request http;
        if (!Send(http, std::wstring(kRepository) + L"/latest", false) || NumberHeader(http, WINHTTP_QUERY_STATUS_CODE) != HTTP_STATUS_REDIRECT) {
            return false;
        }
        std::array<wchar_t, 512> location{};
        DWORD size = sizeof(location);
        if (!WinHttpQueryHeaders(http.request.Get(), WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, location.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
            return false;
        }
        const wchar_t* tag = std::wcsstr(location.data(), L"/tag/v");
        return tag && swscanf_s(tag, L"/tag/v%d.%d.%d", &version[0], &version[1], &version[2]) == 3;
    }

    bool Download(const std::wstring& path, const fs::path& file) {
        Request http;
        if (!Send(http, path, true) || NumberHeader(http, WINHTTP_QUERY_STATUS_CODE) != HTTP_STATUS_OK) {
            return false;
        }
        const DWORD expected = NumberHeader(http, WINHTTP_QUERY_CONTENT_LENGTH);
        std::ofstream out(file, std::ios::binary);
        std::vector<char> buffer(64 * 1024);
        DWORD total = 0;
        while (true) {
            DWORD count = 0;
            if (!WinHttpReadData(http.request.Get(), buffer.data(), static_cast<DWORD>(buffer.size()), &count)) {
                return false;
            }
            if (count == 0) {
                break;
            }
            out.write(buffer.data(), count);
            total += count;
        }
        out.close();
        return out && total != 0 && total == expected;
    }

    bool Extract(const fs::path& directory) {
        std::wstring system(MAX_PATH, L'\0');
        system.resize(GetSystemDirectoryW(system.data(), MAX_PATH));
        const std::wstring tar = system + L"\\tar.exe";
        std::wstring command = std::format(L"\"{}\" -xf {}", tar, kArchiveName);

        STARTUPINFOW startup{.cb = sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(tar.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, directory.c_str(), &startup, &process)) {
            return false;
        }
        DWORD exit_code = 1;
        if (WaitForSingleObject(process.hProcess, kExtractTimeoutMs) == WAIT_OBJECT_0) {
            GetExitCodeProcess(process.hProcess, &exit_code);
        } else {
            TerminateProcess(process.hProcess, 1);
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return exit_code == 0;
    }

    struct Replacement {
        fs::path fresh;
        fs::path target;
        fs::path old;
        bool existed = false;
    };

    bool Move(const fs::path& from, const fs::path& to) noexcept {
        return MoveFileExW(from.c_str(), to.c_str(), 0) != FALSE;
    }

    bool Replace(Replacement& file) {
        fs::create_directories(file.target.parent_path());
        fs::create_directories(file.old.parent_path());
        file.existed = fs::exists(file.target);
        if (file.existed && !Move(file.target, file.old)) {
            return false;
        }
        if (Move(file.fresh, file.target)) {
            return true;
        }
        if (file.existed) {
            Move(file.old, file.target);
        }
        return false;
    }

    void Restore(const Replacement& file) noexcept {
        if (Move(file.target, file.fresh) && file.existed) {
            Move(file.old, file.target);
        }
    }

    bool ReplaceAll(std::vector<Replacement>& files) {
        std::size_t done = 0;
        try {
            while (done < files.size() && Replace(files[done])) {
                ++done;
            }
        } catch (const fs::filesystem_error&) {}
        if (done == files.size()) {
            return true;
        }
        while (done > 0) {
            Restore(files[--done]);
        }
        return false;
    }

    bool InstallPackage(const fs::path& package, const fs::path& old) {
        const fs::path program = win::GetModulePath();
        const fs::path directory = program.parent_path();

        std::vector<Replacement> files;
        for (const fs::directory_entry& entry : fs::recursive_directory_iterator(package)) {
            if (!entry.is_regular_file()) {
                continue;
            }
            const fs::path relative = entry.path().lexically_relative(package);
            // Editor settings belong to the user once they exist.
            if (relative == L".luarc.json" && fs::exists(directory / relative)) {
                continue;
            }
            const bool is_program = relative == L"hyprwin.exe";
            files.push_back({.fresh = entry.path(), .target = is_program ? program : directory / relative, .old = old / relative});
        }

        // The program goes last: until then an interrupted update still starts the old version.
        const auto last = std::ranges::find(files, program, &Replacement::target);
        if (last == files.end()) {
            return false;
        }
        std::iter_swap(last, files.end() - 1);
        return ReplaceAll(files);
    }

    Result InstallLatest() {
        Version latest{};
        if (!QueryLatest(latest)) {
            return Result::Unreachable;
        }
        Version current{};
        sscanf_s(HYPRWIN_VERSION, "%d.%d.%d", &current[0], &current[1], &current[2]);
        if (latest <= current) {
            return Result::UpToDate;
        }

        const fs::path work = WorkDirectory();
        fs::remove_all(work);
        fs::create_directories(work);

        const std::wstring version = std::format(L"{}.{}.{}", latest[0], latest[1], latest[2]);
        const std::wstring name = std::format(L"hyprwin-{}-windows-x64", version);
        if (!Download(std::format(L"{}/download/v{}/{}.zip", kRepository, version, name), work / kArchiveName)) {
            return Result::DownloadFailed;
        }
        if (!Extract(work)) {
            return Result::ExtractFailed;
        }
        if (!InstallPackage(work / name, work / L"old")) {
            return Result::InstallFailed;
        }
        if (win::IsInstalled()) {
            RegSetKeyValueW(
              HKEY_LOCAL_MACHINE, kUninstallKey, L"DisplayVersion", REG_SZ, version.c_str(), static_cast<DWORD>((version.size() + 1) * sizeof(wchar_t)));
        }
        return Result::Installed;
    }

    bool Spawn(std::wstring_view arguments) noexcept {
        try {
            const fs::path program = win::GetModulePath();
            const fs::path directory = program.parent_path();
            std::wstring command = std::format(L"\"{}\" {}", program.native(), arguments);
            STARTUPINFOW startup{.cb = sizeof(startup)};
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, directory.c_str(), &startup, &process)) {
                return false;
            }
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }

} // namespace

bool StartHelper(HWND reply_window, bool manual) noexcept {
    return Spawn(std::format(L"--update {} {}", reinterpret_cast<std::uintptr_t>(reply_window), manual ? 1 : 0));
}

Result Install() noexcept {
    const UpdateLock lock(INFINITE);
    try {
        return InstallLatest();
    } catch (const std::exception&) {
        return Result::InstallFailed;
    }
}

void RemoveOldFiles() noexcept {
    std::error_code error;
    const fs::path work = WorkDirectory();
    if (!fs::exists(work, error)) {
        return;
    }
    // An update that is still running owns the directory.
    if (const UpdateLock lock(0); lock.Owned()) {
        fs::remove_all(work, error);
    }
}

bool StartNewProcess() noexcept {
    return Spawn({});
}

} // namespace update
