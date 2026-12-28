//! targets spirv
#define VIEW_LAYERS
#define VIEW_IMAGES
#define VIEW_IDS
#define VIEW_PLACES
#define VIEW_LIT
#define VIEW_RESOLVE
#define VIEW_OPAQUE_ONLY
#define VIEW_MATERIALS
#define VIEW_AROUND
#define VIEW_AIR
// Tier 1's fused resolve (variant abuf_px_cs; tier1_opaque.slang states the whole path): the lists and
// the opaque pass in, Y10 out.
#include "tier1_list.slang"

// The fused resolve: the lists and the opaque pass in, Y10 out.


// ---- the fused resolve ------------------------------------------------------------------------

static const int kReg = 8;  // one page of fragments, indexed statically after unrolling

bool readNode(uint n, uint s, out Frag f, out uint next) {
    uint b = (n - 1u) * 8u;
    next = gRes.nodes[b];
    float zc = asfloat(gRes.nodes[b + 1]);
    float2 dz = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    f.z = sampleDepthAt(zc, dz, s);
    f.id = gRes.nodes[b + 4];
    f.rg = gRes.nodes[b + 5];
    f.ba = gRes.nodes[b + 6];
    return ((gRes.nodes[b + 7] >> s) & 1u) != 0;
}

// Select the nearest remaining page in one walk. Most samples need just that walk. Unlike
// the Metal tile lists these links belong to all four samples; sorting cannot relink them.
// A page boundary can bisect a group of coincident fragments. Its largest colour words have
// already won, so skip the entire depth/key on the next walk, not just the exact last fragment.
uint compositeList(uint head, uint s, inout Acc acc, out bool cut) {
    cut = false;
    if (head == 0) return 0;
    uint layers = 0;
    Frag last;
    last.z = 2.0; last.id = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (int page = 0; page < 1; ++page) {
        Frag a[kReg];
        [ForceUnroll] for (int k = 0; k < kReg; ++k) a[k] = last;
        int n = 0;
        uint cur = head;
        for (int guard = 0; guard < kReg && cur != 0; ++guard) {
            Frag f;
            uint next;
            bool mine = readNode(cur, s, f, next);
            cur = next;
            if (!mine || (page > 0 && (!inFront(last, f) || sameKey(f, last)))) continue;
            int pos = 0;
            [ForceUnroll] for (int k = 0; k < kReg; ++k) if (k < n && inFront(a[k], f)) ++pos;
            [ForceUnroll] for (int j = kReg - 1; j > 0; --j) if (j > pos && j <= n) a[j] = a[j - 1];
            [ForceUnroll] for (int j = 0; j < kReg; ++j) if (j == pos) a[j] = f;
            ++n;  // count all candidates, even those that sorted beyond this page
        }
        if (cur != 0) { cut = true; return 0; }
        [ForceUnroll] for (int k = 0; k < kReg; ++k) {
            if (k < n && (k == 0 || !sameKey(a[k], a[k - 1]))) { under(acc, a[k]); ++layers; }
        }
        if (n <= kReg) break;
        last = a[kReg - 1];
    }
    return layers;
}

#include "pixels.slang"
