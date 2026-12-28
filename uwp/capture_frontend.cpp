// SPDX-License-Identifier: GPL-3.0-or-later
// Offscreen capture of the same CPU frontend uploaded by app.cpp to DX12.
// This utility does not exercise UWP, DX12 or the game runtime.
#include "frontend.h"
#include <fstream>
#include <iostream>
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: capture_frontend output.ppm\n"; return 2; }
    std::vector<std::uint8_t> pixels;
    msr::uwp::render_frontend(1280,720,pixels,{});
    std::ofstream file(argv[1],std::ios::binary);
    file << "P6\n1280 720\n255\n";
    for (std::size_t i=0; i<pixels.size(); i+=4) {
        const char rgb[]{char(pixels[i+2]),char(pixels[i+1]),char(pixels[i])};
        file.write(rgb,3);
    }
    return file ? 0 : 1;
}
