#include "win/ui.hpp"

#include "log/log.hpp"

#include <atomic>
#include <cstring>
#include <thread>

#include <shobjidl.h>
#include <wrl/client.h>

namespace win {

bool SetClipboardText(std::wstring_view text, HWND owner) noexcept {
    const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) {
        return false;
    }

    auto* dest = static_cast<wchar_t*>(GlobalLock(memory));
    if (!dest) {
        GlobalFree(memory);
        return false;
    }
    std::memcpy(dest, text.data(), text.size() * sizeof(wchar_t));
    dest[text.size()] = L'\0';
    GlobalUnlock(memory);

    if (!OpenClipboard(owner)) {
        GlobalFree(memory);
        return false;
    }
    EmptyClipboard();
    const bool ok = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
    if (!ok) {
        GlobalFree(memory);
    }
    CloseClipboard();
    return ok;
}

void ShowMessageBoxAsync(std::wstring text, std::wstring title, UINT flags) noexcept {
    // One box at a time: a config error loop must not spawn unbounded blocked threads.
    static std::atomic_bool active{false};
    if (active.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    try {
        std::thread([text = std::move(text), title = std::move(title), flags] {
            SET_THREAD_NAME("MSG");
            MessageBoxW(nullptr, text.c_str(), title.c_str(), flags);
            active.store(false, std::memory_order_release);
        }).detach();
    } catch (...) {
        active.store(false, std::memory_order_release);
    }
}

std::filesystem::path PickFolder(const wchar_t* title, const std::filesystem::path& current) {
    using Microsoft::WRL::ComPtr;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    std::filesystem::path folder;
    {
        ComPtr<IFileOpenDialog> dialog;
        ComPtr<IShellItem> item;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
            // Lua depends on the working directory.
            dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
            dialog->SetTitle(title);
            if (SUCCEEDED(SHCreateItemFromParsingName(current.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
                dialog->SetFolder(item.Get());
            }
            PWSTR path = nullptr;
            if (SUCCEEDED(dialog->Show(nullptr)) && SUCCEEDED(dialog->GetResult(item.ReleaseAndGetAddressOf())) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                folder = path;
                CoTaskMemFree(path);
            }
        }
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return folder;
}

} // namespace win
