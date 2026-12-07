// s3-samples: 4 (the follow-up variants assume four samples: 4-bit masks, 4 lanes per pixel; not built for other counts)
// Follow-up round (gen-transp): resolve of the per-pixel slot A-buffer (abuffer_slots.slang): the first K nodes of a
// pixel from its slots (independent loads), the rest from its overflow list; per sample, sorted and composited exactly as
// in abuffer_resolve.slang.
#pragma once
#include "abuffer_resolve.slang"
#include "slots_common.slang"

// Visits the nodes of pixel pix: the slots first (independent loads), then the overflow list.
AOut resolveSlots(int2 p, uint s, out uint layers) {
    AOut o;
    o.scene = float4(0);
    o.display = float4(0);
    o.frontKey = uint2(0xFFFFu, 0);
    layers = 0;
    uint pix = pixelOf(p);
    uint count = gARes.heads[pix * 2];
    if (count == 0) return o;
    uint ovf = gARes.heads[pix * 2 + 1];
    uint inSlots = min(count, slotK());
    Frag local[kLocal];
    int n = 0;
    bool overflow = false;
    uint cur = ovf;
    for (int k = 0; k < kMaxWalk; ++k) {
        uint node;
        if (uint(k) < inSlots) node = slotNode(pix, uint(k));
        else { if (cur == 0) break; node = cur; }
        Frag f;
        uint next;
        bool mine = readNode(node, s, true, f, next);
        if (uint(k) >= inSlots) cur = next;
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
    // More than kLocal fragments at this sample: repeated selection, exact for any length.
    Frag last;
    last.z = 2.0; last.id = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (int layer = 0; layer < kMaxWalk; ++layer) {
        Frag best;
        bool found = false;
        cur = ovf;
        for (int k = 0; k < kMaxWalk; ++k) {
            uint node;
            if (uint(k) < inSlots) node = slotNode(pix, uint(k));
            else { if (cur == 0) break; node = cur; }
            Frag f;
            uint next;
            bool mine = readNode(node, s, true, f, next);
            if (uint(k) >= inSlots) cur = next;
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

[shader("fragment")]
AOut fsAResolveSlots(FSQOut i, uint s : SV_SampleIndex) { uint n; return resolveSlots(int2(i.pos.xy), s, n); }
