// Windows Backend — 시스템 연동 (ShellExecuteExW · SHOpenFolderAndSelectItems · Windows Terminal/cmd · 알림 영역 풍선).
//
// 알림: Shell_NotifyIconW(NIF_INFO). Windows 10 이상에서는 셸이 이를 토스트로 보여 준다. 앱 ID (AUMID) 등록 없이
// 쓸 수 있는 유일한 공개 API 라 이를 택했다. 아이콘 수명을 위해 알림마다 작은 스레드가 메시지 전용 창을 갖고,
// 풍선이 닫히거나 15초가 지나면 아이콘을 지우고 끝난다 (모듈 참조를 잡고 FreeLibraryAndExitThread 로 끝내 DLL 언로드와 경합하지 않는다).

#include "WinCommon.hpp" // windows.h 를 다른 Windows 헤더보다 먼저

#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <atomic>
#include <memory>

#include "ComSupport.hpp"
#include "internal/Backend.hpp"

#include <platformoryta/integration/Integration.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace {

Result<void> shellExecute(const wchar_t* verb, const std::wstring& target, const wchar_t* params = nullptr,
                          const wchar_t* directory = nullptr) {
    return win::runOnSta([&]() -> Result<void> {
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.lpVerb = verb;
        info.lpFile = target.c_str();
        info.lpParameters = params;
        info.lpDirectory = directory;
        info.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&info)) {
            return win::lastError("ShellExecuteExW failed", narrow(target));
        }
        return {};
    });
}

} // namespace

Result<void> integrationAvailability() {
    if (!win::interactiveDesktop()) {
        return makeError(PlatformErrorCode::Unavailable, "no interactive desktop: shell integration is unavailable");
    }
    return {};
}

Result<void> openUrl(std::string_view url) {
    if (auto a = integrationAvailability(); !a) {
        return a;
    }
    return shellExecute(L"open", widen(url));
}

Result<void> openFile(const std::filesystem::path& file, bool allowExecutable) {
    const std::wstring ext = file.extension().wstring();
    if (!allowExecutable && (ext.empty() || AssocIsDangerous(ext.c_str()))) {
        // 확장자가 없으면 연결 프로그램이 정해지지 않으므로 판단할 수 없다 → 안전하게 거부
        return makeError(PlatformErrorCode::PermissionDenied,
                         "refusing to open a potentially executable file type (set OpenFileOptions::allowExecutable)",
                         pathToUtf8(file));
    }
    if (auto a = integrationAvailability(); !a) {
        return a;
    }
    return shellExecute(nullptr, file.wstring());
}

Result<void> openDirectory(const std::filesystem::path& directory) {
    if (auto a = integrationAvailability(); !a) {
        return a;
    }
    // "explore" 동사는 연결 대신 탐색기를 확실히 연다 (폴더가 다른 앱에 연결되어 있어도)
    return shellExecute(L"explore", directory.wstring());
}

Result<void> revealInFileManager(const std::filesystem::path& item) {
    if (auto a = integrationAvailability(); !a) {
        return a;
    }
    return win::runOnSta([&]() -> Result<void> {
        PIDLIST_ABSOLUTE pidl = nullptr;
        HRESULT hr = SHParseDisplayName(item.c_str(), nullptr, &pidl, 0, nullptr);
        if (FAILED(hr)) {
            return win::hrError(hr, "SHParseDisplayName failed", pathToUtf8(item));
        }
        hr = SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
        CoTaskMemFree(pidl);
        if (FAILED(hr)) {
            return win::hrError(hr, "SHOpenFolderAndSelectItems failed", pathToUtf8(item));
        }
        return {};
    });
}

