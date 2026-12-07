// What the Apple tile-memory pass (renderer/metal/tile_step_mtl4.mm) computes, as far as Slang can say it.
//
// Slang has no imageblocks, raster order groups, framebuffer fetch or tile kernels, so that pass's entry points are
// hand-written Metal Shading Language (root I6). They hold storage and plumbing only. Everything radiometric or
// geometric about a fragment stays in Slang, in the functions below: shading (shadeFragment, Slug), the depth plane,
// the transparency key, the draw-table lookups, the under operator, the 3D resolve and the Screen composite.
// build_shaders.py compiles this file like any other; the backend appends its own MSL to the generated text and
// calls the functions by their emitted names (`<name>_0`, trailing argument: the kernel context). Hence the rules:
//  * every exported function takes and returns scalars and vectors only (Slang passes structs by pointer and
//    renames struct fields per use), is [noinline], and has a name unique in the module;
//  * a function called from a tile kernel uses no derivative and no discard.
// The 3D resolve and the composite restate resolve.slang and screen_core.slang over arguments instead of textures
// and the unresolved-sample store; the frames of the tile technique are checked bit for bit against the A-buffer's,
// which is what keeps the two from drifting until one source feeds both.
#include "scene.slang"
#include "screen_core.slang"

uint tilePackHalf2(float a, float b) { return f32tof16(a) | (f32tof16(b) << 16); }
// The half an RGBA16Float attachment keeps of a value. The store-then-resolve path rounds the opaque radiance, the
// accumulated layers, the resolved (O3, W3) and S3 this way when it stores them, and a pass that keeps them in
// registers has to round at the same places to give the same frame. A cast rounds to nearest even; Apple GPUs
// round a stored float toward zero (app/tile_probe.mm, `halfround`), hence the switch.
uint tileStoredHalf(float x, bool towardZero) {
    uint h = f32tof16(x);
    if (towardZero && abs(f16tof32(h)) > abs(x)) h -= 1u;
    return h;
}
float4 tileUnpackHalf4(uint rg, uint ba) { return float4(f16tof32(rg & 0xFFFFu), f16tof32(rg >> 16), f16tof32(ba & 0xFFFFu), f16tof32(ba >> 16)); }

// ---- fragment stage, once per pixel ------------------------------------------------------------------------------
// The depth plane of a fragment re-based to the pixel centre (scene.slang, DepthPlane): returns the depth at the
// centre, the slopes come back through `slope`. Takes derivatives: call it before any branch.
[noinline]
float tileDepthPlane(float4 clip, float2 pixelCentre, out float2 slope) {
    DepthPlane dp = depthPlane(clip);
    slope = dp.slope;
    return depthAt(dp, pixelCentre);
}
// Per sample: the depth every technique orders by.
[noinline]
float tileSampleDepth(float centreDepth, float2 slope, int s) { return planeSample(centreDepth, slope, s); }

// One translucent fragment as every exact technique stores it (abuffer.slang): (key, colour rg, colour ba).
// ems = fwidth(uv), taken by the caller before any branch; nothing here takes a derivative.
[noinline]
uint3 tileTranslucent(float4 clip, float3 worldPos, float3 nrm, float2 uv, uint drawIdx, uint aux, bool front, float2 ems) {
    Shaded sh = shadeFragment(makeSurface(clip, worldPos, nrm, uv, drawIdx, aux), front, ems);
    bool display = (gScene.draws[drawIdx].meta.y & kFlagDisplayReferred) != 0;
    float4 c = display ? sh.display : sh.scene;
    return uint3((drawIdx << 16) | subIdOf(aux), tilePackHalf2(c.r, c.g), tilePackHalf2(c.b, c.a));
}

// One opaque fragment: radiance as the three halves the opaque target would keep and the draw index, in two words
// (rg, b | draw << 16).
[noinline]
uint2 tileOpaque(float4 clip, float3 worldPos, float3 nrm, float2 uv, uint drawIdx, uint aux, bool front, float2 ems, bool towardZero) {
    Shaded sh = shadeFragment(makeSurface(clip, worldPos, nrm, uv, drawIdx, aux), front, ems);
    return uint2(tileStoredHalf(sh.scene.r, towardZero) | (tileStoredHalf(sh.scene.g, towardZero) << 16), tileStoredHalf(sh.scene.b, towardZero) | (drawIdx << 16));
}

// ---- resolve, any stage --------------------------------------------------------------------------------------------
// (flags, entity id) of a draw.
[noinline]
uint2 tileDrawMeta(uint draw) { return gScene.draws[draw].meta.yz; }

// Composites one fragment under the layers accumulated so far (abuffer_resolve.slang, `under`).
[noinline]
void tileUnder(uint key, uint rg, uint ba, inout float4 scene, inout float4 display) {
    float4 c = tileUnpackHalf4(rg, ba);
    if ((gScene.draws[key >> 16].meta.y & kFlagDisplayReferred) != 0) display += (1.0 - display.a) * c;
    else scene += (1.0 - scene.a) * c;
}

