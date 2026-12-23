#pragma once
// 내부 문자열 도구 (공개되지 않는다). UTF-8 ↔ 운영체제 인코딩, 파싱 도우미.

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <axiontela/text/Utf16.hpp>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail {

#if defined(_WIN32)
[[nodiscard]] inline std::wstring widen(std::string_view utf8) {
    return axiontela::utf16::toWide(utf8);
}
[[nodiscard]] inline std::string narrow(std::wstring_view wide) {
    return axiontela::utf16::fromWide(wide);
}
#endif

[[nodiscard]] inline std::filesystem::path pathFromUtf8(std::string_view utf8) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}
[[nodiscard]] inline std::string pathToUtf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

[[nodiscard]] inline std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

[[nodiscard]] inline std::string toLower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

[[nodiscard]] inline bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (usize i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> out;
    usize start = 0;
    while (start <= s.size()) {
        const usize pos = s.find(sep, start);
        if (pos == std::string_view::npos) {
            out.push_back(s.substr(start));
            break;
        }
        out.push_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

template <class T>
[[nodiscard]] std::optional<T> parseNumber(std::string_view s, int base = 10) noexcept {
    s = trim(s);
    T value{};
    const auto* first = s.data();
    const auto* last = s.data() + s.size();
    const auto r = std::from_chars(first, last, value, base);
    if (r.ec != std::errc{} || r.ptr != last || first == last) { // 전체가 숫자여야 한다 (앞뒤 공백은 허용)
        return std::nullopt;
    }
    return value;
}

// "10.0.26100" → {10, 0, 26100}. 숫자가 아닌 부분에서 멈춘다
[[nodiscard]] inline std::vector<u32> parseVersionNumbers(std::string_view s) {
    std::vector<u32> parts;
    usize i = 0;
    while (i < s.size() && parts.size() < 4) {
        usize j = i;
        while (j < s.size() && s[j] >= '0' && s[j] <= '9') {
            ++j;
        }
        if (j == i) {
            break;
        }
        parts.push_back(parseNumber<u32>(s.substr(i, j - i)).value_or(0));
        if (j >= s.size() || s[j] != '.') {
            break;
        }
        i = j + 1;
    }
    return parts;
}

// 이름 검증: 비어 있거나 '=' · NUL 이 있으면 false (환경 변수 이름)
[[nodiscard]] inline bool validEnvironmentName(std::string_view name) noexcept {
    return !name.empty() && name.find('=') == std::string_view::npos && name.find('\0') == std::string_view::npos;
}

// 파일 이름 한 요소로 안전한가 (경로 구분자 · "." · ".." · NUL 없음)
[[nodiscard]] inline bool safeSingleComponent(std::string_view name) noexcept {
    if (name.empty() || name == "." || name == "..") {
        return false;
    }
    return name.find_first_of(std::string_view("/\\\0:", 4)) == std::string_view::npos;
}

} // namespace platformoryta::detail
