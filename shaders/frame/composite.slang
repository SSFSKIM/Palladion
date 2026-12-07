// The composite of root I4 as C1 FD10 states it (gate K6.a): Tier 0's overlay (Y5) over the 3D
// pass's backdrop (Y10), by runs of shutter steps, into the frame's sRGB-encoded 8-bit target.
// New code, not S3's: S3 folded the overlay into each step in display-linear light.
//
// Per step k and pixel: the backdrop parts O', W', S' weighted over the 3D samples by the overlay's
// alphas b_s, q_s = (1 - b_s) / sum(1 - b_s) (1/4 each when the sum is 0); a pixel whose samples are
// equal (no entry in the unresolved-sample store) takes (O3, W3, S3) as they are. Consecutive steps
// whose overlay record (o^, a, b_s: the 16 bytes of Y5) is equal form a run; when a run of m steps
// closes, B = mean(O') + mean(W') TM(sum S' / sum W') (TM's argument 0 when sum W' is 0), and the run
// contributes m/n of: B where a = 0, dec(o^) where a = 1, else dec(o^ + (1 - a) enc(B)). A frame of
// one step, or whose overlay is one step for all (FD6), is one run and compares nothing. A frame
// with no Tier-1 content has the background as its whole backdrop, with the same arithmetic.
//
// Output: per pixel the code floor(255 enc(clamp(final, 0, 1)) + 0.5), written as code / 255 into an
// RGBA8Unorm storage texture (alpha 255), so the store converts exactly on every device.
#include "../tier1/half16.slang"

// One step of the composite (frame.cpp's CompositeUniforms).
struct CompositeUniforms {
    uint4 size;        // x width, y height, z step k, w steps n
    uint4 overlay;     // x: overlay steps in Y5 (0 none, 1, or n); y: this step's Y5 step; z: the previous step's; w: flags
    float4 background; // rgb: display-linear, half-representable (the 3D pass's own background)
    uint4 view;        // x: the view transform (kViewNone, kViewReinhardW4)
};
static const uint kFlagRuns = 1u;           // compare this step's overlay record with the previous step's
static const uint kFlagEntity = 2u;         // write the frame's entity buffer (step 0 only)
static const uint kFlagOverlayEntity = 4u;  // Y5's entity buffer is bound
static const uint kViewNone = 0u;
static const uint kViewReinhardW4 = 1u;

struct CompositeParams {
    ConstantBuffer<CompositeUniforms> u;
    StructuredBuffer<uint4> overlay;       // Y5 records, every step
    StructuredBuffer<uint> overlayEntity;  // Y5 entity indices
    RWStructuredBuffer<float4> runOW;      // the open run: sum O', sum W'
    RWStructuredBuffer<float4> runS;       // sum S', steps in the run
    RWStructuredBuffer<float4> frameOut;   // the frame so far: the closed runs' shares
    RWTexture2D<float4> target;            // rgba8unorm, sRGB-encoded
    RWStructuredBuffer<uint> entityOut;    // FD5's final entity buffer
};
ParameterBlock<CompositeParams> gC;

// The 3D pass's output (Y10), for frames with Tier-1 content.
struct BackdropParams {
    Texture2D<float4> ow;  // O3, W3
    Texture2D<float4> s;   // S3
    Texture2D<uint> edge;  // 0, or 1 + the pixel's index in the store
    Texture2D<uint> entity;
    StructuredBuffer<uint> store;
};
ParameterBlock<BackdropParams> gB;

float srgbEncode1(float x) {
    float a = abs(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return x < 0.0 ? -e : e;
}
float srgbDecode1(float x) {
    float a = abs(x);
    float d = a <= 0.04045 ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4);
    return x < 0.0 ? -d : d;
}
float3 srgbEncode(float3 v) { return float3(srgbEncode1(v.x), srgbEncode1(v.y), srgbEncode1(v.z)); }
float3 srgbDecode(float3 v) { return float3(srgbDecode1(v.x), srgbDecode1(v.y), srgbDecode1(v.z)); }

float reinhardW4(float x) { return clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0); }
float3 toneMap(float3 x) {
    if (gC.u.view.x == kViewReinhardW4) return float3(reinhardW4(x.x), reinhardW4(x.y), reinhardW4(x.z));
    return float3(0);  // kViewNone: only a frame whose W' is 0 at every pixel runs without one
}

struct OverlayRec {
    uint4 raw;
    float3 o;  // premultiplied, sRGB-encoded
    float a;
    float4 b;  // alpha at the four 3D sample positions
};
OverlayRec overlayAt(uint step, uint pix) {
    OverlayRec r;
    r.raw = uint4(0);
    if (gC.u.overlay.x != 0u) r.raw = gC.overlay[step * gC.u.size.x * gC.u.size.y + pix];
    float2 rg = unpackHalf2(r.raw.x), ba = unpackHalf2(r.raw.y), b01 = unpackHalf2(r.raw.z), b23 = unpackHalf2(r.raw.w);
    r.o = float3(rg, ba.x);
    r.a = ba.y;
    r.b = float4(b01, b23);
    return r;
}

