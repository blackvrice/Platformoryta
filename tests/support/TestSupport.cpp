#include "TestSupport.hpp"

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>
#include <thread>

namespace platformoryta::test {

namespace fs = std::filesystem;

namespace {
std::string randomSuffix() {
    static std::atomic<unsigned> counter{0};
    std::random_device rd;
    return std::to_string(rd()) + "-" + std::to_string(counter.fetch_add(1));
}
fs::path u8path(std::string_view s) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}
} // namespace

TempDir::TempDir(std::string_view tag) {
    m_path = fs::temp_directory_path() / u8path("platformoryta-" + std::string(tag) + "-" + randomSuffix());
    fs::create_directories(m_path);
}

TempDir::~TempDir() {
    std::error_code ec;
    // 읽기 전용 항목도 지울 수 있게 권한을 푼다
    for (auto it = fs::recursive_directory_iterator(m_path, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code ignored;
        if (!it->is_symlink(ignored)) {
            fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, ignored);
        }
    }
    fs::remove_all(m_path, ec);
}

fs::path TempDir::operator/(std::string_view utf8) const {
    return m_path / u8path(utf8);
}

void writeText(const fs::path& file, std::string_view content) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

std::string readText(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

fs::path childExecutable() {
    return fs::path(PLATFORMORYTA_TEST_CHILD);
}
fs::path testLibrary() {
    return fs::path(PLATFORMORYTA_TEST_LIBRARY);
}

std::string unicodeName() {
    return "플랫폼_テスト_😀_e\xCC\x81";
}

bool waitUntil(const std::function<bool()>& condition, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return condition();
}

std::string describe(const PlatformError& e) {
    return e.describe();
}

bool runningInCI() {
    const char* ci = std::getenv("CI"); // NOLINT(concurrency-mt-unsafe) 테스트 시작 시 읽기만
    return ci != nullptr && *ci != '\0';
}

} // namespace platformoryta::test
