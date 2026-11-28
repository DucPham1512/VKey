// VKey - Window Picker Base Dialog
// SPDX-License-Identifier: GPL-3.0-only
//
// Base class for app-list dialogs that support window picking and
// running-app enumeration. Eliminates duplicate code across
// ExcludedAppsDialog, TsfAppsDialog, and AppOverridesDialog.

#pragma once

#include "SciterSubDialog.h"
#include "system/InstalledApps.h"
#include <string>
#include <unordered_map>
#include <vector>

#ifndef OCR_NORMAL
#define OCR_NORMAL 32512
#endif

namespace NextKey {

/// Base class for dialogs that let users pick windows or enumerate running apps.
/// Provides: system-cursor crosshair picking, exe-name lookup, the running-apps
/// dropdown feed (exe view or icon + name view) and the icons it shows.
/// Subclasses must implement onWindowPicked() to handle the picked exe name.
class WindowPickerDialog : public SciterSubDialog {
public:
    explicit WindowPickerDialog(const SubDialogConfig& config);

    /// Serves vkicon://app/<exe> icon URLs, defers everything else to the base.
    LRESULT on_load_data(LPSCN_LOAD_DATA pnmld) override;

protected:
    /// Called after stopWindowPicking() when the user clicks a window.
    /// exeName is lowercase. The cursor is already restored when this is called.
    virtual void onWindowPicked(const std::wstring& exeName) = 0;

    /// Handles the running-apps dropdown actions shared by every picker dialog:
    ///   "get-running-apps"                         -> calls JS setRunningApps(...)
    ///   "set-picker-view-icons" / "set-picker-view-exe" -> switches and saves the view
    /// Returns true if the action was one of these.
    bool handlePickerAction(const std::wstring& action);

    /// Get the lowercase exe name from a window handle. Returns "" on failure.
    [[nodiscard]] static std::wstring getExeNameFromWindow(HWND hwnd);

    /// Begin crosshair window picking (captures mouse, replaces system cursor).
    void startWindowPicking();

    /// End picking and restore cursor. Always safe to call even if not picking.
    void stopWindowPicking();

    /// Handles WM_SETCURSOR, WM_LBUTTONUP, WM_KEYDOWN (ESC) for the picker.
    LRESULT onCustomMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) override;

    bool isPickingWindow_ = false;
    HCURSOR savedArrowCursor_ = nullptr;

private:
    enum class InstalledState { NotLoaded, Loading, Ready };

    void sendRunningApps();
    void sendInstalledApps();
    void requestInstalledApps();
    void setPickerView(bool showIcons);
    void applyPickerViewAttribute();
    const std::vector<BYTE>& iconPngFor(const std::wstring& exe);

    bool showIcons_ = false;
    // Installed (Start menu) apps: icon view only, scanned once per dialog on a worker thread.
    InstalledState installedState_ = InstalledState::NotLoaded;
    std::vector<InstalledAppInfo> installedApps_;
    std::unordered_map<std::wstring, std::wstring> iconSourcePaths_;    // exe -> full path
    std::unordered_map<std::wstring, std::vector<BYTE>> iconPngCache_;  // exe -> PNG bytes
};

}  // namespace NextKey
