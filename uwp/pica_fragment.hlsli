// SPDX-License-Identifier: GPL-3.0-or-later
// PICA fragment pipeline. Keep in step with native/runtime/pica_sw.c.
// State, texture and lookup table data are snapshotted before dispatch.
struct Fragment {
    float4 primary;
    float4 diffuse;
    float4 specular;
    float4 tex0;
    float4 tex1;
    float4 tex2;
};

float4 tevSource(uint src, Fragment f, float4 previous, float4 bufferColor, float4 constantColor) {
    float4 result = 0;
    if (src == 0) result = f.primary;
    else if (src == 1) result = f.diffuse;
    else if (src == 2) result = f.specular;
    else if (src == 3) result = f.tex0;
    else if (src == 4) result = f.tex1;
    else if (src == 5) result = f.tex2;
    else if (src == 13) result = bufferColor;
    else if (src == 14) result = constantColor;
    else if (src == 15) result = previous;
    return result;
}

float4 tevOperand(uint stage, uint src, uint ops, uint slot, Fragment f,
                  float4 previous, float4 bufferColor, float4 constantColor) {
    uint shift = slot * 4;
    uint rgbSource = (src >> shift) & 15, alphaSource = (src >> (16 + shift)) & 15;
    // Stage zero routes Previous to source 3, not the input vertex color.
    if (stage == 0 && rgbSource == 15) rgbSource = (src >> 8) & 15;
    if (stage == 0 && alphaSource == 15) alphaSource = (src >> 24) & 15;
    float4 col = tevSource(rgbSource, f, previous, bufferColor, constantColor);
    float4 alp = tevSource(alphaSource, f, previous, bufferColor, constantColor);
    uint rgbOp = (ops >> shift) & 15, alphaOp = (ops >> (12 + shift)) & 7;
    float3 rgb = col.rgb;
    if (rgbOp == 2 || rgbOp == 3) rgb = col.aaa;
    if (rgbOp == 4 || rgbOp == 5) rgb = col.rrr;
    if (rgbOp == 8 || rgbOp == 9) rgb = col.ggg;
    if (rgbOp == 12 || rgbOp == 13) rgb = col.bbb;
    if (rgbOp == 1 || rgbOp == 3 || rgbOp == 5 || rgbOp == 9 || rgbOp == 13) rgb = 1.0 - rgb;
    float alpha = alphaOp < 2 ? alp.a : alphaOp < 4 ? alp.r : alphaOp < 6 ? alp.g : alp.b;
    return float4(rgb, (alphaOp & 1) ? 1.0 - alpha : alpha);
}

float4 combine(uint op, float4 a, float4 b, float4 c) {
    float4 result = a;
    if (op == 1) result = a * b;
    else if (op == 2) result = a + b;
    else if (op == 3) result = a + b - 0.5;
    else if (op == 4) result = a * c + b * (1 - c);
    else if (op == 5) result = a - b;
    else if (op == 8) result = a * b + c;
    else if (op == 9) result = (a + b) * c;
    return result;
}

float4 runTEV(uint state, Fragment f) {
    float4 previous = 0, bufferColor = 0, nextBuffer = unpackRGBA(regAt(state, 0x0fd));
    uint updates = regAt(state, 0x0e0);
    [loop] for (uint i = 0; i < 6; ++i) {
        uint base = 0xc0 + (i << 3) + (i >= 4 ? 0x10 : 0);
        uint src = regAt(state, base), ops = regAt(state, base + 1);
        uint mode = regAt(state, base + 2), scale = regAt(state, base + 4);
        // Skip ordinary pass-through stages. Buffer updates must still happen.
        if (i == 0 || (src & 0x000f000f) != 0x000f000f || (ops & 0x700f) ||
            (mode & 0x000f000f) || (scale & 0x00030003)) {
            float4 k = unpackRGBA(regAt(state, base + 3));
            float4 a = tevOperand(i, src, ops, 0, f, previous, bufferColor, k);
            float4 b = tevOperand(i, src, ops, 1, f, previous, bufferColor, k);
            float4 c = tevOperand(i, src, ops, 2, f, previous, bufferColor, k);
            uint rgbMode = mode & 15, alphaMode = (mode >> 16) & 15;
            float3 rgb = combine(rgbMode, a, b, c).rgb;
            if (rgbMode == 6 || rgbMode == 7) rgb = 4.0 * dot(a.rgb - 0.5, b.rgb - 0.5);
            float alpha = rgbMode == 7 ? rgb.r : combine(alphaMode, a, b, c).a;
            previous.rgb = saturate(rgb * float(1u << (scale & 3)));
            previous.a = saturate(alpha * float(1u << ((scale >> 16) & 3)));
        }
        // The combiner buffer is visible one stage after its update.
        bufferColor = nextBuffer;
        if (i < 4) {
            if ((updates >> (8 + i)) & 1) nextBuffer.rgb = previous.rgb;
            if ((updates >> (12 + i)) & 1) nextBuffer.a = previous.a;
        }
    }
    return previous;
}

