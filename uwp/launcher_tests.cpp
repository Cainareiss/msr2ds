// SPDX-License-Identifier: GPL-3.0-or-later
#include "launcher.h"
#include <cassert>

int main() {
    using namespace msr::uwp;
    using Key = LauncherKey;
    using Page = LauncherPage;
    using Action = LauncherAction;
    Launcher app;
    auto& v=app.view;
    assert(v.page==Page::Home && v.selection==0 && v.mods_enabled);
    assert(app.press(Key::Accept)==Action::ImportGame);
    v.game_ready=true;
    assert(app.press(Key::Accept)==Action::Start);
    app.set_options(31,721);
    assert(v.fps==60 && v.output_height==0);
    app.set_options(144,2160);
    assert(v.fps==144 && v.output_height==2160);
    app.press(Key::Up);
    assert(v.selection==2);
    app.press(Key::Accept);
    assert(v.page==Page::Settings && v.selection==0);
    for (auto rate : {30u,60u,90u,120u,144u}) {
        assert(app.press(Key::Right)==Action::SaveOptions);
        assert(v.fps==rate);
    }
    assert(app.press(Key::Left)==Action::SaveOptions && v.fps==120);
    app.press(Key::Down);
    for (auto height : {0u,720u,1080u,1440u,2160u}) {
        assert(app.press(Key::Accept)==Action::SaveOptions);
        assert(v.output_height==height && v.fps==120);
    }
    app.press(Key::Back);
    assert(v.page==Page::Home && v.selection==2);
    app.press(Key::Up);
    app.press(Key::Accept);
    assert(v.page==Page::Mods && v.selection==0);
    assert(app.press(Key::Accept)==Action::ImportMods);
    v.busy=true;
    v.message="READING USB";
    const auto locked=v;
    for (auto k : {Key::Up,Key::Down,Key::Left,Key::Right,Key::Accept,Key::Back}) {
        assert(app.press(k)==Action::None && v==locked);
    }
    v.busy=false;
    app.press(Key::Down);
    assert(app.press(Key::Accept)==Action::SaveOptions && !v.mods_enabled);
    assert(v.message.empty());
    assert(app.press(Key::Left)==Action::SaveOptions && v.mods_enabled);
    app.press(Key::Down);
    app.press(Key::Accept);
    assert(v.page==Page::Home && v.selection==1 && v.game_ready);
    assert(v.fps==120 && v.output_height==2160);
}
