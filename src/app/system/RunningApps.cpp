// VKey - Running process enumeration for the app-picker dropdowns
// SPDX-License-Identifier: GPL-3.0-only

#include "RunningApps.h"

#ifdef _WIN32

#include <Windows.h>
#include <TlHelp32.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <unordered_map>

#pragma comment(lib, "version.lib")

namespace NextKey {

namespace {

std::wstring ToLowerCopy(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring TrimCopy(const std::wstring& s) {
    size_t begin = 0;
    size_t end = s.size();
    while (begin < end && iswspace(s[begin])) ++begin;
    while (end > begin && iswspace(s[end - 1])) --end;
    return s.substr(begin, end - begin);
}

std::wstring QueryProcessImagePath(DWORD pid) {
    if (pid == 0) return {};
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};

    std::wstring path(1024, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    const BOOL ok = QueryFullProcessImageNameW(process, 0, path.data(), &size);
    CloseHandle(process);
    if (!ok) return {};
    path.resize(size);
    return path;
}

}  // namespace

bool DisplayNameLess(const std::wstring& nameA, const std::wstring& exeA,
                     const std::wstring& nameB, const std::wstring& exeB) {
    // Locale-aware so Vietnamese names sort sensibly.
    const int r = CompareStringEx(LOCALE_NAME_USER_DEFAULT,
                                  LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS,
                                  nameA.c_str(), static_cast<int>(nameA.size()),
                                  nameB.c_str(), static_cast<int>(nameB.size()),
                                  nullptr, nullptr, 0);
    if (r == CSTR_LESS_THAN) return true;
    if (r == CSTR_GREATER_THAN) return false;
    return exeA < exeB;
}

bool IsHiddenPickerProcess(const std::wstring& lowerExe) {
    return lowerExe == L"system" || lowerExe == L"system idle process" ||
           lowerExe == L"svchost.exe" || lowerExe == L"csrss.exe" ||
           lowerExe == L"smss.exe" || lowerExe == L"wininit.exe" ||
           lowerExe == L"services.exe" || lowerExe == L"lsass.exe" ||
           lowerExe == L"conhost.exe" || lowerExe == L"dwm.exe" ||
           lowerExe == L"vkey.exe" || lowerExe == L"[system process]";
}

std::wstring StripExeExtension(const std::wstring& exe) {
    constexpr size_t kExtLen = 4;  // ".exe"
    if (exe.size() > kExtLen &&
        _wcsicmp(exe.c_str() + exe.size() - kExtLen, L".exe") == 0) {
        return exe.substr(0, exe.size() - kExtLen);
    }
    return exe;
}

std::wstring ReadVersionDisplayName(const std::wstring& path) {
    if (path.empty()) return {};

    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (size == 0) return {};

    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};

    // String tables the file declares first, then the common English ones.
    std::vector<std::wstring> tables;
    struct LangCodePage { WORD lang; WORD codePage; };
    LangCodePage* translations = nullptr;
    UINT translationBytes = 0;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation",
                       reinterpret_cast<LPVOID*>(&translations), &translationBytes) &&
        translations) {
        const UINT count = translationBytes / sizeof(LangCodePage);
        for (UINT i = 0; i < count; ++i) {
            wchar_t buf[48] = {};
            swprintf_s(buf, L"\\StringFileInfo\\%04x%04x\\",
                       translations[i].lang, translations[i].codePage);
            tables.emplace_back(buf);
        }
    }
    tables.emplace_back(L"\\StringFileInfo\\040904b0\\");
    tables.emplace_back(L"\\StringFileInfo\\040904e4\\");
    tables.emplace_back(L"\\StringFileInfo\\04090000\\");

    for (const wchar_t* key : {L"FileDescription", L"ProductName"}) {
        for (const auto& table : tables) {
            const std::wstring query = table + key;
            wchar_t* value = nullptr;
            UINT chars = 0;
            if (VerQueryValueW(data.data(), query.c_str(),
                               reinterpret_cast<LPVOID*>(&value), &chars) &&
                value && chars > 0) {
                std::wstring text = TrimCopy(std::wstring(value, wcsnlen(value, chars)));
                if (!text.empty()) return text;
            }
        }
    }
    return {};
}

std::wstring ResolveDisplayName(const std::wstring& path, const std::wstring& exe) {
    static std::mutex mutex;
    static std::unordered_map<std::wstring, std::wstring> cache;  // lowercase path -> name

    if (!path.empty()) {
        const std::wstring key = ToLowerCopy(path);
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto it = cache.find(key);
            if (it != cache.end()) return it->second;
        }
        std::wstring name = ReadVersionDisplayName(path);
        if (name.empty()) name = StripExeExtension(exe);
        std::lock_guard<std::mutex> lock(mutex);
        cache.emplace(key, name);
        return name;
    }
    return StripExeExtension(exe);
}

std::vector<RunningAppInfo> EnumerateRunningApps(bool withDetails) {
    std::vector<RunningAppInfo> apps;
    std::unordered_map<std::wstring, size_t> indexByExe;

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return apps;

    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snapshot, &pe)) {
        do {
            std::wstring exe = ToLowerCopy(pe.szExeFile);
            if (IsHiddenPickerProcess(exe)) continue;

            auto [it, inserted] = indexByExe.try_emplace(exe, apps.size());
            if (inserted) {
                apps.push_back(RunningAppInfo{std::move(exe), {}, {}});
            }
            // Several instances share one entry; keep the first path we may read
            // (an elevated first instance can deny access while a later one won't).
            RunningAppInfo& app = apps[it->second];
            if (withDetails && app.fullPath.empty()) {
                app.fullPath = QueryProcessImagePath(pe.th32ProcessID);
            }
        } while (Process32NextW(snapshot, &pe));
    }
    CloseHandle(snapshot);

    if (withDetails) {
        for (auto& app : apps) {
            app.displayName = ResolveDisplayName(app.fullPath, app.exe);
        }
        std::sort(apps.begin(), apps.end(), [](const RunningAppInfo& a, const RunningAppInfo& b) {
            return DisplayNameLess(a.displayName, a.exe, b.displayName, b.exe);
        });
    } else {
        std::sort(apps.begin(), apps.end(),
                  [](const RunningAppInfo& a, const RunningAppInfo& b) { return a.exe < b.exe; });
    }
    return apps;
}

}  // namespace NextKey

#endif  // _WIN32
