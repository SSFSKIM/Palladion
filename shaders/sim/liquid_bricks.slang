// Which bricks there are, particles in the order of the cells, and where the walls are.
#include "liquid_scene.slang"

float3 xOf(uint i) { return of(parts(0)[min(i, G.particles - 1)].x); }

/// Every particle marks the bricks within two cells of it; one that flies by itself those within one.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqMark(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles || parts(0)[i].free >= 2) return;
    const float3 x = xOf(i) / G.h;
    const float far = parts(0)[i].free >= 1 ? 1 : 2;
    int3 last = int3(0x7fffffff);
    for (int k = 0; k < 8; k++) {
        const int3 b = int3(floor((x + far * float3(corner(k) * 2 - 1)) / 4)), e = b - origin(0);
        if (all(b == last) || any(e < 0) || any(uint3(e) >= dimsOf(0))) continue;
        last = b;
        table(0)[uint(e.x) + G.dims[0] * (uint(e.y) + G.dims[1] * uint(e.z))] = 1;
    }
}
/// P.a: a level above the first, whose places are marked where one of the eight beneath is.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqMarkUp(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li, l = clamp(P.a, 1, 11);
    const uint3 n = dimsOf(l), f = dimsOf(l - 1);
    if (i >= n.x * n.y * n.z) return;
    const uint3 c = uint3(i % n.x, i / n.x % n.y, i / n.x / n.y);
    uint any1 = 0;
    for (int k = 0; k < 8; k++) {
        const uint3 e = 2 * c + uint3(corner(k));
        if (all(e < f)) any1 |= table(0)[G.level[l - 1] + e.x + f.x * (e.y + f.y * e.z)];
    }
    table(0)[G.level[l] + i] = any1 != 0 ? 1 : 0;
}

// A running sum of what stands before: of the table's marks (P.a 0), or of the bricks' particles (1), of which there are P.b. In blocks
// of 1024 first; then over the blocks, whose sum of all stands behind them; then both together.
groupshared uint gS[256];
static const uint kTops = 32768;
uint given(uint i) { return P.a == 0 ? (table(0)[i] != 0 ? 1 : 0) : G.sums[i]; }
[shader("compute")]
[numthreads(256, 1, 1)]
void lqSumBlocks(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint base = gid.x * 1024 + li * 4;
    uint v[4];
    uint s = 0;
    for (uint k = 0; k < 4; k++) v[k] = base + k < P.b ? given(base + k) : 0, s += v[k];
    gS[li] = s;
    GroupMemoryBarrierWithGroupSync();
    for (uint w = 1; w < 256; w *= 2) {  // of each its own and all before it
        const uint got = li >= w ? gS[li - w] : 0;
        GroupMemoryBarrierWithGroupSync();
        gS[li] += got;
        GroupMemoryBarrierWithGroupSync();
    }
    uint before = gS[li] - s;
    for (uint k = 0; k < 4; k++) {
        if (base + k < P.b) G.sums[base + k] = before;
        before += v[k];
    }
    if (li == 255) G.tops[gid.x] = gS[255];
}
[shader("compute")]
[numthreads(256, 1, 1)]
void lqSumTops(uint li : SV_GroupIndex) {
    const uint n = min((P.b + 1023) / 1024, kTops), each = (n + 255) / 256, end = min(li * each + each, n);
    uint s = 0;
    for (uint k = li * each; k < end; k++) s += G.tops[k];
    gS[li] = s;
    GroupMemoryBarrierWithGroupSync();
    for (uint w = 1; w < 256; w *= 2) {
        const uint got = li >= w ? gS[li - w] : 0;
        GroupMemoryBarrierWithGroupSync();
        gS[li] += got;
        GroupMemoryBarrierWithGroupSync();
    }
    uint before = gS[li] - s;
    for (uint k = li * each; k < end; k++) {
        const uint v = G.tops[k];
        G.tops[k] = before, before += v;
    }
    if (li == 255) G.tops[kTops] = gS[255];
}
/// The table's slots, and what is on record of each: its place. P.b: places of the table.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqSlots(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= P.b) return;
    const uint slot = G.sums[i] + G.tops[i / 1024];
    uint l = 0;
    while (l + 1 < G.levels && i >= G.level[l + 1]) l++;
    if (i == G.level[l]) G.count[SLOTS + l] = slot;
    if (i == 0) G.count[SLOTS + G.levels] = G.tops[kTops];
    if (table(0)[i] == 0) { table(0)[i] = NONE; return; }
    table(0)[i] = slot;
    if (slot >= G.pool) return;
    const uint3 n = dimsOf(l);
    const uint e = i - G.level[l];
    const int3 b = int3(uint3(e % n.x, e / n.x % n.y, e / n.x / n.y)) + (l == 0 ? origin(0) : 0);
    for (uint k = 0; k < 3; k++) bricks(0)[slot].at[k] = b[k];
}
/// What lies beside each brick and above it, and which shapes come near at the step's part P.b. P.a: the level.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqBeside(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint l = min(P.a, 11), slot = G.start[l] + gid.x * 64 + li;
    if (slot >= G.start[l + 1] || slot >= G.pool) return;
    const int3 b = place(bricks(0)[slot]);
    for (int i = 0; i < 27; i++) bricks(0)[slot].nb[i] = slotAt(0, l, b + int3(i % 3, i / 3 % 3, i / 9) - 1);
    bricks(0)[slot].up = l + 1 < G.levels ? slotAt(0, l + 1, inRegion(bricks(0)[slot], l) >> 1) : NONE;
    uint near = 0;
    if (l == 0) {
        const float3 mid = (float3(b) * 4 + 2) * G.h;
        const float reach = (3.4642 + 3 + G.cfl) * G.h;  // half its diagonal, what is looked at beyond, and how far something may go in a step
        for (uint k = 0; k < min(G.shapeN, 32); k++)
            if ((G.solids >> k & 1) != 0) {
                const float d = farFrom(k, P.b, mid);
                if (G.shapes[k].open != 0 ? abs(d) < reach : d < reach) near |= 1u << k;
            }
    }
    bricks(0)[slot].near = near;
}

