// SPDX-License-Identifier: GPL-3.0-or-later
// PICA texture level zero, matching pica_sw.c. The batch contains the raw
// guest bytes in 8x8 Morton tiles. Offsets are dwords relative to the SRV.
// word(), regAt() and unpackRGBA() are provided by pica_dx12.hlsl.

uint txByte(uint baseWord, uint byteIndex)
{
    return (word(baseWord + (byteIndex >> 2)) >> ((byteIndex & 3u) * 8u)) & 255u;
}

// Positive ETC1 modifiers, packed small | large << 8. The second bit plane
// of a PICA ETC1 block selects the sign, the first selects the magnitude.
static const uint txEtcModifiers[8] = {
    2u | (8u << 8),   5u | (17u << 8),  9u | (29u << 8),   13u | (42u << 8),
    18u | (60u << 8), 24u | (80u << 8), 33u | (106u << 8), 47u | (183u << 8)
};

float4 txEtc(uint baseWord, uint fmt, uint width, uint x, uint y)
{
    uint tile = (y >> 3) * (width >> 3) + (x >> 3);
    uint quadrant = ((y & 4u) >> 1) | ((x & 4u) >> 2);
    bool hasAlpha = fmt == 13u;
    uint blockWord = baseWord + (tile * 4u + quadrant) * (hasAlpha ? 4u : 2u);
    uint rgbWord = blockWord + (hasAlpha ? 2u : 0u);
    uint lo = word(rgbWord), hi = word(rgbWord + 1u);
    uint k = (x & 3u) * 4u + (y & 3u);
    bool second = ((hi & 1u) != 0u ? (y & 2u) : (x & 2u)) != 0u;
    uint3 fields = uint3(hi >> 24, hi >> 16, hi >> 8);
    int3 rgb;
    if ((hi & 2u) != 0u) {
        rgb = int3((fields >> 3) & 31u);
        if (second) rgb += int3((fields & 7u) ^ 4u) - 4;
        rgb = (rgb << 3) | ((rgb >> 2) & 7);
    } else {
        rgb = int3((fields >> (second ? 0u : 4u)) & 15u) * 17;
    }
    uint tableIndex = (hi >> (second ? 2u : 5u)) & 7u;
    int delta = int((txEtcModifiers[tableIndex] >> (((lo >> k) & 1u) * 8u)) & 255u);
    rgb += ((lo >> (k + 16u)) & 1u) != 0u ? -delta : delta;
    uint a = 255u;
    if (hasAlpha) {
        uint bits = word(blockWord + (k >> 3));
        a = ((bits >> ((k & 7u) * 4u)) & 15u) * 17u;
    }
    return float4(clamp(rgb, 0, 255), a) / 255.0f;
}

uint txSpread(uint c)
{
    return (c & 1u) | ((c & 2u) << 1) | ((c & 4u) << 2);
}

