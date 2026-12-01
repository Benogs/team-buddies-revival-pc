// present.hlsl - the last draw of a frame: a region of the picture into the window's viewport (aspect, filtering).
// One source for Direct3D 11 (platform.cpp, from present_hlsl.inc) and SDL GPU (sdl/sdl_present.cpp, SPIR-V
// from sdl/shaders_spirv.inc); run tools/build_shaders.py after editing.
#ifdef __spirv__
#define SLOT(n) [[vk::combinedImageSampler]] [[vk::binding(n, 2)]]
#define CBUFFER [[vk::binding(0, 1)]] cbuffer
#else
#define SLOT(n)
#define CBUFFER cbuffer
#endif
CBUFFER C : register(b0) { float4 uvrect; };
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VO vs_main(uint id : SV_VertexID) {
    VO o;
    float2 p = float2(id & 1, id >> 1);
    o.pos = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1);
    o.uv = lerp(uvrect.xy, uvrect.zw, p);
    return o;
}
SLOT(0) Texture2D tex : register(t0);
SLOT(0) SamplerState smp : register(s0);
float4 ps_main(VO i) : SV_Target {
    float w, h;
    tex.GetDimensions(w, h);
    float2 size = float2(w, h);
    float2 fp = float2(abs(ddx(i.uv.x)), abs(ddy(i.uv.y))) * size; // source texels per screen pixel
    if (max(fp.x, fp.y) <= 1.0) return float4(tex.SampleLevel(smp, i.uv, 0).rgb, 1); // one mip level only
    // drawn smaller than the source (an internal resolution above the window's): average the texels each pixel
    // covers instead of picking one, so the extra resolution (and MSAA's blended edges) smooth the picture. One tap
    // per texel of the footprint, so taps per pixel times pixels stay about the source's texel count (8x in a window
    // smaller than 2x took 16 of 64 texels with the old cap of 4); 16 only bounds the loop
    int2 n = (int2)min(ceil(fp), 16.0);
    float3 acc = 0;
    for (int y = 0; y < n.y; y++)
        for (int x = 0; x < n.x; x++)
            acc += tex.SampleLevel(smp, i.uv + (float2(x, y) + 0.5 - n * 0.5) * fp / n / size, 0).rgb; // no gradients in a loop
    return float4(acc / (n.x * n.y), 1);
}
// the FPS counter's chip, drawn 1:1 over the picture (premultiplied alpha)
float4 ps_overlay(VO i) : SV_Target { return tex.SampleLevel(smp, i.uv, 0); }

// ---- movies, fmv_filter = sharp (a 24-bit movie frame on the hardware renderer): deblocked at its own size, scaled
// to its size on the screen by an edge-directed filter, then sharpened. Three draws, each over its whole target
// 1:1; the picture is then shown as it is. The scale and sharpen passes follow AMD FidelityFX Super Resolution 1
// (EASU and RCAS, MIT License, licenses/AMD-FidelityFX-FSR1.txt).
float max3(float3 v) { return max(v.r, max(v.g, v.b)); }
float3 texel(int2 p, int2 size) { return tex.Load(int3(clamp(p, int2(0, 0), size - 1), 0)).rgb; }
int2 tex_size() {
    uint w, h;
    tex.GetDimensions(w, h);
    return int2(w, h);
}

