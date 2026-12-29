// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher.h"
#include <algorithm>
#include <array>

namespace msr::uwp {
namespace {
constexpr std::array<unsigned, 5> rates{30, 60, 90, 120, 144};
constexpr std::array<unsigned, 5> outputs{0, 720, 1080, 1440, 2160};

template<std::size_t N>
unsigned step(const std::array<unsigned, N>& choices, unsigned current, bool previous) {
    auto it = std::find(choices.begin(), choices.end(), current);
    if (it == choices.end()) return choices.front();
    const auto index = std::size_t(it - choices.begin());
    return choices[(index + (previous ? N - 1 : 1)) % N];
}
}

void Launcher::set_options(unsigned fps, unsigned output_height) {
    view.fps = std::find(rates.begin(), rates.end(), fps) != rates.end() ? fps : 60;
    view.output_height = std::find(outputs.begin(), outputs.end(), output_height) != outputs.end()
        ? output_height : 0;
}

LauncherAction Launcher::press(LauncherKey key) {
    using Key = LauncherKey;
    using Page = LauncherPage;
    using Action = LauncherAction;
    if (view.busy) return Action::None;
    constexpr unsigned rows = 3;
    if (key == Key::Up || key == Key::Down) {
        view.selection = (view.selection + (key == Key::Up ? rows - 1 : 1)) % rows;
        return Action::None;
    }
    const bool accept = key == Key::Accept;
    if (view.page != Page::Home && (key == Key::Back || (accept && view.selection == rows - 1))) {
        view.selection = view.page == Page::Mods ? 1 : 2;
        view.page = Page::Home;
        view.message.clear();
        return Action::None;
    }
    const bool change = accept || key == Key::Left || key == Key::Right;
    if (view.page == Page::Mods && view.selection == 1 && change) {
        view.mods_enabled = !view.mods_enabled;
        view.message.clear();
        return Action::SaveOptions;
    }
    if (view.page == Page::Settings && view.selection < 2 && change) {
        if (view.selection == 0) view.fps = step(rates, view.fps, key == Key::Left);
        else view.output_height = step(outputs, view.output_height, key == Key::Left);
        view.message.clear();
        return Action::SaveOptions;
    }
    if (!accept) return Action::None;
    if (view.page == Page::Mods) return Action::ImportMods;
    if (view.page == Page::Home) {
        if (!view.selection) return view.game_ready ? Action::Start : Action::ImportGame;
        view.page = view.selection == 1 ? Page::Mods : Page::Settings;
        view.selection = 0;
        view.message.clear();
    }
    return Action::None;
}
}