namespace {

std::wstring searchExecutable(const wchar_t* name) {
    return win::growBuffer([&](wchar_t* buf, DWORD size) { return SearchPathW(nullptr, name, nullptr, size, buf, nullptr); });
}

std::wstring systemExecutable(const wchar_t* name) {
    std::wstring dir = win::growBuffer([](wchar_t* buf, DWORD size) { return GetSystemDirectoryW(buf, size); });
    if (dir.empty()) {
        return {};
    }
    return dir + L"\\" + name;
}

Result<void> launchDetached(std::wstring application, std::wstring commandLine, const std::filesystem::path& cwd, DWORD flags) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // CreateProcessW 는 명령줄 버퍼를 고칠 수 있다
    if (!CreateProcessW(application.c_str(), commandLine.data(), nullptr, nullptr, FALSE, flags | CREATE_UNICODE_ENVIRONMENT,
                        nullptr, cwd.c_str(), &si, &pi)) {
        return win::lastError("CreateProcessW failed", narrow(application));
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {};
}

} // namespace

Result<void> openTerminal(const std::filesystem::path& workingDirectory) {
    if (auto a = integrationAvailability(); !a) {
        return a;
    }
    const std::wstring dir = workingDirectory.wstring();
    // Windows Terminal (설치되어 있으면 앱 실행 별칭 wt.exe) → 없으면 시스템 디렉터리의 cmd.exe.
    // PATH 의 현재 디렉터리 항목을 통한 가로채기를 피하려고 SearchPathW 결과가 절대 경로일 때만 쓴다.
    if (const std::wstring wt = searchExecutable(L"wt.exe"); !wt.empty() && std::filesystem::path(wt).is_absolute()) {
        std::wstring cmd = L"\"" + wt + L"\" -d " + widen(process::quoteWindowsArgument(pathToUtf8(workingDirectory)));
        if (launchDetached(wt, std::move(cmd), workingDirectory, 0)) {
            return {};
        }
    }
    const std::wstring cmdExe = systemExecutable(L"cmd.exe");
    if (cmdExe.empty()) {
        return win::lastError("GetSystemDirectoryW failed");
    }
    (void)dir;
    return launchDetached(cmdExe, L"\"" + cmdExe + L"\"", workingDirectory, CREATE_NEW_CONSOLE);
}

// --- 알림 ------------------------------------------------------------------------------------------------

namespace {

constexpr UINT kCallbackMessage = WM_APP + 1;
constexpr UINT_PTR kTimeoutTimer = 1;
constexpr UINT kLifetimeMs = 15000;

struct NotificationJob {
    std::wstring title;
    std::wstring body;
    std::wstring tip;
    UINT id = 0;
    HANDLE ready = nullptr;          // 시작 결과를 알리는 이벤트
    std::shared_ptr<std::atomic<DWORD>> error = std::make_shared<std::atomic<DWORD>>(ERROR_SUCCESS); // 시작 결과 (호출자와 공유)
    HMODULE module = nullptr;        // 스레드가 잡은 모듈 참조
};

std::atomic<UINT> g_nextId{1};

HMODULE thisModule() noexcept {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&thisModule), &m);
    return m;
}

LRESULT CALLBACK notifyWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == kCallbackMessage) {
        const UINT event = LOWORD(lp);
        if (event == NIN_BALLOONTIMEOUT || event == NIN_BALLOONUSERCLICK || event == NIN_BALLOONHIDE) {
            DestroyWindow(hwnd);
        }
        return 0;
    }
    if (msg == WM_TIMER && wp == kTimeoutTimer) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

const wchar_t* notifyWindowClass() {
    static const ATOM atom = [] {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = notifyWndProc;
        wc.hInstance = thisModule();
        wc.lpszClassName = L"PlatformorytaNotifyWindow";
        return RegisterClassExW(&wc);
    }();
    return atom != 0 ? L"PlatformorytaNotifyWindow" : nullptr;
}

