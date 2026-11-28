// VKey - Window Picker Base Dialog Implementation
// SPDX-License-Identifier: GPL-3.0-only

#include "WindowPickerDialog.h"
#include "helpers/AppHelpers.h"
#include "core/config/ConfigManager.h"
#include "system/RunningApps.h"
#include "sciter-x-dom.hpp"
#include "sciter-x-graphics.hpp"
#include <shellapi.h>
#include <ShlObj.h>
#include <cwchar>
#include <cwctype>
#include <memory>
#include <thread>

namespace NextKey {

namespace {

// Posted by the installed-apps worker; lParam owns a heap std::vector<InstalledAppInfo>.
constexpr UINT WM_PICKER_INSTALLED_APPS = WM_APP + 21;

constexpr wchar_t kIconScheme[] = L"vkicon://app/";
constexpr size_t kIconSchemeLen = (sizeof(kIconScheme) / sizeof(wchar_t)) - 1;

/// Decode %XX escapes (UTF-8) in case Sciter normalised the icon URL.
std::wstring PercentDecode(const wchar_t* s) {
    std::string bytes;
    for (const wchar_t* p = s; *p; ++p) {
        if (*p == L'%' && iswxdigit(p[1]) && iswxdigit(p[2])) {
            const wchar_t hex[3] = {p[1], p[2], 0};
            bytes.push_back(static_cast<char>(wcstoul(hex, nullptr, 16)));
            p += 2;
        } else if (*p < 0x80) {
            bytes.push_back(static_cast<char>(*p));
        } else {
            // Already-decoded non-ASCII: re-encode as UTF-8 so one decode path handles both.
            char buf[8] = {};
            const int n = WideCharToMultiByte(CP_UTF8, 0, p, 1, buf, sizeof(buf), nullptr, nullptr);
            bytes.append(buf, n > 0 ? static_cast<size_t>(n) : 0);
        }
    }
    if (bytes.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(len > 0 ? len : 0), L'\0');
    if (len > 0) {
        MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), out.data(), len);
    }
    return out;
}

/// Pixel size for a 24 CSS-px icon at this window's DPI.
int IconPixelSize(HWND hwnd) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static const auto pfn = reinterpret_cast<GetDpiForWindowFn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    UINT dpi = (pfn && hwnd) ? pfn(hwnd) : 0;
    if (dpi == 0) dpi = 96;
    return MulDiv(24, static_cast<int>(dpi), 96);
}

/// HICON -> PNG bytes via Sciter's encoder. Returns empty on failure.
std::vector<BYTE> IconToPng(HICON icon) {
    std::vector<BYTE> png;
    if (!icon) return png;

    ICONINFO info = {};
    if (!GetIconInfo(icon, &info)) return png;

    if (info.hbmColor) {
        BITMAP bm = {};
        if (GetObjectW(info.hbmColor, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0 &&
            bm.bmWidth <= 256 && bm.bmHeight <= 256) {
            const int w = bm.bmWidth;
            const int h = bm.bmHeight;

            BITMAPINFO bi = {};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -h;  // top-down
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;

            const size_t pixelCount = static_cast<size_t>(w) * static_cast<size_t>(h);
            std::vector<BYTE> pixels(pixelCount * 4);
            HDC dc = GetDC(nullptr);
            bool ok = dc && GetDIBits(dc, info.hbmColor, 0, static_cast<UINT>(h), pixels.data(),
                                      &bi, DIB_RGB_COLORS) == h;
            if (ok) {
                bool hasAlpha = false;
                for (size_t i = 0; i < pixelCount && !hasAlpha; ++i) {
                    hasAlpha = pixels[i * 4 + 3] != 0;
                }
                if (!hasAlpha) {
                    // Legacy icon without an alpha channel: transparency lives in the AND mask.
                    std::vector<BYTE> mask(pixelCount * 4);
                    const bool maskOk = info.hbmMask &&
                        GetDIBits(dc, info.hbmMask, 0, static_cast<UINT>(h), mask.data(),
                                  &bi, DIB_RGB_COLORS) == h;
                    for (size_t i = 0; i < pixelCount; ++i) {
                        pixels[i * 4 + 3] = (maskOk && mask[i * 4] != 0) ? 0 : 255;
                    }
                }
            }
            if (dc) ReleaseDC(nullptr, dc);

            if (ok) {
                sciter::image img = sciter::image::create(static_cast<UINT>(w), static_cast<UINT>(h),
                                                          pixels.data(), SCITER_PIXMAP_FORMAT_RAW);
                if (img.is_valid()) {
                    sciter::bytes_writer writer;
                    img.save(writer, SCITER_IMAGE_ENCODING_PNG);
                    const aux::bytes encoded = writer.bytes();
                    png.assign(encoded.start, encoded.start + encoded.length);
                }
            }
        }
        DeleteObject(info.hbmColor);
    }
    if (info.hbmMask) DeleteObject(info.hbmMask);
    return png;
}

std::vector<BYTE> ExtractFileIconPng(const std::wstring& path, int size) {
    if (path.empty()) return {};
    HICON icon = nullptr;
    if (SHDefExtractIconW(path.c_str(), 0, 0, &icon, nullptr, static_cast<UINT>(size)) != S_OK) {
        return {};
    }
    std::vector<BYTE> png = IconToPng(icon);
    DestroyIcon(icon);
    return png;
}

const std::vector<BYTE>& GenericAppIconPng() {
    static const std::vector<BYTE> png = [] {
        SHSTOCKICONINFO sii = {};
        sii.cbSize = sizeof(sii);
        std::vector<BYTE> bytes;
        if (SUCCEEDED(SHGetStockIconInfo(SIID_APPLICATION, SHGSI_ICON | SHGSI_LARGEICON, &sii))) {
            bytes = IconToPng(sii.hIcon);
            DestroyIcon(sii.hIcon);
        }
        return bytes;
    }();
    return png;
}

}  // namespace

