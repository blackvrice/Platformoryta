#pragma once
// Windows Backend — COM 아파트 도우미 (Dialog · Integration). IFileDialog · Shell API 는 STA 가 필요하다.

#include <objbase.h>

#include <thread>
#include <utility>

#include "WinCommon.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::win {

// fn 을 STA 에서 실행한다. 호출 스레드가 이미 MTA 로 초기화되어 있으면 (RPC_E_CHANGED_MODE) 새 STA 스레드에서 실행하고 기다린다.
template <class F>
auto runOnSta(F&& fn) -> decltype(fn()) {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (hr == RPC_E_CHANGED_MODE) {
        std::optional<decltype(fn())> result;
        std::thread t([&] {
            const HRESULT inner = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            result.emplace(fn());
            if (SUCCEEDED(inner)) {
                CoUninitialize();
            }
        });
        t.join();
        return std::move(*result);
    }
    auto r = fn();
    if (SUCCEEDED(hr)) {
        CoUninitialize(); // S_OK · S_FALSE 모두 짝을 맞춘다
    }
    return r;
}

template <class T>
class ComPtr {
public:
    ComPtr() noexcept = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ~ComPtr() { reset(); }
    void reset() noexcept {
        if (m_p != nullptr) {
            m_p->Release();
            m_p = nullptr;
        }
    }
    T** put() noexcept {
        reset();
        return &m_p;
    }
    void** putVoid() noexcept { return reinterpret_cast<void**>(put()); }
    T* operator->() const noexcept { return m_p; }
    T* get() const noexcept { return m_p; }
    explicit operator bool() const noexcept { return m_p != nullptr; }

private:
    T* m_p = nullptr;
};

} // namespace platformoryta::detail::win
