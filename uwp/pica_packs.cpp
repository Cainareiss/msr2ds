// SPDX-License-Identifier: GPL-3.0-or-later
#include "pica_packs.h"
#include "../src/common/cityhash.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
extern "C" {
int msr_textures_active(void);
uint64_t msr_texture_find(const uint8_t*,uint32_t,uint32_t,int,uint64_t,int*);
int msr_texture_copy(uint64_t,uint8_t**,uint32_t*,uint32_t*);
void msr_texture_done(uint64_t);
}
namespace {
struct Entry { std::shared_ptr<const std::vector<uint8_t>> bytes; uint32_t w,h; uint64_t use; };
struct Cache { std::map<uint64_t,Entry> entries; size_t size=0; uint64_t clock=0; };
Cache& cache() { static auto* c=new Cache; return *c; }
unsigned spread(unsigned c) { return (c&1)|((c&2)<<1)|((c&4)<<2); }
Entry replacement(uint64_t key) {
    auto& c=cache();
    if (auto it=c.entries.find(key);it!=c.entries.end()) { it->second.use=++c.clock;return it->second; }
    uint8_t* rgba=nullptr;uint32_t w=0,h=0;
    if (msr_texture_copy(key,&rgba,&w,&h)!=1) return {};
    std::unique_ptr<uint8_t,decltype(&std::free)> own(rgba,&std::free);
    if (!w||!h||w>16384||h>16384) return {};
    // Bound cache/upload costs and fit the PICA packet's 11-bit dimensions.
    unsigned dw=std::min(w,1024u),dh=std::min(h,1024u);
    dw=(dw+7)&~7u;dh=(dh+7)&~7u;
    auto bytes=std::make_shared<std::vector<uint8_t>>(size_t(dw)*dh*4);
    for (unsigned y=0;y<dh;++y) for(unsigned x=0;x<dw;++x) {
        // Upstream replacement rows are bottom-up. Raw PICA storage is top-down.
        auto src=rgba+((size_t(h-1-y*h/dh)*w)+size_t(x)*w/dw)*4;
        auto dest=bytes->data()+((y/8)*(dw/8)*64+(x/8)*64+spread(x)+2*spread(y))*4;
        dest[0]=src[3];dest[1]=src[2];dest[2]=src[1];dest[3]=src[0];
    }
    constexpr size_t budget=32u<<20;
    while(c.size+bytes->size()>budget&&!c.entries.empty()) {
        auto oldest=std::min_element(c.entries.begin(),c.entries.end(),[](auto& a,auto& b){return a.second.use<b.second.use;});
        c.size-=oldest->second.bytes->size();c.entries.erase(oldest);
    }
    Entry e{bytes,dw,dh,++c.clock};c.size+=bytes->size();c.entries.emplace(key,e);
    msr_texture_done(key);
    std::fprintf(stderr,"PICA DX12 pack: %016llx %ux%u -> %ux%u\n",static_cast<unsigned long long>(key),w,h,dw,dh);
    return e;
}
}
MsrPicaPackDraw::MsrPicaPackDraw(const MsrPicaDraw& source):draw(source) {
    if(!source.regs||!msr_textures_active())return;
    std::memcpy(regs.data(),source.regs,sizeof regs);draw.regs=regs.data();
    constexpr unsigned dim[]={0x82,0x92,0x9a},fmt[]={0x8e,0x96,0x9e};
    constexpr unsigned bits[]={32,24,16,16,16,16,16,8,8,8,4,4,4,8};
    for(unsigned u=0;u<3;++u) {
        if(!(regs[0x80]&(1u<<u))||!source.textures[u])continue;
        unsigned w=regs[dim[u]]>>16&2047,h=regs[dim[u]]&2047,f=regs[fmt[u]]&15;
        if(!w||!h||((w|h)&7)||f>13)continue;
        // Feedback reads must retain their original semantics.
        auto overlaps=[](const uint8_t* a,size_t an,const uint8_t* b,size_t bn){
            if(!a||!b)return false;
            auto x=reinterpret_cast<uintptr_t>(a),y=reinterpret_cast<uintptr_t>(b);
            return x<=y?y-x<an:x-y<bn;
        };
        size_t n=size_t(w)*h*bits[f]/8,fb=size_t(source.width)*source.height*4;
        if(overlaps(source.textures[u],n,source.color,fb)||overlaps(source.textures[u],n,source.depth,fb))continue;
        const auto content=Common::CityHash64(reinterpret_cast<const char*>(source.textures[u]),n);
        int pending=0;const auto key=msr_texture_find(source.textures[u],w,h,f,content,&pending);
        if(!key)continue;
        auto e=replacement(key);if(!e.bytes)continue;
        pixels[u]=e.bytes;draw.textures[u]=e.bytes->data();regs[dim[u]]=(e.w<<16)|e.h;regs[fmt[u]]=0;
    }
}
