// VKey Shared JavaScript Utilities
// Reusable functions for all Sciter dialogs

// ============================================
// SUBDIALOG INIT - Common setup for subdialog windows
// ============================================

// Common subdialog initialization (blur + theme + scrollbar + i18n)
// Theme is set by C++ via body class before JS runs; JS reads it here.
// Translations are deferred to next frame so C++ can set lang="en" after load().
function initSubDialog(scrollSelector) {
    var isDark = document.body.classList.contains("dark");
    requestAnimationFrame(function() {
        if (!document.body.classList.contains("win10")) {
            Window.this.blurBehind = (document.body.classList.contains("dark") ? "dark" : "light") + " source-auto";
        } else {
            Window.this.blurBehind = "none";
        }
    });

    if (scrollSelector) initializeScrollbarResize(scrollSelector);
    requestAnimationFrame(function() {
        if (typeof applyTranslations === "function") applyTranslations();
    });
}

var THEME_BASE_RGB_DARK = "18, 20, 28";
var THEME_BASE_RGB_LIGHT = "244, 245, 247";

function getThemeBackgroundColor(isDark, opacity) {
    var baseRgb = isDark ? THEME_BASE_RGB_DARK : THEME_BASE_RGB_LIGHT;
    return "rgba(" + baseRgb + ", " + opacity + ")";
}

// Set background opacity (called from C++ via call_function)
// Shared between all subdialogs that use frosted glass effect
function setBackgroundOpacity(value) {
    var opacity = value / 100;
    var container = document.getElementById("main-container");
    if (container) {
        var isDark = document.body.classList.contains("dark");
        container.style.backgroundColor = getThemeBackgroundColor(isDark, opacity);
    }
}

// ============================================
// SCROLLBAR RESIZE - Thin when idle, normal when scrolling
// Sciter approach: Find scrollbar element and style directly
// ============================================
var scrollResizeTimeout = null;

function initializeScrollbarResize(containerSelector) {
    containerSelector = containerSelector || ".tab-body, .macro-list, .app-list";
    var containers = document.querySelectorAll(containerSelector);

    containers.forEach(function (container) {
        // Find the scrollbar element inside container
        var scrollbar = container.querySelector("scrollbar");

        if (scrollbar) {
            // Initially thin
            setScrollbarThin(scrollbar);

            // Expand on scroll
            container.addEventListener("scroll", function () {
                setScrollbarNormal(scrollbar);
                resetShrinkTimer(scrollbar);
            });

            // Expand on mouse wheel
            container.addEventListener("wheel", function () {
                setScrollbarNormal(scrollbar);
                resetShrinkTimer(scrollbar);
            });

            // Expand on hover
            container.addEventListener("mouseenter", function () {
                setScrollbarNormal(scrollbar);
            });

            // Shrink on leave
            container.addEventListener("mouseleave", function () {
                shrinkScrollbarDelayed(scrollbar, 500);
            });
        }
    });
}

function setScrollbarThin(scrollbar) {
    scrollbar.style.width = "2px";
    scrollbar.style.opacity = "0.3";
}

function setScrollbarNormal(scrollbar) {
    scrollbar.style.width = "6px";
    scrollbar.style.opacity = "1";
}

function resetShrinkTimer(scrollbar) {
    if (scrollResizeTimeout) {
        clearTimeout(scrollResizeTimeout);
        scrollResizeTimeout = null;
    }
}

function shrinkScrollbarDelayed(scrollbar, delay) {
    if (scrollResizeTimeout) {
        clearTimeout(scrollResizeTimeout);
    }
    scrollResizeTimeout = setTimeout(function () {
        setScrollbarThin(scrollbar);
    }, delay);
}

// ============================================
// RUNNING APPS DROPDOWN - Shared dropdown component
// Used by excludedapps.js and appoverrides.js
// ============================================

/**
 * Creates a running apps dropdown controller
 * @param {Object} options Configuration options
 * @param {string} options.inputId - ID of the input element
 * @param {string} options.dropdownId - ID of the dropdown container element
 * @param {function} options.triggerAction - Function to call C++ actions
 * @returns {Object} Controller object with methods
 */
