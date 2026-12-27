#ifdef VIEW_PLACES
#include "seen.slang"
// The places' words and then the list's, for the one permutation that the four sorts reuse.
uint tailGather(uint head, uint limit, int2 p) {
    if (head == 0) return 0;
    for (uint k = 0; k < kNear; ++k) groupWords[k] = seenNear(p, k);
    uint cur = head;
    for (uint i = kNear; i < limit; ++i) {
        if (cur == 0) return i;
        groupWords[i] = seenFar(cur);
        cur = seenNext(cur);
    }
    return cur == 0 ? limit : 0;
}
// A fragment once: its samples, its depth at each, its id and its colour.
void tailDepths(uint i, uint start) {
    const Seen f = seenAt(groupWords[i]);
    const uint key = start + TAIL_KEY * i;
#if TAIL_KEY == 7
    const uint at = key;
    groupWords[i] = (key + 1) | f.mask << 28;
#else
    const uint at = key + 1;
    tailKeys[key] = f.mask;
    groupWords[i] = key + 1;
#endif
    for (uint s = 0; s < 4; ++s) tailKeys[at + s] = asuint(sampleDepthAt(f.z, f.slope, s));
    tailKeys[at + 4] = f.id, tailKeys[at + 5] = f.rg, tailKeys[at + 6] = f.ba;
}
Frag tailFrag(uint n, uint s) {
#if TAIL_KEY == 7
    n = (n & 0xfffffff) - 1;
#endif
    Frag f;
    f.z = asfloat(tailKeys[n + s]), f.id = tailKeys[n + 4], f.rg = tailKeys[n + 5], f.ba = tailKeys[n + 6];
    return f;
}
#if TAIL_KEY == 7
uint tailMask(uint n) { return n >> 28; }
#else
uint tailMask(uint n) { return tailKeys[n - 1]; }
#endif
#else
// Gather into the one permutation that the four sorts reuse.
uint tailGather(uint head, uint limit) {
    uint cur = head;
    for (uint i = 0; i < limit; ++i) {
        if (cur == 0) return i;
        groupWords[i] = cur;
        cur = gRes.nodes[(cur - 1) * 8];
    }
    return cur == 0 ? limit : 0;
}

// Keep the node pool read-only so N3 can recycle it across views.
// Materialize depth once per sample, before comparing pairs (issue #2).
void tailDepths(uint i, uint start) {
    uint node = groupWords[i];
    uint b = (node - 1) * 8;
    uint key = start + 5 * i;
    float z = asfloat(gRes.nodes[b + 1]);
    float2 slope = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    tailKeys[key] = node;
    for (uint s = 0; s < 4; ++s)
        tailKeys[key + 1 + s] = asuint(sampleDepthAt(z, slope, s));
    groupWords[i] = key + 1;
}

Frag tailFrag(uint n, uint s) {
    uint b = (tailKeys[n - 1] - 1) * 8;
    Frag f;
    f.z = asfloat(tailKeys[n + s]);
    f.id = gRes.nodes[b + 4];
    f.rg = gRes.nodes[b + 5];
    f.ba = gRes.nodes[b + 6];
    return f;
}

uint tailMask(uint n) { return gRes.nodes[(tailKeys[n - 1] - 1) * 8 + 7]; }

#endif

// A 513-link list in the 4096 class sorts 1024 entries, not 4096.
uint tailExtent(uint n) {
    uint width = 1;
    for (uint i = 0; i < 12 && width < n; ++i) width *= 2;
    return width;
}

// One compare-exchange in a bitonic network. Insert a zero bit at
// 'step' in the pair number: no two lanes touch the same index.
void tailCompare(uint pair, uint span, uint step, uint s) {
    uint i = 2 * pair - (pair & (step - 1));
    uint j = i + step;
    if ((i & span) != 0) { uint t = i; i = j; j = t; }
    uint a = groupWords[i], b = groupWords[j];
    if (b == 0) return;
    if (a != 0) {
        if (!inFront(tailFrag(b, s), tailFrag(a, s))) return;
    }
    groupWords[i] = b;
    groupWords[j] = a;
}


// Keep the full permutation for the next sample, even entries not
// covered here. Deduplicate against the last *covered* key only.
#ifndef TAIL_ACC
#define TAIL_ACC inout Acc
#endif
uint tailFold(uint s, uint limit, TAIL_ACC acc) {
    uint layers = 0;
    Held held;
    held.count = 0u;
    Frag prev;
    prev.z = 2.0;
    prev.id = prev.ba = prev.rg = 0;
    bool over = false;
    for (uint i = 0; !over; ++i) {
        const uint n = i < limit ? groupWords[i] : 0;
        over = n == 0;
        Frag f = prev;
        if (!over) {
            if ((tailMask(n) & (1u << s)) == 0) continue;
            f = tailFrag(n, s);
            if (sameKey(prev, f)) continue;
        }
        const uint out = over ? held.count : leaves(held, f);
        for (uint j = 0; j < out; ++j) layerOn(acc, held.all[j]);
        if (!over) {
            hold(held, out, f, touchingAt(asfloat(tailKeys[n]), asfloat(tailKeys[n + 1]), asfloat(tailKeys[n + 2]), asfloat(tailKeys[n + 3])));
            ++layers;
            prev = f;
        }
    }
    return layers;
}