// MDEC codes a frame in 8x8 blocks from its top-left corner, and strong compression leaves small steps at block
// edges in smooth areas. Along one axis: a pixel 2 or 1 to either side of a block edge (p1 p0 | q0 q1) moves by its
// share of the step left after the slope on both sides, turning it into a ramp over the 4 pixels. Larger steps
// (real edges) and busy sides are left alone, with soft limits so a pixel does not flicker between frames.
float3 deblock_axis(int2 p, int2 dir, int at, int len, int2 size) {
    const int o = ((at & 7) + 2) & 7; // 0 p1, 1 p0, 2 q0, 3 q1; 4-7 inside a block
    const int edge = at - o + 2;      // where q0 is
    if (o > 3 || edge <= 0 || edge >= len) return 0;
    const int2 s = p - dir * o;
    const float3 p1 = texel(s, size), p0 = texel(s + dir, size), q0 = texel(s + dir * 2, size), q1 = texel(s + dir * 3, size);
    const float3 d = (q0 - p0) - 0.5 * ((p0 - p1) + (q1 - q0));
    const float w = (1 - smoothstep(10.0 / 255, 26.0 / 255, max3(abs(d)))) *
                    (1 - smoothstep(4.0 / 255, 12.0 / 255, max(max3(abs(p0 - p1)), max3(abs(q1 - q0)))));
    const float k[4] = {1.0 / 8, 3.0 / 8, -3.0 / 8, -1.0 / 8};
    return d * (k[o] * w);
}
float4 ps_fmv_deblock(VO i) : SV_Target {
    const int2 size = tex_size(), p = int2(i.pos.xy);
    const float3 c = texel(p, size) + deblock_axis(p, int2(1, 0), p.x, size.x, size) + deblock_axis(p, int2(0, 1), p.y, size.y, size);
    return float4(saturate(c), 1);
}

// EASU: 12 texels around the spot (b c / e f g h / i j k l / n o); the luma gradients of the 4 nearest give an edge
// direction and strength, and a windowed lanczos-like kernel stretched along that edge weighs the 12, clamped to the
// range of the 4 nearest (no ringing)
float easu_luma(float3 c) { return c.b * 0.5 + (c.r * 0.5 + c.g); }
void easu_set(inout float2 dir, inout float len, float w, float lA, float lB, float lC, float lD, float lE) {
    const float dc = lD - lC, cb = lC - lB;
    const float dirX = lD - lB;
    float lenX = saturate(abs(dirX) / max(max(abs(dc), abs(cb)), 1.0 / 65536));
    dir.x += dirX * w;
    len += lenX * lenX * w;
    const float ec = lE - lC, ca = lC - lA;
    const float dirY = lE - lA;
    float lenY = saturate(abs(dirY) / max(max(abs(ec), abs(ca)), 1.0 / 65536));
    dir.y += dirY * w;
    len += lenY * lenY * w;
}
void easu_tap(inout float3 acc, inout float accw, float2 off, float2 dir, float2 len2, float lob, float clp, float3 c) {
    float2 v = float2(off.x * dir.x + off.y * dir.y, off.x * -dir.y + off.y * dir.x) * len2;
    const float d2 = min(v.x * v.x + v.y * v.y, clp);
    float wB = 2.0 / 5 * d2 - 1, wA = lob * d2 - 1;
    wB *= wB;
    wA *= wA;
    wB = 25.0 / 16 * wB - (25.0 / 16 - 1);
    const float w = wB * wA;
    acc += c * w;
    accw += w;
}
float4 ps_fmv_scale(VO i) : SV_Target {
    const int2 size = tex_size();
    float2 pp = i.uv * size - 0.5;
    const float2 fp = floor(pp);
    pp -= fp;
    const int2 q = int2(fp);
    const float3 bC = texel(q + int2(0, -1), size), cC = texel(q + int2(1, -1), size);
    const float3 eC = texel(q + int2(-1, 0), size), fC = texel(q, size), gC = texel(q + int2(1, 0), size), hC = texel(q + int2(2, 0), size);
    const float3 iC = texel(q + int2(-1, 1), size), jC = texel(q + int2(0, 1), size), kC = texel(q + int2(1, 1), size), lC = texel(q + int2(2, 1), size);
    const float3 nC = texel(q + int2(0, 2), size), oC = texel(q + int2(1, 2), size);
    const float bL = easu_luma(bC), cL = easu_luma(cC), eL = easu_luma(eC), fL = easu_luma(fC), gL = easu_luma(gC), hL = easu_luma(hC);
    const float iL = easu_luma(iC), jL = easu_luma(jC), kL = easu_luma(kC), lL = easu_luma(lC), nL = easu_luma(nC), oL = easu_luma(oC);
    float2 dir = 0;
    float len = 0;
    easu_set(dir, len, (1 - pp.x) * (1 - pp.y), bL, eL, fL, gL, jL);
    easu_set(dir, len, pp.x * (1 - pp.y), cL, fL, gL, hL, kL);
    easu_set(dir, len, (1 - pp.x) * pp.y, fL, iL, jL, kL, nL);
    easu_set(dir, len, pp.x * pp.y, gL, jL, kL, lL, oL);
    const float dirR = dir.x * dir.x + dir.y * dir.y;
    const bool zero = dirR < 1.0 / 32768;
    dir = zero ? float2(1, 0) : dir * rsqrt(dirR);
    len *= 0.5;
    len *= len;
    const float stretch = (dir.x * dir.x + dir.y * dir.y) / max(abs(dir.x), abs(dir.y));
    const float2 len2 = float2(1 + (stretch - 1) * len, 1 - 0.5 * len);
    const float lob = 0.5 + ((1.0 / 4 - 0.04) - 0.5) * len;
    const float clp = 1 / lob;
    float3 acc = 0;
    float accw = 0;
    easu_tap(acc, accw, float2(0, -1) - pp, dir, len2, lob, clp, bC);
    easu_tap(acc, accw, float2(1, -1) - pp, dir, len2, lob, clp, cC);
    easu_tap(acc, accw, float2(-1, 1) - pp, dir, len2, lob, clp, iC);
    easu_tap(acc, accw, float2(0, 1) - pp, dir, len2, lob, clp, jC);
    easu_tap(acc, accw, float2(0, 0) - pp, dir, len2, lob, clp, fC);
    easu_tap(acc, accw, float2(-1, 0) - pp, dir, len2, lob, clp, eC);
    easu_tap(acc, accw, float2(1, 1) - pp, dir, len2, lob, clp, kC);
    easu_tap(acc, accw, float2(2, 1) - pp, dir, len2, lob, clp, lC);
    easu_tap(acc, accw, float2(2, 0) - pp, dir, len2, lob, clp, hC);
    easu_tap(acc, accw, float2(1, 0) - pp, dir, len2, lob, clp, gC);
    easu_tap(acc, accw, float2(1, 2) - pp, dir, len2, lob, clp, oC);
    easu_tap(acc, accw, float2(0, 2) - pp, dir, len2, lob, clp, nC);
    const float3 mn = min(min(fC, gC), min(jC, kC)), mx = max(max(fC, gC), max(jC, kC));
    return float4(clamp(acc / accw, mn, mx), 1);
}

