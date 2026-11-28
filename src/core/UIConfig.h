// VKey - UI Configuration
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <cstdint>

namespace NextKey {

/// UI configuration for app appearance and behavior
/// Stored in [ui] section of config.toml
struct UIConfig {
    // Panel state
    bool showAdvanced = false;      // Advanced settings panel expanded

    // Appearance
    uint8_t backgroundOpacity = 80; // 0-100, background transparency

    // Window state (future)
    bool pinned = false;            // Window always on top

    // Running-apps dropdown (App Overrides / Excluded Apps / TSF Apps):
    // false = exe names only (default), true = icon + display name + exe.
    bool appPickerShowIcons = false;

    // Default constructor
    UIConfig() = default;
};

}  // namespace NextKey
