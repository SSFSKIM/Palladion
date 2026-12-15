// Gather once into the group's permutation. After gathering the
// permutation holds depth-key offsets plus one (zero pads and sorts last).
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

// After sorting sample zero, its first count entries are all real.
// A raw list ordered at another sample stays ordered when that sample's
// uncovered entries are removed. Depth ties need the full packed order:
// the winning colour of a coincident layer may depend on coverage.
uint tailInversions(uint count, uint lane) {
    uint mask = 0;
    for (uint i = lane + 1; i < count; i += 32) {
        uint a = groupWords[i - 1], b = groupWords[i];
        for (uint s = 1; s < 4; ++s) {
            float front = asfloat(tailKeys[a + s]), back = asfloat(tailKeys[b + s]);
            if (front > back) continue;
            if (front == back && !inFront(tailFrag(b, s), tailFrag(a, s))) continue;
            mask |= 1u << s;
        }
    }
    return mask;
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
        if ((gRes.nodes[(tailKeys[n - 1] - 1) * 8 + 7] & (1u << s)) == 0) continue;
        Frag f = tailFrag(n, s);
        if (!sameKey(prev, f)) {
            under(acc, f);
            ++layers;
            prev = f;
        }
    }
    return layers;
}