// PICA does not decode subnormals like IEEE half. Preserve the interpreter's
// exact bit expansion for both position and distance attenuation registers.
float f16Pica(uint v) {
    uint expBits = (v >> 10) & 31, mant = v & 1023;
    uint outExp = expBits == 31 ? 255 : (expBits | mant) == 0 ? 0 : expBits + 112;
    return asfloat(((v & 0x8000) << 16) | (outExp << 23) | (mant << 13));
}
float f20Pica(uint v) {
    uint expBits = (v >> 12) & 127, mant = v & 4095;
    uint outExp = expBits == 127 ? 255 : (expBits | mant) == 0 ? 0 : expBits + 64;
    return asfloat(((v & 0x80000) << 12) | (outExp << 23) | (mant << 11));
}
float3 lightColor(uint v) {
    return float3((v >> 20) & 255, (v >> 10) & 255, v & 255) / 255.0;
}
float3 unitVector(float3 v) {
    float mag = length(v);
    return mag > 0 ? v / mag : v;
}
float3 rotateByQuat(float4 q, float3 v) {
    return v + 2 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}
int signed13(uint x) { return asint(x << 19) >> 19; }

float getLightLUT(uint state, uint tableID, uint idx, float delta) {
    uint entry = lightEntry(state, tableID * 256 + (idx & 255));
    // Lighting differences are sign-magnitude, unlike fog's two's complement.
    float slope = float((entry >> 12) & 2047) / 2047.0;
    return float(entry & 4095) / 4095.0 + ((entry & 0x800000) ? -slope : slope) * delta;
}

float fogFactor(uint state, float z) {
    float pos = ((regAt(state, 0xe0) & 0x10000) ? 1.0 - z : z) * 128;
    float idx = clamp(floor(pos), 0.0, 127.0);
    uint entry = fogEntry(state, (uint)idx);
    return saturate(float((entry >> 13) & 2047) / 2047.0 + float(signed13(entry)) / 2047.0 * (pos - idx));
}

uint lightingSamplers(uint cfg) {
    uint result = 0;
    if (cfg == 0) result = 0x41;
    else if (cfg == 1) result = 0x48;
    else if (cfg == 2) result = 0x43;
    else if (cfg == 3) result = 0x0b;
    else if (cfg == 4) result = 0x73;
    else if (cfg == 5) result = 0x79;
    else if (cfg == 6 || cfg == 7) result = 0x4b;
    else if (cfg == 8) result = 0x7b;
    return result;
}

struct LightInputs {
    float normalHalf;
    float viewHalf;
    float normalView;
    float lightNormal;
    float spot;
    float tangent;
    bool twoSided;
    uint selector;
    uint absoluteControl;
    uint scales;
};

float lightSample(uint state, LightInputs values, uint slot, uint tableID) {
    uint bitIndex = slot * 4;
    uint sel = (values.selector >> bitIndex) & 7;
    bool useAbs = ((values.absoluteControl >> bitIndex) & 2) == 0;
    float v = sel == 0 ? values.normalHalf : sel == 1 ? values.viewHalf :
              sel == 2 ? values.normalView : sel == 3 ? values.lightNormal :
              sel == 4 ? values.spot : sel == 5 ? values.tangent : 0.0;
    float idx;
    if (useAbs) {
        v = (values.twoSided ? abs(v) : max(v, 0.0)) * 256.0;
        idx = clamp(floor(v), 0.0, 255.0);
    } else {
        v *= 128.0;
        idx = clamp(floor(v), -128.0, 127.0);
    }
    uint scale = (values.scales >> bitIndex) & 7;
    float mult = scale < 4 ? float(1u << scale) : scale == 6 ? 0.25 : scale == 7 ? 0.5 : 0.0;
    return getLightLUT(state, tableID, asuint(int(idx)) & 255u, v - idx) * mult;
}

