// Process 테스트용 자식 프로그램 (Platformoryta 를 링크하지 않는다 — 검증 대상과 독립).
//   echo-args A B …    인자를 한 줄에 하나씩 stdout 으로 (UTF-8)
//   cat                stdin 을 그대로 stdout 으로
//   stderr TEXT        TEXT 를 stderr 로
//   exit N             종료 코드 N
//   sleep MS           MS 밀리초 잔다
//   env NAME           환경 변수 값 (없으면 "<unset>")
//   cwd                현재 디렉터리 (UTF-8)
//   spam BYTES         stdout 과 stderr 에 번갈아 BYTES 바이트씩 (파이프 교착 검사)
// 여러 명령을 이어 쓸 수 있다: "stderr x exit 3"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

namespace {

std::string toUtf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(reinterpret_cast<const char*>(s.data()), s.size());
}

#ifdef _WIN32
std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
    if (n > 1) {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    }
    return out;
}
#endif

std::string getEnv(const std::string& name, bool& found) {
#ifdef _WIN32
    const int wn = MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, nullptr, 0);
    std::wstring wname(static_cast<size_t>(wn), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, name.c_str(), -1, wname.data(), wn);
    const DWORD n = GetEnvironmentVariableW(wname.c_str(), nullptr, 0);
    if (n == 0) {
        found = false;
        return {};
    }
    std::wstring value(n, L'\0');
    GetEnvironmentVariableW(wname.c_str(), value.data(), n);
    found = true;
    return narrow(value.c_str());
#else
    const char* v = std::getenv(name.c_str());
    found = v != nullptr;
    return v != nullptr ? v : "";
#endif
}

void out(FILE* f, const std::string& s) {
    std::fwrite(s.data(), 1, s.size(), f);
    std::fflush(f);
}

int run(const std::vector<std::string>& args) {
    int code = 0;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& cmd = args[i];
        if (cmd == "echo-args") {
            for (size_t j = i + 1; j < args.size(); ++j) {
                out(stdout, args[j] + "\n");
            }
            return code;
        }
        if (cmd == "cat") {
            char buf[4096];
            size_t n = 0;
            while ((n = std::fread(buf, 1, sizeof(buf), stdin)) > 0) {
                std::fwrite(buf, 1, n, stdout);
            }
            std::fflush(stdout);
        } else if (cmd == "stderr" && i + 1 < args.size()) {
            out(stderr, args[++i]);
        } else if (cmd == "exit" && i + 1 < args.size()) {
            code = std::atoi(args[++i].c_str());
        } else if (cmd == "sleep" && i + 1 < args.size()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(args[++i].c_str())));
        } else if (cmd == "env" && i + 1 < args.size()) {
            bool found = false;
            const std::string v = getEnv(args[++i], found);
            out(stdout, (found ? v : std::string("<unset>")) + "\n");
        } else if (cmd == "cwd") {
            out(stdout, toUtf8(std::filesystem::current_path()) + "\n");
        } else if (cmd == "spam" && i + 1 < args.size()) {
            const long long total = std::atoll(args[++i].c_str());
            const std::string chunk(4096, 'x');
            for (long long done = 0; done < total; done += static_cast<long long>(chunk.size())) {
                const size_t n = static_cast<size_t>(std::min<long long>(total - done, static_cast<long long>(chunk.size())));
                std::fwrite(chunk.data(), 1, n, stdout);
                std::fwrite(chunk.data(), 1, n, stderr);
            }
            std::fflush(stdout);
            std::fflush(stderr);
        } else {
            out(stderr, "unknown command: " + cmd + "\n");
            return 99;
        }
    }
    return code;
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
    _setmode(_fileno(stdin), _O_BINARY);
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.push_back(narrow(argv[i]));
    }
    return run(args);
}
#else
int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    return run(args);
}
#endif
