// A group owns one pixel's list. Only its indices live in group memory:
// at most 4096 uints. Zero pads to a power of two and sorts last. No
// links change until one lane has checked termination at the class bound.
uint tailGather(uint head, uint limit) {
    uint cur = head;
    for (uint i = 0; i < limit; ++i) {
        if (cur == 0) return i;
        groupWords[i] = cur;
        cur = gRes.nodes[(cur - 1) * 8];
    }
    return cur == 0 ? limit : 0;
}

// A 513-link list in the 4096 class sorts 1024 entries, not 4096.
uint tailExtent(uint n) {
    uint width = 1;
    for (uint i = 0; i < 12 && width < n; ++i) width *= 2;
    return width;
}

// After gathering, words next/centre/dx/dy are dead. Materialize depth
// exactly once per sample before comparing any pair (tier1.h, issue #2).
// The group must synchronize device memory before the first sort.
void tailDepths(uint node) {
    if (node == 0) return;
    uint b = (node - 1) * 8;
    float z = asfloat(gRes.nodes[b + 1]);
    float2 slope = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    for (uint s = 0; s < 4; ++s)
        gRes.nodes[b + s] = asuint(sampleDepthAt(z, slope, s));
}

Frag tailFrag(uint node, uint s) {
    uint b = (node - 1) * 8;
    Frag f;
    f.z = asfloat(gRes.nodes[b + s]);
    f.id = gRes.nodes[b + 4];
    f.rg = gRes.nodes[b + 5];
    f.ba = gRes.nodes[b + 6];
    return f;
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
    Frag prev;
    prev.z = 2.0;
    prev.id = prev.ba = prev.rg = 0;
    for (uint i = 0; i < limit; ++i) {
        uint n = groupWords[i];
        if (n == 0) break;
        if ((gRes.nodes[(n - 1) * 8 + 7] & (1u << s)) == 0) continue;
        Frag f = tailFrag(n, s);
        if (!sameKey(prev, f)) {
            under(acc, f);
            ++layers;
            prev = f;
        }
    }
    return layers;
}
