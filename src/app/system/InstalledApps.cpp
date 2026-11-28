// VKey - Installed (Start menu / desktop shortcut) apps for the app-picker dropdowns
// SPDX-License-Identifier: GPL-3.0-only

#include "InstalledApps.h"

#ifdef _WIN32

#include "RunningApps.h"

#include <Windows.h>
#include <ShlObj.h>
#include <Msi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <system_error>
#include <unordered_map>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "msi.lib")

namespace NextKey {

namespace {

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring FileNameOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

bool EndsWith(const std::wstring& s, const wchar_t* suffix) {
    const size_t n = wcslen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

bool FileExists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &raw)) && raw) {
        path = raw;
    }
    CoTaskMemFree(raw);
    return path;
}

struct ComInit {
    HRESULT hr;
    ComInit() : hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
    ~ComInit() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

struct LinkTarget {
    std::wstring path;
    std::wstring args;
};

/// Resolve a .lnk without IShellLink::Resolve (which may search the disk).
bool ReadShortcut(const std::wstring& lnkPath, LinkTarget& out) {
    // MSI "advertised" shortcuts (Office and others) point at an icon stub;
    // the Windows Installer knows the real component path.
    wchar_t product[39] = {};
    wchar_t feature[MAX_FEATURE_CHARS + 1] = {};
    wchar_t component[39] = {};
    if (MsiGetShortcutTargetW(lnkPath.c_str(), product, feature, component) == ERROR_SUCCESS) {
        wchar_t buf[MAX_PATH * 2] = {};
        DWORD len = static_cast<DWORD>(std::size(buf));
        const INSTALLSTATE state = MsiGetComponentPathW(product, component, buf, &len);
        if ((state == INSTALLSTATE_LOCAL || state == INSTALLSTATE_SOURCE) && buf[0]) {
            out.path = buf;
            out.args.clear();
            return true;
        }
    }

    ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) {
        return false;
    }
    ComPtr<IPersistFile> file;
    if (FAILED(link.As(&file)) || FAILED(file->Load(lnkPath.c_str(), STGM_READ))) {
        return false;
    }
    wchar_t path[MAX_PATH * 2] = {};
    if (link->GetPath(path, static_cast<int>(std::size(path)), nullptr, 0) != S_OK || !path[0]) {
        return false;  // no file target (URL, shell item, Store app)
    }
    wchar_t args[2048] = {};
    if (FAILED(link->GetArguments(args, static_cast<int>(std::size(args))))) args[0] = 0;
    out.path = path;
    out.args = args;
    return true;
}

/// Squirrel layout: <root>\Update.exe + <root>\app-1.2.3\<exeName>. Newest folder wins.
std::wstring ResolveSquirrelApp(const std::wstring& updateExePath, const std::wstring& exeName) {
    std::error_code ec;
    const fs::path root = fs::path(updateExePath).parent_path();
    fs::path best;
    fs::file_time_type bestTime{};
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        const std::wstring dir = Lower(it->path().filename().wstring());
        if (dir.rfind(L"app-", 0) != 0) continue;
        const fs::path candidate = it->path() / exeName;
        if (!fs::is_regular_file(candidate, ec)) continue;
        const auto time = fs::last_write_time(candidate, ec);
        if (best.empty() || time > bestTime) {
            best = candidate;
            bestTime = time;
        }
    }
    return best.wstring();
}

struct Candidate {
    std::wstring linkName;
    std::wstring path;
    bool hasArgs = false;
    bool resolvedLauncher = false;  // Squirrel stub already resolved to the real exe
};

void CollectShortcuts(const std::wstring& root, bool recursive,
                      std::unordered_map<std::wstring, std::vector<Candidate>>& byExe,
                      std::vector<std::wstring>& order) {
    if (root.empty()) return;
    std::error_code ec;
    auto handle = [&](const fs::directory_entry& entry) {
        std::error_code fileEc;
        if (!entry.is_regular_file(fileEc)) return;
        const std::wstring lnk = entry.path().wstring();
        if (!EndsWith(Lower(lnk), L".lnk")) return;

        LinkTarget target;
        if (!ReadShortcut(lnk, target)) return;

        std::wstring path = target.path;
        std::wstring exe = Lower(FileNameOf(path));
        if (!EndsWith(exe, L".exe")) return;

        bool resolved = false;
        if (exe == L"update.exe") {
            const std::wstring real = ParseProcessStartArg(target.args);
            if (!real.empty()) {
                const std::wstring realPath = ResolveSquirrelApp(path, real);
                if (!realPath.empty()) {
                    path = realPath;
                    exe = Lower(FileNameOf(realPath));
                    resolved = true;
                }
            }
        }

        const std::wstring linkName = entry.path().stem().wstring();
        if (IsHiddenPickerProcess(exe) || IsInstallerLike(exe, Lower(linkName))) return;
        if (!FileExists(path)) return;

        auto [it, inserted] = byExe.try_emplace(exe);
        if (inserted) order.push_back(exe);
        it->second.push_back(Candidate{linkName, path, !target.args.empty() && !resolved, resolved});
    };

    if (recursive) {
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            handle(*it);
        }
    } else {
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            handle(*it);
        }
    }
}

}  // namespace

