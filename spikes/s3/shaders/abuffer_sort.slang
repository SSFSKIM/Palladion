// s3-samples: 4 (the follow-up variants assume four samples: 4-bit masks, 4 lanes per pixel; not built for other counts)
// Follow-up round (gen-transp): list resolves whose sort stays in registers.
//
// The first-round resolve (abuffer_resolve.slang) insertion-sorts into `Frag local[16]` with a dynamic index; GPUs keep
// a dynamically indexed array in per-thread local memory (on the L4 the sort is ~0.26 ms of the 1.40 ms resolve on W-3d;
// the rest is the list walk). Here every array index is a compile-time constant after unrolling, so the
// array is registers: the insertion position is counted against all kReg slots and the shift and the store are
// predicated selects. Lists longer than kReg fall back to the first round's repeated selection (exact for any length).
// Order and the same-key collapse are abuffer_resolve.slang's (inFront, sameKey), so the composite is the same, step for step.
#pragma once
#include "abuffer_resolve.slang"

// Rounds to binary16 and back as an RGBA16F render-target store does, so the fused and compute resolves composite the
// values the two-pass path reads back from its accumulation targets. Those stores round toward zero on both measured GPUs
// (L4 and M1 Max: with this rounding "fr" and "cs" are bit-identical to the two-pass path on W-3d frame 60; with round to
// nearest even about 20K pixels change which samples are kept unresolved and the image moves by one 8-bit code here and
// there). f32tof16/f16tof32 is not used: on the L4 the driver did not round through that round trip (OpFConvert to half and back),
// samples kept float32 differences below half precision, which nearly doubled the unresolved-pixel store (174,714 against 92,386). Float-only ops, all exact:
// truncating the low 13 mantissa bits for normal halves, multiples of 2^-24 below them, clamped at the largest half.
float roundHalf1(float x) {
    float a = abs(x);
    float r = a < 6.103515625e-5 ? trunc(a * 16777216.0) * 5.9604644775390625e-8 : asfloat(asuint(min(a, 65504.0)) & 0xFFFFE000u);
    return asfloat(asuint(r) | (asuint(x) & 0x80000000u));
}
float4 roundHalf(float4 v) { return float4(roundHalf1(v.x), roundHalf1(v.y), roundHalf1(v.z), roundHalf1(v.w)); }

static const int kReg = 8;

// resolveList (abuffer_resolve.slang) that also counts the layers it composites.
AOut resolveListCounted(int2 p, uint s, bool perPixel, out uint layers) {
    AOut o;
    o.scene = float4(0);
    o.display = float4(0);
    o.frontKey = uint2(0xFFFFu, 0);
    layers = 0;
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint head = perPixel ? gARes.heads[cell] : gARes.heads[cell * 4 + s];
    if (head == 0) return o;
    Frag local[kLocal];
    int n = 0;
    bool overflow = false;
    uint cur = head;
    for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
        Frag f;
        uint next;
        bool mine = readNode(cur, s, perPixel, f, next);
        cur = next;
        if (!mine) continue;
        if (n == kLocal) { overflow = true; break; }
        int j = n;
        while (j > 0 && inFront(f, local[j - 1])) { local[j] = local[j - 1]; --j; }
        local[j] = f;
        ++n;
    }
    if (!overflow) {
        for (int k = 0; k < n; ++k) {
            if (k > 0 && sameKey(local[k], local[k - 1])) continue;
            under(o, local[k]);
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
            bool mine = readNode(cur, s, perPixel, f, next);
            cur = next;
            if (!mine) continue;
            if (!inFront(last, f) || (layer > 0 && sameKey(f, last))) continue;
            if (!found || inFront(f, best)) { best = f; found = true; }
        }
        if (!found) break;
        under(o, best);
        ++layers;
        last = best;
    }
    return o;
}

// layout: 0 = lists (per-pixel or per-sample), 1 = register sort over lists, 2 = per-pixel slots + overflow


// Composites sample s of the list at `head` front to back into o; returns the number of layers composited.
uint compositeSorted(uint head, uint s, bool perPixel, inout AOut o) {
    uint layers = 0;
    if (head == 0) return 0;
    Frag a[kReg];
    [ForceUnroll] for (int k = 0; k < kReg; ++k) { a[k].z = 0; a[k].id = 0; a[k].rg = 0; a[k].ba = 0; }
    int n = 0;
    bool overflow = false;
    uint cur = head;
    for (int guard = 0; guard < kMaxWalk && cur != 0; ++guard) {
        Frag f;
        uint next;
        bool mine = readNode(cur, s, perPixel, f, next);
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
        [ForceUnroll] for (int k = 0; k < kReg; ++k) {
            if (k < n && (k == 0 || !sameKey(a[k], a[k - 1]))) { under(o, a[k]); ++layers; }
        }
        return layers;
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
            bool mine = readNode(cur, s, perPixel, f, next);
            cur = next;
            if (!mine) continue;
            if (!inFront(last, f) || (layer > 0 && sameKey(f, last))) continue;
            if (!found || inFront(f, best)) { best = f; found = true; }
        }
        if (!found) break;
        under(o, best);
        ++layers;
        last = best;
    }
    return layers;
}

AOut resolveListRS(int2 p, uint s, bool perPixel, out uint layers) {
    AOut o;
    o.scene = float4(0);
    o.display = float4(0);
    o.frontKey = uint2(0xFFFFu, 0);
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    layers = compositeSorted(perPixel ? gARes.heads[cell] : gARes.heads[cell * 4 + s], s, perPixel, o);
    return o;
}

[shader("fragment")]
AOut fsAResolveSampleRS(FSQOut i, uint s : SV_SampleIndex) { uint n; return resolveListRS(int2(i.pos.xy), s, false, n); }

[shader("fragment")]
AOut fsAResolvePixelRS(FSQOut i, uint s : SV_SampleIndex) { uint n; return resolveListRS(int2(i.pos.xy), s, true, n); }
