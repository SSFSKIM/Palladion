// Tier 1's fused resolve (variant abuf_px_cs; tier1_opaque.slang states the whole path): the lists and
// the opaque pass in, Y10 out.
#include "tier1_scene.slang"

// The fused resolve: the lists and the opaque pass in, Y10 out.
struct ResolveParams {
    Texture2DMS<float4> opaqueColor;   // rgb: radiance or display colour; a: 1 SceneReferred, 0 DisplayReferred
    Texture2DMS<uint> opaqueDraw;      // draw index + 1, 0 where nothing opaque is drawn
    Texture2DMS<float> opaqueDepth;
    StructuredBuffer<uint> heads;
    StructuredBuffer<uint> nodes;
    StructuredBuffer<uint> entities;   // per draw: its entity index (read for the entity output only)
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

struct Frag { float z; uint id; uint rg; uint ba; };

// "a is in front of b": nearer (reversed Z: greater), then the later draw (and sub-element), then,
// for coinciding fragments of one key, which count as one layer, the larger colour words, so the
// survivor does not depend on the order the fragments were inserted in (S3 abuffer_resolve.slang).
bool inFront(Frag a, Frag b) {
    if (a.z != b.z) return a.z > b.z;
    if (a.id != b.id) return a.id > b.id;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}
bool sameKey(Frag a, Frag b) { return a.z == b.z && a.id == b.id; }

struct Acc {
    float3 O;
    float W;
    float3 S;
    float T;
    uint front;  // the frontmost layer with alpha > 0: its draw, or kNoDraw
};

void under(inout Acc acc, Frag f) {
    float2 rg = unpackHalf2(f.rg), ba = unpackHalf2(f.ba);
    float3 c = float3(rg, ba.x);
    float alpha = ba.y;
    uint draw = f.id >> 16;
    if ((gScene.draws[draw].meta.x & kFlagDisplay) != 0) {
        acc.O += acc.T * c;
    } else {
        acc.S += acc.T * c;
        acc.W += acc.T * alpha;
    }
    if (acc.front == kNoDraw && alpha > 0.0) acc.front = draw;
    acc.T *= 1.0 - alpha;
}

// The longest list a pixel may hold: the resolve walks at most this many nodes and flags a longer list
// in counters[2], so the CPU refuses the frame (TIER1_LAYERS_EXCEEDED) instead of returning it cut.
static const int kMaxWalk = 4096;
static const int kReg = 8;         // lists up to this length sort in registers; longer ones by repeated selection

bool readNode(uint n, uint s, out Frag f, out uint next) {
    uint b = n * 8;
    next = gRes.nodes[b];
    float zc = asfloat(gRes.nodes[b + 1]);
    float2 dz = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    f.z = saturate(zc + dz.x * (kSamplePos4[s].x - 0.5) + dz.y * (kSamplePos4[s].y - 0.5));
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

// A 32-lane group is one subgroup holding 8 pixels x 4 samples (lane = 4 x pixel + sample): the 4
// lanes of a pixel walk its list together and combine their samples by shuffles (S3 F3). Needs
// 32-wide subgroups with lanes in invocation order (Tier1Pass checks Caps::subgroupSize).
[shader("compute")]
[numthreads(32, 1, 1)]
void csResolve(uint3 gid : SV_GroupID) {
    uint lane = WaveGetLaneIndex();
    uint s = lane & 3u, b = lane & ~3u;
    int2 p = int2(gid.x * 8 + (lane >> 2), gid.y + gScene.step.band.x);
    if (p.x >= int(gScene.step.size.x)) return;  // a pixel's four lanes leave together

    Acc acc;
    acc.O = float3(0); acc.W = 0; acc.S = float3(0); acc.T = 1.0; acc.front = kNoDraw;
    bool cut;
    uint layers = compositeList(gRes.heads[uint(p.y) * gScene.step.size.x + uint(p.x)], s, acc, cut);
    if (cut) gRes.counters[2].max(1u);
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    if (od != 0u) {
        float4 oc = loadMS(gRes.opaqueColor, p, int(s));
        if (oc.a > 0.5) { acc.S += acc.T * oc.rgb; acc.W += acc.T; }
        else acc.O += acc.T * oc.rgb;
        if (acc.front == kNoDraw) acc.front = od - 1u;
    } else {
        acc.O += acc.T * gScene.step.background.rgb;
    }
    uint4 w = uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, acc.W), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, 0.0));

    uint4 w0 = WaveReadLaneAt(w, b);
    bool differ = false;
    float4 sumOW = float4(0);
    float3 sumS = float3(0);
    for (uint j = 0; j < 4; ++j) {
        uint4 wj = WaveReadLaneAt(w, b + j);
        if (any(wj != w0)) differ = true;
        float2 a0 = unpackHalf2(wj.x), a1 = unpackHalf2(wj.y), a2 = unpackHalf2(wj.z), a3 = unpackHalf2(wj.w);
        sumOW += float4(a0, a1);
        sumS += float3(a2, a3.x);
    }
    uint front0 = WaveReadLaneAt(acc.front, b);

    uint edge = 0;
    if (differ) {
        uint idx = 0;
        if (s == 0) idx = gRes.counters[0].add(1);
        idx = WaveReadLaneAt(idx, b);
        if (idx < gScene.step.size.w) {
            uint e = (idx * 4 + s) * 4;
            gRes.store[e + 0] = w.x;
            gRes.store[e + 1] = w.y;
            gRes.store[e + 2] = w.z;
            gRes.store[e + 3] = w.w;
            edge = idx + 1;
        }
    }
    uint most = WaveActiveMax(layers);
    if (WaveIsFirstLane() && most > 0) gRes.counters[1].max(most);
    if (s == 0) {
        if (differ) {
            gRes.outOW[p] = roundHalf4(sumOW * 0.25);
            gRes.outS[p] = float4(roundHalf3(sumS * 0.25), 0.0);
        } else {
            gRes.outOW[p] = float4(unpackHalf2(w.x), unpackHalf2(w.y));
            gRes.outS[p] = float4(unpackHalf2(w.z), unpackHalf2(w.w).x, 0.0);
        }
        gRes.outEdge[p] = edge;
        gRes.outEntity[p] = front0 != kNoDraw ? gRes.entities[front0] : 0u;
        gRes.outDepth[p] = loadMS(gRes.opaqueDepth, p, 0);
    }
}

