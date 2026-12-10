// Tier 1's fused resolve (variant abuf_px_cs; tier1_opaque.slang states the whole path): the lists and
// the opaque pass in, Y10 out.
#include "tier1_list.slang"

// The fused resolve: the lists and the opaque pass in, Y10 out.
struct ResolveParams {
    Texture2DMS<float4> opaqueColor;   // rgb: radiance or display colour; a: 1 SceneReferred, 0 DisplayReferred
    Texture2DMS<uint> opaqueDraw;      // draw index + 1, 0 where nothing opaque is drawn
    Texture2DMS<float> opaqueDepth;
    StructuredBuffer<uint> heads;
    StructuredBuffer<uint> nodes;
    StructuredBuffer<uint> entities;   // the entity table, by entitySlot (read for the entity output only)
    RWStructuredBuffer<Atomic<uint>> counters;  // [0] unresolved pixels asked for, [1] most layers at a sample,
                                                // [2] non-zero when some pixel's list is longer than kMaxWalk
    RWStructuredBuffer<uint> store;    // per unresolved pixel, per sample: O.rg, O.b | W, S.rg, S.b (halves)
    RWTexture2D<float4> outOW;         // rgba16f: O3, W3
    RWTexture2D<float4> outS;          // rgba16f: S3, 0
    RWTexture2D<uint> outEdge;         // r32uint: 0 samples equal, else 1 + the pixel's index in the store
    RWTexture2D<uint> outEntity;       // r32uint: FD5 at sample 0, 0 for none
    RWTexture2D<float> outDepth;       // r32f: the opaque depth at sample 0 (reversed: 0 far)
};
ParameterBlock<ResolveParams> gRes;

// ---- the fused resolve ------------------------------------------------------------------------

static const int kReg = 8;         // lists up to this length sort in registers; longer ones by repeated selection

bool readNode(uint n, uint s, out Frag f, out uint next) {
    uint b = n * 8;
    next = gRes.nodes[b];
    float zc = asfloat(gRes.nodes[b + 1]);
    float2 dz = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    f.z = sampleDepthAt(zc, dz, s);
    f.id = gRes.nodes[b + 4];
    f.rg = gRes.nodes[b + 5];
    f.ba = gRes.nodes[b + 6];
    return ((gRes.nodes[b + 7] >> s) & 1u) != 0;
}

// Composites sample s of the list at `head` front to back into acc; returns the layers composited.
// Sorted in registers (every index constant after unrolling) up to kReg fragments, else by repeated
// selection of the frontmost fragment behind the last one, exact for any length up to kMaxWalk
// (S3 abuffer_sort.slang). `cut`: the list is longer than kMaxWalk (acc is then not the sample's).
uint compositeList(uint head, uint s, inout Acc acc, out bool cut) {
    uint layers = 0;
    cut = false;
    if (head == 0) return 0;
    Frag a[kReg];
    [ForceUnroll] for (int k = 0; k < kReg; ++k) { a[k].z = 0; a[k].id = 0; a[k].rg = 0; a[k].ba = 0; }
    int n = 0;
    bool overflow = false;
    uint cur = head;
    for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
        Frag f;
        uint next;
        bool mine = readNode(cur, s, f, next);
        cur = next;
        if (!mine) continue;
        if (n == kReg) { overflow = true; break; }
        int pos = 0;
        [ForceUnroll] for (int k = 0; k < kReg; ++k) if (k < n && inFront(a[k], f)) ++pos;
        [ForceUnroll] for (int j = kReg - 1; j > 0; --j) if (j > pos && j <= n) a[j] = a[j - 1];
        [ForceUnroll] for (int j = 0; j < kReg; ++j) if (j == pos) a[j] = f;
        ++n;
    }
    if (!overflow) {
        if (cur != 0) { cut = true; return 0; }
        [ForceUnroll] for (int k = 0; k < kReg; ++k) {
            if (k < n && (k == 0 || !sameKey(a[k], a[k - 1]))) { under(acc, a[k]); ++layers; }
        }
        return layers;
    }
    Frag last;
    last.z = 2.0; last.id = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (int layer = 0; layer < kMaxWalk; ++layer) {
        Frag best;
        best.z = 0; best.id = 0; best.rg = 0; best.ba = 0;
        bool found = false;
        cur = head;
        for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
            Frag f;
            uint next;
            bool mine = readNode(cur, s, f, next);
            cur = next;
            if (!mine) continue;
            if (!inFront(last, f) || (layer > 0 && sameKey(f, last))) continue;
            if (!found || inFront(f, best)) { best = f; found = true; }
        }
        if (cur != 0) { cut = true; return layers; }
        if (!found) break;
        under(acc, best);
        ++layers;
        last = best;
    }
    return layers;
}

