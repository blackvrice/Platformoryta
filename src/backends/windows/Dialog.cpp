// Windows Backend — 네이티브 다이얼로그 (IFileOpenDialog · IFileSaveDialog · MessageBoxW).

#include "WinCommon.hpp" // windows.h 를 다른 Windows 헤더보다 먼저

#include <shobjidl.h>

#include "ComSupport.hpp"
#include "internal/Backend.hpp"

namespace platformoryta::inline PLATFORMORYTA_ABI_NAMESPACE::detail::backend {

using namespace dialog;

Result<void> dialogAvailability() {
    if (!win::interactiveDesktop()) {
        return makeError(PlatformErrorCode::Unavailable, "no interactive desktop (service or non-interactive session)");
    }
    return {};
}

namespace {

Result<std::filesystem::path> itemPath(IShellItem* item) {
    PWSTR p = nullptr;
    const HRESULT hr = item->GetDisplayName(SIGDN_FILESYSPATH, &p);
    if (FAILED(hr)) {
        return win::hrError(hr, "IShellItem::GetDisplayName failed");
    }
    std::filesystem::path out(p);
    CoTaskMemFree(p);
    return out;
}

Result<std::vector<std::filesystem::path>> showFileDialog(FileDialogKind kind, const FileDialogOptions& o) {
    const bool save = kind == FileDialogKind::Save;
    win::ComPtr<IFileDialog> dlg;
    HRESULT hr = CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  save ? IID_IFileSaveDialog : IID_IFileOpenDialog, dlg.putVoid());
    if (FAILED(hr)) {
        return win::hrError(hr, "CoCreateInstance(FileDialog) failed");
    }
    FILEOPENDIALOGOPTIONS opts = 0;
    dlg->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
    switch (kind) {
    case FileDialogKind::Open: opts |= FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST; break;
    case FileDialogKind::OpenMultiple: opts |= FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_ALLOWMULTISELECT; break;
    case FileDialogKind::Directory: opts |= FOS_PICKFOLDERS | FOS_PATHMUSTEXIST; break;
    case FileDialogKind::Save:
        opts |= FOS_PATHMUSTEXIST;
        if (o.confirmOverwrite) {
            opts |= FOS_OVERWRITEPROMPT;
        } else {
            opts &= ~static_cast<FILEOPENDIALOGOPTIONS>(FOS_OVERWRITEPROMPT);
        }
        break;
    }
    dlg->SetOptions(opts);
    if (!o.title.empty()) {
        dlg->SetTitle(widen(o.title).c_str());
    }
    // 필터: COMDLG_FILTERSPEC 가 가리키는 문자열은 Show 가 끝날 때까지 살아 있어야 한다
    std::vector<std::wstring> names, specs;
    std::vector<COMDLG_FILTERSPEC> filters;
    if (kind != FileDialogKind::Directory) {
        for (const auto& f : o.filters) {
            std::wstring spec;
            for (const auto& ext : f.extensions) {
                if (!spec.empty()) {
                    spec += L';';
                }
                spec += L"*." + widen(ext);
            }
            names.push_back(widen(f.name.empty() ? std::string("Files") : f.name));
            specs.push_back(spec.empty() ? L"*.*" : spec);
        }
        for (usize i = 0; i < names.size(); ++i) {
            filters.push_back({names[i].c_str(), specs[i].c_str()});
        }
        if (!filters.empty()) {
            dlg->SetFileTypes(static_cast<UINT>(filters.size()), filters.data());
            dlg->SetFileTypeIndex(1);
            if (save && !o.filters.front().extensions.empty()) {
                dlg->SetDefaultExtension(widen(o.filters.front().extensions.front()).c_str());
            }
        }
    }
    if (!o.initialDirectory.empty()) {
        win::ComPtr<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(o.initialDirectory.c_str(), nullptr, IID_IShellItem, folder.putVoid()))) {
            dlg->SetFolder(folder.get());
        }
    }
    if (!o.defaultFileName.empty()) {
        dlg->SetFileName(widen(o.defaultFileName).c_str());
    }
    hr = dlg->Show(static_cast<HWND>(o.parent.value));
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
        return std::vector<std::filesystem::path>{};
    }
    if (FAILED(hr)) {
        return win::hrError(hr, "IFileDialog::Show failed");
    }
    std::vector<std::filesystem::path> out;
    if (kind == FileDialogKind::OpenMultiple) {
        win::ComPtr<IFileOpenDialog> open;
        win::ComPtr<IShellItemArray> items;
        if (FAILED(hr = dlg->QueryInterface(IID_IFileOpenDialog, open.putVoid())) || FAILED(hr = open->GetResults(items.put()))) {
            return win::hrError(hr, "IFileOpenDialog::GetResults failed");
        }
        DWORD count = 0;
        items->GetCount(&count);
        for (DWORD i = 0; i < count; ++i) {
            win::ComPtr<IShellItem> item;
            if (SUCCEEDED(items->GetItemAt(i, item.put()))) {
                auto p = itemPath(item.get());
                if (!p) {
                    return std::unexpected(std::move(p).error());
                }
                out.push_back(std::move(*p));
            }
        }
    } else {
        win::ComPtr<IShellItem> item;
        if (FAILED(hr = dlg->GetResult(item.put()))) {
            return win::hrError(hr, "IFileDialog::GetResult failed");
        }
        auto p = itemPath(item.get());
        if (!p) {
            return std::unexpected(std::move(p).error());
        }
        out.push_back(std::move(*p));
    }
    return out;
}

} // namespace

Result<std::vector<std::filesystem::path>> fileDialog(FileDialogKind kind, const FileDialogOptions& options) {
    if (auto a = dialogAvailability(); !a) {
        return std::unexpected(std::move(a).error());
    }
    return win::runOnSta([&] { return showFileDialog(kind, options); });
}

Result<MessageResponse> messageDialog(const MessageDialogOptions& o) {
    if (auto a = dialogAvailability(); !a) {
        return std::unexpected(std::move(a).error());
    }
    UINT flags = MB_SETFOREGROUND;
    switch (o.level) {
    case MessageLevel::Info: flags |= MB_ICONINFORMATION; break;
    case MessageLevel::Warning: flags |= MB_ICONWARNING; break;
    case MessageLevel::Error: flags |= MB_ICONERROR; break;
    case MessageLevel::Question: flags |= MB_ICONQUESTION; break;
    }
    switch (o.buttons) {
    case MessageButtons::Ok: flags |= MB_OK; break;
    case MessageButtons::OkCancel: flags |= MB_OKCANCEL; break;
    case MessageButtons::YesNo: flags |= MB_YESNO; break;
    case MessageButtons::YesNoCancel: flags |= MB_YESNOCANCEL; break;
    }
    const int r = MessageBoxW(static_cast<HWND>(o.parent.value), widen(o.message).c_str(), widen(o.title).c_str(), flags);
    switch (r) {
    case IDOK: return MessageResponse::Ok;
    case IDCANCEL: return MessageResponse::Cancel;
    case IDYES: return MessageResponse::Yes;
    case IDNO: return MessageResponse::No;
    case 0: return win::lastError("MessageBoxW failed");
    default: return MessageResponse::Cancel;
    }
}

} // namespace platformoryta::detail::backend
