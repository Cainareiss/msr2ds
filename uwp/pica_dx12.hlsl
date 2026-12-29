// SPDX-License-Identifier: GPL-3.0-or-later
// D3D12 PICA tile rasterizer. Every lane owns one pixel for the entire ordered
// bin. Feedback from blending and depth tests stays in registers until the end.
// Offsets in the input stream and target are dwords. Only the raw resource
// operations take byte offsets.
ByteAddressBuffer dataIn : register(t0);
RWByteAddressBuffer target : register(u0);

uint word(uint i) { return dataIn.Load(i * 4); }
uint regAt(uint state, uint i) { return word(state + i); }
uint lightEntry(uint state, uint i) { return word(regAt(state, 772) + i); }
uint fogEntry(uint state, uint i) { return word(regAt(state, 771) + i); }
float4 unpackRGBA(uint v) {
    return float4(uint4(v, v >> 8, v >> 16, v >> 24) & 255u) / 255.0;
}

#include "pica_texture.hlsli"
#include "pica_fragment.hlsli"

float4 colorUnpack(uint fmt, uint v) {
    float4 result = 0;
    if (fmt == 0) result = unpackRGBA(v).wzyx;
    else if (fmt == 2) result = float4(v >> 11, (v >> 6) & 31, (v >> 1) & 31, v & 1) / float4(31, 31, 31, 1);
    else if (fmt == 3) result = float4(v >> 11, (v >> 5) & 63, v & 31, 1) / float4(31, 63, 31, 1);
    else result = float4(uint4(v >> 12, v >> 8, v >> 4, v) & 15u) / 15.0;
    return result;
}

uint colorPack(uint fmt, float4 color) {
    uint4 v = uint4(color * 255.0 + 0.5);
    uint result = 0;
    if (fmt == 0) result = (v.r << 24) | (v.g << 16) | (v.b << 8) | v.a;
    else if (fmt == 2) result = ((v.r >> 3) << 11) | ((v.g >> 3) << 6) | ((v.b >> 3) << 1) | (v.a >> 7);
    else if (fmt == 3) result = ((v.r >> 3) << 11) | ((v.g >> 2) << 5) | (v.b >> 3);
    else result = ((v.r >> 4) << 12) | ((v.g >> 4) << 8) | ((v.b >> 4) << 4) | (v.a >> 4);
    return result;
}

bool comparePica(uint op, float a, float b) {
    bool result = false;
    if (op == 1) result = true;
    else if (op == 2) result = a == b;
    else if (op == 3) result = a != b;
    else if (op == 4) result = a < b;
    else if (op == 5) result = a <= b;
    else if (op == 6) result = a > b;
    else if (op == 7) result = a >= b;
    return result;
}
uint stencilOp(uint packedZ, uint op, uint reference, uint mask) {
    uint old = packedZ >> 24, v = old;
    if (op == 1) v = 0;
    if (op == 2) v = reference;
    if (op == 3) v = min(old + 1u, 255u);
    if (op == 4) v = old > 0 ? old - 1 : 0;
    if (op == 5) v = ~old;
    if (op == 6) v = old + 1;
    if (op == 7) v = old - 1;
    return (packedZ & ~(mask << 24)) | ((v & mask) << 24);
}

float4 blendFactor(uint factor, float4 src, float4 dst, float4 k) {
    float4 result = 1;
    if (factor == 0) result = 0;
    else if (factor == 2) result = src;
    else if (factor == 3) result = 1.0 - src;
    else if (factor == 4) result = dst;
    else if (factor == 5) result = 1.0 - dst;
    else if (factor == 6) result = src.aaaa;
    else if (factor == 7) result = 1.0 - src.aaaa;
    else if (factor == 8) result = dst.aaaa;
    else if (factor == 9) result = 1.0 - dst.aaaa;
    else if (factor == 10) result = k;
    else if (factor == 11) result = 1.0 - k;
    else if (factor == 12) result = k.aaaa;
    else if (factor == 13) result = 1.0 - k.aaaa;
    else if (factor == 14) result = float4(min(src.aaa, 1.0 - dst.aaa), 1.0);
    return result;
}

float4 blendEquation(uint eq, float4 src, float4 dst, float4 sf, float4 df) {
    float4 result = saturate(src * sf + dst * df);
    if (eq == 1) result = saturate(src * sf - dst * df);
    else if (eq == 2) result = saturate(dst * df - src * sf);
    else if (eq == 3) result = min(src, dst);
    else if (eq == 4) result = max(src, dst);
    return result;
}

