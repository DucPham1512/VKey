// VKey — InstalledApps (Start menu apps for the app picker) unit tests (Windows-only)
// SPDX-License-Identifier: GPL-3.0-only

#include <gtest/gtest.h>
#include "app/system/InstalledApps.h"
#include "app/system/RunningApps.h"

#ifdef _WIN32

#include <Windows.h>
#include <cwctype>
#include <set>

namespace NextKey {

TEST(InstalledAppsTest, ParseProcessStartArg_Squirrel) {
    EXPECT_EQ(ParseProcessStartArg(L"--processStart \"Discord.exe\""), L"Discord.exe");
    EXPECT_EQ(ParseProcessStartArg(L"--processStart Slack.exe"), L"Slack.exe");
    EXPECT_EQ(ParseProcessStartArg(L"--processStart \"GitHubDesktop.exe\" --process-start-args \"--x\""),
              L"GitHubDesktop.exe");
    EXPECT_EQ(ParseProcessStartArg(L"--processStartAndWait \"App.exe\""), L"App.exe");
    EXPECT_EQ(ParseProcessStartArg(L"--PROCESSSTART=App.exe"), L"App.exe");
}

TEST(InstalledAppsTest, ParseProcessStartArg_Rejects) {
    EXPECT_EQ(ParseProcessStartArg(L""), L"");
    EXPECT_EQ(ParseProcessStartArg(L"--update https://example"), L"");
    EXPECT_EQ(ParseProcessStartArg(L"--processStart"), L"");
    EXPECT_EQ(ParseProcessStartArg(L"--processStart \"C:\\x\\App.exe\""), L"");  // paths not allowed
    EXPECT_EQ(ParseProcessStartArg(L"--processStart readme.txt"), L"");
}

TEST(InstalledAppsTest, LooksLikeLauncher) {
    EXPECT_TRUE(LooksLikeLauncher(L"launcher.exe"));
    EXPECT_TRUE(LooksLikeLauncher(L"epicgameslauncher.exe"));
    EXPECT_TRUE(LooksLikeLauncher(L"update.exe"));
    EXPECT_TRUE(LooksLikeLauncher(L"bootstrapper.exe"));
    EXPECT_FALSE(LooksLikeLauncher(L"code.exe"));
    EXPECT_FALSE(LooksLikeLauncher(L"blender.exe"));
    EXPECT_FALSE(LooksLikeLauncher(L"winword.exe"));
}

TEST(InstalledAppsTest, IsInstallerLike) {
    EXPECT_TRUE(IsInstallerLike(L"unins000.exe", L"uninstall foo"));
    EXPECT_TRUE(IsInstallerLike(L"uninstall.exe", L"foo"));
    EXPECT_TRUE(IsInstallerLike(L"msiexec.exe", L"foo"));
    EXPECT_TRUE(IsInstallerLike(L"setup.exe", L"foo"));
    EXPECT_TRUE(IsInstallerLike(L"foo.exe", L"uninstall foo"));
    EXPECT_FALSE(IsInstallerLike(L"code.exe", L"visual studio code"));
    EXPECT_FALSE(IsInstallerLike(L"setupapi-viewer.exe", L"viewer"));
}

TEST(InstalledAppsTest, EnumerationIsWellFormed) {
    // Content depends on the machine (CI runners have few shortcuts), so only
    // structural guarantees are checked.
    const auto apps = EnumerateInstalledApps();
    std::set<std::wstring> seen;
    for (size_t i = 0; i < apps.size(); ++i) {
        const auto& app = apps[i];
        std::wstring lower = app.exe;
        for (auto& c : lower) c = static_cast<wchar_t>(towlower(c));
        EXPECT_EQ(app.exe, lower);
        EXPECT_GT(app.exe.size(), 4u);
        EXPECT_EQ(app.exe.substr(app.exe.size() - 4), L".exe") << app.exe;
        EXPECT_TRUE(seen.insert(app.exe).second) << "duplicate " << app.exe;
        EXPECT_FALSE(app.displayName.empty()) << app.exe;
        EXPECT_FALSE(IsHiddenPickerProcess(app.exe)) << app.exe;
        EXPECT_FALSE(IsInstallerLike(app.exe, L"")) << app.exe;
        const DWORD attrs = GetFileAttributesW(app.fullPath.c_str());
        EXPECT_NE(attrs, INVALID_FILE_ATTRIBUTES) << app.fullPath;
        if (i > 0) {
            EXPECT_FALSE(DisplayNameLess(app.displayName, app.exe,
                                         apps[i - 1].displayName, apps[i - 1].exe))
                << "not sorted at " << app.exe;
        }
    }
}

}  // namespace NextKey

#endif  // _WIN32
