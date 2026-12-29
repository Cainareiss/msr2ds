// SPDX-License-Identifier: GPL-3.0-or-later
// Command-list batching for the PICA compute pipeline. All offsets sent to
// the shader are absolute 32-bit word indices. A tile owns all its pixels
// and visits triangles in draw order, including across state changes.
#include "pica_batch.h"
#include "pica_device.h"
#include "pica_packs.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <new>
#include <cstring>
#include <vector>
#include <chrono>

namespace {
using U = uint32_t;
constexpr U headerWords = 8, stateWords = 773, vertexWords = 22;
constexpr U maxRefs = 1024 * 1024, maxWords = 8 * 1024 * 1024;
constexpr U maxDraws = 512, maxTriangles = 65536;
static_assert(sizeof(MsrScreenVertex) == vertexWords * sizeof(U));
struct Range {
    U left, right, bottom, top, vertex, state;
};
struct Draw {
    U state, vertex, triangles;
};
struct Texture {
    const uint8_t *address;
    U bytes, offset;
};
struct Surface {
    U w, h, cf, df;
    uint8_t *color, *depth;
    U cb, db;
    bool matches(const Surface& b) const {
        return w == b.w && h == b.h && cf == b.cf && df == b.df &&
               color == b.color && depth == b.depth;
    }
    static bool overlaps(const void* a, size_t an, const void* b, size_t bn) {
        if (!an || !bn) return false;
        auto x = reinterpret_cast<uintptr_t>(a), y = reinterpret_cast<uintptr_t>(b);
        return x <= y ? y - x < an : x - y < bn;
    }
    bool reads(const void* p, size_t n) const {
        return overlaps(p,n,color,cb) || overlaps(p,n,depth,db);
    }
};

struct Metrics {
    std::atomic<unsigned long long> draws{}, triangles{}, batches{}, fallback{}, replay{}, us{}, bytes{};
} stats;

// Validate dimensions before multiplication. The C adapter has already
// checked the complete guest address spans against VRAM/linear RAM.
bool validate(const MsrPicaDraw& d, Surface& out, U texBytes[3]) {
    if (!d.regs || !d.vertices || !d.triangles || d.triangles > maxTriangles ||
        !d.color || !d.width || !d.height || d.width > 2048 || d.height > 1024 ||
        (d.width | d.height) & 7 || d.cfmt > 4 || d.cfmt == 1) return false;
    const U *r = d.regs;
    const bool depth = ((r[0x114] | r[0x115]) & 3) != 0;
    if (depth && (!d.depth || d.dfmt > 3 || d.dfmt == 1)) return false;
    const U pixels = d.width * d.height;
    out = {d.width,d.height,d.cfmt,depth ? d.dfmt : 0,d.color,depth ? d.depth : nullptr,
           pixels * (d.cfmt == 0 ? 4u : 2u),depth ? pixels * (d.dfmt == 0 ? 2u : d.dfmt == 3 ? 4u : 3u) : 0};
    if (Surface::overlaps(out.color,out.cb,out.depth,out.db)) return false;
    if (((r[0xe0] & 7) == 5 && !d.fog) || ((r[0x8f]&1) && !(r[0x1c6]&1) && !d.light)) return false;
    constexpr U dim[] = {0x82,0x92,0x9a}, fmt[] = {0x8e,0x96,0x9e};
    constexpr U bits[] = {32,24,16,16,16,16,16,8,8,8,4,4,4,8};
    for (U i = 0; i < 3; ++i) {
        if (!(r[0x80] & (1u << i)) || !d.textures[i]) continue;
        U w = r[dim[i]] >> 16 & 2047, h = r[dim[i]] & 2047, f = r[fmt[i]] & 15;
        if (!w || !h || f > 13) continue;
        if ((w | h) & 7) return false;
        texBytes[i] = w * h * bits[f] / 8;
        // Render-to-texture feedback must observe earlier writes, including
        // those by other fragments of this draw. Leave it to the reference.
        if (out.reads(d.textures[i],texBytes[i])) return false;
    }
    return true;
}

struct Batch {
    Surface fb{};
    std::vector<U> input, output, counts;
    std::vector<Range> ranges, pending;
    std::vector<Draw> draws;
    std::vector<Texture> textures;
    U refs{}, fog{}, light{};
    U append(const void *p, size_t bytes) {
        U start = U(input.size());
        input.resize(start + bytes / 4);
        std::memcpy(input.data()+start,p,bytes);
        return start;
    }
    U lut(const U* source, U n, U& old) {
        if (!old || std::memcmp(input.data()+old,source,n*4)) old = append(source,n*4);
        return old;
    }
    void begin(const Surface& s) {
        fb = s;
        const U tiles = s.w * s.h / 64;
        input.resize(headerWords + 2 * tiles);
        input[0]=s.w; input[1]=s.h; input[2]=s.cf; input[3]=s.df;
        input[4]=s.db ? s.cb/4 : 0; input[5]=s.w/8;
    }
    void replay() const {
        for (auto d : draws) {
            const U* r = input.data()+d.state;
            MsrPicaDraw sw{fb.w,fb.h,fb.cf,fb.df,fb.color,fb.depth,r,
                r[771] ? input.data()+r[771] : nullptr, r[772] ? input.data()+r[772] : nullptr,
                {},reinterpret_cast<const MsrScreenVertex*>(input.data()+d.vertex),d.triangles};
            for (U i=0;i<3;++i) if (r[768+i])
                sw.textures[i]=reinterpret_cast<const uint8_t*>(input.data()+r[768+i]);
            msr_pica_replay(&sw);
        }
        stats.replay += draws.size();
    }
    bool dispatch() {
        if (!refs) return true;
        const U tiles = fb.w * fb.h / 64, pitch = fb.w/8;
        counts.assign(tiles,0);
        for (const auto &r : ranges)
            for (U y=r.bottom;y<=r.top;++y)
                for (U x=r.left;x<=r.right;++x) ++counts[y*pitch+x];
        U cursor = U(input.size());
        for (U i=0;i<tiles;++i) {
            const U n = counts[i];
            if (n > 2048) return false; // Bound the long tail of single-tile overdraw.
            input[headerWords+2*i]=cursor; input[headerWords+2*i+1]=n;
            counts[i]=cursor; cursor += n*2;
        }
        input.resize(cursor);
        for (const auto &r : ranges)
            for (U y=r.bottom;y<=r.top;++y)
                for (U x=r.left;x<=r.right;++x) {
                    U &dst=counts[y*pitch+x];
                    input[dst++]=r.state; input[dst++]=r.vertex;
                }
        output.resize((fb.cb+fb.db)/4);
        std::memcpy(output.data(),fb.color,fb.cb);
        if (fb.db) std::memcpy(output.data()+fb.cb/4,fb.depth,fb.db);
        const auto start=std::chrono::steady_clock::now();
        if (!msr_pica_dispatch(input.data(),input.size()*4,output.data(),output.size()*4,pitch,fb.h/8)) return false;
        stats.us += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
        stats.bytes += input.size()*4 + output.size()*8;
        std::memcpy(fb.color,output.data(),fb.cb);
        if (fb.db) std::memcpy(fb.depth,output.data()+fb.cb/4,fb.db);
        stats.draws += draws.size(); stats.triangles += ranges.size(); ++stats.batches;
        return true;
    }
    void flush() noexcept {
        if (!draws.empty()) {
            bool ok = false;
            try { ok = dispatch(); } catch (...) {}
            if (!ok) replay();
        }
        input.clear(); ranges.clear(); draws.clear(); textures.clear();
        refs = fog = light = 0;
    }
    // Bound tile references, even for adversarial full-screen overdraw.
    bool bin(const MsrPicaDraw& d, U& extra) {
        pending.clear();
        const U cull = d.regs[0x40] & 3;
        for (U i=0;i<d.triangles;++i) {
            const auto* v=d.vertices+3*i;
            for (U k=0;k<3;++k) if (!std::isfinite(v[k].x) || !std::isfinite(v[k].y) ||
                !std::isfinite(v[k].z) || !(v[k].iw>0) || !std::isfinite(v[k].iw)) return false;
            float area = (v[1].x-v[0].x)*(v[2].y-v[0].y)-(v[2].x-v[0].x)*(v[1].y-v[0].y);
            if (!std::isfinite(area)) return false;
            if (area==0 || (cull==1 && area>0) || (cull==2 && area<0)) continue;
            float x0=std::min({v[0].x,v[1].x,v[2].x}), x1=std::max({v[0].x,v[1].x,v[2].x});
            float y0=std::min({v[0].y,v[1].y,v[2].y}), y1=std::max({v[0].y,v[1].y,v[2].y});
            if (x1<0 || y1<0 || x0>=d.width || y0>=d.height) continue;
            Range b{U(std::max(0.f,x0))/8,U(std::min(float(d.width-1),x1))/8,
                    U(std::max(0.f,y0))/8,U(std::min(float(d.height-1),y1))/8,i*3*vertexWords,0};
            extra += (b.right-b.left+1)*(b.top-b.bottom+1);
            if (extra > maxRefs) return false;
            pending.push_back(b);
        }
        return true;
    }
    bool submit(const MsrPicaDraw& d) {
        Surface next{}; U bytes[3]{}, extra=0;
        if (!validate(d,next,bytes) || !bin(d,extra)) return false;
        if (!extra) return true;
        const U cost = stateWords + U(d.triangles)*3*vertexWords + 128 + 24*256 +
                       (bytes[0]+bytes[1]+bytes[2])/4 + extra*2;
        if (cost + headerWords + next.w*next.h/32 > maxWords) return false;
        if (!draws.empty() && (!fb.matches(next) || draws.size()>=maxDraws ||
            input.size()+refs*2+cost>maxWords || refs+extra>maxRefs ||
            ranges.size()+pending.size()>maxTriangles)) flush();
        if (draws.empty()) begin(next);
        U state=append(d.regs,768*4);
        input.resize(state+stateWords);
        for (U i=0;i<3;++i) if (bytes[i]) {
            U off=0;
            for (const auto& t : textures)
                if (t.address==d.textures[i] && t.bytes==bytes[i] && !std::memcmp(input.data()+t.offset,d.textures[i],bytes[i])) { off=t.offset; break; }
            if (!off) {
                off=append(d.textures[i],bytes[i]);
                textures.push_back({d.textures[i],bytes[i],off});
            }
            input[state+768+i]=off;
        }
        if ((d.regs[0xe0]&7)==5) input[state+771]=lut(d.fog,128,fog);
        if ((d.regs[0x8f]&1) && !(d.regs[0x1c6]&1)) input[state+772]=lut(d.light,24*256,light);
        U vertex=append(d.vertices,d.triangles*3*sizeof(MsrScreenVertex));
        // Commit this draw only after all potentially throwing allocations.
        const auto need = ranges.size()+pending.size();
        if (need > ranges.capacity()) ranges.reserve(std::max(need,ranges.capacity()*2));
        draws.push_back({state,vertex,U(d.triangles)});
        for (auto b : pending) { b.vertex+=vertex; b.state=state; ranges.push_back(b); }
        refs+=extra;
        return true;
    }
};
Batch& batch() {
    // Runtime workers may outlive global destructors during app teardown.
    alignas(Batch) static unsigned char bytes[sizeof(Batch)];
    static Batch *const storage = ::new (bytes) Batch;
    return *storage;
}
}
extern "C" int msr_pica_submit(const MsrPicaDraw *d) {
    try { if (d && msr_pica_available()) { MsrPicaPackDraw packed(*d); if (batch().submit(packed.draw)) return 1; } } catch (...) {}
    batch().flush(); ++stats.fallback; return 0;
}
extern "C" void msr_pica_flush(void) { batch().flush(); }
extern "C" void msr_pica_before_read(const uint8_t *p, size_t n) {
    auto& b=batch();
    if (!b.draws.empty() && b.fb.reads(p,n)) b.flush();
}
extern "C" uint64_t msr_pica_completed_draws(void) { return stats.draws.load(); }
extern "C" uint64_t msr_pica_completed_batches(void) { return stats.batches.load(); }
extern "C" void msr_pica_log_stats(void) {
    std::fprintf(stderr,"PICA DX12: draws=%llu triangles=%llu batches=%llu software=%llu replay=%llu sync-us=%llu transfer-bytes=%llu\n",
        stats.draws.load(),stats.triangles.load(),stats.batches.load(),stats.fallback.load(),
        stats.replay.load(),stats.us.load(),stats.bytes.load());
}
