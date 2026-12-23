// Linux Backend — 네이티브 다이얼로그 (zenity → kdialog). XDG Desktop Portal (D-Bus) 는 [계획] — Dialog.hpp 참고.
// 취소: 두 도구 모두 종료 코드 1 + 빈 출력. 그 밖의 종료 코드는 오류다.

#include "DesktopTools.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace dialog;
namespace ld = detail::linux_desktop;
namespace stdfs = std::filesystem;

namespace {

enum class Tool : u8 { Zenity, KDialog };

Result<std::pair<Tool, stdfs::path>> pickTool() {
    if (!ld::hasDisplay()) {
        return ld::noDisplay("a native dialog");
    }
    if (auto z = ld::findTool({"zenity"})) {
        return std::pair{Tool::Zenity, *z};
    }
    if (auto k = ld::findTool({"kdialog"})) {
        return std::pair{Tool::KDialog, *k};
    }
    return ld::noTool("a native dialog", "zenity, kdialog");
}

std::string parentId(const NativeWindowHandle& h) {
    return h.value != nullptr ? std::to_string(reinterpret_cast<std::uintptr_t>(h.value)) : std::string();
}

std::vector<stdfs::path> splitPaths(std::string_view out, char sep) {
    std::vector<stdfs::path> paths;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) {
        out.remove_suffix(1);
    }
    for (auto p : split(out, sep)) {
        if (!p.empty()) {
            paths.emplace_back(std::string(p));
        }
    }
    return paths;
}

} // namespace

Result<void> dialogAvailability() {
    auto t = pickTool();
    if (!t) {
        return std::unexpected(std::move(t).error());
    }
    return {};
}

Result<std::vector<std::filesystem::path>> fileDialog(FileDialogKind kind, const FileDialogOptions& o) {
    auto tool = pickTool();
    if (!tool) {
        return std::unexpected(std::move(tool).error());
    }
    std::vector<std::string> args;
    const stdfs::path start = o.initialDirectory.empty()
                                  ? stdfs::path(o.defaultFileName)
                                  : (o.defaultFileName.empty() || kind != FileDialogKind::Save ? o.initialDirectory / ""
                                                                                                : o.initialDirectory / o.defaultFileName);
    if (tool->first == Tool::Zenity) {
        args.push_back("--file-selection");
        if (!o.title.empty()) args.push_back("--title=" + o.title);
        if (kind == FileDialogKind::OpenMultiple) {
            args.push_back("--multiple");
            args.push_back("--separator=\n"); // 파일 이름에 '|' 가 있을 수 있다 — 줄바꿈 (이름에 줄바꿈은 매우 드물다)
        }
        if (kind == FileDialogKind::Save) {
            args.push_back("--save");
            if (o.confirmOverwrite) args.push_back("--confirm-overwrite"); // 새 zenity 는 무시하고 항상 묻는다
        }
        if (kind == FileDialogKind::Directory) args.push_back("--directory");
        if (!start.empty()) args.push_back("--filename=" + pathToUtf8(start));
        for (const auto& f : o.filters) {
            std::string spec = f.name.empty() ? std::string("Files") : f.name;
            spec += " |";
            if (f.extensions.empty()) {
                spec += " *";
            }
            for (const auto& e : f.extensions) {
                spec += " *." + e;
            }
            args.push_back("--file-filter=" + spec);
        }
        if (auto p = parentId(o.parent); !p.empty()) args.push_back("--attach=" + p);
    } else {
        switch (kind) {
        case FileDialogKind::Open: args.push_back("--getopenfilename"); break;
        case FileDialogKind::OpenMultiple: args.insert(args.end(), {"--getopenfilename", "--multiple", "--separate-output"}); break;
        case FileDialogKind::Save: args.push_back("--getsavefilename"); break;
        case FileDialogKind::Directory: args.push_back("--getexistingdirectory"); break;
        }
        // kdialog 는 --multiple 이 위치 인자 앞에 와야 한다. 시작 위치 → 필터 순
        args.push_back(start.empty() ? std::string(".") : pathToUtf8(start));
        if (kind != FileDialogKind::Directory && !o.filters.empty()) {
            std::string spec;
            for (const auto& f : o.filters) {
                if (!spec.empty()) spec += "\n";
                std::string pats;
                for (const auto& e : f.extensions) {
                    pats += (pats.empty() ? "*." : " *.") + e;
                }
                spec += (f.name.empty() ? std::string("Files") : f.name) + " (" + (pats.empty() ? "*" : pats) + ")";
            }
            args.push_back(spec);
        }
        if (!o.title.empty()) args.insert(args.end(), {"--title", o.title});
        if (auto p = parentId(o.parent); !p.empty()) args.insert(args.end(), {"--attach", p});
    }
    auto r = ld::runTool(tool->second, args);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    if (r->status.reason != process::ProcessExitStatus::Reason::Exited) {
        return makeError(PlatformErrorCode::UnknownError, "dialog program was terminated by a signal", pathToUtf8(tool->second));
    }
    if (r->status.code == 1) {
        return std::vector<stdfs::path>{}; // 취소
    }
    if (r->status.code != 0) {
        return makeError(PlatformErrorCode::UnknownError,
                         "dialog program failed (exit " + std::to_string(r->status.code) + "): " + std::string(trim(r->standardError)),
                         pathToUtf8(tool->second));
    }
    auto paths = splitPaths(r->standardOutput, '\n');
    if (kind != FileDialogKind::OpenMultiple && paths.size() > 1) {
        paths.resize(1);
    }
    return paths;
}