// ---- Particles by cell ----------------------------------------------------------------------------------------------------
[shader("compute")]
[numthreads(64, 1, 1)]
void lqTally(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles) return;
    if (parts(0)[i].free >= 2) { G.key[i] = NONE; return; }
    const int3 c = int3(floor(xOf(i) / G.h));
    const uint s = min(slotAt(0, 0, c >> 2), G.flows - 1), k = s * 64 + in4(c);  // there always is one: it marked it
    G.key[i] = k;
    InterlockedAdd(G.tally[k], 1);
}
groupshared uint gN[64];
/// P.a 0: how many a brick has, to `sums`. 1: where each cell's begin; the tally begins anew.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqCells(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    const uint k = slot * 64 + li;
    gN[li] = G.tally[k];
    GroupMemoryBarrierWithGroupSync();
    if (P.a == 0) {
        if (li != 0) return;
        uint s = 0;
        for (uint i = 0; i < 64; i++) s += gN[i];
        G.sums[slot] = s;
        return;
    }
    uint before = G.sums[slot] + G.tops[slot / 1024];
    for (uint i = 0; i < li; i++) before += gN[i];
    G.first[k] = before, G.tally[k] = 0;
    if (slot == G.flows - 1 && li == 63) G.first[k + 1] = before + gN[63];
}
/// To their places, in the other half's room; which one of a cell stands first hangs on nothing that shows.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqPlace(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles) return;
    if (G.key[i] == NONE) return;
    const uint k = min(G.key[i], G.flows * 64 - 1);
    uint n;
    InterlockedAdd(G.tally[k], 1, n);
    const uint to_ = min(G.first[k] + n, G.most - 1);
    parts(1)[to_] = parts(0)[i];
    if (G.heap != 0) grains(1)[to_] = grains(0)[i];
}

