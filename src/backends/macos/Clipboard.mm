// macOS Backend — 클립보드 (NSPasteboard generalPasteboard). NSPasteboard 는 어느 스레드에서나 쓸 수 있다.
// 형식: kTextFormat ↔ public.utf8-plain-text (NSPasteboardTypeString), 그 밖의 이름은 그대로 pasteboard 형식 (UTI) 으로 쓴다.

#import <AppKit/AppKit.h>

#include <sys/stat.h>
#include <unistd.h>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using clipboard::kTextFormat;

namespace {
NSString* typeFor(std::string_view format) {
    if (format == kTextFormat) {
        return NSPasteboardTypeString;
    }
    return [[NSString alloc] initWithBytes:format.data() length:format.size() encoding:NSUTF8StringEncoding];
}
} // namespace

Result<void> clipboardAvailability() {
    // pasteboard 서버 (pboard) 는 사용자 로그인 세션 (Aqua 또는 그 세션의 SSH 가 아닌 프로세스) 에서만 닿는다
    struct stat console{};
    if (!(::stat("/dev/console", &console) == 0 && console.st_uid == ::getuid())) {
        return makeError(PlatformErrorCode::Unavailable, "the pasteboard is only reachable from the logged-in console user's session");
    }
    return {};
}

Result<std::vector<std::string>> clipboardFormats() {
    if (auto a = clipboardAvailability(); !a) return std::unexpected(std::move(a).error());
    std::vector<std::string> out;
    @autoreleasepool {
        bool text = false;
        for (NSPasteboardType t in [NSPasteboard generalPasteboard].types) {
            if ([t isEqualToString:NSPasteboardTypeString]) {
                text = true;
                continue;
            }
            out.emplace_back(t.UTF8String);
        }
        if (text) out.insert(out.begin(), std::string(kTextFormat));
    }
    return out;
}

Result<std::optional<std::string>> clipboardText() {
    if (auto a = clipboardAvailability(); !a) return std::unexpected(std::move(a).error());
    @autoreleasepool {
        NSString* s = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
        if (s == nil) return std::optional<std::string>{};
        return std::optional<std::string>(std::string(s.UTF8String));
    }
}

Result<void> clipboardSetText(std::string_view utf8) {
    if (auto a = clipboardAvailability(); !a) return std::unexpected(std::move(a).error());
    @autoreleasepool {
        NSPasteboard* pb = [NSPasteboard generalPasteboard];
        [pb clearContents];
        NSString* s = [[NSString alloc] initWithBytes:utf8.data() length:utf8.size() encoding:NSUTF8StringEncoding];
        if (s == nil || ![pb setString:s forType:NSPasteboardTypeString]) {
            return makeError(PlatformErrorCode::IOError, "NSPasteboard setString failed");
        }
    }
    return {};
}

Result<std::optional<std::vector<std::byte>>> clipboardData(std::string_view format) {
    if (auto a = clipboardAvailability(); !a) return std::unexpected(std::move(a).error());
    @autoreleasepool {
        NSData* d = [[NSPasteboard generalPasteboard] dataForType:typeFor(format)];
        if (d == nil) return std::optional<std::vector<std::byte>>{};
        const auto* p = static_cast<const std::byte*>(d.bytes);
        return std::optional<std::vector<std::byte>>(std::vector<std::byte>(p, p + d.length));
    }
}

Result<void> clipboardSetData(std::string_view format, std::span<const std::byte> bytes) {
    if (auto a = clipboardAvailability(); !a) return std::unexpected(std::move(a).error());
    @autoreleasepool {
        NSPasteboard* pb = [NSPasteboard generalPasteboard];
        [pb clearContents];
        NSData* d = [NSData dataWithBytes:bytes.data() length:bytes.size()];
        if (![pb setData:d forType:typeFor(format)]) {
            return makeError(PlatformErrorCode::IOError, "NSPasteboard setData failed", std::string(format));
        }
    }
    return {};
}

Result<void> clipboardClear() {
    if (auto a = clipboardAvailability(); !a) return std::unexpected(std::move(a).error());
    @autoreleasepool {
        [[NSPasteboard generalPasteboard] clearContents];
    }
    return {};
}

} // namespace platformoryta::detail::backend
