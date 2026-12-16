// Gather once into the group's permutation. After gathering the
// permutation holds depth-key offsets plus one (zero pads and sorts last).
uint tailGather(uint head, uint limit) {
    uint cur = head;
    for (uint i = 0; i < limit; ++i) {
        if (cur == 0) return i;
        groupWords[i] = cur;
        cur = nodeAt(cur)[0];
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
    uint* src = nodeAt(node);
    uint key = start + 5 * i;
    float z = asfloat(src[1]);
    float2 slope = float2(asfloat(src[2]), asfloat(src[3]));
    tailKeys[key] = node;
    for (uint s = 0; s < 4; ++s)
        tailKeys[key + 1 + s] = asuint(sampleDepthAt(z, slope, s));
    groupWords[i] = key + 1;
}

Frag tailFrag(uint n, uint s) {
    uint* src = nodeAt(tailKeys[n - 1]);
    Frag f;
    f.z = asfloat(tailKeys[n + s]);
    f.id = src[4];
    f.rg = src[5];
    f.ba = src[6];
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
uint tailFold(uint s, uint limit, TAIL_ACC acc, int2 pixel) {
    uint layers = 0;
    Frag prev;
    prev.z = 2.0;
    prev.id = prev.ba = prev.rg = 0;
    for (uint i = 0; i < limit; ++i) {
        uint n = groupWords[i];
        if (n == 0) break;
        uint node = tailKeys[n - 1];
        if ((nodeAt(node)[7] & (1u << s)) == 0) continue;
        Frag f = tailFrag(n, s);
#ifdef VIEW_PAIRED
        if (!visibleAt(node, pixel, s, f.z, f.id)) continue;
#endif
        if (!sameKey(prev, f)) {
            under(acc, f);
            ++layers;
            prev = f;
        }
    }
    return layers;
}