uint outputColor(uint state, uint fmt, uint packed, float4 color, uint mask) {
    uint result = packed;
    float4 old = colorUnpack(fmt, packed);
    if (regAt(state, 0x100) & 256) {
        uint bl = regAt(state, 0x101);
        float4 k = unpackRGBA(regAt(state, 0x103));
        float4 sf = blendFactor((bl >> 16) & 15, color, old, k);
        float4 df = blendFactor((bl >> 20) & 15, color, old, k);
        sf.a = blendFactor((bl >> 24) & 15, color, old, k).a;
        df.a = blendFactor((bl >> 28) & 15, color, old, k).a;
        color = float4(blendEquation(bl & 7, color, old, sf, df).rgb,
                       blendEquation((bl >> 8) & 7, color, old, sf, df).a);
    } else {
        uint logic = regAt(state, 0x102) & 15;
        if (logic == 6) mask = 0;
        else if (logic == 0) color = 0;
    }
    if (mask != 0) {
        if (!(mask & 1)) color.r = old.r;
        if (!(mask & 2)) color.g = old.g;
        if (!(mask & 4)) color.b = old.b;
        if (!(mask & 8)) color.a = old.a;
        result = colorPack(fmt, color);
    }
    return result;
}

// Each CPU-transformed vertex contains x,y,z,1/w followed by 18 attributes
// already divided by w. Interpolate four adjacent attributes in one load.
float4 vertex4(uint i) { return asfloat(dataIn.Load4(i * 4)); }
float4 interpolate4(uint i, float3 weights, float reciprocalW) {
    return (weights.x * vertex4(i) + weights.y * vertex4(i + 22) +
            weights.z * vertex4(i + 44)) * reciprocalW;
}

float4 shadePixel(uint state, uint v, float3 weights, float reciprocalW) {
    Fragment f = (Fragment)0;
    f.primary = saturate(interpolate4(v + 4, weights, reciprocalW));
    f.tex0 = f.tex1 = f.tex2 = float4(0, 0, 0, 1);
    uint enabled = regAt(state, 0x80);
    if (enabled & 7) {
        float4 uv01 = interpolate4(v + 8, weights, reciprocalW);
        float2 uv2 = (enabled & 8192) ? uv01.zw : interpolate4(v + 12, weights, reciprocalW).xy;
        // Reuse one decoder for the three independently configured units.
        [loop] for (uint unit = 0; unit < 3; ++unit) {
            if (!(enabled & (1u << unit))) continue;
            float2 uv = unit == 0 ? uv01.xy : unit == 1 ? uv01.zw : uv2;
            float4 texel = sampleUnit(state, unit, uv);
            if (unit == 0) f.tex0 = texel;
            else if (unit == 1) f.tex1 = texel;
            else f.tex2 = texel;
        }
    }
    if ((regAt(state, 0x8f) & 1) && !(regAt(state, 0x1c6) & 1)) {
        float4 quat = interpolate4(v + 15, weights, reciprocalW);
        float3 viewDir = interpolate4(v + 18, weights, reciprocalW).yzw;
        fragmentLight(state, quat, viewDir, f);
    }
    return runTEV(state, f);
}

void rasterPixel(uint2 xy, uint state, uint v, uint cfmt, uint dfmt, bool depthBound,
                 inout uint packedColor, inout uint packedZ) {
    if (regAt(state, 0x65) & 3) {
        uint lo = regAt(state, 0x66), hi = regAt(state, 0x67);
        if (xy.x < (lo & 1023) || xy.y < ((lo >> 16) & 1023) ||
            xy.x > (hi & 1023) || xy.y > ((hi >> 16) & 1023)) return;
    }
    float4 a = vertex4(v), b = vertex4(v + 22), c = vertex4(v + 44);
    precise float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    uint cull = regAt(state, 0x40) & 3;
    if (area == 0.0 || (cull == 1 && area > 0.0) || (cull == 2 && area < 0.0)) return;
    float2 p = float2(xy) + 0.5;
    precise float invArea = 1.0 / area;
    precise float3 weights;
    weights.x = ((b.x - p.x) * (c.y - p.y) - (c.x - p.x) * (b.y - p.y)) * invArea;
    weights.y = ((c.x - p.x) * (a.y - p.y) - (a.x - p.x) * (c.y - p.y)) * invArea;
    weights.z = 1.0 - weights.x - weights.y;
    if (any(weights < 0.0)) return;
    precise float z = weights.x * a.z + weights.y * b.z + weights.z * c.z;
    precise float iw = weights.x * a.w + weights.y * b.w + weights.z * c.w;
    float rw = 1.0 / iw;
    if (!(regAt(state, 0x6d) & 1)) z *= rw;
    z = saturate(z);

    uint om = regAt(state, 0x107), st = regAt(state, 0x105);
    bool depthOn = depthBound && (((regAt(state, 0x114) | regAt(state, 0x115)) & 3) != 0);
    bool stencilOn = depthOn && dfmt == 3 && ((st & 1) != 0);
    uint zMask = dfmt == 0 ? 65535u : 16777215u;
    bool depthPass = !depthOn || !(om & 1) ||
                     comparePica((om >> 4) & 7, z, float(packedZ & zMask) / float(zMask));
    if (!stencilOn && !depthPass) return;

    float4 color = shadePixel(state, v, weights, rw);
    uint alpha = regAt(state, 0x104);
    if ((alpha & 1) && !comparePica((alpha >> 4) & 7, floor(color.a * 255.0 + 0.5), float((alpha >> 8) & 255))) return;
    if ((regAt(state, 0xe0) & 7) == 5) {
        float fog = fogFactor(state, z);
        color.rgb = fog * color.rgb + (1.0 - fog) * unpackRGBA(regAt(state, 0xe1)).rgb;
    }

    if (stencilOn) {
        uint ops = regAt(state, 0x106);
        uint refVal = (st >> 16) & 255, inputMask = st >> 24;
        uint writeMask = (regAt(state, 0x115) & 3) ? (st >> 8) & 255 : 0;
        bool stencilPass = comparePica((st >> 4) & 7, float(refVal & inputMask), float((packedZ >> 24) & inputMask));
        uint shift = !stencilPass ? 0 : !depthPass ? 4 : 8;
        packedZ = stencilOp(packedZ, (ops >> shift) & 7, refVal, writeMask);
        if (!stencilPass || !depthPass) return;
    }
    if (regAt(state, 0x113) & 15)
        packedColor = outputColor(state, cfmt, packedColor, color, (om >> 8) & 15);
    if (depthOn && (om & 4096))
        packedZ = (packedZ & ~zMask) | (uint(z * float(zMask) + 0.5) & zMask);
}

