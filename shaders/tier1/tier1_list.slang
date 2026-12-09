// What every transparency variant of Tier 1 computes about a sample (tier1_opaque.slang states the
// path): the order of fragments, compositing one under the others, ending the stack with the opaque
// surface or the background, and the per-pixel combination of the four samples into Y10. Both
// variants include it (abuf_px_cs in tier1_resolve.slang; tile through tier1_tile.slang's exported
// wrappers), so the arithmetic of Y10 has one source.
#pragma once
#include "tier1_scene.slang"

// A translucent fragment at one sample: depth (reversed: greater is nearer), key = draw << 16 |
// sub-element, premultiplied colour as four halves (rg, ba).
struct Frag { float z; uint id; uint rg; uint ba; };

// "a is in front of b": nearer, then the later draw (and sub-element), then, for coinciding fragments
// of one key, which count as one layer, the larger colour words, so the survivor does not depend on
// the order the fragments were inserted in (S3 abuffer_resolve.slang). A total order on distinct
// fragments: every variant composites the same sequence whatever order its storage holds them in.
bool inFront(Frag a, Frag b) {
    if (a.z != b.z) return a.z > b.z;
    if (a.id != b.id) return a.id > b.id;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}
bool sameKey(Frag a, Frag b) { return a.z == b.z && a.id == b.id; }

// The depth of a fragment at standard 4x sample s, from its depth at the pixel centre and its slopes
// (msaa.slang's sampleDepth4 re-based): the one formula the build, the list resolve and the tile
// pass evaluate.
// [ForceInline] on what a tile fragment computes: Slang inlines it, so no call of it is left for the
// Metal compiler to keep, and the tile variant shades at pixel rate (tier1_tile.slang, "Inlining").
[ForceInline]
float sampleDepthAt(float centre, float2 slope, uint s) {
    return saturate(centre + slope.x * (kSamplePos4[s].x - 0.5) + slope.y * (kSamplePos4[s].y - 0.5));
}

// One sample's stack, front to back with one transmittance T (root I4): a DisplayReferred layer adds
// T x its colour to O; a SceneReferred layer adds T x its radiance to S and T x its alpha to W.
struct Acc {
    float3 O;
    float W;
    float3 S;
    float T;
    uint front;  // the frontmost layer with alpha > 0: its key (draw << 16 | sub-element), or kNoDraw
};

Acc emptyAcc() {
    Acc a;
    a.O = float3(0); a.W = 0; a.S = float3(0); a.T = 1.0; a.front = kNoDraw;
    return a;
}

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
    if (acc.front == kNoDraw && alpha > 0.0) acc.front = f.id;
    acc.T *= 1.0 - alpha;
}

// Ends the stack: the opaque surface (`opaqueDraw` = its draw + 1, 0 for none; `opaque` its colour as
// the opaque pass keeps it, half-representable; `opaqueScene` whether it is SceneReferred) with alpha
// 1, else the background, display-referred. Returns the sample's four words as Y10 keeps them:
// (O.r | O.g << 16), (O.b | W << 16), (S.r | S.g << 16), (S.b), halves rounded to nearest even.
uint4 endStack(inout Acc acc, uint opaqueDraw, float3 opaque, bool opaqueScene, float3 background) {
    if (opaqueDraw != 0u) {
        if (opaqueScene) { acc.S += acc.T * opaque; acc.W += acc.T; }
        else acc.O += acc.T * opaque;
        if (acc.front == kNoDraw) acc.front = (opaqueDraw - 1u) << 16;
    } else {
        acc.O += acc.T * background;
    }
    return uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, acc.W), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, 0.0));
}

// The pixel's resolved values from its four samples' words, in sample order: equal samples are kept as
// they are, differing ones averaged and rounded once. `differ` says which.
void combineSamples(uint4 w0, uint4 w1, uint4 w2, uint4 w3, out float4 ow, out float3 s, out bool differ) {
    uint4 w[4] = { w0, w1, w2, w3 };
    differ = false;
    float4 sumOW = float4(0);
    float3 sumS = float3(0);
    for (uint j = 0; j < 4; ++j) {
        if (any(w[j] != w0)) differ = true;
        float2 a0 = unpackHalf2(w[j].x), a1 = unpackHalf2(w[j].y), a2 = unpackHalf2(w[j].z), a3 = unpackHalf2(w[j].w);
        sumOW += float4(a0, a1);
        sumS += float3(a2, a3.x);
    }
    if (differ) {
        ow = roundHalf4(sumOW * 0.25);
        s = roundHalf3(sumS * 0.25);
    } else {
        ow = float4(unpackHalf2(w0.x), unpackHalf2(w0.y));
        s = float3(unpackHalf2(w0.z), unpackHalf2(w0.w).x);
    }
}

// The longest list a sample may hold: a resolve walks at most this many fragments and flags a longer
// list, so the CPU refuses the frame (TIER1_LAYERS_EXCEEDED) instead of returning it cut.
static const int kMaxWalk = 4096;
