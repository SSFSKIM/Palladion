// The order of a pixel's fragments in tail_fours.slang: a permutation of kLinks places from `start` on. tail_test.cpp
// compiles this text as C++ too.
Frag fragmentAt(uint at, uint s) {
    Frag f;
    f.z = asfloat(groupDepth[4 * at + s]);
    f.id = groupId[at];
    f.rg = groupRg[at];
    f.ba = groupBa[at];
    return f;
}

#ifdef VIEW_PLACES
void takeFragment(uint start, uint i, uint count) {
    const uint at = start + i;
    groupOrder[at] = i < count ? i + 1 : 0;
    if (i >= count) return;
    const Seen f = seenAt(groupNode[at]);
    for (uint s = 0; s < 4; ++s) groupDepth[4 * at + s] = asuint(sampleDepthAt(f.z, f.slope, s));
    groupId[at] = f.id, groupRg[at] = f.rg, groupBa[at] = f.ba, groupNode[at] = f.mask;
}
#else
// Fragment i of the pixel from its node, whose place in the group then holds the coverage; or none, past the end.
void takeFragment(uint start, uint i, uint count) {
    const uint at = start + i;
    groupOrder[at] = i < count ? i + 1 : 0;
    if (i >= count) return;
    const uint b = 8 * (groupNode[at] - 1);
    const float z = asfloat(gRes.nodes[b + 1]);
    const float2 slope = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    for (uint s = 0; s < 4; ++s) groupDepth[4 * at + s] = asuint(sampleDepthAt(z, slope, s));
    groupId[at] = gRes.nodes[b + 4];
    groupRg[at] = gRes.nodes[b + 5];
    groupBa[at] = gRes.nodes[b + 6];
    groupNode[at] = gRes.nodes[b + 7];
}
#endif

// One compare-exchange of a bitonic network, for sample s. Insert a zero bit at `step` in the pair's number: no two
// threads touch the same place.
void exchange(uint start, uint pair, uint span, uint step, uint s) {
    uint i = 2 * pair - (pair & (step - 1)), j = i + step;
    if ((i & span) != 0) { const uint t = i; i = j; j = t; }
    const uint a = groupOrder[start + i], b = groupOrder[start + j];
    if (b == 0 || (a != 0 && !inFront(fragmentAt(start + b - 1, s), fragmentAt(start + a - 1, s)))) return;
    groupOrder[start + i] = b;
    groupOrder[start + j] = a;
}

// The samples for which the fragment at place i + 1 of the order belongs in front of the one at i.
uint misplaced(uint start, uint i) {
    const uint a = start + groupOrder[start + i] - 1, b = start + groupOrder[start + i + 1] - 1;
    uint wrong = 0;
    for (uint s = 1; s < 4; ++s) if (inFront(fragmentAt(b, s), fragmentAt(a, s))) wrong |= 1u << s;
    return wrong;
}

// Coincident fragments of one key count once: the first of them, whose colour words are the largest.
#ifndef TAIL_ACC
#define TAIL_ACC inout Acc
#endif
uint foldOrder(uint start, uint count, uint s, TAIL_ACC acc) {
    uint layers = 0;
    Held held;
    held.count = 0u;
    Frag last;
    last.z = 2.0; last.id = last.rg = last.ba = 0;
    for (uint i = 0; i <= count; ++i) {
        const bool over = i == count;
        const uint at = over ? start : start + groupOrder[start + i] - 1;
        if (!over && (groupNode[at] & (1u << s)) == 0) continue;
        const Frag f = fragmentAt(at, s);
        if (!over && sameKey(last, f)) continue;
        const uint out = over ? held.count : leaves(held, f);
        for (uint j = 0; j < out; ++j) layerOn(acc, held.all[j]);
        if (over) break;
        hold(held, out, f, touchingAt(asfloat(groupDepth[4 * at]), asfloat(groupDepth[4 * at + 1]), asfloat(groupDepth[4 * at + 2]), asfloat(groupDepth[4 * at + 3])));
        ++layers;
        last = f;
    }
    return layers;
}
