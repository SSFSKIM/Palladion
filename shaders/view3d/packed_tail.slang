#define VIEW_RESOLVE
#include "tier1_list.slang"

// Four disjoint permutations, one per coverage bit. Link order, the
// full tie key and the current view's opaque test all survive compaction.
groupshared uint links[32];
groupshared uint groupWords[32]; // packed exclusive prefixes, then finishSample
groupshared uint ids[32], rgWords[32], baWords[32];
groupshared uint depths[128], order[128];
groupshared uint rawCount, totals, widest;
#include "resolve_store.slang"

uint byteAt(uint word, uint s) { return (word >> (8 * s)) & 255u; }

uint extentOf(uint n) {
    uint e = 1;
    while (e < n) e *= 2;
    return e;
}

void gather(uint head) {
    uint cur = head, n = 0, prefix = 0;
    while (cur != 0 && n < 32) {
        uint* src = nodeAt(cur);
        links[n] = cur;
        groupWords[n] = prefix;
        // Spread mask bits 0,1,2,3 to bits 0,8,16,24. Each count
        // is at most 32, so addition cannot carry across samples.
        prefix += ((src[7] & 15u) * 0x00204081u) & 0x01010101u;
        cur = src[0];
        ++n;
    }
    rawCount = cur == 0 ? n : 0;
    if (rawCount == 0) gRes.report->truncated.max(1u);
    totals = prefix;
    uint largest = 0;
    for (uint s = 0; s < 4; ++s) largest = max(largest, byteAt(prefix, s));
    widest = extentOf(largest);
}

// Diagnostic only: on the 320x180 comparison each ticket accounts for
// at most 960 network pairs. Counts include padding and non-sort syncs.
uint rounds(uint e) {
    uint levels = 0;
    while (e > 1) { ++levels; e /= 2; }
    return levels * (levels + 1) / 2;
}

void measure() {
    uint visits = 0, pairs = 0;
    for (uint s = 0; s < 4; ++s) {
        uint n = byteAt(totals, s);
        uint e = extentOf(n);
        visits += n;
        pairs += e / 2 * rounds(e);
    }
    uint old = extentOf(rawCount);
    Atomic<uint>* stats = (Atomic<uint>*)gRes.report + 22;
    stats[0].add(1u);
    stats[1].add(4 * rawCount);
    stats[2].add(visits);
    stats[3].add(2 * old * rounds(old));
    stats[4].add(pairs);
    stats[5].add(8 + 4 * rounds(old));
    stats[6].add(3 + rounds(widest));
    stats[7].add(visits == 4 * rawCount ? 1u : 0u);
}

void scatter(uint lane) {
    // Pads and ranked writes never alias, even across waves.
    for (uint s = 0; s < 4; ++s)
        if (lane >= byteAt(totals, s)) order[s * 32 + lane] = 0;
    if (lane >= rawCount) return;
    uint* src = nodeAt(links[lane]);
    uint prefix = groupWords[lane];
    float z = asfloat(src[1]);
    float2 slope = float2(asfloat(src[2]), asfloat(src[3]));
    ids[lane] = src[4];
    rgWords[lane] = src[5];
    baWords[lane] = src[6];
    for (uint s = 0; s < 4; ++s) {
        if ((src[7] & (1u << s)) == 0) continue;
        depths[s * 32 + lane] = asuint(sampleDepthAt(z, slope, s));
        order[s * 32 + byteAt(prefix, s)] = lane + 1;
    }
}

Frag fragmentAt(uint base, uint index) {
    Frag f;
    f.z = asfloat(depths[base + index]);
    f.id = ids[index];
    f.rg = rgWords[index];
    f.ba = baWords[index];
    return f;
}

void comparePair(uint base, uint pair, uint span, uint step) {
    uint i = 2 * pair - (pair & (step - 1));
    uint j = i + step;
    if ((i & span) != 0) { uint t = i; i = j; j = t; }
    uint a = order[base + i], b = order[base + j];
    if (b == 0) return;
    if (a != 0) {
        if (!inFront(fragmentAt(base, b - 1), fragmentAt(base, a - 1))) return;
    }
    order[base + i] = b;
    order[base + j] = a;
}

uint composite(int2 p, uint s, uint n) {
    Acc acc = emptyAcc();
    uint layers = 0;
    Frag prev;
    prev.z = 2.0;
    prev.id = prev.ba = prev.rg = 0;
    for (uint i = 0; i < n; ++i) {
        uint index = order[s * 32 + i] - 1;
        Frag f = fragmentAt(s * 32, index);
        if (!visibleAt(links[index], p, s, f.z, f.id)) continue;
        if (sameKey(prev, f)) continue;
        under(acc, f);
        prev = f;
        ++layers;
    }
    return finishSample(0, p, s, acc, layers);
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csTail(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (gid.x >= gRes.firstRow || gid.y != 0 || gid.z != 0) return;
    uint ticket = gRes.width + 2 * gid.x;
    uint pixel = gRes.heads[ticket];
    uint width = gScene.step[0].size.x;
    int2 p = int2(pixel % width, pixel / width);
    if (lane == 0) gather(gRes.heads[ticket + 1]);
    GroupMemoryBarrierWithGroupSync();
    if (rawCount == 0) return;
    scatter(lane);
    if (lane == 0) measure();
    GroupMemoryBarrierWithGroupSync();

    // All lanes synchronize on the widest network. A sample stops
    // issuing pairs at its own extent, including empty and singleton.
    uint s = lane / 8, owner = lane % 8;
    uint n = byteAt(totals, s), e = extentOf(n);
    for (uint span = 2; span <= widest; span *= 2) {
        for (uint step = span / 2; step != 0; step /= 2) {
            if (span <= e)
                for (uint pair = owner; pair < e / 2; pair += 8)
                    comparePair(s * 32, pair, span, step);
            GroupMemoryBarrierWithGroupSync();
        }
    }
    uint front = kNoDraw;
    if (owner == 0) front = composite(p, s, n);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) finishPixel(0, p, front);
}