// Packed 16- and 24-bit pixels can share a dword with neighboring lanes.
// Store one dword per lane only after the whole Morton tile has finished.
groupshared uint tileColor[64];
groupshared uint tileDepth[64];

uint load16(uint base, uint px) {
    return (target.Load((base + (px >> 1)) * 4) >> ((px & 1u) * 16)) & 65535u;
}
uint load24(uint base, uint px) {
    uint first = base + ((px * 3) >> 2), shift = ((px * 3) & 3) * 8;
    uint v = target.Load(first * 4) >> shift;
    [branch] if (shift > 8) v |= target.Load((first + 1) * 4) << (32 - shift);
    return v & 0xffffffu;
}
uint depthWord24(uint lane) {
    // Groups of four depth values A B C D occupy three little-endian words.
    uint i = lane * 4 / 3;
    uint a = tileDepth[i], b = tileDepth[i + 1];
    uint shift = (lane % 3) * 8;
    return (a >> shift) | (b << (24 - shift));
}

[numthreads(8, 8, 1)]
void main(uint3 group : SV_GroupID, uint3 threadID : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    uint tilesX = word(5);
    uint bin = 8 + (group.y * tilesX + group.x) * 2;
    uint start = word(bin), count = word(bin + 1);
    if (count == 0) return; // uniform across the group
    uint cfmt = word(2), dfmt = word(3), depthOffset = word(4);
    bool depthBound = depthOffset != 0;
    // PICA screen coordinates count from the bottom, framebuffer storage
    // counts from the top. Flip both the tile row and the sub-tile row.
    uint tile = ((word(1) >> 3) - 1 - group.y) * tilesX + group.x;
    uint px = txSpread(threadID.x) | (txSpread(7 - threadID.y) << 1);
    uint colorBase = tile * (cfmt == 0 ? 64 : 32);
    uint depthBase = depthOffset + tile * (dfmt == 0 ? 32 : dfmt == 2 ? 48 : 64);
    uint packedColor;
    [branch] if (cfmt == 0) packedColor = target.Load((colorBase + px) * 4);
    else packedColor = load16(colorBase, px);
    uint packedZ = 0;
    [branch] if (depthBound) {
        [branch] if (dfmt == 0) packedZ = load16(depthBase, px);
        else if (dfmt == 2) packedZ = load24(depthBase, px);
        else packedZ = target.Load((depthBase + px) * 4);
    }

    uint2 xy = group.xy * 8 + threadID.xy;
    [loop] for (uint i = 0; i < count; ++i) {
        uint item = start + 2 * i;
        rasterPixel(xy, word(item), word(item + 1), cfmt, dfmt, depthBound, packedColor, packedZ);
    }
    tileColor[px] = packedColor;
    tileDepth[px] = packedZ;
    GroupMemoryBarrierWithGroupSync();

    if (cfmt == 0) target.Store((colorBase + lane) * 4, tileColor[lane]);
    else if (lane < 32) target.Store((colorBase + lane) * 4, tileColor[lane * 2] | (tileColor[lane * 2 + 1] << 16));
    if (depthBound) {
        if (dfmt == 3) target.Store((depthBase + lane) * 4, tileDepth[lane]);
        else if (dfmt == 2) {
            if (lane < 48) target.Store((depthBase + lane) * 4, depthWord24(lane));
        } else if (lane < 32) {
            target.Store((depthBase + lane) * 4, tileDepth[lane * 2] | (tileDepth[lane * 2 + 1] << 16));
        }
    }
}