// ---- Walls ----------------------------------------------------------------------------------------------------------------
/// How far the walls are from the surface's places, as they stand at the step's part P.a.
[shader("compute")]
[numthreads(4, 4, 4)]
void lqSolid(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 at_;
    if (!anEighth(gid.xy, l, slot, at_)) return;
    const Brick b = bricks(0)[slot];
    G.solid[slot * 512 + in8(at_)] = min(wallFar(b.near, P.a, placeOf(3, place(b) * 8 + at_)), 100 * G.h);
}
/// `links` of a grid P.b, with the walls at the step's part P.a: of 64 places in a group; P.c times as many groups a brick.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqLinks(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint g = min(P.b, 4), per = max(P.c, 1), id = inRows(gid.xy), slot = id / per;
    if (slot >= G.flows) return;
    const Brick b = bricks(0)[slot];
    const uint i = (id % per) * 64 + li;
    const int3 n = g == 3 ? place(b) * 8 + un8(i) : place(b) * 4 + un4(i);
    uint how = 7;
    if (b.near != 0) {
        float3 x = 0;
        [loop] for (int a = -1; a < 3 && (how & ALL_WALL) == 0; a++) {
            int3 one = 0;
            if (a >= 0) one[a] = 1;
            float d;
            const float3 y = outside(b.near, P.a, placeOf(g, n + one), d);
            if (a < 0) {
                x = y;
                if (d < 1.8 * G.h) how = NEAR;
                if (d < .02 * G.h) how |= d < -1.5 * G.h || wallFar(b.near, P.a, x) < 0 ? ALL_WALL : IN_WALL;
            } else if (d >= -1.5 * G.h && !parted(b.near, P.a, x, y)) how |= 1u << a;
            else how &= ~(1u << a);
        }
    }
    const uint k = indexOf(g, slot, n);
    if (g < 3) G.faces[k] = how; else if (g == 3) fars(0)[k] = how; else G.cells[k] = how;
}
/// How open each face is, and how fast the wall there goes; a wall thinner than a cell closes it between what the two cells stand for.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqOpen(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint id = inRows(gid.xy), slot = id / 3, c = id % 3;
    if (slot >= G.flows) return;
    const Brick b = bricks(0)[slot];
    const int3 n = place(b) * 4 + un4(li);
    const uint k = indexOf(c, slot, n);
    float open = 1, goes = 0;
    uint whose = NONE;
    if (b.near != 0) {
        const float3 x = placeOf(c, n);
        uint which;
        const float d = wallFar(b.near, P.a, x, which);
        if (d < 3 * G.h) {
            goes = speedOf(which, P.a, x)[c];
            if ((G.floating >> which & 1) != 0) whose = G.which[which];
        }
        if (d < 1.3 * G.h) {
            int3 one = 0;
            one[c] = 1;
            open = 0;
            // What the two cells stand for, and nine places of the face: those that neither is parted from.
            const int m = 3;
            float3 side[2];
            bool all2 = true;
            [loop] for (int i = -2; i < m * m && all2; i++) {
                float3 y = x;
                if (i < 0) y = placeOf(4, n - (i == -2 ? one : 0));
                else y[(c + 1) % 3] += ((i % m + .5) / m - .5) * G.h, y[(c + 2) % 3] += ((i / m + .5) / m - .5) * G.h;
                float e;
                y = outside(b.near, P.a, y, e);
                if (i < 0) { side[i + 2] = y, all2 = e > -1.5 * G.h; continue; }
                const float part = saturate(.5 + e * m / G.h);
                bool sees = part > 0;
                [loop] for (int j = 0; j < 2 && sees; j++) sees = !parted(b.near, P.a, j == 0 ? side[0] : y, j == 0 ? y : side[1]);
                if (sees) open += part;
            }
            open /= m * m;
            if (open < .02) open = 0;
        }
    }
    G.open[k] = open, G.wall[k] = goes;
    if (G.floatN != 0) G.whose[k] = whose;
}
