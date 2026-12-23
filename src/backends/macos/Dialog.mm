// macOS Backend — 네이티브 다이얼로그 (NSOpenPanel · NSSavePanel · NSAlert). AppKit 은 주 스레드에서만 쓸 수 있다:
// 다른 스레드에서 부르면 주 스레드로 보내 (dispatch_sync) 끝날 때까지 기다린다 — 주 스레드가 그 호출을 기다리며 막혀 있으면
// 교착되므로 문서 (ThreadSafety.md) 에 적었다. 주 스레드에서 부르면 모달 루프를 직접 돈다.

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <unistd.h>
#include <sys/stat.h>

#include "MacCommon.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace dialog;
namespace stdfs = std::filesystem;

namespace {

NSString* ns(std::string_view s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding];
}

bool graphicalSession() {
    struct stat console{};
    return ::stat("/dev/console", &console) == 0 && console.st_uid == ::getuid() && ::getenv("SSH_CONNECTION") == nullptr;
}

template <class F>
void onMain(F&& f) {
    if ([NSThread isMainThread]) {
        f();
    } else {
        dispatch_sync(dispatch_get_main_queue(), ^{
          f();
        });
    }
}

void ensureApplication() {
    // 명령줄 프로그램: NSApplication 이 없으면 만들고 Dock 아이콘 없이 (accessory) 앞으로 가져온다
    if (NSApp == nil) {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    }
    [NSApp activateIgnoringOtherApps:YES];
}

void applyFilters(NSSavePanel* panel, const FileDialogOptions& o) {
    NSMutableArray<UTType*>* types = [NSMutableArray array];
    for (const auto& f : o.filters) {
        if (f.extensions.empty()) {
            return; // "모든 파일" 필터가 있으면 제한하지 않는다
        }
        for (const auto& e : f.extensions) {
            if (UTType* t = [UTType typeWithFilenameExtension:ns(e)]) {
                [types addObject:t];
            }
        }
    }
    if (types.count > 0) {
        panel.allowedContentTypes = types;
    }
}

} // namespace

Result<void> dialogAvailability() {
    if (!graphicalSession()) {
        return makeError(PlatformErrorCode::Unavailable, "no Aqua (window server) session for this user — SSH or background daemon");
    }
    return {};
}

Result<std::vector<std::filesystem::path>> fileDialog(FileDialogKind kind, const FileDialogOptions& o) {
    if (auto a = dialogAvailability(); !a) {
        return std::unexpected(std::move(a).error());
    }
    __block std::vector<stdfs::path> result;
    onMain([&] {
        @autoreleasepool {
            ensureApplication();
            NSSavePanel* panel = nil;
            if (kind == FileDialogKind::Save) {
                NSSavePanel* save = [NSSavePanel savePanel];
                if (!o.defaultFileName.empty()) save.nameFieldStringValue = ns(o.defaultFileName);
                panel = save;
            } else {
                NSOpenPanel* open = [NSOpenPanel openPanel];
                open.canChooseFiles = kind != FileDialogKind::Directory;
                open.canChooseDirectories = kind == FileDialogKind::Directory;
                open.allowsMultipleSelection = kind == FileDialogKind::OpenMultiple;
                open.canCreateDirectories = kind == FileDialogKind::Directory;
                panel = open;
            }
            if (!o.title.empty()) panel.message = ns(o.title); // NSOpenPanel 은 제목 막대가 없어 message 로 보인다
            if (!o.initialDirectory.empty()) {
                panel.directoryURL = [NSURL fileURLWithPath:ns(o.initialDirectory.native()) isDirectory:YES];
            }
            if (kind != FileDialogKind::Directory) applyFilters(panel, o);
            if ([panel runModal] != NSModalResponseOK) {
                return; // 취소
            }
            if (kind == FileDialogKind::Save) {
                result.emplace_back(panel.URL.fileSystemRepresentation);
            } else {
                for (NSURL* url in static_cast<NSOpenPanel*>(panel).URLs) {
                    result.emplace_back(url.fileSystemRepresentation);
                }
            }
        }
    });
    return result;
}

Result<MessageResponse> messageDialog(const MessageDialogOptions& o) {
    if (auto a = dialogAvailability(); !a) {
        return std::unexpected(std::move(a).error());
    }
    __block MessageResponse response = MessageResponse::Cancel;
    onMain([&] {
        @autoreleasepool {
            ensureApplication();
            NSAlert* alert = [[NSAlert alloc] init];
            alert.messageText = ns(o.title.empty() ? o.message : o.title);
            if (!o.title.empty()) alert.informativeText = ns(o.message);
            alert.alertStyle = o.level == MessageLevel::Error ? NSAlertStyleCritical
                               : o.level == MessageLevel::Warning ? NSAlertStyleWarning
                                                                 : NSAlertStyleInformational;
            std::vector<MessageResponse> order; // 버튼 추가 순서 = NSAlertFirstButtonReturn + i
            switch (o.buttons) {
            case MessageButtons::Ok: order = {MessageResponse::Ok}; break;
            case MessageButtons::OkCancel: order = {MessageResponse::Ok, MessageResponse::Cancel}; break;
            case MessageButtons::YesNo: order = {MessageResponse::Yes, MessageResponse::No}; break;
            case MessageButtons::YesNoCancel: order = {MessageResponse::Yes, MessageResponse::No, MessageResponse::Cancel}; break;
            }
            for (MessageResponse r : order) {
                NSString* label = r == MessageResponse::Ok ? @"OK" : r == MessageResponse::Cancel ? @"Cancel" : r == MessageResponse::Yes ? @"Yes" : @"No";
                NSButton* b = [alert addButtonWithTitle:label];
                if (r == MessageResponse::Cancel) b.keyEquivalent = @"\033";
            }
            const NSModalResponse r = [alert runModal];
            const NSInteger idx = r - NSAlertFirstButtonReturn;
            response = idx >= 0 && static_cast<std::size_t>(idx) < order.size() ? order[static_cast<std::size_t>(idx)] : MessageResponse::Cancel;
        }
    });
    return response;
}

} // namespace platformoryta::detail::backend
