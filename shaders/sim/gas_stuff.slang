// The stuff: carried along the flow's way (gasCarry), and packed for a file (gasPack, palladion/ir/field_block.h).
#include "gas_scene.slang"

/// The way that the gas went at a cell: at the finest flow, what was added up; on a level above (P.c 1), its own speed times the
/// steps that went by, P.mix as a float.
float3 wentAt(uint slot, int3 c) {
    uint n = beside(slot, c);
    if (n == NONE) n = slot, c = clamp(c, 0, 7);
    const uint k = flowing(n, c);
    if (P.c == 0) return float3(G.flow[3 * k], G.flow[3 * k + 1], G.flow[3 * k + 2]);
    float* p = moments(P.flip) + 10 * k;
    return float3(p[1], p[2], p[3]) * asfloat(P.mix);
}
float3 wentTo(uint slot, float3 x) {
    const int3 c = int3(floor(x));
    const float3 f = x - floor(x);
    float3 v = 0;
    for (int i = 0; i < 8; i++) v += share(corner(i), f) * wentAt(slot, c + corner(i));
    return v;
}
float3 way(Brick b, uint slot, float3 x) { return b.level >= G.first ? wentTo(slot, x) : 2 * wentTo(b.up, (float3((place(b) & 1) * 8) + x + .5) * .5 - .5); }
float4 cubic(float t) {
    const float t2 = t * t, t3 = t2 * t;
    return float4(-.5 * t + t2 - .5 * t3, 1 - 2.5 * t2 + 1.5 * t3, .5 * t + 2 * t2 - 1.5 * t3, .5 * t3 - .5 * t2);
}

