// VKey - Running process enumeration for the app-picker dropdowns
// SPDX-License-Identifier: GPL-3.0-only
//
// Used by the Sciter app-list dialogs (App Overrides, Excluded Apps, TSF Apps).
// Plain Win32; no Sciter dependency, so it can be unit tested.

#pragma once

#ifdef _WIN32

#include <string>
#include <vector>

namespace NextKey {

struct RunningAppInfo {
    std::wstring exe;          // lowercase exe file name; the value configs are keyed by
    std::wstring displayName;  // filled only when details are requested
    std::wstring fullPath;     // filled only when details are requested; empty if access denied
};

/// True for processes the picker never lists (kernel/session processes, VKey itself).
[[nodiscard]] bool IsHiddenPickerProcess(const std::wstring& lowerExe);

/// "chrome.exe" -> "chrome". Leaves names without a trailing ".exe" untouched.
[[nodiscard]] std::wstring StripExeExtension(const std::wstring& exe);

/// FileDescription, else ProductName, from the file's version resource.
/// Returns "" when the file has no usable version strings.
[[nodiscard]] std::wstring ReadVersionDisplayName(const std::wstring& path);

/// ReadVersionDisplayName(path), falling back to the exe name without ".exe".
/// Results are cached per path for the life of the process.
[[nodiscard]] std::wstring ResolveDisplayName(const std::wstring& path, const std::wstring& exe);

/// Case-insensitive, locale-aware ordering of display names (ties: exe name).
[[nodiscard]] bool DisplayNameLess(const std::wstring& nameA, const std::wstring& exeA,
                                   const std::wstring& nameB, const std::wstring& exeB);

/// All running processes except IsHiddenPickerProcess ones, one entry per exe.
///   withDetails == false: exe only, sorted by exe (the original picker behaviour).
///   withDetails == true:  also full path + display name, sorted by display name.
[[nodiscard]] std::vector<RunningAppInfo> EnumerateRunningApps(bool withDetails);

}  // namespace NextKey

#endif  // _WIN32
