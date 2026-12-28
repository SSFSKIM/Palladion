// A part of an open sea: what a splash needs of it is worked out, and all that lies round and beneath that is said: waves that go as they go
// (docs/doperpowers/specs/2026-12-28-wakes-and-splashes.md). A box of cells goes along with what splashes. At its sides and at its bottom a few
// cells are the sea's anew in every step, their surface, their speeds and their particles; inwards from there a rim is drawn towards the sea, more and
// more, so that waves come in, and what the splash sends out ends there without an echo. The pressure goes on beyond the box (`pressBeyond`).
#include "liquid_scene.slang"

/// What the sea does under one place two cells from the next: at each of kDepths depths at rest where that water is now, how fast it goes, and how much higher the
/// water stands that presses there. Waves draw water to and fro, so the water that is here now is sought first.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqSea(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li, wide = max(G.seaWide[0], 1);
    if (i >= G.seaWide[0] * G.seaWide[1]) return;
    const float2 x = (float2(G.seaOrg[0], G.seaOrg[1]) + float2(i % wide, i / wide)) * 2 * G.h - float2(G.drift[0], G.drift[1]);
    float2 by = 0;
    [loop] for (uint j = 0; j < kDepths; j++) {
        const float t = float(j) / float(kDepths - 1), deep = t * t * G.reachDown;
        float up = 0, press = 0;
        float3 v = 0;
        const int turns = j == 0 ? 4 : 1;
        [loop] for (int turn = 0; turn <= turns; turn++) {
            const float2 rest = x - by;
            float2 to_ = 0;
            up = 0, press = 0, v = 0;
            [loop] for (uint n = 0; n < G.waveN; n++) {
                const Wave w = G.waves[n];
                const uint lot = min(w.lot, 11);
                const float much = G.amount[lot];
                if (much == 0) continue;
                const float2 k = float2(w.kx, w.ky);
                const float l = max(length(k), 1e-9), D = max(G.seaDeep, 1e-3);
                const float a = exp(-2 * l * max(D - deep, 0)), b = exp(-2 * l * D), e = exp(-l * deep) * much;
                const float even = e * (1 + a) / (1 + b), high = e * (1 - a) / max(1 - b, 1e-9);
                const float phase = dot(k, rest) - w.turns * G.seconds[lot];
                const float c = cos(phase), s = sin(phase), re = w.re * c - w.im * s, im = w.re * s + w.im * c;
                const float2 way = k / l * (w.chop * even);
                to_ -= way * im;
                v += float3(way * (re * w.turns), im * w.turns * high);
                up += re * high, press += re * even;
            }
            by = lerp(by, to_, turn == 0 && j == 0 ? 1 : .9);
        }
        float* o = G.sea + 5 * (kDepths * i + j);
        o[0] = G.stands - deep + up, o[1] = v.x + G.driftBy[0], o[2] = v.y + G.driftBy[1], o[3] = v.z, o[4] = press;
    }
}
/// The speeds of what is the sea's, and of the rim a part of the way there.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqSeaFaces(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint id = inRows(gid.xy), slot = id / 3, a = id % 3;
    if (slot >= G.flows) return;
    const float3 x = placeOf(a, place(bricks(0)[slot]) * 4 + un4(li));
    const float part = easedAt(x);
    if (part <= 0) return;
    const uint k = slot * 192 + a * 64 + li;
    const Sea s = seaAt(x);
    if (part >= 1) G.u0[k] = s.v[a], G.known0[k] = s.far < 1.5 * G.h ? 1 : 0;
    else if (G.known0[k] != 0) G.u0[k] = lerp(G.u0[k], s.v[a], part);
}
/// And their surface.
[shader("compute")]
[numthreads(4, 4, 4)]
void lqSeaSkin(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 c;
    if (!anEighth(gid.xy, l, slot, c)) return;
    const float3 x = placeOf(3, place(bricks(0)[slot]) * 8 + c);
    const float part = easedAt(x);
    if (part <= 0) return;
    const uint k = slot * 512 + in8(c);
    const float most = 6 * G.h, d = clamp(seaAt(x).far, -most, most), was = phi(0)[k];
    if (part >= 1) phi(0)[k] = d;
    else if (min(abs(d), abs(was)) < 3 * G.h) phi(0)[k] = lerp(was, d, part);
}
/// Its particles: eight in each cell that is the sea's, where it isn't above the surface or in a wall. Each lies anywhere in its eighth of the cell, elsewhere in every step, P.c: so as many
/// go on inwards in all as the sea brings, where a slow flow would never bring one over that lay at the same place again and again. P.a: behind which particle
/// they stand; P.b: how many cells there are.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqSeaFill(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= 8 * P.b || P.a + i >= G.most) return;
    const int3 lo = int3(G.box0[0], G.box0[1], G.box0[2]), hi = int3(G.box1[0], G.box1[1], G.box1[2]);
    const uint3 n = uint3(max(hi - lo, 1));
    // The bottom's cells first, over all of it; then of what is above them the sides across x, and between those the sides across y.
    uint j = i / 8;
    const uint low = min(G.ringLow, n.z), t = G.ring, tall = n.z - low, flat = n.x * n.y * low, x2 = min(2 * t, n.x), sides = x2 * n.y * tall;
    int3 c;
    if (j < flat) c = int3(j % n.x, j / n.x % n.y, j / (n.x * n.y));
    else if ((j -= flat) < sides) {
        const uint x = j % x2;
        c = int3(x < t ? x : n.x - x2 + x, j / x2 % n.y, low + j / (x2 * n.y));
    } else {
        j -= sides;
        const uint mid = max(n.x - x2, 1), y2 = min(2 * t, n.y), y = j / mid % y2;
        c = int3(t + j % mid, y < t ? y : n.y - y2 + y, low + j / (mid * y2));
    }
    c += lo;
    uint3 r = (uint3(2 * c + corner(int(i & 7))) + uint3(0, P.c * 7919u, P.c)) * 1664525u + 1013904223u;
    r.x += r.y * r.z, r.y += r.z * r.x, r.z += r.x * r.y, r ^= r >> 16, r.x += r.y * r.z, r.y += r.z * r.x, r.z += r.x * r.y;
    const float3 x = (float3(c) + .5 * (float3(corner(int(i & 7))) + float3(r >> 12) / 1048576)) * G.h;
    const Sea s = seaAt(x);
    Particle p;
    p.x = to(x), p.v = to(s.v), p.free = 0;
    for (uint k = 0; k < 9; k++) p.c[k] = 0;
    if (s.far >= 0 || wallFar(G.solids, G.steps, x) < 0) p.free = 2, InterlockedAdd(G.count[GONE], 1);
    else InterlockedMax(G.count[FAST], asuint(length(s.v)));
    parts(0)[P.a + i] = p;
}
/// How high the water stands over each cell of the box, by a sheet as large as that which comes round, where a cell lies by its number in the scene: so a box
/// that goes along writes each place where it was. It is read from `work`, where the surface is as it is drawn.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqSeaTop(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    const int2 lo = int2(G.box0[0], G.box0[1]), n = max(int2(G.box1[0], G.box1[1]) - lo, 1);
    if (i >= uint(n.x * n.y)) return;
    const int2 c = lo + ((int2(i % n.x, i / n.x) - lo) % n + n) % n;
    float before = G.h, seen = 2 * G.box0[2];
    // Four of the surface's columns stand in a cell; what is between their middles is their mean.
    [loop] for (int z = 2 * G.box1[2] + 3; z >= 2 * G.box0[2]; z--) {
        float d = 0;
        for (int k = 0; k < 4; k++) {
            const int3 e = int3(2 * c + int2(k & 1, k >> 1), z);
            const uint s = slotAt(0, 0, e >> 3);
            d += .25 * (s < G.flows ? G.work[s * 512 + in8(e)] : G.h);
        }
        if (d < 0) { seen = float(z) + .5 + saturate(d / min(d - before, -1e-9)); break; }
        before = d;
    }
    ((float*)G.known0)[i] = seen * .5 * G.h - G.stands;
}
