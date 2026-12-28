// Things that a liquid moves: what floats, sinks, is washed away. They stand in the pressure's own equations, each with its six ways to go: where the
// liquid presses on one, that one gives way as light as it is, and the liquid finds it gone. So a cork on a wave is as steady as an anchor, whatever
// the step's length. What the solve says for the liquid's weight is a constant where it lies level, so its lift is summed over the thing's own skin,
// about the height of the surface there: exact for what is under, and even as a waterline goes from cell to cell.
#include "liquid_scene.slang"

static const uint kPulls = 48;
/// Adds to one of a float's sums. In whole numbers of 2^-40, by sixteen bits, the next sixteen and all above them, so that no order shows and nothing runs over.
void tell(uint at_, float v) {
    const float q = v * 1099511627776.0, up = trunc(q / 4294967296.0), rest = q - up * 4294967296.0, next = trunc(rest / 65536);
    InterlockedAdd(G.pulls[at_], int(rest - next * 65536)), InterlockedAdd(G.pulls[at_ + 1], int(next)), InterlockedAdd(G.pulls[at_ + 2], int(up));
}
float told(uint at_) { return float(G.pulls[at_ + 2]) / 256 + (float(G.pulls[at_ + 1]) / 16777216 + float(G.pulls[at_]) / 1099511627776.0); }
float3 told3(uint b, uint k) { const uint i = kPulls * b + 3 * k; return float3(told(i), told(i + 3), told(i + 6)); }
float3 by9(float m[9], float3 v) { return float3(m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z, m[6] * v.x + m[7] * v.y + m[8] * v.z); }

/// The bricks that touch one, in no order that matters. P.a 1: how many there are, for who goes over them.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqTie(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    if (P.a != 0) {
        const uint n = min(G.count[24], P.b);
        if (gid.x == 0 && li == 0) G.turns[0] = min(n, kAcross), G.turns[1] = (n + kAcross - 1) / kAcross, G.turns[2] = 1, G.turns[3] = 0;
        return;
    }
    const uint slot = inRows(gid.xy) * 64 + li;
    if (slot >= G.flows) return;
    const uint mask = bricks(0)[slot].near & G.floating;
    if (mask == 0) return;
    const float3 mid = (float3(place(bricks(0)[slot]) * 4) + 2) * G.h;
    for (uint k = 0; k < 32; k++) {
        if ((mask >> k & 1) == 0) continue;
        const float d = farFrom(k, 0, mid);
        if ((G.shapes[k].open != 0 ? abs(d) : d) > 5.5 * G.h) continue;
        uint n;
        InterlockedAdd(G.count[24], 1, n);
        if (n < P.b) G.tied[n] = slot | G.which[k] << 24;
    }
}
groupshared float3 gF[64], gT[64];
/// How the liquid pushes each: P.a 0 by a round's `y`; 1 as if it said one everywhere; 2 by what was found.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqTell(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    if (P.a == 0 && G.num[6] != 0) return;
    const uint tie = inRows(gid.xy);
    if (tie >= G.count[24]) return;
    const uint id = G.tied[tie], slot = min(id & 0xffffff, G.flows - 1), b = min(id >> 24, G.floatN - 1), me = slot * 64 + li;
    float3 f = 0, t = 0;
    if (P.a == 1 ? G.own[me] < 0 : G.d[me] > 0) {
        const float x = P.a == 0 ? G.y[me] : P.a == 1 ? 1 : G.x[me];
        const int3 c = un4(li), at_ = place(bricks(0)[slot]) * 4;
        float shutBy = 0;
        for (int s = 0; s < 6; s++) {
            const int a = s >> 1;
            int3 n = c;
            n[a] += s & 1;
            const uint fs = beside4(slot, n);
            if (fs >= G.flows) { shutBy += 1; continue; }
            const uint k = indexOf(a, fs, n);
            shutBy += G.open[k];
            if (G.whose[k] != b || !(G.open[k] < 1)) continue;
            const float v = ((s & 1) != 0 ? 1 : -1) * (1 - G.open[k]) * x;
            f[a] += v;
            t += cross(placeOf(a, at_ + n) - of(G.floats[b].at), float3(along(a)) * v);
        }
        if (P.a == 1 && !(shutBy > 0)) f = 0, t = 0;  // walls all round: it isn't in the equations
    }
    gF[li] = f, gT[li] = t;
    GroupMemoryBarrierWithGroupSync();
    if (li != 0) return;
    f = 0, t = 0;
    for (uint i = 0; i < 64; i++) f += gF[i], t += gT[i];
    for (uint k = 0; k < 3; k++) tell(kPulls * b + 3 * k, f[k]), tell(kPulls * b + 9 + 3 * k, t[k]);
}
groupshared float gW[64][14];
/// What the liquid's weight does to each, over 64 places of its skin: their sums by how wet they are, in cells and from its middle.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqWet(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    uint b = 0;
    for (uint k = 0; k < 14; k++) gW[li][k] = 0;
    if (i < G.skinN) {
        const Skin s = G.skin[i];
        b = min(s.whose, G.floatN - 1);
        Afloat* f = G.floats + b;
        const float3 r = by9(f->own, of(s.x) - of(f->mid)), n = by9(f->own, of(s.n)) * length(float3(f->own[0], f->own[3], f->own[6])) / (G.h * G.h);  // `own` turns and sizes
        const float3 x = of(f->at) + r;
        const uint mask = nearOf(0, x);
        const float w = saturate(.5 - at(0, 3, outside(mask, 0, x), mask, 0, 3 * G.h) / G.h), z = r.z / G.h, e = w * (1 - w) * length(n);
        const float3 m = cross(r / G.h, n);
        for (uint k = 0; k < 3; k++) gW[li][k] = w * n[k], gW[li][3 + k] = w * z * n[k], gW[li][6 + k] = w * m[k], gW[li][9 + k] = w * z * m[k];
        gW[li][12] = e * z, gW[li][13] = e;
    }
    GroupMemoryBarrierWithGroupSync();
    if (li != 0 || i >= G.skinN) return;
    for (uint k = 0; k < 14; k++) {
        float v = 0;
        for (uint j = 0; j < 64; j++) v += gW[j][k];
        tell(kPulls * b + 3 * k, v);
    }
}
/// What was told, at work. P.a 0: a round's, to `dv` and `dw`; 1: what the surface's height was counted for; 2: what was found; 3: the liquid's weight.
[shader("compute")]
[numthreads(32, 1, 1)]
void lqPull(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint b = gid.x * 32 + li;
    if (b >= G.floatN || (P.a == 0 && G.num[6] != 0)) return;
    Afloat* f = G.floats + b;
    float3 v = told3(b, 0), w = told3(b, 3);
    if (P.a == 3) {
        const uint i = kPulls * b;
        const float some = told(i + 39), high = some > 1e-3 ? told(i + 36) / some : 0;  // how high the surface is where it meets it
        f->rest = G.dt / G.h * G.gravity * (f->at.z + high * G.h - G.middle);
        v = (told3(b, 3) - high * v) * (G.gravity * G.dt), w = (told3(b, 9) - high * told3(b, 6)) * (G.gravity * G.dt * G.h);
    } else if (P.a == 1) v *= -f->rest, w *= -f->rest;
    v *= f->share, w = by9(f->turns, w);
    if (P.a == 0) f->dv = to(v), f->dw = to(w); else f->v = to(of(f->v) + v), f->w = to(of(f->w) + w);
    for (uint k = 0; k < kPulls; k++) G.pulls[kPulls * b + k] = 0;
}