function createRunningAppsDropdown(options) {
    var inputId = options.inputId || "app-name";
    var dropdownId = options.dropdownId || "running-apps-dropdown";
    var triggerAction = options.triggerAction;

    // State
    var runningApps = [];          // normalized: { exe, name, icon }
    var runningAppsLoaded = false;
    var runningAppsHaveDetails = false;  // true when C++ sent names + icons
    var installedApps = [];        // icon view only: Start menu apps { exe, name, icon, launcher }
    var highlightedIndex = -1;
    var skipNextFocus = false;

    function tr(key, fallback) {
        return (typeof t === "function" && t(key)) || fallback;
    }

    // View mode lives on <body data-app-picker-view="exe|icons"> (set by C++ from config)
    function getView() {
        return document.body.getAttribute("data-app-picker-view") === "icons" ? "icons" : "exe";
    }

    // C++ sends plain exe strings (exe view) or { exe, name, icon[, launcher] } objects (icon view)
    function normalizeApp(app) {
        if (typeof app === "string") {
            return { exe: app, name: "", icon: "", launcher: false };
        }
        return {
            exe: String(app.exe || ""),
            name: String(app.name || ""),
            icon: String(app.icon || ""),
            launcher: !!app.launcher
        };
    }

    function appMatches(app, lowerQuery, view) {
        if (lowerQuery === "") return true;
        if (app.exe.toLowerCase().indexOf(lowerQuery) !== -1) return true;
        return view === "icons" && app.name.toLowerCase().indexOf(lowerQuery) !== -1;
    }

    function buildItem(app, view) {
        var item = document.createElement("div");
        item.className = "dropdown-item";
        item.setAttribute("data-app", app.exe);

        if (view !== "icons") {
            item.textContent = app.exe;
            return item;
        }

        item.classList.add("with-icon");
        item.setAttribute("title", app.exe);

        var icon = document.createElement("img");
        icon.className = "dropdown-item-icon";
        if (app.icon) icon.setAttribute("src", app.icon);
        item.appendChild(icon);

        // Two lines: display name, then the exe (the value that gets saved)
        var text = document.createElement("div");
        text.className = "dropdown-item-text";

        var name = document.createElement("div");
        name.className = "dropdown-item-name";
        name.textContent = app.name || app.exe;
        text.appendChild(name);

        var exe = document.createElement("div");
        exe.className = "dropdown-item-exe";
        exe.textContent = app.exe;
        text.appendChild(exe);

        // Installed shortcut whose exe looks like a launcher/updater: warn, since
        // the app the user types into is often a different process.
        if (app.launcher) {
            item.classList.add("maybe-launcher");
            exe.textContent = app.exe + " · " + tr("picker_maybe_launcher", "có thể là trình khởi chạy");
            item.setAttribute("title", tr("picker_launcher_hint",
                "Đây có thể là trình khởi chạy, không phải ứng dụng bạn gõ phím. " +
                "Hãy mở ứng dụng rồi chọn nó trong mục Đang chạy hoặc dùng Chọn cửa sổ."));
        }

        item.appendChild(text);
        return item;
    }

    // Switch exe <-> icon view; C++ saves the choice to config.
    function toggleView() {
        var next = getView() === "icons" ? "exe" : "icons";
        document.body.setAttribute("data-app-picker-view", next);
        if (triggerAction) triggerAction("set-picker-view-" + next);

        if (next === "icons" && !runningAppsHaveDetails) {
            // Current list has no names/icons yet: fetch it again with details.
            runningAppsLoaded = false;
            if (triggerAction) triggerAction("get-running-apps");
        } else {
            var input = getInput();
            filterAndShow(input ? input.value : "");
        }
    }

    // Get elements
    function getInput() {
        return document.getElementById(inputId);
    }

    function getDropdown() {
        return document.getElementById(dropdownId);
    }

    // Show dropdown
    function show() {
        var dropdown = getDropdown();
        if (dropdown) {
            dropdown.classList.add("visible");
        }
    }

    // Hide dropdown
    function hide() {
        var dropdown = getDropdown();
        if (dropdown) {
            dropdown.classList.remove("visible");
        }
        highlightedIndex = -1;
    }

    // Filter and show dropdown based on query
    function filterAndShow(query) {
        var dropdown = getDropdown();
        if (!dropdown) return;

        dropdown.innerHTML = "";
        highlightedIndex = -1;

        var filtered = [];
        var filteredInstalled = [];
        var lowerQuery = (query || "").toLowerCase();
        var view = getView();

        for (var i = 0; i < runningApps.length; i++) {
            if (appMatches(runningApps[i], lowerQuery, view)) {
                filtered.push(runningApps[i]);
            }
        }

        // Icon view also lists installed apps that are not running. A running
        // exe is shown only once, under Running: that is the process which
        // really receives the keystrokes (a launcher's child, for example).
        if (view === "icons" && installedApps.length > 0) {
            var runningSet = {};
            for (var r = 0; r < runningApps.length; r++) runningSet[runningApps[r].exe] = true;
            for (var k = 0; k < installedApps.length; k++) {
                var inst = installedApps[k];
                if (!runningSet[inst.exe] && appMatches(inst, lowerQuery, view)) {
                    filteredInstalled.push(inst);
                }
            }
        }
        var nothingListed = runningApps.length === 0 &&
            (view !== "icons" || installedApps.length === 0);

        // Show message if no apps
        if (filtered.length === 0 && filteredInstalled.length === 0) {
            if (runningAppsLoaded && nothingListed) {
                var msg = (typeof t === "function" && t("no_apps_found")) || "Không tìm thấy ứng dụng nào";
                dropdown.innerHTML = '<div class="dropdown-empty">' + msg + '</div>';
            } else if (query !== "") {
                var msg = (typeof t === "function" && t("no_matching")) || "Không có kết quả phù hợp";
                dropdown.innerHTML = '<div class="dropdown-empty">' + msg + '</div>';
            } else {
                hide();
                return;
            }
            show();
            return;
        }

        // Build dropdown items (section headers only when both kinds are listed)
        var withSections = filteredInstalled.length > 0;
        if (withSections && filtered.length > 0) {
            appendSection(dropdown, tr("picker_section_running", "Đang chạy"));
        }
        appendItems(dropdown, filtered, view);
        if (withSections) {
            appendSection(dropdown, tr("picker_section_installed", "Đã cài đặt"));
            appendItems(dropdown, filteredInstalled, view);
        }

        show();
    }

    function appendSection(dropdown, label) {
        var header = document.createElement("div");
        header.className = "dropdown-section";
        header.textContent = label;
        dropdown.appendChild(header);
    }

    function appendItems(dropdown, apps, view) {
        for (var j = 0; j < apps.length; j++) {
            var item = buildItem(apps[j], view);

            (function (appName) {
                item.addEventListener("click", function (e) {
                    e.stopPropagation();
                    selectItem(appName);
                });
            })(apps[j].exe);

            dropdown.appendChild(item);
        }
    }

    // Select an item from dropdown
    function selectItem(appName) {
        var input = getInput();
        if (input) {
            input.value = appName;
        }
        hide();

        // Focus back to input, but skip showing dropdown THIS time
        if (input) {
            skipNextFocus = true;
            input.focus();
            // Reset skipNextFocus after a short delay so user can reopen by clicking again
            setTimeout(function () {
                skipNextFocus = false;
            }, 200);
        }
    }

    // Update highlight on keyboard navigation
    function updateHighlight(items) {
        for (var i = 0; i < items.length; i++) {
            if (i === highlightedIndex) {
                items[i].classList.add("highlighted");
                items[i].scrollIntoView({ block: "nearest" });
            } else {
                items[i].classList.remove("highlighted");
            }
        }
    }

    // Handle keyboard navigation
    function handleKeyboard(e) {
        var dropdown = getDropdown();
        if (!dropdown || !dropdown.classList.contains("visible")) return;

        var items = dropdown.querySelectorAll(".dropdown-item");
        if (items.length === 0) return;

        if (e.code === "ArrowDown") {
            e.preventDefault();
            highlightedIndex = (highlightedIndex + 1) % items.length;
            updateHighlight(items);
        } else if (e.code === "ArrowUp") {
            e.preventDefault();
            highlightedIndex = highlightedIndex <= 0 ? items.length - 1 : highlightedIndex - 1;
            updateHighlight(items);
        } else if (e.code === "Enter") {
            e.preventDefault();
            if (highlightedIndex >= 0 && highlightedIndex < items.length) {
                var appName = items[highlightedIndex].getAttribute("data-app");
                selectItem(appName);
            }
        }
    }

    // Initialize event listeners
    function init() {
        var input = getInput();

        if (input) {
            // Focus: Request running apps from C++ (only first time)
            input.addEventListener("focus", function () {
                if (skipNextFocus) {
                    skipNextFocus = false;
                    return;
                }
                if (!runningAppsLoaded) {
                    if (triggerAction) triggerAction("get-running-apps");
                } else {
                    filterAndShow(input.value);
                }
            });

            // Input: Filter dropdown as user types
            input.addEventListener("input", function () {
                filterAndShow(this.value);
            });

            // Keydown: Navigate dropdown with arrow keys
            input.addEventListener("keydown", function (e) {
                if (e.code === "ArrowDown" || e.code === "ArrowUp" || e.code === "Enter") {
                    handleKeyboard(e);
                } else if (e.code === "Escape") {
                    hide();
                }
            });
        }

        // View toggle button (exe <-> icon + name), optional per dialog
        var viewBtn = document.getElementById("btn-view-mode");
        if (viewBtn) {
            viewBtn.addEventListener("click", function (e) {
                // Keep the document click handler below from closing the list we just redrew
                e.stopPropagation();
                toggleView();
            });
        }

        // Document click: Close dropdown if clicking outside
        document.addEventListener("click", function (e) {
            var input = getInput();
            var inputContainer = input ? input.parentElement : null;
            if (inputContainer && !inputContainer.contains(e.target)) {
                hide();
            }
        });
    }

    // Public API
    return {
        init: init,
        show: show,
        hide: hide,
        filterAndShow: filterAndShow,
        selectItem: selectItem,
        toggleView: toggleView,

        // Called by C++ to set the list of running apps
        setApps: function (apps) {
            runningApps = [];
            runningAppsHaveDetails = false;
            if (apps && apps.length) {
                for (var i = 0; i < apps.length; i++) {
                    var app = normalizeApp(apps[i]);
                    if (app.name || app.icon) runningAppsHaveDetails = true;
                    runningApps.push(app);
                }
            }
            runningAppsLoaded = true;
            var input = getInput();
            if (input) {
                filterAndShow(input.value);
            }
        },

        // Called by C++ (icon view) when the Start menu scan finishes. Arrives after
        // the running list, so only redraw if the user still has the list open.
        setInstalledApps: function (apps) {
            installedApps = [];
            if (apps && apps.length) {
                for (var i = 0; i < apps.length; i++) {
                    installedApps.push(normalizeApp(apps[i]));
                }
            }
            var dropdown = getDropdown();
            if (dropdown && dropdown.classList.contains("visible") && getView() === "icons") {
                var input = getInput();
                filterAndShow(input ? input.value : "");
            }
        },

        // Reset cache (for refresh button)
        resetCache: function () {
            runningAppsLoaded = false;
            runningApps = [];
        },

        // Check if apps are loaded
        isLoaded: function () {
            return runningAppsLoaded;
        }
    };
}