// K6.d S3R (measurement only): S3's csAResolvePixel (abuffer_cs.slang, abuffer_sort.slang at 516e22b)
// verbatim, in production's bindings. Changes to bind: gARes/gCs -> gRes; the display flag read from
// meta.x (kFlagDisplay) instead of meta.y; the opaque colour from opaqueColor.rgb (S3's opaque target);
// the entity through production's entity table (entities[entitySlot(key)]) instead of draws[].meta.z;
// the store capacity from size.w instead of limits.y; production's readNode (the same arithmetic as
// S3's per-pixel branch). Output arithmetic is S3's, so Y10 differs from production's.
struct S3AOut { float4 scene; float4 display; uint frontKey; };
static const int kS3Local = 16;
void s3Under(inout S3AOut o, Frag f) {
    float4 c = float4(f16tof32(f.rg & 0xFFFFu), f16tof32(f.rg >> 16), f16tof32(f.ba & 0xFFFFu), f16tof32(f.ba >> 16));
    uint draw = f.id >> 16;
    if ((gScene.draws[draw].meta.x & kFlagDisplay) != 0) o.display += (1.0 - o.display.a) * c;
    else o.scene += (1.0 - o.scene.a) * c;
    if (o.frontKey == kNoDraw) o.frontKey = f.id;
}
S3AOut s3ResolveListCounted(int2 p, uint s, out uint layers) {
    S3AOut o;
    o.scene = float4(0);
    o.display = float4(0);
    o.frontKey = kNoDraw;
    layers = 0;
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint head = gRes.heads[cell];
    if (head == 0) return o;
    Frag local[kS3Local];
    int n = 0;
    bool overflow = false;
    uint cur = head;
    for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
        Frag f;
        uint next;
        bool mine = readNode(cur, s, f, next);
        cur = next;
        if (!mine) continue;
        if (n == kS3Local) { overflow = true; break; }
        int j = n;
        while (j > 0 && inFront(f, local[j - 1])) { local[j] = local[j - 1]; --j; }
        local[j] = f;
        ++n;
    }
    if (!overflow) {
        for (int k = 0; k < n; ++k) {
            if (k > 0 && sameKey(local[k], local[k - 1])) continue;
            s3Under(o, local[k]);
            ++layers;
        }
        return o;
    }
    Frag last;
    last.z = 2.0; last.id = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (int layer = 0; layer < kMaxWalk; ++layer) {
        Frag best;
        bool found = false;
        cur = head;
        for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
            Frag f;
            uint next;
            bool mine = readNode(cur, s, f, next);
            cur = next;
            if (!mine) continue;
            if (!inFront(last, f) || (layer > 0 && sameKey(f, last))) continue;
            if (!found || inFront(f, best)) { best = f; found = true; }
        }
        if (!found) break;
        s3Under(o, best);
        ++layers;
        last = best;
    }
    return o;
}
float s3RoundHalf1(float x) {
    float a = abs(x);
    float r = a < 6.103515625e-5 ? trunc(a * 16777216.0) * 5.9604644775390625e-8 : asfloat(asuint(min(a, 65504.0)) & 0xFFFFE000u);
    return asfloat(asuint(r) | (asuint(x) & 0x80000000u));
}
float4 s3RoundHalf(float4 v) { return float4(s3RoundHalf1(v.x), s3RoundHalf1(v.y), s3RoundHalf1(v.z), s3RoundHalf1(v.w)); }
uint s3PackHalf2(float a, float b) { return f32tof16(a) | (f32tof16(b) << 16); }
void s3WriteResolve(int2 p, uint lane, S3AOut a, uint layers) {
    const uint s = lane & 3u, b = lane & ~3u;
    float4 d = s3RoundHalf(a.display), sc = s3RoundHalf(a.scene);
    float3 op = loadMS(gRes.opaqueColor, p, int(s)).rgb;
    float3 L = sc.rgb + (1.0 - sc.a) * op;
    float4 d0 = WaveReadLaneAt(d, b);
    float3 L0 = WaveReadLaneAt(L, b);
    float4 sumO = float4(0);
    float3 sumS = float3(0);
    bool differ = false;
    for (uint j = 0; j < 4; ++j) {
        float4 dj = WaveReadLaneAt(d, b + j);
        float3 Lj = WaveReadLaneAt(L, b + j);
        sumO += float4(dj.rgb, 1.0 - dj.a);
        sumS += (1.0 - dj.a) * Lj;
        if (j > 0 && (any(dj != d0) || any(Lj != L0))) differ = true;
    }
    uint fk = WaveReadLaneAt(a.frontKey, b);
    uint edge = 0;
    if (differ) {
        uint idx = 0;
        if (s == 0) idx = gRes.counters[0].add(1);
        idx = WaveReadLaneAt(idx, b);
        if (idx < gScene.step.size.w) {
            uint e = idx * 16 + s * 4;
            gRes.store[e + 0] = s3PackHalf2(d.r, d.g);
            gRes.store[e + 1] = s3PackHalf2(d.b, d.a);
            gRes.store[e + 2] = s3PackHalf2(L.r, L.g);
            gRes.store[e + 3] = s3PackHalf2(L.b, 0.0);
            edge = idx + 1;
        }
    }
    uint maxLayers = WaveActiveMax(layers);
    if (WaveIsFirstLane() && maxLayers > 0) gRes.counters[1].max(maxLayers);
    if (s == 0) {
        gRes.outOW[p] = sumO * 0.25;
        gRes.outS[p] = float4(sumS * 0.25, 1.0);
        gRes.outEdge[p] = edge;
        gRes.outEntity[p] = fk != kNoDraw ? gRes.entities[entitySlot(fk)] : 0u;
        gRes.outDepth[p] = loadMS(gRes.opaqueDepth, p, 0);
    }
}
[shader("compute")]
[numthreads(32, 1, 1)]
void csResolve(uint3 gid : SV_GroupID) {
    uint lane = WaveGetLaneIndex();
    int2 p = int2(gid.x * 8 + (lane >> 2), gid.y + gScene.step.band.x);
    if (p.x >= int(gScene.step.size.x)) return;
    uint layers;
    S3AOut a = s3ResolveListCounted(p, lane & 3u, layers);
    s3WriteResolve(p, lane, a, layers);
}