float4 txTexel(uint baseWord, uint fmt, uint width, uint x, uint y)
{
    float4 color = 0;
    uint i = txSpread(x) + 2u * txSpread(y) + (x & ~7u) * 8u + (y & ~7u) * width;
    [branch] if (fmt >= 12u) {
        color = txEtc(baseWord, fmt, width, x, y);
    } else if (fmt == 0u) {
        color = unpackRGBA(word(baseWord + i)).wzyx;
    } else if (fmt == 1u) {
        // An RGB8 texel can straddle a word boundary.
        uint b = i * 3u;
        color = float4(txByte(baseWord, b + 2u), txByte(baseWord, b + 1u),
                       txByte(baseWord, b), 255u) / 255.0f;
    } else {
        uint4 c = 0;
        if (fmt < 7u) {
            uint p = (word(baseWord + (i >> 1)) >> ((i & 1u) * 16u)) & 65535u;
            // Guest RGB5/6 use truncation to eight bits before filtering.
            if (fmt == 2u) {
                c = uint4(((p >> 11) * 255u) / 31u, (((p >> 6) & 31u) * 255u) / 31u,
                          (((p >> 1) & 31u) * 255u) / 31u, (p & 1u) * 255u);
            } else if (fmt == 3u) {
                c = uint4(((p >> 11) * 255u) / 31u, (((p >> 5) & 63u) * 255u) / 63u,
                          ((p & 31u) * 255u) / 31u, 255u);
            } else if (fmt == 4u) {
                c = (uint4(p >> 12, p >> 8, p >> 4, p) & 15u) * 17u;
            } else if (fmt == 5u) {
                c = uint4(p >> 8, p >> 8, p >> 8, p & 255u);
            } else {
                c = uint4(p >> 8, p & 255u, 0u, 255u);
            }
        } else if (fmt < 10u) {
            uint q = txByte(baseWord, i);
            if (fmt == 7u) c = uint4(q, q, q, 255u);
            else if (fmt == 8u) c = uint4(0u, 0u, 0u, q);
            else c = uint4(q >> 4, q >> 4, q >> 4, q & 15u) * 17u;
        } else {
            uint nibble = ((txByte(baseWord, i >> 1) >> ((i & 1u) * 4u)) & 15u) * 17u;
            c = fmt == 10u ? uint4(nibble, nibble, nibble, 255u) : uint4(0u, 0u, 0u, nibble);
        }
        color = float4(c) / 255.0f;
    }
    return color;
}

int txWrap(int coord, int extent, uint mode)
{
    int result = coord;
    if (mode == 0u) result = clamp(coord, 0, extent - 1);
    else if (mode == 1u) result = (coord < 0 || coord >= extent) ? -1 : coord;
    else {
        // Positive modulo even for negative coordinates. Avoid signed remainder.
        uint period = uint(extent) * (mode == 3u ? 2u : 1u);
        uint m = (coord < 0) ? period - 1u - (uint(~coord) % period) : (uint(coord) % period);
        result = int(m >= uint(extent) ? period - 1u - m : m);
    }
    return result;
}

float4 sampleUnit(uint state, uint unit, float2 uv)
{
    uint dimReg = unit == 0u ? 0x082u : (unit == 1u ? 0x092u : 0x09au);
    uint dims = regAt(state, dimReg);
    uint width = (dims >> 16) & 0x7ffu, height = dims & 0x7ffu;
    uint fmt = regAt(state, dimReg + (unit == 0u ? 12u : 4u)) & 15u;
    uint baseWord = regAt(state, 768u + unit);
    float4 sum = 1;
    [branch] if (baseWord && width && height && fmt <= 13u) {
        uint params = regAt(state, dimReg + 1u);
        uint sMode = (params >> 12) & 7u, tMode = (params >> 8) & 7u;
        bool bilinear = (params & 2u) != 0u;
        float2 pos = uv * float2(width, height) - (bilinear ? 0.5f : 0.0f);
        int2 origin = int2(floor(pos));
        float2 fracPos = pos - float2(origin);
        sum = 0;
        // A single loop avoids replicating format decoders in the DXBC for
        // each tap. Filter and wrap modes are uniform across a draw.
        [loop] for (uint tap = 0u; tap < (bilinear ? 4u : 1u); ++tap) {
            int x = txWrap(origin.x + int(tap & 1u), int(width), sMode);
            int y = txWrap(origin.y + int(tap >> 1), int(height), tMode);
            float4 color;
            [branch] if (x < 0 || y < 0) color = unpackRGBA(regAt(state, dimReg - 1u));
            else color = txTexel(baseWord, fmt, width, uint(x), height - 1u - uint(y));
            float weight = bilinear ? ((tap & 1u) != 0u ? fracPos.x : 1.0f - fracPos.x)
                                    * ((tap & 2u) != 0u ? fracPos.y : 1.0f - fracPos.y) : 1.0f;
            sum += color * weight;
        }
    }
    return sum;
}