Result<MessageResponse> messageDialog(const MessageDialogOptions& o) {
    auto tool = pickTool();
    if (!tool) {
        return std::unexpected(std::move(tool).error());
    }
    std::vector<std::string> args;
    const bool question = o.buttons != MessageButtons::Ok;
    if (tool->first == Tool::Zenity) {
        if (question) {
            args.push_back("--question");
            if (o.buttons == MessageButtons::OkCancel) {
                args.insert(args.end(), {"--ok-label=OK", "--cancel-label=Cancel"});
            } else if (o.buttons == MessageButtons::YesNoCancel) {
                args.insert(args.end(), {"--ok-label=Yes", "--cancel-label=Cancel", "--extra-button=No"});
            } else {
                args.insert(args.end(), {"--ok-label=Yes", "--cancel-label=No"});
            }
            if (o.level == MessageLevel::Warning) args.push_back("--icon-name=dialog-warning");
            else if (o.level == MessageLevel::Error) args.push_back("--icon-name=dialog-error");
        } else {
            args.push_back(o.level == MessageLevel::Error     ? "--error"
                           : o.level == MessageLevel::Warning ? "--warning"
                                                              : "--info");
        }
        args.push_back("--no-markup");
        if (!o.title.empty()) args.push_back("--title=" + o.title);
        args.push_back("--text=" + o.message);
        if (auto p = parentId(o.parent); !p.empty()) args.push_back("--attach=" + p);
    } else {
        switch (o.buttons) {
        case MessageButtons::Ok:
            args.push_back(o.level == MessageLevel::Error ? "--error" : o.level == MessageLevel::Warning ? "--sorry" : "--msgbox");
            break;
        case MessageButtons::OkCancel:
            args.push_back("--warningcontinuecancel");
            break;
        case MessageButtons::YesNo: args.push_back(o.level == MessageLevel::Warning ? "--warningyesno" : "--yesno"); break;
        case MessageButtons::YesNoCancel:
            args.push_back(o.level == MessageLevel::Warning ? "--warningyesnocancel" : "--yesnocancel");
            break;
        }
        args.push_back(o.message);
        if (o.buttons == MessageButtons::OkCancel) args.insert(args.end(), {"--continue-label", "OK"});
        if (!o.title.empty()) args.insert(args.end(), {"--title", o.title});
        if (auto p = parentId(o.parent); !p.empty()) args.insert(args.end(), {"--attach", p});
    }
    auto r = ld::runTool(tool->second, args);
    if (!r) {
        return std::unexpected(std::move(r).error());
    }
    const int code = r->status.reason == process::ProcessExitStatus::Reason::Exited ? r->status.code : -1;
    const std::string out(trim(r->standardOutput));
    switch (o.buttons) {
    case MessageButtons::Ok:
        if (code == 0 || code == 1) return MessageResponse::Ok; // 창 닫기 (1) 도 확인으로 본다 — 선택지가 하나뿐
        break;
    case MessageButtons::OkCancel:
        if (code == 0) return MessageResponse::Ok;
        if (code == 1 || code == 2) return MessageResponse::Cancel;
        break;
    case MessageButtons::YesNo:
        if (code == 0) return MessageResponse::Yes;
        if (code == 1) return MessageResponse::No;
        break;
    case MessageButtons::YesNoCancel:
        if (code == 0) return MessageResponse::Yes;
        if (tool->first == Tool::Zenity) {
            if (code == 1) return out == "No" ? MessageResponse::No : MessageResponse::Cancel; // 추가 버튼은 이름을 출력한다
        } else {
            if (code == 1) return MessageResponse::No;
            if (code == 2) return MessageResponse::Cancel;
        }
        break;
    }
    return makeError(PlatformErrorCode::UnknownError,
                     "dialog program failed (exit " + std::to_string(code) + "): " + std::string(trim(r->standardError)),
                     pathToUtf8(tool->second));
}

} // namespace platformoryta::detail::backend
