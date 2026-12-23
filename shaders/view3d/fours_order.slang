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

// Fragment i of the pixel from its node, whose place in the group then holds the coverage; or none, past the end. The
// depths of the samples that it lets nothing through at, 0 at the others.
float4 takeFragment(uint start, uint i, uint count) {
    const uint at = start + i;
    groupOrder[at] = i < count ? i + 1 : 0;
    if (i >= count) return float4(0.0);
    const uint b = 8 * (groupNode[at] - 1);
    const float z = asfloat(gRes.nodes[b + 1]);
    const float2 slope = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
    for (uint s = 0; s < 4; ++s) groupDepth[4 * at + s] = asuint(sampleDepthAt(z, slope, s));
    groupId[at] = gRes.nodes[b + 4];
    groupRg[at] = gRes.nodes[b + 5];
    groupBa[at] = gRes.nodes[b + 6];
    groupNode[at] = gRes.nodes[b + 7];
    float4 solid = float4(0.0);
    if (groupBa[at] >> 16 == 0x3C00u)  // an alpha of 1
        for (uint s = 0; s < 4; ++s) if ((groupNode[at] >> s & 1u) != 0) solid[s] = asfloat(groupDepth[4 * at + s]);
    return solid;
}
// Whether a sample may see the fragment: it is no farther there than the nearest that lets nothing through.
bool seenBefore(uint at, float4 solid) {
    for (uint s = 0; s < 4; ++s)
        if ((groupNode[at] >> s & 1u) != 0 && asfloat(groupDepth[4 * at + s]) >= solid[s]) return true;
    return false;
}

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

// Coincident fragments of one key count once: the first of them, whose colour words are the largest. kMisplaced where the
// order is not this sample's: of the fragments that it sees, one belongs in front of the one before it.
static const uint kMisplaced = 0xFFFFFFFFu;
#ifndef TAIL_ACC
#define TAIL_ACC inout Acc
#endif
uint foldOrder(uint start, uint count, uint s, TAIL_ACC acc) {
    uint layers = 0;
    Frag last;
    last.z = 2.0; last.id = last.rg = last.ba = 0;
    for (uint i = 0; i < count; ++i) {
        const uint at = start + groupOrder[start + i] - 1;
        if ((groupNode[at] & (1u << s)) == 0) continue;
        const Frag f = fragmentAt(at, s);
        if (inFront(f, last)) return kMisplaced;
        if (sameKey(last, f)) continue;
        under(acc, f);
        ++layers;
        last = f;
    }
    return layers;
}
