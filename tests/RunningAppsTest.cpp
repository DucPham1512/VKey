// VKey — RunningApps (app-picker process enumeration) unit tests (Windows-only)
// SPDX-License-Identifier: GPL-3.0-only

#include <gtest/gtest.h>
#include "app/system/RunningApps.h"

#ifdef _WIN32

#include <Windows.h>
#include <algorithm>
#include <cwctype>
#include <set>

namespace NextKey {

namespace {

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring OwnExePath() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

std::wstring OwnExeName() {
    const std::wstring path = OwnExePath();
    const size_t slash = path.find_last_of(L'\\');
    return Lower(slash == std::wstring::npos ? path : path.substr(slash + 1));
}

std::wstring SystemFile(const wchar_t* name) {
    wchar_t dir[MAX_PATH] = {};
    GetSystemDirectoryW(dir, MAX_PATH);
    return std::wstring(dir) + L"\\" + name;
}

}  // namespace

TEST(RunningAppsTest, StripExeExtension) {
    EXPECT_EQ(StripExeExtension(L"chrome.exe"), L"chrome");
    EXPECT_EQ(StripExeExtension(L"Code.EXE"), L"Code");
    EXPECT_EQ(StripExeExtension(L"noext"), L"noext");
    EXPECT_EQ(StripExeExtension(L".exe"), L".exe");
    EXPECT_EQ(StripExeExtension(L"archive.exe.bak"), L"archive.exe.bak");
}

TEST(RunningAppsTest, HiddenProcesses) {
    EXPECT_TRUE(IsHiddenPickerProcess(L"svchost.exe"));
    EXPECT_TRUE(IsHiddenPickerProcess(L"vkey.exe"));
    EXPECT_TRUE(IsHiddenPickerProcess(L"[system process]"));
    EXPECT_FALSE(IsHiddenPickerProcess(L"chrome.exe"));
    EXPECT_FALSE(IsHiddenPickerProcess(L"explorer.exe"));
}

TEST(RunningAppsTest, ReadVersionDisplayName_SystemDll) {
    // kernel32.dll always carries a FileDescription.
    EXPECT_FALSE(ReadVersionDisplayName(SystemFile(L"kernel32.dll")).empty());
}

TEST(RunningAppsTest, ReadVersionDisplayName_MissingFile) {
    EXPECT_TRUE(ReadVersionDisplayName(L"C:\\definitely\\not\\here.exe").empty());
    EXPECT_TRUE(ReadVersionDisplayName(L"").empty());
}

TEST(RunningAppsTest, ResolveDisplayName_FallsBackToExeName) {
    EXPECT_EQ(ResolveDisplayName(L"", L"myapp.exe"), L"myapp");
    EXPECT_EQ(ResolveDisplayName(L"C:\\definitely\\not\\here.exe", L"here.exe"), L"here");
}

TEST(RunningAppsTest, ResolveDisplayName_PrefersVersionInfo) {
    const std::wstring path = SystemFile(L"kernel32.dll");
    EXPECT_EQ(ResolveDisplayName(path, L"kernel32.dll"), ReadVersionDisplayName(path));
}

TEST(RunningAppsTest, ExeListIsLowercaseSortedUniqueAndFiltered) {
    const auto apps = EnumerateRunningApps(false);
    ASSERT_FALSE(apps.empty());

    std::set<std::wstring> seen;
    for (size_t i = 0; i < apps.size(); ++i) {
        const auto& app = apps[i];
        EXPECT_EQ(app.exe, Lower(app.exe));
        EXPECT_FALSE(IsHiddenPickerProcess(app.exe)) << app.exe;
        EXPECT_TRUE(seen.insert(app.exe).second) << "duplicate " << app.exe;
        EXPECT_TRUE(app.displayName.empty());
        EXPECT_TRUE(app.fullPath.empty());
        if (i > 0) EXPECT_LT(apps[i - 1].exe, app.exe);
    }
    EXPECT_TRUE(seen.count(OwnExeName()) == 1);
}

TEST(RunningAppsTest, DetailedListHasSameExesAndOwnDetails) {
    const auto plain = EnumerateRunningApps(false);
    const auto detailed = EnumerateRunningApps(true);

    std::set<std::wstring> detailedExes;
    for (const auto& app : detailed) {
        detailedExes.insert(app.exe);
        EXPECT_FALSE(app.displayName.empty()) << "no display name for " << app.exe;
    }
    // Processes can start/exit between the two snapshots; our own must be in both.
    EXPECT_TRUE(detailedExes.count(OwnExeName()) == 1);
    EXPECT_GT(detailed.size(), plain.size() / 2);

    auto own = std::find_if(detailed.begin(), detailed.end(),
                            [](const RunningAppInfo& a) { return a.exe == OwnExeName(); });
    ASSERT_NE(own, detailed.end());
    EXPECT_EQ(Lower(own->fullPath), Lower(OwnExePath()));
    // The test binary has no version resource, so the name falls back to the exe stem.
    EXPECT_EQ(own->displayName, StripExeExtension(own->exe));
}

}  // namespace NextKey

#endif  // _WIN32