groupshared float2 D[1960];
groupshared uint gMost, gRough[8];
/// Half a brick, by where each cell's gas was: cubic, held between its eight neighbours, so that nothing rings.
[shader("compute")]
[numthreads(8, 8, 4)]
void gasCarry(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {
    const uint slot = min(G.list[P.start + gid.x / 2], G.pool - 1);
    const int half = int(gid.x & 1) * 4;
    const Brick b = G.bricks[slot];
    const float h = cellOf(b.level);
    if (li == 0) {
        gMost = 0;
        for (uint i = 0; i < 8; i++) gRough[i] = 0;
    }
    for (uint i = li; i < 1960; i += 256) {
        const int3 c = int3(i % 14, i / 14 % 14, i / 196 + half) - 3;
        const uint n = beside(slot, c), k = 2 * at(n, c);
        if (n != NONE) D[i] = float2(stuff(P.b)[k], stuff(P.b)[k + 1]);
        else D[i] = b.up == NONE ? float2(0) : coarserStuff(b, c, P.b);
    }
    GroupMemoryBarrierWithGroupSync();
    const int3 x = int3(l) + int3(0, 0, half);
    const float3 v = clamp(way(b, slot, float3(x) - .5 * way(b, slot, float3(x))), -1.99, 1.99), from = float3(x) - v, f = from - floor(from);
    const int3 c = int3(floor(from));
    const float4 wx = cubic(f.x), wy = cubic(f.y), wz = cubic(f.z);
    float2 s = 0, low = 1e9, high = -1e9;
    for (int i = 0; i < 64; i++) {
        const int3 o = int3(i & 3, i >> 2 & 3, i >> 4), e = c + o + 2;
        const float2 a = D[uint(clamp(e.x, 0, 13) + 14 * (clamp(e.y, 0, 13) + 14 * clamp(e.z - half, 0, 9)))];
        s += wx[o.x] * wy[o.y] * wz[o.z] * a;
        if (all(o > 0) && all(o < 3)) low = min(low, a), high = max(high, a);
    }
    s = clamp(s, low, high) * float2(P.thin, P.cool);
    s.x = max(s.x - P.dry, 0);
    const uint own = (l.x + 3) + 14 * ((l.y + 3) + 14 * (l.z + 3));
    const float two = 2 * D[own].x;
    const float rough = max(abs(D[own - 1].x + D[own + 1].x - two), max(abs(D[own - 14].x + D[own + 14].x - two), abs(D[own - 196].x + D[own + 196].x - two)));
    if (b.near != 0) {
        const float3 p = metres(b, x);
        for (uint k = 0; k < min(G.sourceN, 32); k++) {
            const Source o = G.sources[k];
            const Flow q = G.pours[min(P.when, G.steps) * G.sourceN + k];
            if ((b.near >> o.shape & 1) == 0 || !(q.amount > 0)) continue;
            const float held = fills(k, P.when, p, h);
            if (held <= 0) continue;
            const float3 y = ownPlace(o.shape, P.when, p) / o.size;
            const float along = q.way / o.size;
            // Off a cup, a wet road or a slow fire it comes in patches: half as wide as the mouth, and longer along the way that it goes.
            const float patch = lerp(1, saturate(.5 + 1.5 * airValue(1.9 * y + float3(0, 0, -1.1 * along), 8)), o.patches);
            const float2 comes = held * patch * float2(q.amount, q.heat) * (1 + .35 * airValue(y * 4 + float3(0, 0, -4.4 * along), 7));
            s.x = max(s.x, comes.x);
            // As far from the air's heat as the source's share of the cell takes it, upwards or down; what lies on the other side of the
            // air's is drawn over by that share, carrying by carrying.
            if (s.y * comes.y < 0) s.y = s.y * (1 - held) + comes.y;
            else s.y = comes.y < 0 ? min(s.y, comes.y) : max(s.y, comes.y);
        }
        if (bodyAt(b.near, P.when, p, 0, .3 * h) != 0) s = 0;
    }
    const uint cell = 2 * at(slot, x);
    float* B = stuff(P.b ^ 1);
    B[cell] = s.x, B[cell + 1] = s.y;
    InterlockedMax(gMost, asuint(s.x));
    InterlockedMax(gRough[uint((x.x >> 2) + 2 * (x.y >> 2) + 4 * (x.z >> 2))], asuint(rough));
    GroupMemoryBarrierWithGroupSync();
    if (li == 0) {
        InterlockedMax(G.most[9 * slot], gMost);
        for (uint i = 0; i < 8; i++) InterlockedMax(G.most[9 * slot + 1 + i], gRough[i]);
    }
}

groupshared uint gLow, gHigh, gWords[128];
/// A brick's 154 words: its lowest stuff and the step between two of its 256 numbers, the speed at the middles of its 8 pieces in
/// cells a step, its 512 numbers. P.c: which brick of the file is the first. Two cells a thread: a Mac's cards take no 512 threads in a group.
[shader("compute")]
[numthreads(8, 8, 4)]
void gasPack(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {
    const uint slot = min(G.list[P.start + gid.x], G.pool - 1);
    const Brick b = G.bricks[slot];
    if (li == 0) gLow = 0x7f800000, gHigh = 0;
    if (li < 128) gWords[li] = 0;
    GroupMemoryBarrierWithGroupSync();
    float s[2];
    for (int i = 0; i < 2; i++) {
        s[i] = stuff(P.b)[2 * at(slot, int3(l) + int3(0, 0, 4 * i))];
        InterlockedMin(gLow, asuint(s[i])), InterlockedMax(gHigh, asuint(s[i]));
    }
    GroupMemoryBarrierWithGroupSync();
    const float low = asfloat(gLow), wide = asfloat(gHigh) - low, step = wide > 1e-30 ? asfloat(asuint(wide / 255) + 1) : 0;
    for (int i = 0; i < 2; i++) InterlockedOr(gWords[li / 4 + 64 * i], (step > 0 ? min(uint(round((s[i] - low) / step)), 255) : 0) << 8 * (li & 3));
    GroupMemoryBarrierWithGroupSync();
    uint* out = G.out + 154 * (P.c + gid.x);
    if (li < 128) out[26 + li] = gWords[li];
    if (li == 0) out[0] = asuint(low), out[1] = asuint(step);
    if (li < 8) {  // where there is no flow of its own, the one above's
        const bool own = b.level >= G.first;
        const int wide = own ? 4 : 2;
        const uint from = own ? slot : b.up;
        const int3 first = (own ? int3(0) : (place(b) & 1) * 4) + corner(int(li)) * wide;
        float3 v = 0;
        for (int i = 0; i < 64; i++) {
            const int3 o = int3(i & 3, i >> 2 & 3, i >> 4);
            if (any(o >= wide)) continue;
            float* p = moments(own ? P.flip : P.upOld) + 10 * flowing(from, first + o);
            v += float3(p[1], p[2], p[3]);
        }
        v /= float(wide * wide * wide);
        for (uint k = 0; k < 3; k++) out[2 + 3 * li + k] = asuint(v[k]);
    }
}