DWORD WINAPI notificationThread(void* param) {
    std::unique_ptr<NotificationJob> job(static_cast<NotificationJob*>(param));
    HMODULE module = job->module;
    HWND hwnd = nullptr;
    NOTIFYICONDATAW nid{};
    const wchar_t* cls = notifyWindowClass();
    if (cls == nullptr) {
        job->error->store(GetLastError());
    } else {
        hwnd = CreateWindowExW(0, cls, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, thisModule(), nullptr);
        if (hwnd == nullptr) {
            job->error->store(GetLastError());
        }
    }
    if (hwnd != nullptr) {
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd;
        nid.uID = job->id;
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_INFO;
        nid.uCallbackMessage = kCallbackMessage;
        HICON icon = nullptr;
        wchar_t exe[MAX_PATH];
        if (GetModuleFileNameW(nullptr, exe, MAX_PATH) != 0) {
            ExtractIconExW(exe, 0, nullptr, &icon, 1);
        }
        nid.hIcon = icon != nullptr ? icon : LoadIconW(nullptr, IDI_APPLICATION);
        wcsncpy_s(nid.szTip, job->tip.c_str(), _TRUNCATE);
        wcsncpy_s(nid.szInfoTitle, job->title.c_str(), _TRUNCATE);
        wcsncpy_s(nid.szInfo, job->body.c_str(), _TRUNCATE);
        nid.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
        if (!Shell_NotifyIconW(NIM_ADD, &nid)) {
            job->error->store(ERROR_ACCESS_DENIED); // Shell_NotifyIconW 는 GetLastError 를 설정하지 않는다 (탐색기 셸 없음 등)
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
        if (icon != nullptr && hwnd == nullptr) {
            DestroyIcon(icon);
            icon = nullptr;
        }
        if (hwnd != nullptr) {
            SetTimer(hwnd, kTimeoutTimer, kLifetimeMs, nullptr);
        }
        SetEvent(job->ready);
        job->ready = nullptr; // 호출자가 닫는다
        if (hwnd != nullptr) {
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                DispatchMessageW(&msg);
            }
            NOTIFYICONDATAW del{};
            del.cbSize = sizeof(del);
            del.hWnd = hwnd;
            del.uID = nid.uID;
            Shell_NotifyIconW(NIM_DELETE, &del);
        }
        if (icon != nullptr) {
            DestroyIcon(icon);
        }
    } else {
        SetEvent(job->ready);
        job->ready = nullptr;
    }
    job.reset();
    if (module != nullptr) {
        FreeLibraryAndExitThread(module, 0);
    }
    return 0;
}

} // namespace

Result<void> showNotification(const integration::Notification& n) {
    if (auto a = integrationAvailability(); !a) {
        return a;
    }
    auto job = std::make_unique<NotificationJob>();
    job->title = widen(n.title);
    job->body = widen(n.body);
    job->tip = widen(n.applicationName);
    job->id = g_nextId.fetch_add(1);
    win::Handle ready(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!ready) {
        return win::lastError("CreateEventW failed");
    }
    job->ready = ready.get();
    // 스레드가 끝날 때까지 이 모듈 (DLL) 이 내려가지 않도록 참조를 하나 잡는다. 실행 파일 자체면 잡지 않는다.
    HMODULE self = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&notificationThread), &self) &&
        self == GetModuleHandleW(nullptr)) {
        FreeLibrary(self);
        self = nullptr;
    }
    job->module = self;
    auto startError = job->error;
    NotificationJob* raw = job.get();
    HANDLE thread = CreateThread(nullptr, 0, notificationThread, raw, 0, nullptr);
    if (thread == nullptr) {
        const DWORD e = GetLastError();
        if (self != nullptr) {
            FreeLibrary(self);
        }
        return nativeError(win::win32(e), "CreateThread failed");
    }
    job.release(); // 이제 스레드 소유
    CloseHandle(thread);
    // 스레드가 job 을 지운 뒤에도 startError 는 공유 포인터로 살아 있다
    const DWORD wait = WaitForSingleObject(ready.get(), 10000);
    if (wait != WAIT_OBJECT_0) {
        return makeError(PlatformErrorCode::Timeout, "notification thread did not start in time");
    }
    if (const DWORD e = startError->load(); e != ERROR_SUCCESS) {
        return nativeError(win::win32(e), "Shell_NotifyIconW(NIM_ADD) failed: no notification area (explorer shell) available");
    }
    return {};
}

} // namespace platformoryta::detail::backend
