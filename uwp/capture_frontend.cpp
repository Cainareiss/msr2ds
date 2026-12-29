// SPDX-License-Identifier: GPL-3.0-or-later
// Offscreen capture of the same CPU frontend uploaded by app.cpp to DX12.
// This utility does not exercise UWP, DX12 or the game runtime.
#include "frontend.h"
#include <fstream>
#include <iostream>
#include <string_view>
int main(int argc, char** argv) {
    const auto usage = [] {
        std::cerr << "usage: capture_frontend output.ppm [backdrop.bmp] [--runtime-linked]\n"
                     "--runtime-linked selects a linked build with missing game data; it does not run the game.\n";
        return 2;
    };
    if (argc < 2 || argc > 4) return usage();
    msr::uwp::FrontendState state{};
    const char* backdrop_path = nullptr;
    for (int i = 2; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (option == "--runtime-linked") {
            if (state.runtime_linked) return usage();
            state.runtime_linked = true;
            state.game_data_missing = true;
            // This is an explicit UI snapshot with no game data, never a running session.
        } else if (option.substr(0, 2) == "--" || backdrop_path) return usage();
        else backdrop_path = argv[i];
    }
    try {
        msr::uwp::FrontendBackdrop backdrop;
        if (backdrop_path) {
            std::ifstream source(backdrop_path,std::ios::binary);
            backdrop=msr::uwp::load_frontend_bmp(source);
        }
        std::vector<std::uint8_t> pixels;
        msr::uwp::render_frontend(1280,720,pixels,state,backdrop_path?&backdrop:nullptr);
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
