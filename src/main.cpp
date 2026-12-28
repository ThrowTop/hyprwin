#include "config/settings.hpp"
#include "keyboard/keyboard.hpp"
#include "log/log.hpp"
#include "mouse/mouse.hpp"
#include "overlay/service.hpp"
#include "perf/perf.hpp"
#include "res/resource_ids.h"
#include "tray/tray.hpp"
#include "update/update.hpp"
#include "util/debug.hpp"
#include "util/strings.hpp"
#include "version.hpp"
#include "win/native.hpp"
#include "win/startup.hpp"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <windows.h>

namespace {
constexpr int kExitAlreadyRunning = 2;
#if defined(HYPRWIN_RELEASE) && !HYPRWIN_ENABLE_PERF
constexpr bool kUpdatesEnabled = true;
#else
constexpr bool kUpdatesEnabled = false;
#endif
constexpr wchar_t kAppId[] = L"hyprwin.throwtop.dev";
#ifdef NDEBUG
constexpr char kBuildType[] = "release";
#else
constexpr char kBuildType[] = "debug";
#endif

struct AppState {
    hw::AtomicSettingsPtr settings;
    std::atomic<POINT> latest_mouse_pos{};
};

bool g_restart = false;

std::wstring UpdateMessage(update::Result result) {
    switch (result) {
        case update::Result::UpToDate:
            return L"HyprWin is up to date.";
        case update::Result::Installed:
            return L"An update was installed. Select Restart to Update in the tray menu to use it.";
        case update::Result::Unreachable:
            return L"GitHub could not be reached.";
        case update::Result::DownloadFailed:
            return L"The update could not be downloaded.";
        case update::Result::ExtractFailed:
            return L"The update could not be extracted.";
        case update::Result::InstallFailed:
            return L"The update could not be installed.";
    }
    return {};
}

// Editors and custom shaders look for these files beside hyprwin.lua.
void CopyEditorFiles() {
    namespace fs = std::filesystem;
    const fs::path program = win::GetModuleDirectory();
    const fs::path config = win::GetConfigDirectory();
    std::error_code ec;
    // A missing folder may be on a drive that is not connected: it must not be created.
    if (!fs::is_directory(config, ec) || fs::equivalent(config, program, ec)) {
        return;
    }
    const auto copy = [&](const wchar_t* name, fs::copy_options options) {
        std::error_code error;
        fs::create_directories((config / name).parent_path(), error);
        fs::copy_file(program / name, config / name, options, error);
        if (error) {
            LOG_WARN("failed to copy {}: {}", ::util::WideToUtf8(name), error.message());
        }
    };
    copy(L".luarc.json", fs::copy_options::skip_existing);
    copy(L"hw_annotations.lua", fs::copy_options::overwrite_existing);
    copy(L"shaders\\hyprwin_shader_api.hlsl", fs::copy_options::overwrite_existing);
}

// Returns the message to show, empty when nothing changed.
std::wstring ChangeConfigFolder(hw::Keyboard& keyboard) {
    namespace fs = std::filesystem;
    const fs::path current = win::GetConfigDirectory();
    const fs::path folder = win::PickFolder(L"Choose the folder for hyprwin.lua", current);
    std::error_code error;
    if (folder.empty() || fs::equivalent(folder, current, error)) {
        return {};
    }
    const fs::path source = current / L"hyprwin.lua";
    const fs::path target = folder / L"hyprwin.lua";
    if (!fs::exists(target, error) && fs::exists(source, error) && !fs::copy_file(source, target, error)) {
        LOG_ERROR("failed to copy the config to {}: {}", ::util::WideToUtf8(folder.native()), error.message());
        return L"hyprwin.lua could not be copied to the new folder. The config folder was not changed.";
    }
    if (!win::SetConfigDirectory(folder)) {
        LOG_ERROR("failed to save the config folder");
        return L"The config folder could not be changed.";
    }
    CopyEditorFiles();
    keyboard.RequestReloadConfig();
    LOG_INFO("config folder changed to {}", ::util::WideToUtf8(folder.native()));
    return L"HyprWin now uses hyprwin.lua in " + folder.native();
}
} // namespace

int hyprwin_main(bool from_task);