// ============================================================
// PREMIUM TOAST NOTIFICATION SYSTEM
// Glassmorphic toast with smooth slide-down-and-fade animation
// ============================================================
var toastTimeout = null;

function showToast(message) {
    // Check if toast is enabled
    var body = document.body;
    var enableToast = body.getAttribute("data-enable-toast");
    if (enableToast === "false") {
        return;
    }

    // Remove existing toast if any to prevent overlapping
    var existing = document.querySelector(".vkey-toast");
    if (existing) {
        existing.remove();
        if (toastTimeout) {
            clearTimeout(toastTimeout);
            toastTimeout = null;
        }
    }

    // Create toast element
    var toast = document.createElement("div");
    toast.className = "vkey-toast";
    toast.textContent = message;

    // Append to body (so it's positioned relative to the window viewport)
    document.body.appendChild(toast);

    // Fade and slide down
    requestAnimationFrame(function() {
        requestAnimationFrame(function() {
            toast.classList.add("visible");
        });
    });

    // Hide after 2 seconds
    toastTimeout = setTimeout(function() {
        toast.classList.remove("visible");
        // Remove from DOM after fade out completes
        toastTimeout = setTimeout(function() {
            toast.remove();
            toastTimeout = null;
        }, 200);
    }, 2000);
}

// Locale-aware convenience wrapper: picks the EN or VI message based on the
// current <html lang> (defaults to "vi"). Use this instead of repeating the
// lang lookup + showToast() guard at every call site.
function showToastI18n(viMessage, enMessage) {
    var lang = document.documentElement.getAttribute("lang") || "vi";
    showToast(lang === "en" ? enMessage : viMessage);
}

// Copy text to the system clipboard. Sciter exposes the Clipboard global; the
// guard is for the older engine builds that don't, so a copy button degrades to
// a toast instead of a script error.
function copyToClipboard(text) {
    try {
        if (typeof Clipboard !== "undefined" && Clipboard.writeText) {
            Clipboard.writeText(text);
            return true;
        }
    } catch (e) {
        console.log("copyToClipboard error:", e);
    }
    return false;
}