// RCAS: sharpens each pixel against its 4 neighbours as far as the neighbours' range allows (no clipping, no
// ringing), less where the cross looks like noise
#define FMV_SHARPNESS 0.25 // in stops: 0 = the most, each +1 halves it
float4 ps_fmv_sharpen(VO i) : SV_Target {
    const int2 size = tex_size(), p = int2(i.pos.xy);
    const float3 b = texel(p + int2(0, -1), size), d = texel(p + int2(-1, 0), size), e = texel(p, size);
    const float3 f = texel(p + int2(1, 0), size), h = texel(p + int2(0, 1), size);
    const float bL = easu_luma(b), dL = easu_luma(d), eL = easu_luma(e), fL = easu_luma(f), hL = easu_luma(h);
    float nz = 0.25 * (bL + dL + fL + hL) - eL;
    const float range = max(max(max(bL, dL), max(eL, fL)), hL) - min(min(min(bL, dL), min(eL, fL)), hL);
    nz = 1 - 0.5 * saturate(abs(nz) / max(range, 1.0 / 65536));
    const float3 mn4 = min(min(b, d), min(f, h)), mx4 = max(max(b, d), max(f, h));
    const float3 hitMin = min(mn4, e) / max(4 * mx4, 1.0 / 256);
    const float3 hitMax = (1 - max(mx4, e)) / min(4 * mn4 - 4, -1.0 / 256);
    const float3 lobeRGB = max(-hitMin, hitMax);
    const float lobe = max(-(0.25 - 1.0 / 16), min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0)) * exp2(-FMV_SHARPNESS) * nz;
    return float4(saturate((lobe * (b + d + f + h) + e) / (4 * lobe + 1)), 1);
}
