// VKey - Installed (Start menu / desktop shortcut) apps for the app-picker dropdowns
// SPDX-License-Identifier: GPL-3.0-only
//
// Reads .lnk shortcuts from the Start menu (all users + current user, recursive)
// and the desktops (top level only), resolves each to an exe, and returns one
// entry per exe. Desktop apps only: Store apps have no exe to key a config by.
// Plain Win32/COM; no Sciter dependency, so it can be unit tested.
//
// Launcher handling (a shortcut's exe is not always the process you type into):
//   - Squirrel/Electron "Update.exe --processStart X.exe" resolves to app-*\X.exe
//   - MSI advertised shortcuts (e.g. Office) resolve through the Windows Installer
//   - exe names that look like launchers/updaters are flagged likelyLauncher
//   - uninstallers, installers and msiexec are dropped

#pragma once

#ifdef _WIN32

#include <string>
#include <vector>

namespace NextKey {

struct InstalledAppInfo {
    std::wstring exe;          // lowercase exe file name; the value configs are keyed by
    std::wstring displayName;  // shortcut name (or the exe's version name for shared hosts)
    std::wstring fullPath;     // resolved exe path
    bool likelyLauncher = false;
};

/// "--processStart \"Discord.exe\" --process-start-args ..." -> "Discord.exe" ("" if absent).
[[nodiscard]] std::wstring ParseProcessStartArg(const std::wstring& args);

/// True for exe names that usually start another process (launcher, updater, bootstrap).
[[nodiscard]] bool LooksLikeLauncher(const std::wstring& lowerExe);

/// True for uninstallers/installers, by exe name or shortcut name.
[[nodiscard]] bool IsInstallerLike(const std::wstring& lowerExe, const std::wstring& lowerLinkName);

/// Blocking scan (tens to hundreds of ms); call it off the UI thread.
/// Never throws: returns what it could read.
[[nodiscard]] std::vector<InstalledAppInfo> EnumerateInstalledApps() noexcept;

}  // namespace NextKey

#endif  // _WIN32
