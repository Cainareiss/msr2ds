// SPDX-License-Identifier: GPL-3.0-or-later
// Uses the actual WindowsStore library. WARP is selected only in this test.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <array>
#include <utility>
#include <cstdlib>
#include <stdexcept>
#include "../pica_batch.h"
#include "../pica_device.h"
#include "../dx12_requirements.h"
#include "pica_texture_cases.h"
#include "pica_command_case.h"
#include "pica_pack_tests.h"

extern "C" uint8_t *g_mem;
extern "C" int rt_mem_init(void);
using Microsoft::WRL::ComPtr;
using U = uint32_t;
static void require(bool ok, const char *what) {
    if (!ok) throw std::runtime_error(what);
}

static void exercise() {
    constexpr size_t span=16*16*4;
    std::array<U,768> regs{};
    std::array<U,128> fog{};
    std::array<U,24*256> lights{};
    U *r=regs.data();
    r[0x113]=15; r[0x107]=0xf00; r[0x102]=3; r[0x6d]=1;
    for (U base : {0xc8,0xd0,0xd8,0xf0,0xf8}) r[base]=0xf000f;
    MsrScreenVertex v[6]={{0,0},{16,0},{0,16},{16,0},{16,16},{0,16}};
    for (auto& a : v) {
        a.z=0.5f; a.iw=1;
        a.a[0]=0.25f; a.a[1]=0.125f; a.a[2]=0.75f; a.a[3]=0.625f;
        a.a[14]=a.a[17]=1;
    }
    MsrPicaDraw d{16,16,0,0,g_mem+0x1f000000,g_mem+0x1f100000,
        r,fog.data(),lights.data(),{},v,2};
    auto reset=[&] {
        for (size_t i=0;i<span;++i) {
            d.color[i]=uint8_t(173*i+(i>>4)*5+17);
            d.depth[i]=uint8_t(i*43+1);
        }
    };
    std::array<uint8_t,span> rgba{}, z{};
    auto snapshot=[&] {
        std::memcpy(rgba.data(),d.color,span);
        std::memcpy(z.data(),d.depth,span);
    };
    unsigned cases=0;
    auto compare=[&](const char* name, unsigned tolerance) {
        for (size_t i=0;i<span;++i) {
            if (unsigned(std::abs(int(d.color[i])-rgba[i]))>tolerance || z[i]!=d.depth[i]) {
                std::fprintf(stderr,"PICA mismatch %s at byte %zu, RGBA %u expected %u, depth %u expected %u\n",
                    name,i,d.color[i],rgba[i],d.depth[i],z[i]);
                throw std::runtime_error(name);
            }
        }
        ++cases;
        std::printf("PASS %s\n",name);
    };
    auto check=[&](const char* name, unsigned tolerance=0) {
        reset();
        msr_pica_replay(&d);
        snapshot();
        reset();
        auto done=msr_pica_completed_draws();
        require(msr_pica_submit(&d)!=0,name);
        msr_pica_flush();
        require(msr_pica_completed_draws()==done+1,"DX12 dispatch was replaced by CPU replay");
        compare(name,tolerance);
    };
    check("RGBA8 full target");
    require(d.color[0]!=17 && d.color[span-1]!=uint8_t((span-1)*173+63*5+17),"no color writes");
    for (U fmt : {2,3,4}) {
        d.cfmt=fmt;
        check(fmt==2?"RGBA5551":fmt==3?"RGB565":"RGBA4");
    }
    d.cfmt=0;
    testTextures(d,r,v,g_mem+0x14000000,check);
    {
        const auto saved = regs;
        // Vary the perspective divisor and vertex colors across the diagonal.
        MsrScreenVertex backup[6];
        std::memcpy(backup,v,sizeof v);
        for (auto& a : v) {
            a.iw = a.x > 0 ? 0.5f : 1.f;
            a.a[0] = a.iw * a.y / 16;
            a.a[1] = a.iw * a.x / 16;
            a.a[2] = 0.5f * a.iw;
            a.a[3] = a.iw;
        }
        check("perspective color gradient",1);
        r[0xe0]=0x3300;
        r[0xc0]=0xe000e0; r[0xc2]=0x10001; r[0xc3]=0xf077aa88;
        r[0xc8]=0xef00ef; r[0xca]=0x10002; r[0xcb]=0xb9295760;
        r[0xd0]=0xedf0edf; r[0xd2]=0x40004; r[0xd3]=0x75849ba0;
        r[0xd8]=0xef00ef; r[0xda]=0x10001; r[0xdb]=0xefe9acbc;
        r[0xf0]=0xef00ef; r[0xf2]=0x20002; r[0xf3]=0x17340519;
        r[0xf8]=0xef00ef; r[0xfa]=0x10001; r[0xfb]=0xa1b2c3d4;
        check("six TEV stages and delayed combiner buffer",1);
        regs=saved;
        std::memcpy(v,backup,sizeof v);
        std::swap(v[4],v[5]);
        r[0x40]=1; check("clockwise culling");
        r[0x40]=2; check("counterclockwise culling");
        std::memcpy(v,backup,sizeof v);
        regs=saved;
        r[0x6d]=0; r[0x107]=0x1f41; r[0x114]=r[0x115]=3;
        for (auto& a : v) { a.z=0.125f; a.iw=0.5f; }
        check("W buffer D16");
        regs=saved;
        std::memcpy(v,backup,sizeof v);
    }
    r[0x65]=1; r[0x66]=0x20003; r[0x67]=0xc000c;
    check("scissor"); r[0x65]=0;
    r[0x104]=0xff61;
    check("alpha reject"); r[0x104]=0;
    r[0x107]=0x1f41; r[0x114]=r[0x115]=3;
    for (U fmt : {0,2,3}) {
        d.dfmt=fmt;
        check(fmt==0?"D16":fmt==2?"D24":"D24S8");
    }
    r[0x105]=0xff4a7f41; r[0x106]=0x432;
    check("stencil and depth operations");
    r[0x105]=r[0x114]=r[0x115]=0; r[0x107]=0xf00;
    r[0x100]=256; r[0x101]=0x76760000;
    check("alpha blending",1);
    r[0x100]=0;
    fog.fill(1536<<13);
    r[0xe0]=5; r[0xe1]=0x985623;
    check("fog table",1); r[0xe0]=0;
    lights.fill(3072);
    r[0x8f]=1; r[0xc0]=0x10001; r[0x142]=0x1004020; r[0x145]=0x3c00; r[0x149]=1;
    check("directional lighting and LUTs",1);
    r[0x8f]=r[0xc0]=0;
    // Verify that two submissions share one dispatch, that register and
    // vertex state was captured, and that only a guest alias forces a drain.
    reset();
    msr_pica_replay(&d);
    r[0x107]=0x100;
    for (auto& a : v) a.a[0]=0.875f;
    msr_pica_replay(&d); snapshot(); reset();
    const auto before=msr_pica_completed_batches(), draws=msr_pica_completed_draws();
    r[0x107]=0xf00;
    for (auto& a : v) a.a[0]=0.25f;
    require(msr_pica_submit(&d)!=0,"first draw");
    r[0x107]=0x100;
    for (auto& a : v) a.a[0]=0.875f;
    require(msr_pica_submit(&d)!=0,"masked draw");
    msr_pica_before_read(d.color+span,4);
    require(msr_pica_completed_batches()==before,"unnecessary flush");
    msr_pica_before_read(d.color+span-1,1);
    require(msr_pica_completed_batches()==before+1 && msr_pica_completed_draws()==draws+2,"batch or alias detection");
    compare("ordered multi-draw and guest alias",0);
    testPicaCommandList();
    const auto completed=msr_pica_completed_draws();
    r[0x80]=1; r[0x82]=0x100010;
    d.textures[0]=d.color;
    require(!msr_pica_submit(&d),"feedback must be rejected");
    r[0x80]=0; d.textures[0]=nullptr;
    reset(); msr_pica_replay(&d); snapshot(); reset();
    require(msr_pica_submit(&d)!=0,"device loss setup");
    msr_pica_set_device(nullptr);
    msr_pica_flush();
    require(msr_pica_completed_draws()==completed && !msr_pica_available(),"device loss accounting");
    compare("CPU replay after device detachment",0);
    msr_pica_log_stats();
    std::printf("PASS %u PICA comparisons using the packaged runtime and D3D12 WARP\n",cases);
}
int main(int argc, char**) {
    try {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D12Device> device;
        require(SUCCEEDED(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory))),"DXGI factory");
        require(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))),"WARP adapter");
        require(SUCCEEDED(msr::uwp::dx12::create_device(adapter.Get(),device.GetAddressOf())),"WARP D3D12");
        require(rt_mem_init()==0,"guest memory allocation");
        msr_pica_set_device(device.Get());
        exercise();
        msr_pica_set_device(device.Get());
        testPicaPacks(argc==1);
        msr_pica_set_device(nullptr);
        std::fflush(nullptr);
        // Upstream texture workers are detached for the runtime lifetime.
        // Let process termination reclaim them instead of destroying their locks.
        std::_Exit(0);
    } catch (const std::exception& e) {
        std::fprintf(stderr,"PICA test failed: %s\n",e.what());
        msr_pica_set_device(nullptr);
        return 1;
    }
}
