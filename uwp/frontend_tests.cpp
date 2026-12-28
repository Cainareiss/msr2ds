// SPDX-License-Identifier: GPL-3.0-or-later
#include "frontend.h"
#include <cassert>
#include <stdexcept>
int main() {
    std::vector<std::uint8_t> pixels;
    msr::uwp::render_frontend(1280,720,pixels,{});
    assert(pixels.size()==1280u*720u*4u);
    const auto pending = pixels;
    msr::uwp::render_frontend(1280,720,pixels,{true,-1,true,1});
    assert(pixels!=pending);
    for (std::size_t i=3;i<pixels.size();i+=4) assert(pixels[i]==255);
    msr::uwp::render_frontend(1,1,pixels,{});
    assert(pixels.size()==4 && pixels[3]==255);
    msr::uwp::render_frontend(1,0,pixels,{});
    assert(pixels.empty());
    bool rejected=false;
    try { msr::uwp::render_frontend(0xffffffffu,1,pixels,{}); }
    catch(const std::length_error&) { rejected=true; }
    assert(rejected);
}