// A value as an RGBA16Float attachment would hand it back (tileStoredHalf).
[noinline]
float4 tileAsHalf4(float4 v, bool towardZero) {
    return float4(f16tof32(tileStoredHalf(v.x, towardZero)), f16tof32(tileStoredHalf(v.y, towardZero)), f16tof32(tileStoredHalf(v.z, towardZero)), f16tof32(tileStoredHalf(v.w, towardZero)));
}

// One sample of the 3D resolve (resolve.slang): d = accumulated display-referred layers, a = accumulated
// scene-referred layers, opaque = packed opaque radiance. Returns L_s and adds the sample to the sums.
[noinline]
float3 tileResolveSample(float4 d, float4 a, uint opaqueRG, uint opaqueB, inout float4 sumO, inout float3 sumS) {
    float3 op = tileUnpackHalf4(opaqueRG, opaqueB & 0xFFFFu).rgb;
    float3 L = a.rgb + (1.0 - a.a) * op;
    sumO += float4(d.rgb, 1.0 - d.a);
    sumS += (1.0 - d.a) * L;
    return L;
}
// The pixel's resolved (O3, W3) and S3 from the sums, as the resolved targets hold them.
[noinline]
float4 tileResolvedOW(float4 sumO, bool towardZero) { return tileAsHalf4(sumO * 0.25, towardZero); }
[noinline]
float3 tileResolvedS(float3 sumS, bool towardZero) { return tileAsHalf4(float4(sumS * 0.25, 1.0), towardZero).rgb; }
// The four words the unresolved-sample store keeps of one sample.
[noinline]
uint4 tileEdgeWords(float4 o, float3 L) { return uint4(tilePackHalf2(o.r, o.g), tilePackHalf2(o.b, o.a), tilePackHalf2(L.r, L.g), tilePackHalf2(L.b, 0.0)); }

// Screen composite of one pixel (screen_core.slang, compositePixel) with the four 3D samples as arguments. The
// samples are (o_s, L_s) as the unresolved-sample store would return them, that is, after tileEdgeWords.
[noinline]
float4 tileComposite(float4 ov, float4 b, bool unresolved, float4 resolvedOW, float3 resolvedS,
                     uint4 e0, uint4 e1, uint4 e2, uint4 e3, out float3 outS) {
    float a = ov.a;
    float3 o = a > 0.0 ? a * srgbDecode(saturate(ov.rgb / a)) : float3(0);
    float3 O, S;
    float W;
    if (!unresolved) {
        O = resolvedOW.rgb;
        W = resolvedOW.a;
        S = resolvedS;
    } else {
        uint4 e[4] = { e0, e1, e2, e3 };
        float4 q = 1.0 - b;
        float qsum = q.x + q.y + q.z + q.w;
        O = float3(0);
        S = float3(0);
        W = 0.0;
        for (int s = 0; s < 4; ++s) {
            float qs = qsum > 0.0 ? q[s] / qsum : 0.25;
            float4 to = tileUnpackHalf4(e[s].x, e[s].y);
            float3 tL = tileUnpackHalf4(e[s].z, e[s].w).rgb;
            O += qs * to.rgb;
            W += qs * (1.0 - to.a);
            S += qs * (1.0 - to.a) * tL;
        }
    }
    outS = (1.0 - a) * S;
    return float4(o + (1.0 - a) * O, (1.0 - a) * W);
}

// The entry point exists so that slangc emits the functions above; the backend never creates a pipeline from it.
[shader("fragment")]
float4 fsTileShared(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) : SV_Target0 {
    float2 slope;
    float2 ems = fwidth(i.uv);
    float zc = tileDepthPlane(i.clip, floor(i.pos.xy) + 0.5, slope);
    uint3 t = tileTranslucent(i.clip, i.worldPos, i.nrm, i.uv, i.drawIdx, i.aux, front, ems);
    bool rz = s == 0;
    uint2 op = tileOpaque(i.clip, i.worldPos, i.nrm, i.uv, i.drawIdx, i.aux, front, ems, rz);
    float z = tileSampleDepth(zc, slope, int(s));
    uint2 meta = tileDrawMeta(t.x >> 16);
    float4 accS = float4(0), accD = float4(0), sumO = float4(0);
    float3 sumS = float3(0), outS;
    tileUnder(t.x, t.y, t.z, accS, accD);
    float3 L = tileResolveSample(tileAsHalf4(accD, rz), tileAsHalf4(accS, rz), op.x, op.y, sumO, sumS);
    uint4 e = tileEdgeWords(accD, L);
    float4 ow = tileComposite(accS, accD, meta.x != 0, tileResolvedOW(sumO, rz), tileResolvedS(sumS, rz), e, e, e, e, outS);
    return ow + float4(outS, z);
}