// One run's contribution before its share: B, then the encoded overlay composite with its two identities.
float3 closeRun(float4 ow, float4 s, OverlayRec ov) {
    float m = s.w;
    float3 L = ow.w > 0.0 ? s.xyz / ow.w : float3(0);
    float3 B = ow.xyz / m + (ow.w / m) * toneMap(L);
    if (ov.a == 0.0) return B;
    if (ov.a == 1.0) return srgbDecode(ov.o);
    return srgbDecode(ov.o + (1.0 - ov.a) * srgbEncode(B));
}

void writeFinal(int2 p, float3 lin) {
    float3 e = srgbEncode(saturate(lin));
    float3 code = floor(e * 255.0 + 0.5);
    gC.target[p] = float4(code / 255.0, 1.0);
}

// The step's parts O' (xyz), W' (w) and S' at one pixel, then the run bookkeeping.
void accumulate(int2 p, uint pix, float4 ow, float3 s, OverlayRec ov) {
    uint k = gC.u.size.z, n = gC.u.size.w;
    if (n == 1u) {
        writeFinal(p, closeRun(ow, float4(s, 1.0), ov));
        return;
    }
    float4 runOW = ow, runS = float4(s, 1.0);
    float3 acc = float3(0);
    if (k > 0u) {
        float4 prevOW = gC.runOW[pix], prevS = gC.runS[pix];
        acc = gC.frameOut[pix].xyz;
        bool split = false;
        if ((gC.u.overlay.w & kFlagRuns) != 0u) {
            OverlayRec prev = overlayAt(gC.u.overlay.z, pix);
            split = any(prev.raw != ov.raw);
            if (split) acc += (prevS.w / float(n)) * closeRun(prevOW, prevS, prev);
        }
        if (!split) {
            runOW = prevOW + ow;
            runS = prevS + float4(s, 1.0);
        }
    }
    if (k + 1u == n) {
        acc += (runS.w / float(n)) * closeRun(runOW, runS, ov);
        writeFinal(p, acc);
    } else {
        gC.runOW[pix] = runOW;
        gC.runS[pix] = runS;
        gC.frameOut[pix] = float4(acc, 0.0);
    }
}

void writeEntity(uint pix, uint entity3d) {
    if (gC.u.size.z != 0u || (gC.u.overlay.w & kFlagEntity) == 0u) return;
    uint e2d = (gC.u.overlay.w & kFlagOverlayEntity) != 0u ? gC.overlayEntity[pix] : 0u;
    gC.entityOut[pix] = e2d != 0u ? e2d : entity3d;
}

// A frame whose Tier-1 section is empty: the background is the backdrop (W' = S' = 0).
[shader("compute")]
[numthreads(8, 8, 1)]
void csComposite2D(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gC.u.size.x || t.y >= gC.u.size.y) return;
    int2 p = int2(t.xy);
    uint pix = t.y * gC.u.size.x + t.x;
    OverlayRec ov = overlayAt(gC.u.overlay.y, pix);
    writeEntity(pix, 0u);
    accumulate(p, pix, float4(gC.u.background.rgb, 0.0), float3(0), ov);
}

// A frame with Tier-1 content: the step's Y10, weighted by the overlay's b_s where the samples differ.
[shader("compute")]
[numthreads(8, 8, 1)]
void csComposite3D(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gC.u.size.x || t.y >= gC.u.size.y) return;
    int2 p = int2(t.xy);
    uint pix = t.y * gC.u.size.x + t.x;
    OverlayRec ov = overlayAt(gC.u.overlay.y, pix);
    writeEntity(pix, gB.entity.Load(int3(p, 0)));
    uint e = gB.edge.Load(int3(p, 0));
    float4 ow;
    float3 s;
    if (e == 0u) {
        ow = gB.ow.Load(int3(p, 0));
        s = gB.s.Load(int3(p, 0)).xyz;
    } else {
        float4 q = float4(1.0) - ov.b;
        float qsum = q.x + q.y + q.z + q.w;
        q = qsum > 0.0 ? q / qsum : float4(0.25);
        ow = float4(0);
        s = float3(0);
        for (uint j = 0; j < 4; ++j) {
            uint base = ((e - 1u) * 4u + j) * 4u;
            float2 o01 = unpackHalf2(gB.store[base + 0]), ob = unpackHalf2(gB.store[base + 1]);
            float2 s01 = unpackHalf2(gB.store[base + 2]), sb = unpackHalf2(gB.store[base + 3]);
            ow += q[j] * float4(o01, ob);
            s += q[j] * float3(s01, sb.x);
        }
    }
    accumulate(p, pix, ow, s, ov);
}