WindowPickerDialog::WindowPickerDialog(const SubDialogConfig& config)
    : SciterSubDialog(config) {
    showIcons_ = ConfigManager::LoadUIConfigOrDefault().appPickerShowIcons;
    applyPickerViewAttribute();
}

LRESULT WindowPickerDialog::on_load_data(LPSCN_LOAD_DATA pnmld) {
    if (pnmld && pnmld->uri && wcsncmp(pnmld->uri, kIconScheme, kIconSchemeLen) == 0) {
        const std::wstring exe = ToLowerAscii(PercentDecode(pnmld->uri + kIconSchemeLen));
        const std::vector<BYTE>& png = iconPngFor(exe);
        if (png.empty()) return LOAD_DISCARD;
        ::SciterDataReady(pnmld->hwnd, pnmld->uri, png.data(), static_cast<UINT>(png.size()));
        return LOAD_OK;
    }
    return SciterSubDialog::on_load_data(pnmld);
}

bool WindowPickerDialog::handlePickerAction(const std::wstring& action) {
    if (action == L"get-running-apps") {
        sendRunningApps();
        return true;
    }
    if (action == L"set-picker-view-icons" || action == L"set-picker-view-exe") {
        setPickerView(action == L"set-picker-view-icons");
        return true;
    }
    return false;
}

void WindowPickerDialog::sendRunningApps() {
    const auto apps = EnumerateRunningApps(showIcons_);
    sciter::value arr;
    for (size_t i = 0; i < apps.size(); ++i) {
        const auto& app = apps[i];
        if (!showIcons_) {
            // Exe view: the original payload, an array of exe-name strings.
            arr.set_item(static_cast<int>(i), sciter::value(app.exe.c_str()));
            continue;
        }
        iconSourcePaths_[app.exe] = app.fullPath;
        const std::wstring iconUrl = std::wstring(kIconScheme) + app.exe;
        sciter::value item = sciter::value::make_map();
        item.set_item(sciter::value("exe"), sciter::value(app.exe.c_str()));
        item.set_item(sciter::value("name"), sciter::value(app.displayName.c_str()));
        item.set_item(sciter::value("icon"), sciter::value(iconUrl.c_str()));
        arr.set_item(static_cast<int>(i), item);
    }
    call_function("setRunningApps", arr);

    if (showIcons_) {
        if (installedState_ == InstalledState::Ready) {
            sendInstalledApps();
        } else {
            requestInstalledApps();
        }
    }
}

void WindowPickerDialog::requestInstalledApps() {
    if (installedState_ != InstalledState::NotLoaded) return;
    installedState_ = InstalledState::Loading;

    // Reading every Start menu shortcut takes long enough to stall the dialog,
    // so it runs on a worker; the result comes back as WM_PICKER_INSTALLED_APPS.
    // Detached: subdialogs end with ExitProcess, and a late post to a destroyed
    // window just fails (the vector is freed below).
    const HWND hwnd = get_hwnd();
    std::thread([hwnd] {
        auto apps = std::make_unique<std::vector<InstalledAppInfo>>(EnumerateInstalledApps());
        if (PostMessageW(hwnd, WM_PICKER_INSTALLED_APPS, 0, reinterpret_cast<LPARAM>(apps.get()))) {
            apps.release();  // ownership passed to the UI thread
        }
    }).detach();
}

void WindowPickerDialog::sendInstalledApps() {
    sciter::value arr;
    for (size_t i = 0; i < installedApps_.size(); ++i) {
        const auto& app = installedApps_[i];
        // A running instance's path (set by sendRunningApps) wins for the icon.
        iconSourcePaths_.try_emplace(app.exe, app.fullPath);
        const std::wstring iconUrl = std::wstring(kIconScheme) + app.exe;
        sciter::value item = sciter::value::make_map();
        item.set_item(sciter::value("exe"), sciter::value(app.exe.c_str()));
        item.set_item(sciter::value("name"), sciter::value(app.displayName.c_str()));
        item.set_item(sciter::value("icon"), sciter::value(iconUrl.c_str()));
        item.set_item(sciter::value("launcher"), sciter::value(app.likelyLauncher));
        arr.set_item(static_cast<int>(i), item);
    }
    call_function("setInstalledApps", arr);
}

