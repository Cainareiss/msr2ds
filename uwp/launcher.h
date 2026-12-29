// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

namespace msr::uwp {
enum class LauncherPage { Home, Mods, Settings };
enum class LauncherKey { Up, Down, Left, Right, Accept, Back };
enum class LauncherAction { None, Start, ImportGame, ImportMods, SaveOptions };

// Snapshot consumed by the portable renderer. Only the UI thread changes it.
struct LauncherView {
    LauncherPage page = LauncherPage::Home;
    unsigned selection = 0;
    unsigned fps = 60;           // Requested guest frame cap, not measured FPS.
    unsigned output_height = 0; // Swap-chain height. Zero follows the display.
    bool game_ready = false;
    bool busy = false;
    bool mods_enabled = true;
    std::string message;

    bool operator==(const LauncherView& b) const {
        return page == b.page && selection == b.selection && fps == b.fps &&
               output_height == b.output_height && game_ready == b.game_ready &&
               busy == b.busy && mods_enabled == b.mods_enabled && message == b.message;
    }
    bool operator!=(const LauncherView& b) const { return !(*this == b); }
};

class Launcher {
public:
    LauncherView view;
    void set_options(unsigned fps, unsigned output_height);
    // One call per button press. The host owns storage, I/O and runtime startup.
    LauncherAction press(LauncherKey key);
};
}