int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
    if (__argc == 4 && std::string_view(__argv[1]) == "--update") {
        const auto reply_window = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(std::strtoull(__argv[2], nullptr, 10)));
        const bool manual = std::string_view(__argv[3]) == "1";
        update::Result result = update::Install();
        // At sign-in the network may not be up yet.
        for (int retry = 0; retry < 10 && !manual && result == update::Result::Unreachable; ++retry) {
            Sleep(30'000);
            if (!IsWindow(reply_window)) {
                return EXIT_SUCCESS;
            }
            result = update::Install();
        }
        PostMessageW(reply_window, WM_TRAY_UPDATE, static_cast<WPARAM>(result), manual);
        return EXIT_SUCCESS;
    }
    // Run by the installer.
    if (__argc == 3 && std::string_view(__argv[1]) == "--startup") {
        return win::SetStartupEnabled(std::string_view(__argv[2]) == "on") ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    logging::init({
      .console = false,
      .file_path = logging::make_run_log_file_path(),
    });
    const int r = hyprwin_main(__argc == 2 && std::string_view(__argv[1]) == win::kStartupTaskArgument);
    perf::DumpSummary();
#ifndef HYPRWIN_RELEASE
    if (r == EXIT_SUCCESS) {
        hw::debug::ReportDxLiveObjects();
    }
#endif
    logging::shutdown();
    if (g_restart) {
        update::StartNewProcess();
    }
    return r;
}