void WindowPickerDialog::setPickerView(bool showIcons) {
    showIcons_ = showIcons;
    applyPickerViewAttribute();

    UIConfig uiConfig = ConfigManager::LoadUIConfigOrDefault();
    if (uiConfig.appPickerShowIcons != showIcons) {
        uiConfig.appPickerShowIcons = showIcons;
        (void)ConfigManager::SaveUIConfig(ConfigManager::GetConfigPath(), uiConfig);
    }
}

void WindowPickerDialog::applyPickerViewAttribute() {
    sciter::dom::element htmlRoot(get_root());
    if (!htmlRoot.is_valid()) return;
    sciter::dom::element body = htmlRoot.find_first("body");
    if (body.is_valid()) {
        body.set_attribute("data-app-picker-view", showIcons_ ? L"icons" : L"exe");
    }
}

const std::vector<BYTE>& WindowPickerDialog::iconPngFor(const std::wstring& exe) {
    auto cached = iconPngCache_.find(exe);
    if (cached != iconPngCache_.end()) return cached->second;

    std::vector<BYTE> png;
    auto source = iconSourcePaths_.find(exe);
    if (source != iconSourcePaths_.end()) {
        png = ExtractFileIconPng(source->second, IconPixelSize(get_hwnd()));
    }
    if (png.empty()) png = GenericAppIconPng();
    return iconPngCache_.emplace(exe, std::move(png)).first->second;
}

std::wstring WindowPickerDialog::getExeNameFromWindow(HWND hwnd) {
    if (!hwnd) return L"";

    DWORD processId = 0;
    GetWindowThreadProcessId(hwnd, &processId);
    if (processId == 0) return L"";

    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!hProcess) return L"";

    wchar_t exePath[MAX_PATH] = {};
    DWORD size = MAX_PATH;
    std::wstring result;
    if (QueryFullProcessImageNameW(hProcess, 0, exePath, &size)) {
        const wchar_t* filename = wcsrchr(exePath, L'\\');
        result = ToLowerAscii(filename ? filename + 1 : exePath);
    }
    CloseHandle(hProcess);
    return result;
}

void WindowPickerDialog::startWindowPicking() {
    isPickingWindow_ = true;
    SetCapture(get_hwnd());

    // Save original arrow cursor before replacing
    HCURSOR hOriginalArrow = LoadCursor(nullptr, IDC_ARROW);
    savedArrowCursor_ = CopyCursor(hOriginalArrow);

    // Replace system arrow cursor with crosshair globally
    HCURSOR hCross = LoadCursor(nullptr, IDC_CROSS);
    SetSystemCursor(CopyCursor(hCross), OCR_NORMAL);
}

void WindowPickerDialog::stopWindowPicking() {
    isPickingWindow_ = false;
    ReleaseCapture();

    // Restore original arrow cursor (SetSystemCursor takes ownership of the handle)
    if (savedArrowCursor_) {
        SetSystemCursor(savedArrowCursor_, OCR_NORMAL);
        savedArrowCursor_ = nullptr;
    }

    SetForegroundWindow(get_hwnd());
}

LRESULT WindowPickerDialog::onCustomMessage(HWND hwnd, UINT msg,
                                             WPARAM wParam, LPARAM lParam) {
    // Installed-apps worker finished (see requestInstalledApps)
    if (msg == WM_PICKER_INSTALLED_APPS) {
        std::unique_ptr<std::vector<InstalledAppInfo>> apps(
            reinterpret_cast<std::vector<InstalledAppInfo>*>(lParam));
        if (apps) installedApps_ = std::move(*apps);
        installedState_ = InstalledState::Ready;
        if (showIcons_) sendInstalledApps();
        return 0;
    }

    // Window Picker: show crosshair cursor continuously
    if (msg == WM_SETCURSOR && isPickingWindow_) {
        SetCursor(LoadCursor(nullptr, IDC_CROSS));
        return TRUE;
    }

    // Window Picker: click to capture target window
    if (msg == WM_LBUTTONUP && isPickingWindow_) {
        POINT pt;
        GetCursorPos(&pt);
        HWND targetWnd = WindowFromPoint(pt);
        if (targetWnd) targetWnd = GetAncestor(targetWnd, GA_ROOT);

        if (targetWnd && targetWnd != hwnd) {
            std::wstring exeName = getExeNameFromWindow(targetWnd);
            if (!exeName.empty()) {
                stopWindowPicking();
                onWindowPicked(exeName);
                return 0;
            }
        }
        stopWindowPicking();
        return 0;
    }

    // Window Picker: ESC to cancel
    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE && isPickingWindow_) {
        stopWindowPicking();
        return 0;
    }

    return -1;  // Unhandled
}

}  // namespace NextKey
