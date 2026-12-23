#pragma once
// 테스트 도구: 임시 디렉터리 (RAII), 자식 프로세스 도우미 경로, 유니코드 · 긴 경로 이름.

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

#include <platformoryta/error/PlatformError.hpp>

namespace platformoryta::test {

// 테스트마다 새 디렉터리 (시스템 임시 디렉터리 아래). 소멸 시 재귀 삭제 (읽기 전용 속성도 풀고 지운다)
class TempDir {
public:
    explicit TempDir(std::string_view tag = "t");
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    ~TempDir();
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return m_path; }
    [[nodiscard]] std::filesystem::path operator/(std::string_view utf8) const;

private:
    std::filesystem::path m_path;
};

// UTF-8 문자열로 파일을 쓰고 읽는다 (std::filesystem 만 사용 — 검증 대상과 독립)
void writeText(const std::filesystem::path& file, std::string_view content);
[[nodiscard]] std::string readText(const std::filesystem::path& file);

[[nodiscard]] std::filesystem::path childExecutable();
[[nodiscard]] std::filesystem::path testLibrary();

// 한글 · 일본어 · 이모지 · 결합 문자가 섞인 이름
[[nodiscard]] std::string unicodeName();

// 조건이 참이 될 때까지 기다린다 (바쁜 대기 대신 짧게 잠잔다)
bool waitUntil(const std::function<bool()>& condition, std::chrono::milliseconds timeout);

// 결과가 오류면 그 설명을 doctest 메시지로 (FAIL 은 호출 쪽에서)
[[nodiscard]] std::string describe(const PlatformError& e);

[[nodiscard]] bool runningInCI();

} // namespace platformoryta::test

// Result 검사 도우미: 실패하면 오류 설명을 함께 출력한다
#define PLATFORMORYTA_REQUIRE_OK(expr)                                                                         \
    do {                                                                                                     \
        const auto& _pr = (expr);                                                                            \
        if (!_pr) {                                                                                          \
            FAIL_CHECK(#expr << " failed: " << ::platformoryta::test::describe(_pr.error()));               \
            REQUIRE(static_cast<bool>(_pr));                                                                 \
        }                                                                                                    \
    } while (false)
#define PLATFORMORYTA_CHECK_OK(expr)                                                                           \
    do {                                                                                                     \
        const auto& _pr = (expr);                                                                            \
        if (!_pr) {                                                                                          \
            FAIL_CHECK(#expr << " failed: " << ::platformoryta::test::describe(_pr.error()));               \
        }                                                                                                    \
    } while (false)