std::wstring ParseProcessStartArg(const std::wstring& args) {
    const std::wstring lower = Lower(args);
    static const std::wstring kFlag = L"--processstart";
    size_t pos = lower.find(kFlag);
    if (pos == std::wstring::npos) return {};
    pos += kFlag.size();
    // Squirrel also accepts "--processStartAndWait"; skip any letters after the flag.
    while (pos < args.size() && iswalpha(args[pos])) ++pos;
    if (pos < args.size() && args[pos] == L'=') ++pos;
    while (pos < args.size() && iswspace(args[pos])) ++pos;
    if (pos >= args.size()) return {};

    std::wstring value;
    if (args[pos] == L'"') {
        const size_t close = args.find(L'"', pos + 1);
        value = args.substr(pos + 1, close == std::wstring::npos ? std::wstring::npos : close - pos - 1);
    } else {
        size_t end = pos;
        while (end < args.size() && !iswspace(args[end])) ++end;
        value = args.substr(pos, end - pos);
    }
    // Only a bare exe name is meaningful here.
    if (value.find_first_of(L"\\/") != std::wstring::npos || !EndsWith(Lower(value), L".exe")) {
        return {};
    }
    return value;
}

bool LooksLikeLauncher(const std::wstring& lowerExe) {
    const std::wstring stem = StripExeExtension(lowerExe);
    for (const wchar_t* token : {L"launcher", L"bootstrap", L"updater", L"update"}) {
        if (stem.find(token) != std::wstring::npos) return true;
    }
    return false;
}

bool IsInstallerLike(const std::wstring& lowerExe, const std::wstring& lowerLinkName) {
    const std::wstring stem = StripExeExtension(lowerExe);
    if (stem == L"msiexec" || stem == L"setup" || stem == L"install" || stem == L"installer") return true;
    if (stem.rfind(L"unins", 0) == 0 || stem.find(L"uninstall") != std::wstring::npos) return true;
    if (lowerLinkName.find(L"uninstall") != std::wstring::npos) return true;
    return false;
}

std::vector<InstalledAppInfo> EnumerateInstalledApps() noexcept {
    std::vector<InstalledAppInfo> apps;
    try {
        ComInit com;
        std::unordered_map<std::wstring, std::vector<Candidate>> byExe;
        std::vector<std::wstring> order;

        CollectShortcuts(KnownFolder(FOLDERID_CommonPrograms), true, byExe, order);
        CollectShortcuts(KnownFolder(FOLDERID_Programs), true, byExe, order);
        CollectShortcuts(KnownFolder(FOLDERID_PublicDesktop), false, byExe, order);
        CollectShortcuts(KnownFolder(FOLDERID_Desktop), false, byExe, order);

        apps.reserve(order.size());
        for (const auto& exe : order) {
            const auto& candidates = byExe[exe];
            // Prefer a shortcut that launches the exe plainly (no arguments).
            auto plain = std::find_if(candidates.begin(), candidates.end(),
                                      [](const Candidate& c) { return !c.hasArgs; });
            const Candidate& chosen = plain != candidates.end() ? *plain : candidates.front();

            InstalledAppInfo info;
            info.exe = exe;
            info.fullPath = chosen.path;
            // Several shortcuts that all pass arguments to one exe (mmc.exe for the
            // admin tools, rundll32 ...) mean the exe is a host: its own name is
            // more honest than whichever shortcut came first.
            const bool sharedHost = plain == candidates.end() && candidates.size() > 1;
            info.displayName = sharedHost ? ResolveDisplayName(chosen.path, exe) : chosen.linkName;
            info.likelyLauncher = !chosen.resolvedLauncher && LooksLikeLauncher(exe);
            apps.push_back(std::move(info));
        }

        std::sort(apps.begin(), apps.end(), [](const InstalledAppInfo& a, const InstalledAppInfo& b) {
            return DisplayNameLess(a.displayName, a.exe, b.displayName, b.exe);
        });
    } catch (...) {
        // Partial results are still useful; a scan failure must never take the dialog down.
    }
    return apps;
}

}  // namespace NextKey

#endif  // _WIN32
