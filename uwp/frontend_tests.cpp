// SPDX-License-Identifier: GPL-3.0-or-later
#include "frontend.h"
#include <cassert>
#include <sstream>
#include <stdexcept>
#include <string>

static std::string bmp(bool top_down, bool rgba) {
    const unsigned stride=rgba?8:8;
    std::string bytes(54+stride*2, '\0');
    auto put=[&](unsigned off,std::uint32_t v) {
        for(unsigned i=0;i<4;++i) bytes[off+i]=char(v>>(i*8));
    };
    bytes[0]='B'; bytes[1]='M'; put(2,unsigned(bytes.size())); put(10,54);
    put(14,40); put(18,2); put(22,top_down?0xfffffffeu:2);
    bytes[26]=1; bytes[28]=rgba?32:24;
    // First stored row blue, second red. The fourth BI_RGB byte is reserved.
    for(unsigned row=0;row<2;++row) for(unsigned x=0;x<2;++x) {
        const unsigned start=54+row*stride+x*(rgba?4:3);
        bytes[start+(row?2:0)]=char(255);
    }
    return bytes;
}
int main() {
    std::vector<std::uint8_t> pixels;
    msr::uwp::render_frontend(1280,720,pixels,{});
    assert(pixels.size()==1280u*720u*4u);
    const auto pending=pixels;
    msr::uwp::render_frontend(1280,720,pixels,{true,-1,true,1});
    assert(pixels!=pending);
    for(std::size_t i=3;i<pixels.size();i+=4) assert(pixels[i]==255);
    const auto failed=pixels;
    msr::uwp::render_frontend(1280,720,pixels,{true,1,true,0});
    assert(pixels!=failed && pixels!=pending);
    const auto waiting=pixels;
    msr::uwp::render_frontend(1280,720,pixels,{true,0,false,0,true});
    assert(pixels!=pending && pixels!=failed && pixels!=waiting);
    const auto missing_data=pixels;
    msr::uwp::render_frontend(1280,720,pixels,{true,0,false,0,false});
    assert(pixels!=missing_data);
    msr::uwp::render_frontend(1280,720,pixels,{true,2,true,0});
    assert(pixels!=waiting);
    msr::uwp::render_frontend(1,1,pixels,{});
    assert(pixels.size()==4 && pixels[3]==255);
    msr::uwp::render_frontend(1,0,pixels,{});
    assert(pixels.empty());
    bool rejected=false;
    try { msr::uwp::render_frontend(0xffffffffu,1,pixels,{}); }
    catch(const std::length_error&) { rejected=true; }
    assert(rejected);
    for(bool top : {false,true}) for(bool rgba : {false,true}) {
        std::istringstream source(bmp(top,rgba));
        const auto image=msr::uwp::load_frontend_bmp(source);
        assert(image.width==2 && image.height==2 && image.bgra.size()==16);
        assert(image.bgra[top?0:2]==255);
        for(std::size_t i=3;i<image.bgra.size();i+=4) assert(image.bgra[i]==255);
        msr::uwp::render_frontend(1280,720,pixels,{},&image);
        assert(pixels!=pending);
    }
    for(auto invalid : {std::string("bad"),bmp(false,false).substr(0,55)}) {
        std::istringstream source(invalid);
        rejected=false;
        try { msr::uwp::load_frontend_bmp(source); }
        catch(const std::runtime_error&) { rejected=true; }
        assert(rejected);
    }
    // Incomplete decoded images must never be sampled out of bounds.
    msr::uwp::FrontendBackdrop invalid{400,240,{0}};
    msr::uwp::render_frontend(1280,720,pixels,{},&invalid);
    assert(pixels==pending);
    msr::uwp::FrontendState menu{};
    menu.runtime_linked=true;
    menu.launcher.game_ready=true;
    auto render=[&] { msr::uwp::render_frontend(640,360,pixels,menu); return pixels; };
    const auto home=render();
    menu.launcher.selection=1;
    assert(render()!=home);
    menu.launcher.page=msr::uwp::LauncherPage::Mods;
    const auto mods=render();
    menu.launcher.mods_enabled=false;
    assert(render()!=mods);
    menu.launcher.page=msr::uwp::LauncherPage::Settings;
    const auto settings=render();
    assert(settings!=mods && settings!=home);
    menu.launcher.output_height=1080;
    const auto hd=render();
    assert(hd!=settings);
    menu.launcher.busy=true;
    menu.launcher.message=std::string(4096,'W');
    assert(render()!=hd);
    for(std::size_t i=3;i<pixels.size();i+=4) assert(pixels[i]==255);
}