void fragmentLight(uint state, float4 q, float3 viewDir, inout Fragment f) {
    uint cfg0 = regAt(state, 0x1c3), cfg1 = regAt(state, 0x1c4);
    uint bump = (cfg0 >> 28) & 3, bumpSource = (cfg0 >> 22) & 3;
    float3 surfaceN = float3(0, 0, 1), surfaceT = float3(1, 0, 0);
    if (bump && bumpSource < 3) {
        float3 m = 2 * (bumpSource == 0 ? f.tex0.rgb : bumpSource == 1 ? f.tex1.rgb : f.tex2.rgb) - 1;
        if (bump == 1) {
            surfaceN = m;
            if (!(cfg0 & (1u << 30))) surfaceN.z = sqrt(max(1 - dot(m.xy, m.xy), 0.0));
        } else surfaceT = m;
    }
    float qLength = length(q);
    q = qLength > 0 ? q / qLength : float4(0, 0, 0, 1);
    float3 normal = rotateByQuat(q, surfaceN);
    float3 tangent = rotateByQuat(q, surfaceT);
    float3 unitView = unitVector(viewDir);
    float4 diffuse = float4(0, 0, 0, 1), specular = diffuse;
    uint disableBits = cfg1 >> 16;
    uint disabled = (disableBits & 15) | ((disableBits & 64) >> 2) |
                    (disableBits & 32) | ((disableBits & 16) << 2);
    uint have = lightingSamplers((cfg0 >> 4) & 15) & ~disabled;
    LightInputs values;
    values.selector = regAt(state, 0x1d1);
    values.absoluteControl = regAt(state, 0x1d0);
    values.scales = regAt(state, 0x1d2);
    values.normalView = dot(normal, unitView);
    uint count = (regAt(state, 0x1c2) & 7) + 1;
    uint order = regAt(state, 0x1d9);
    [loop] for (uint i = 0; i < count; ++i) {
        uint id = (order >> (i * 4)) & 7;
        uint base = 0x140 + id * 16;
        uint cfg = regAt(state, base + 9);
        values.twoSided = (cfg & 2) != 0;
        uint packedXY = regAt(state, base + 4);
        float3 pos = float3(f16Pica(packedXY), f16Pica(packedXY >> 16), f16Pica(regAt(state, base + 5)));
        float3 lv = unitVector((cfg & 1) ? pos : pos + viewDir);
        float3 halfV = unitView + lv, normHalf = unitVector(halfV);
        values.normalHalf = dot(normal, normHalf);
        values.viewHalf = dot(unitView, normHalf);
        values.lightNormal = dot(lv, normal);
        values.tangent = dot(unitVector(halfV - normal * dot(normal, halfV)), tangent);
        uint spotXY = regAt(state, base + 6);
        float3 spot = float3(signed13(spotXY), signed13(spotXY >> 16), signed13(regAt(state, base + 7)));
        values.spot = dot(lv, spot / 2047.0);

        float attenuation = 1;
        if (!(cfg1 & (1u << (24 + id)))) {
            float dist = length(viewDir + pos);
            float scaled = 256.0 * saturate(f20Pica(regAt(state, base + 11)) * dist + f20Pica(regAt(state, base + 10)));
            float idx = min(floor(scaled), 255.0);
            attenuation = getLightLUT(state, 16 + id, (uint)idx, scaled - idx);
        }
        if (!(cfg1 & (1u << (8 + id)))) attenuation *= lightSample(state, values, 2, 8 + id);

        float d0 = 1, d1 = 1;
        float3 refl = 1;
        if (have & 1) d0 = lightSample(state, values, 0, 0);
        if (have & 2) d1 = lightSample(state, values, 1, 1);
        if (have & 64) refl.r = lightSample(state, values, 6, 6);
        refl.g = (have & 32) ? lightSample(state, values, 5, 5) : refl.r;
        refl.b = (have & 16) ? lightSample(state, values, 4, 4) : refl.r;
        if (have & 8) {
            float fresnel = lightSample(state, values, 3, 3);
            if (cfg0 & 4) diffuse.a = fresnel;
            if (cfg0 & 8) specular.a = fresnel;
        }
        float3 spec0 = lightColor(regAt(state, base)) * d0;
        float3 spec1 = lightColor(regAt(state, base + 1)) * refl * d1;
        float ndl = values.twoSided ? abs(values.lightNormal) : max(values.lightNormal, 0.0);
        if (cfg & 12) {
            float g = dot(halfV, halfV);
            g = g == 0 ? 0 : min(ndl / g, 1.0);
            if (cfg & 4) spec0 *= g;
            if (cfg & 8) spec1 *= g;
        }
        diffuse.rgb += (lightColor(regAt(state, base + 2)) * ndl + lightColor(regAt(state, base + 3))) * attenuation;
        if (!(cfg0 & (1u << 27)) || ndl != 0.0) specular.rgb += (spec0 + spec1) * attenuation;
    }
    diffuse.rgb += lightColor(regAt(state, 0x1c0));
    f.diffuse = saturate(diffuse);
    f.specular = saturate(specular);
}
