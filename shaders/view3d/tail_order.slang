// Serial sorts reuse one permutation. Parallel sorts interleave the four
// permutations so adjacent lanes see adjacent samples of the same pair.
uint tailIndex(uint i, uint s) {
#ifdef TAIL_PARALLEL32
    return i * 4 + s;
#else
    return i;
#endif
}

// Gather into sample zero's permutation. The same lane that reads its
// pointer initializes all four entries, including padding, before sorting.
uint tailGather(uint head, uint limit) {
    uint cur = head;
    for (uint i = 0; i < limit; ++i) {
        if (cur == 0) return i;
        groupWords[tailIndex(i, 0)] = cur;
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

// Keep the node pool read-only so N3 can recycle it across views.
// Materialize depth once per sample, before comparing pairs (issue #2).
#ifdef TAIL_PARALLEL32
// Depths are interleaved like the permutations. Payload planes are
// shared by the four samples. No node-pool reads during compare or fold.
void tailPrepare32(uint i, uint count) {
    if (i < count) {
        uint b = (groupWords[4 * i] - 1) * 8;
        float z = asfloat(gRes.nodes[b + 1]);
        float2 slope = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
        for (uint s = 0; s < 4; ++s)
            tailKeys[4 * i + s] = asuint(sampleDepthAt(z, slope, s));
        for (uint k = 0; k < 4; ++k)
            tailKeys[128 + 32 * k + i] = gRes.nodes[b + 4 + k];
    }
    for (uint s = 0; s < 4; ++s) groupWords[4 * i + s] = i < count ? i + 1 : 0;
}

Frag tailFrag(uint n, uint s) {
    uint i = n - 1;
    Frag f;
    f.z = asfloat(tailKeys[4 * i + s]);
    f.id = tailKeys[128 + i];
    f.rg = tailKeys[160 + i];
    f.ba = tailKeys[192 + i];
    return f;
}

uint tailMask(uint n) { return tailKeys[224 + n - 1]; }
#else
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

// One compare-exchange in a bitonic network. Insert a zero bit at
// 'step' in the pair number: no two lanes touch the same index.
void tailCompare(uint pair, uint span, uint step, uint s) {
    uint i = 2 * pair - (pair & (step - 1));
    uint j = i + step;
    if ((i & span) != 0) { uint t = i; i = j; j = t; }
    i = tailIndex(i, s);
    j = tailIndex(j, s);
    uint a = groupWords[i], b = groupWords[j];
    if (b == 0) return;
    if (a != 0) {
        if (!inFront(tailFrag(b, s), tailFrag(a, s))) return;
    }
    groupWords[i] = b;
    groupWords[j] = a;
}

#ifdef TAIL_PARALLEL32
void tailStage32(uint lane, uint extent, uint span, uint step) {
    for (uint t = lane; t < extent * 2; t += 32)
        tailCompare(t / 4, span, step, t % 4);
}
#endif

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
        uint n = groupWords[tailIndex(i, s)];
        if (n == 0) break;
        if ((tailMask(n) & (1u << s)) == 0) continue;
        Frag f = tailFrag(n, s);
        if (!sameKey(prev, f)) {
            under(acc, f);
            ++layers;
            prev = f;
        }
    }
    return layers;
}
