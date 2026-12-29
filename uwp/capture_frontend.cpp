// SPDX-License-Identifier: GPL-3.0-or-later
// Offscreen capture of the same CPU frontend uploaded by app.cpp to DX12.
// This utility does not exercise UWP, DX12 or the game runtime.
#include "frontend.h"
#include <fstream>
#include <iostream>
int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) {
        std::cerr << "usage: capture_frontend output.ppm [backdrop.bmp]\n";
        return 2;
    }
    try {
        msr::uwp::FrontendBackdrop backdrop;
        if (argc==3) {
            std::ifstream source(argv[2],std::ios::binary);
            backdrop=msr::uwp::load_frontend_bmp(source);
        }
        std::vector<std::uint8_t> pixels;
        msr::uwp::render_frontend(1280,720,pixels,{},argc==3?&backdrop:nullptr);
        std::ofstream file(argv[1],std::ios::binary);
        file << "P6\n1280 720\n255\n";
        for (std::size_t i=0;i<pixels.size();i+=4) {
            const char rgb[]{char(pixels[i+2]),char(pixels[i+1]),char(pixels[i])};
            file.write(rgb,3);
        }
        file.flush();
        return file?0:1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
