#include "win/startup.hpp"

#include <filesystem>
#include <format>
#include <string>

#include <comdef.h>
#include <sddl.h>
#include <taskschd.h>
#include <wrl/client.h>

#include "util/strings.hpp"
#include "win/app.hpp"

namespace win {
namespace {
    using Microsoft::WRL::ComPtr;

    constexpr wchar_t kTaskName[] = L"HyprWin";

    class ComScope {
      public:
        ComScope() noexcept : m_hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
        ~ComScope() {
            if (SUCCEEDED(m_hr)) {
                CoUninitialize();
            }
        }
        ComScope(const ComScope&) = delete;
        ComScope& operator=(const ComScope&) = delete;

      private:
        HRESULT m_hr;
    };

    ComPtr<ITaskFolder> OpenTaskFolder() {
        ComPtr<ITaskService> service;
        ComPtr<ITaskFolder> folder;
        if (FAILED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&service))) ||
            FAILED(service->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t())) || FAILED(service->GetFolder(_bstr_t(L"\\"), &folder))) {
            return nullptr;
        }
        return folder;
    }

    // Null when the task starts another copy of the program.
    ComPtr<IRegisteredTask> FindTask(ITaskFolder* folder) {
        ComPtr<IRegisteredTask> task;
        ComPtr<ITaskDefinition> definition;
        ComPtr<IActionCollection> actions;
        ComPtr<IAction> action;
        ComPtr<IExecAction> exec;
        _bstr_t path;
        if (!folder || FAILED(folder->GetTask(_bstr_t(kTaskName), &task)) || FAILED(task->get_Definition(&definition)) || FAILED(definition->get_Actions(&actions)) ||
            FAILED(actions->get_Item(1, &action)) || FAILED(action.As(&exec)) || FAILED(exec->get_Path(path.GetAddress())) || !path) {
            return nullptr;
        }
        const std::wstring program = GetModulePath().wstring();
        return CompareStringOrdinal(path, -1, program.c_str(), -1, TRUE) == CSTR_EQUAL ? task : nullptr;
    }

    std::wstring CurrentUserSid() {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
            return {};
        }
        alignas(TOKEN_USER) BYTE buffer[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)]{};
        DWORD size = 0;
        std::wstring sid;
        wchar_t* text = nullptr;
        if (GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size) && ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, &text)) {
            sid = text;
            LocalFree(text);
        }
        CloseHandle(token);
        return sid;
    }

    std::wstring EscapeXml(const std::wstring& text) {
        std::wstring out;
        for (const wchar_t ch : text) {
            if (ch == L'&') {
                out += L"&amp;";
            } else {
                out += ch;
            }
        }
        return out;
    }

    // The defaults would lower the priority, end the program after three days and not start it on battery.
    std::wstring TaskXml(const std::wstring& sid) {
        const std::filesystem::path program = GetModulePath();
        return std::format(LR"(<Task version="1.4" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">
  <RegistrationInfo><Description>Starts HyprWin with administrator rights when you sign in.</Description></RegistrationInfo>
  <Triggers><LogonTrigger><UserId>{0}</UserId></LogonTrigger></Triggers>
  <Principals><Principal id="Author">
    <UserId>{0}</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel>
  </Principal></Principals>
  <Settings>
    <MultipleInstancesPolicy>Parallel</MultipleInstancesPolicy>
    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>
    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>
    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>
    <Priority>4</Priority>
  </Settings>
  <Actions Context="Author"><Exec>
    <Command>{1}</Command><Arguments>{2}</Arguments><WorkingDirectory>{3}</WorkingDirectory>
  </Exec></Actions>
</Task>)",
          sid,
          EscapeXml(program.wstring()),
          ::util::Utf8ToWide(kStartupTaskArgument),
          EscapeXml(program.parent_path().wstring()));
    }

} // namespace

bool IsStartupEnabled() noexcept {
    try {
        const ComScope com;
        return FindTask(OpenTaskFolder().Get()) != nullptr;
    } catch (const _com_error&) {
        return false;
    }
}

bool SetStartupEnabled(bool enabled) noexcept {
    try {
        const ComScope com;
        const ComPtr<ITaskFolder> folder = OpenTaskFolder();
        if (!folder) {
            return false;
        }
        if (!enabled) {
            return !FindTask(folder.Get()) || SUCCEEDED(folder->DeleteTask(_bstr_t(kTaskName), 0));
        }
        const std::wstring sid = CurrentUserSid();
        if (sid.empty()) {
            return false;
        }
        // The user may start the task, but only an administrator may change it.
        const std::wstring access = std::format(L"D:P(A;;FA;;;BA)(A;;FA;;;SY)(A;;GRGX;;;{})", sid);
        ComPtr<IRegisteredTask> task;
        return SUCCEEDED(folder->RegisterTask(_bstr_t(kTaskName),
          _bstr_t(TaskXml(sid).c_str()),
          TASK_CREATE_OR_UPDATE,
          _variant_t(sid.c_str()),
          _variant_t(),
          TASK_LOGON_INTERACTIVE_TOKEN,
          _variant_t(access.c_str()),
          &task));
    } catch (const _com_error&) {
        return false;
    }
}

bool RunStartupTask() noexcept {
    try {
        const ComScope com;
        const ComPtr<IRegisteredTask> task = FindTask(OpenTaskFolder().Get());
        ComPtr<IRunningTask> running;
        return task && SUCCEEDED(task->Run(_variant_t(), &running));
    } catch (const _com_error&) {
        return false;
    }
}

} // namespace win