int hyprwin_main([[maybe_unused]] bool from_task) {
    SET_THREAD_NAME("MAIN");
    LOG_INFO("hyprwin starting version={} build={} arch=x64 pid={} perf={}", HYPRWIN_VERSION, kBuildType, GetCurrentProcessId(), HYPRWIN_ENABLE_PERF != 0);

#ifdef HYPRWIN_RELEASE
    if (!win::EnsureRunAsAdminAndExitIfNot(from_task)) {
        return EXIT_FAILURE;
    }
#endif

    auto single_instance = win::SingleInstance::Create(kAppId);
    if (!single_instance.IsValid()) {
        LOG_CRITICAL("single instance mutex creation failed: {}", single_instance.Error());

        return EXIT_FAILURE;
    }

    if (single_instance.AlreadyRunning()) {
        LOG_WARN("another hyprwin instance is already running");
        MessageBoxW(nullptr, L"Another HyprWin instance is already running.", L"HyprWin", MB_OK | MB_ICONWARNING);

        return kExitAlreadyRunning;
    }

    if constexpr (kUpdatesEnabled) {
        update::RemoveOldFiles();
    }

    CopyEditorFiles();

    win::SetProcessIdentity(kAppId);
    if (!win::SetPerMonitorDpiAwareness()) {
        LOG_WARN("failed to set per-monitor DPI awareness");
    }

    win::DisableProcessThrottling();

    AppState state{};
    state.settings.store(hw::DefaultSettings(), std::memory_order_release);
    const auto settings = state.settings.load(std::memory_order_acquire);

    hw::OverlayService overlay(GetModuleHandleW(nullptr), &state.latest_mouse_pos, &state.settings);
    overlay.Start();

    hw::Mouse mouse(&state.latest_mouse_pos, &state.settings, &overlay);

    std::unique_ptr<tray::Tray> sys_tray;
    try {
        sys_tray = std::make_unique<tray::Tray>(L"HyprWin", tray::Icon(IDI_APPICON));
    } catch (const std::runtime_error& error) {
        LOG_CRITICAL("tray startup failed: {}", error.what());
        return EXIT_FAILURE;
    }

    hw::Keyboard keyboard(settings->super_vk,
      hw::Keyboard::LuaServices{
        .settings = &state.settings,
        .reload_overlay_settings = [&] { overlay.MarkSettingsDirty(); },
        .request_app_exit = [&] { return sys_tray->requestExit(); },
        .request_notification =
          [&](lua::Notification notification) {
              DWORD flags = NIIF_INFO;
              if (notification.level == "warn") {
                  flags = NIIF_WARNING;
              } else if (notification.level == "error") {
                  flags = NIIF_ERROR;
              }
              return sys_tray->requestNotification(std::move(notification.title), std::move(notification.body), flags);
          },
        .check_for_updates =
          [&] {
              if (kUpdatesEnabled && !update::StartHelper(sys_tray->window(), false)) {
                  LOG_ERROR("failed to start the update helper");
              }
          },
      },
      hw::Keyboard::SuperCallbacks{
        .pressed = [&mouse] { mouse.InstallHook(); },
        .released = [&mouse] { mouse.UninstallHook(); },
      });

    sys_tray->setTooltip(::util::Utf8ToWide("HyprWin " HYPRWIN_VERSION));

    sys_tray->DarkMode(tray::dark::AppModeForceDark);

    auto reloadBtn = sys_tray->addEntry(tray::Button(L"Reload Config", [&] { keyboard.RequestReloadConfig(); }));
    reloadBtn->setDefault(true);
    reloadBtn->setGlyphIcon(tray::Icon(IDI_APPICON));

    sys_tray
      ->addEntry(tray::Button(L"Open Config Folder",
        [] {
            const std::filesystem::path dir = win::GetConfigDirectory();
            if (dir.empty() || !win::RunProcess(dir.native(), {}, {}, false))
                LOG_ERROR("open config folder failed");
        }))
      ->setGlyphIcon(tray::Icon::FromStock(SIID_FOLDEROPEN));

    // The dialog runs its own message loop, so the menu still works while it is open.
    bool choosing_folder = false;
    sys_tray
      ->addEntry(tray::Button(L"Change Config Folder...",
        [&] {
            if (std::exchange(choosing_folder, true)) {
                return;
            }
            const std::wstring message = ChangeConfigFolder(keyboard);
            choosing_folder = false;
            if (!message.empty()) {
                sys_tray->showNotification(L"HyprWin", message);
            }
        }))
      ->setGlyphIcon(tray::Icon::FromStock(SIID_FOLDER));

    sys_tray
      ->addEntry(tray::Button(L"Debug Logs", [] {
          if (logging::viewer_open()) {
              logging::close_viewer();
          } else {
              logging::open_viewer();
          }
      }))
      ->setGlyphIcon(tray::Icon::FromStock(SIID_INFO));

    bool startup_enabled = win::IsStartupEnabled();
    sys_tray->addEntry(tray::Toggle(L"Start with Windows", &startup_enabled, [&](bool& enabled) -> std::wstring {
        if (!win::SetStartupEnabled(enabled)) {
            LOG_ERROR("failed to change the startup task enabled={}", enabled);
            sys_tray->showNotification(L"HyprWin", L"Start with Windows could not be changed.", NIIF_WARNING);
            enabled = !enabled;
        }
        return {};
    }));

    bool update_installed = false;
    if constexpr (kUpdatesEnabled) {
        auto update_button = sys_tray->addEntry(tray::Button(L"Check for Updates", [&] {
            if (update_installed) {
                g_restart = true;
                keyboard.RequestExit();
            } else if (!update::StartHelper(sys_tray->window(), true)) {
                LOG_ERROR("failed to start the update helper");
            }
        }));
        update_button->setGlyphIcon(tray::Icon::FromStock(SIID_WORLD));

        sys_tray->onUpdateResult([&, update_button](WPARAM wparam, LPARAM manual) {
            if (update_installed) {
                return;
            }
            const auto result = static_cast<update::Result>(wparam);
            const std::wstring message = UpdateMessage(result);
            const bool failed = result != update::Result::UpToDate && result != update::Result::Installed;
            if (failed) {
                LOG_WARN("update: {}", ::util::WideToUtf8(message));
            } else {
                LOG_INFO("update: {}", ::util::WideToUtf8(message));
            }
            if (result == update::Result::Installed) {
                update_installed = true;
                update_button->setText(L"Restart to Update");
            }
            if (manual || update_installed) {
                sys_tray->showNotification(L"HyprWin", message, failed ? NIIF_WARNING : NIIF_INFO);
            }
        });
    }

    sys_tray->addEntry(tray::Separator());

    sys_tray->addEntry(tray::Button(L"Exit", [&] { keyboard.RequestExit(); }))->setGlyphIcon(tray::Icon(LoadIconW(nullptr, IDI_HAND), tray::OwnershipPolicy::Borrow));

    LOG_TRACE("tray loop starting");
    sys_tray->run();
    LOG_TRACE("tray loop stopped");

    return EXIT_SUCCESS;
}
