// Windows Backend — 클립보드 (OpenClipboard · CF_UNICODETEXT · RegisterClipboardFormatW).
//
// 소유 창: OpenClipboard(NULL) 뒤 EmptyClipboard 를 하면 소유자가 NULL 이 되어 SetClipboardData 가 실패할 수 있으므로
// 작업마다 메시지 전용 창 (HWND_MESSAGE) 을 만들어 소유자로 쓴다. 즉시 렌더링만 쓰므로 창을 없애도 데이터는 남는다.

#include <thread>

#include "WinCommon.hpp"
#include "internal/Backend.hpp"

#include <platformoryta/clipboard/Clipboard.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

namespace {

constexpr std::string_view kStandardPrefix = "windows/cf-";

class ClipboardSession {
public:
    ClipboardSession() = default;
    ClipboardSession(const ClipboardSession&) = delete;
    ClipboardSession& operator=(const ClipboardSession&) = delete;
    ~ClipboardSession() {
        if (m_open) {
            CloseClipboard();
        }
        if (m_window != nullptr) {
            DestroyWindow(m_window);
        }
    }

    Result<void> open() {
        m_window = CreateWindowExW(0, L"STATIC", L"platformoryta-clipboard", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
        if (m_window == nullptr) {
            return win::lastError("CreateWindowExW(HWND_MESSAGE) failed");
        }
        // 다른 프로세스가 잠깐 열고 있을 수 있다: 최대 약 250ms 재시도
        for (int attempt = 0; attempt < 25; ++attempt) {
            if (OpenClipboard(m_window)) {
                m_open = true;
                return {};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        const DWORD e = GetLastError();
        auto err = makeNativeError(win::win32(e), "OpenClipboard failed: the clipboard is held by another process");
        err.code = PlatformErrorCode::ResourceBusy;
        return std::unexpected(std::move(err));
    }

private:
    HWND m_window = nullptr;
    bool m_open = false;
};

class GlobalLock_ {
public:
    explicit GlobalLock_(HGLOBAL h) noexcept : m_h(h), m_p(GlobalLock(h)) {}
    GlobalLock_(const GlobalLock_&) = delete;
    GlobalLock_& operator=(const GlobalLock_&) = delete;
    ~GlobalLock_() {
        if (m_p != nullptr) {
            GlobalUnlock(m_h);
        }
    }
    [[nodiscard]] void* get() const noexcept { return m_p; }

private:
    HGLOBAL m_h;
    void* m_p;
};

Result<UINT> formatId(std::string_view format, bool registerIfMissing) {
    if (format.starts_with(kStandardPrefix)) {
        auto n = parseNumber<u32>(format.substr(kStandardPrefix.size()));
        if (!n || *n == 0 || *n >= 0xC000) {
            return makeError(PlatformErrorCode::InvalidArgument, "invalid standard clipboard format", std::string(format));
        }
        return static_cast<UINT>(*n);
    }
    (void)registerIfMissing; // RegisterClipboardFormatW 는 이미 있으면 같은 ID 를 돌려준다 (전역 원자 표)
    const UINT id = RegisterClipboardFormatW(widen(format).c_str());
    if (id == 0) {
        return win::lastError("RegisterClipboardFormatW failed", std::string(format));
    }
    return id;
}

std::string formatName(UINT id) {
    if (id == CF_UNICODETEXT || id == CF_TEXT || id == CF_OEMTEXT) {
        return std::string(clipboard::kTextFormat);
    }
    if (id >= 0xC000) {
        wchar_t buf[256];
        const int n = GetClipboardFormatNameW(id, buf, 256);
        if (n > 0) {
            return narrow(std::wstring_view(buf, static_cast<usize>(n)));
        }
    }
    return std::string(kStandardPrefix) + std::to_string(id);
}

Result<void> putGlobal(UINT format, const void* bytes, usize size) {
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, size == 0 ? 1 : size);
    if (mem == nullptr) {
        return makeError(PlatformErrorCode::ResourceExhausted, "GlobalAlloc failed for clipboard data");
    }
    {
        GlobalLock_ lock(mem);
        if (lock.get() == nullptr) {
            GlobalFree(mem);
            return win::lastError("GlobalLock failed");
        }
        if (size != 0) {
            std::memcpy(lock.get(), bytes, size);
        }
    }
    if (SetClipboardData(format, mem) == nullptr) {
        const DWORD e = GetLastError();
        GlobalFree(mem); // 실패하면 소유권은 여전히 우리에게 있다
        return nativeError(win::win32(e), "SetClipboardData failed");
    }
    return {};
}

} // namespace

Result<void> clipboardAvailability() {
    if (!win::interactiveDesktop()) {
        return makeError(PlatformErrorCode::Unavailable, "no interactive window station: clipboard is unavailable");
    }
    return {};
}

Result<std::vector<std::string>> clipboardFormats() {
    if (auto a = clipboardAvailability(); !a) {
        return std::unexpected(std::move(a).error());
    }
    ClipboardSession s;
    if (auto o = s.open(); !o) {
        return std::unexpected(std::move(o).error());
    }
    std::vector<std::string> out;
    SetLastError(ERROR_SUCCESS);
    for (UINT f = EnumClipboardFormats(0); f != 0; f = EnumClipboardFormats(f)) {
        std::string name = formatName(f);
        if (std::find(out.begin(), out.end(), name) == out.end()) {
            out.push_back(std::move(name));
        }
    }
    if (const DWORD e = GetLastError(); e != ERROR_SUCCESS) {
        return nativeError(win::win32(e), "EnumClipboardFormats failed");
    }
    return out;
}

Result<std::optional<std::string>> clipboardText() {
    if (auto a = clipboardAvailability(); !a) {
        return std::unexpected(std::move(a).error());
    }
    ClipboardSession s;
    if (auto o = s.open(); !o) {
        return std::unexpected(std::move(o).error());
    }
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return std::optional<std::string>{};
    }
    HANDLE h = GetClipboardData(CF_UNICODETEXT); // 시스템이 CF_TEXT 를 자동 변환해 준다
    if (h == nullptr) {
        return win::lastError("GetClipboardData(CF_UNICODETEXT) failed");
    }
    GlobalLock_ lock(h);
    if (lock.get() == nullptr) {
        return win::lastError("GlobalLock failed");
    }
    const usize bytes = GlobalSize(h);
    const auto* w = static_cast<const wchar_t*>(lock.get());
    usize len = 0;
    while (len * sizeof(wchar_t) < bytes && w[len] != L'\0') {
        ++len;
    }
    return std::optional<std::string>(narrow(std::wstring_view(w, len)));
}

Result<void> clipboardSetText(std::string_view utf8) {
    if (auto a = clipboardAvailability(); !a) {
        return a;
    }
    const std::wstring w = widen(utf8);
    ClipboardSession s;
    if (auto o = s.open(); !o) {
        return o;
    }
    if (!EmptyClipboard()) {
        return win::lastError("EmptyClipboard failed");
    }
    return putGlobal(CF_UNICODETEXT, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
}

Result<std::optional<std::vector<std::byte>>> clipboardData(std::string_view format) {
    if (format == clipboard::kTextFormat) {
        auto t = clipboardText();
        if (!t) {
            return std::unexpected(std::move(t).error());
        }
        if (!*t) {
            return std::optional<std::vector<std::byte>>{};
        }
        const auto* p = reinterpret_cast<const std::byte*>((*t)->data());
        return std::optional<std::vector<std::byte>>(std::vector<std::byte>(p, p + (*t)->size()));
    }
    if (auto a = clipboardAvailability(); !a) {
        return std::unexpected(std::move(a).error());
    }
    auto id = formatId(format, false);
    if (!id) {
        return std::unexpected(std::move(id).error());
    }
    ClipboardSession s;
    if (auto o = s.open(); !o) {
        return std::unexpected(std::move(o).error());
    }
    if (!IsClipboardFormatAvailable(*id)) {
        return std::optional<std::vector<std::byte>>{};
    }
    HANDLE h = GetClipboardData(*id);
    if (h == nullptr) {
        return win::lastError("GetClipboardData failed", std::string(format));
    }
    // 메모리 기반 (HGLOBAL) 형식만 읽을 수 있다. GDI 핸들 형식 (CF_BITMAP 등) 은 Unsupported.
    const usize size = GlobalSize(h);
    if (size == 0) {
        return makeError(PlatformErrorCode::Unsupported, "clipboard format is not memory-based (GDI handle)", std::string(format));
    }
    GlobalLock_ lock(h);
    if (lock.get() == nullptr) {
        return win::lastError("GlobalLock failed", std::string(format));
    }
    const auto* p = static_cast<const std::byte*>(lock.get());
    return std::optional<std::vector<std::byte>>(std::vector<std::byte>(p, p + size));
}

Result<void> clipboardSetData(std::string_view format, std::span<const std::byte> bytes) {
    if (format == clipboard::kTextFormat) {
        const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        if (text.find('\0') != std::string_view::npos) {
            return makeError(PlatformErrorCode::InvalidArgument, "clipboard text contains NUL");
        }
        return clipboardSetText(text);
    }
    if (auto a = clipboardAvailability(); !a) {
        return a;
    }
    auto id = formatId(format, true);
    if (!id) {
        return std::unexpected(std::move(id).error());
    }
    if (*id < 0xC000) {
        return makeError(PlatformErrorCode::Unsupported, "writing predefined clipboard formats as raw bytes is not supported",
                         std::string(format));
    }
    ClipboardSession s;
    if (auto o = s.open(); !o) {
        return o;
    }
    if (!EmptyClipboard()) {
        return win::lastError("EmptyClipboard failed");
    }
    return putGlobal(*id, bytes.data(), bytes.size());
}

Result<void> clipboardClear() {
    if (auto a = clipboardAvailability(); !a) {
        return a;
    }
    ClipboardSession s;
    if (auto o = s.open(); !o) {
        return o;
    }
    if (!EmptyClipboard()) {
        return win::lastError("EmptyClipboard failed");
    }
    return {};
}

} // namespace platformoryta::detail::backend
