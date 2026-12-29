// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../pica_packs.h"
#include "../../src/common/cityhash.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>

extern "C" {
extern uint8_t* g_mem;
int msr_textures_add_pack(const char*);
void msr_textures_start(void);
int msr_textures_active(void);
void msr_textures_stats(unsigned*,unsigned*,unsigned*);
}

// The first pack determines PNG orientation for the whole process. Use a
// fresh process for each orientation. Requires allocated guest RAM and DX12.
inline void testPicaPacks(bool flip=true) {
    namespace fs = std::filesystem;
    using namespace std::chrono;
    // Synthetic 16x16 RGBA PNG. Four colored quadrants, a one-pixel white
    // strip on the left, and two alpha values distinct from opaque.
    constexpr uint8_t png[] = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x10,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0xf3, 0xff, 0x61, 0x00, 0x00, 0x00,
        0x2e, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0xf8, 0xf5, 0xf9, 0xd5,
        0xff, 0x55, 0x82, 0x2e, 0x38, 0xb1, 0xea, 0x9e, 0xd0, 0x7a, 0x7c, 0x98,
        0x61, 0xd4, 0x80, 0x61, 0x63, 0xc0, 0x95, 0x2a, 0x55, 0x9c, 0x58, 0xd2,
        0x7b, 0xdd, 0x03, 0x7c, 0x78, 0xd4, 0x80, 0x61, 0x61, 0x00, 0x00, 0xd7,
        0x0c, 0x1f, 0xbf, 0xf1, 0x97, 0xe4, 0x90, 0x00, 0x00, 0x00, 0x00, 0x49,
        0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    };
    auto* tex=g_mem+0x14080000;
    constexpr unsigned rawBytes=8*8*2; // black RGB565 in guest memory
    std::memset(tex,0,rawBytes);
    const auto hash=Common::CityHash64(reinterpret_cast<const char*>(tex),rawBytes);
    char name[80];
    std::snprintf(name,sizeof name,"tex1_8x8_%016llX_3_mip0.png",static_cast<unsigned long long>(hash));
    const auto root=fs::path("test-pack-"+std::to_string(steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(root)) throw std::runtime_error("Cannot create temporary texture pack");
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir,ec); }
    } cleanup{root};
    {
        std::ofstream config(root/"pack.json");
        config<<"{\"options\":{\"use_new_hash\":true,\"flip_png_files\":"<<(flip?"true":"false")<<"}}";
        std::ofstream image(root/name,std::ios::binary);
        image.write(reinterpret_cast<const char*>(png),sizeof png);
        if (!config.flush() || !image.flush()) throw std::runtime_error("Cannot write test texture pack");
    }
    if (msr_textures_add_pack(root.string().c_str())!=0) throw std::runtime_error("Texture pack import");
    msr_textures_start();
    if (!msr_textures_active()) throw std::runtime_error("Texture pack support unavailable");

    std::array<uint32_t,768> r{};
    r[0x113]=15; r[0x107]=0xf00; r[0x102]=3; r[0x6d]=1;
    r[0x80]=1; r[0x82]=0x80008; r[0x85]=0x20080000>>3; r[0x8e]=3;
    r[0xc0]=0x30003; // TEV replaces RGB and alpha from texture 0.
    for (unsigned base : {0xc8,0xd0,0xd8,0xf0,0xf8}) r[base]=0xf000f;
    MsrScreenVertex vertices[6]={{0,0,.5f,1,{}},{16,0,.5f,1,{}},{0,16,.5f,1,{}},
                                 {16,0,.5f,1,{}},{16,16,.5f,1,{}},{0,16,.5f,1,{}}};
    for (auto& a : vertices) {
        a.a[4]=a.x/16; a.a[5]=a.y/16;
    }
    MsrPicaDraw d{16,16,0,0,g_mem+0x1f080000,nullptr,r.data(),nullptr,nullptr,{tex},vertices,2};
    const auto deadline=steady_clock::now()+seconds(8);
    for (;;) {
        const MsrPicaPackDraw probe(d);
        if (probe.pixels[0]) {
            const MsrPicaPackDraw cached(d);
            if (cached.pixels[0]!=probe.pixels[0] || probe.pixels[0]->size()!=16*16*4 ||
                probe.draw.regs[0x82]!=0x100010 || probe.draw.regs[0x8e]!=0 ||
                d.regs[0x82]!=0x80008 || d.regs[0x8e]!=3)
                throw std::runtime_error("Replacement dimensions, cache or guest register preservation");
            break;
        }
        unsigned count=0,loaded=0,failed=0;
        msr_textures_stats(&count,&loaded,&failed);
        if (count!=1 || failed || steady_clock::now()>=deadline)
            throw std::runtime_error("Asynchronous PNG lookup or decode failed");
        std::this_thread::sleep_for(milliseconds(5));
    }
    const auto draw=[&] {
        const auto before=msr_pica_completed_draws();
        std::memset(d.color,0xcc,16*16*4);
        if (!msr_pica_submit(&d)) throw std::runtime_error("Texture pack draw rejected");
        msr_pica_flush();
        if (msr_pica_completed_draws()!=before+1) throw std::runtime_error("Texture pack DX12 fallback");
    };
    draw();
    for (unsigned y=0;y<16;++y) for (unsigned x=0;x<16;++x) {
        const unsigned row=flip?y:15-y;
        const uint32_t expected=x==0 ? 0xfaf3eaffu :
            row<8 ? (x<8?0xaa1144ffu:0x25bc557fu) : (x<8?0xd47a25ffu:0x194baee0u);
        unsigned i=((y/8)*2+x/8)*64;
        for (unsigned b=0;b<3;++b) {
            i|=((x>>b)&1u)<<(2*b);
            i|=((y>>b)&1u)<<(2*b+1);
        }
        uint32_t actual;
        std::memcpy(&actual,d.color+4*i,4);
        if (actual!=expected) {
            std::fprintf(stderr,"Pack mismatch at (%u,%u) actual=%08x expected=%08x\n",x,y,actual,expected);
            throw std::runtime_error("PNG orientation, alpha or replacement image mismatch");
        }
    }
    // Reusing the same guest address with different contents must bypass the
    // replacement. White RGB565 must expand to opaque white RGBA8 everywhere.
    for (unsigned i=0;i<rawBytes;++i)
        if (tex[i]) throw std::runtime_error("Texture pack changed original guest data");
    std::memset(tex,0xff,rawBytes);
    draw();
    for (unsigned i=0;i<16*16*4;++i)
        if (d.color[i]!=255) throw std::runtime_error("Texture replacement survived a content change");
    std::printf("PASS PICA DX12 texture pack, 8x8 RGB565 to 16x16 RGBA8, flip=%d, cache and guest mutation\n",int(flip));
}
