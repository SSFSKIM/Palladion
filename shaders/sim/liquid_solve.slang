// The solve: conjugate gradients, prepared by a cycle over levels whose equations are sums of the finer ones', so that thin walls, slits and drops
// need no case of their own. Bricks are relaxed each by itself in the group's own memory, so a level costs three dispatches. Once the rest is small enough whatever is still to come
// does nothing: `num[6]`, which the solve's beginning clears.
#include "liquid_scene.slang"

bool done() { return G.num[6] != 0; }
uint slotOf(uint l, uint i) { return G.start[l] + i; }
struct Cross { uint at[6]; };  // the cells beside one: below and above along each axis, or none
Cross cross(uint slot, uint i) {
    Cross o;
    const int3 c = un4(i);
    for (int a = 0; a < 3; a++)
        for (int u = 0; u < 2; u++) {
            int3 e = c;
            e[a] += 2 * u - 1;
            const uint s = beside4(slot, e);
            o.at[2 * a + u] = s < G.pool ? s * 64 + in4(e) : NONE;
        }
    return o;
}
/// The part of a row that others have.
float others(float* q, uint me, Cross k) {
    float s = 0;
    for (int a = 0; a < 3; a++) {
        if (k.at[2 * a] != NONE) s += G.a[a][k.at[2 * a]] * q[k.at[2 * a]];
        if (k.at[2 * a + 1] != NONE) s += G.a[a][me] * q[k.at[2 * a + 1]];
    }
    return s;
}
/// The equations of the level above P.a, from its own: each brick makes an eighth of the one above it.
[shader("compute")]
[numthreads(8, 1, 1)]
void lqCoarse(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint l = min(P.a, 10), slot = slotOf(l, inRows(gid.xy));
    if (slot >= G.start[l + 1]) return;
    const Brick b = bricks(0)[slot];
    if (b.up >= G.pool) return;
    const int3 o = corner(int(li));
    float d = 0;
    float3 n = 0;
    for (int i = 0; i < 8; i++) {
        const int3 e = corner(i);
        const uint k = slot * 64 + in4(2 * o + e);
        d += G.d[k];
        for (int a = 0; a < 3; a++) { const float v = G.a[a][k]; if (e[a] != 0) n[a] += v; else d -= 2 * v; }
    }
    const uint to_ = b.up * 64 + in4(2 * (inRegion(b, l) & 1) + o);
    G.d[to_] = d < 1e-12 ? 0 : d;
    for (int a = 0; a < 3; a++) G.a[a][to_] = n[a];
}
/// On along the way by what the last round said, and the next way (Chronopoulos and Gear, 1989: so that a round asks for its sums once).
void on(uint me) {
    const float b = G.num[3], a = G.num[2];
    const float p = G.y[me] + (b != 0 ? b * G.s[me] : 0), q = G.w[me] + (b != 0 ? b * G.q[me] : 0);
    G.s[me] = p, G.q[me] = q, G.x[me] += a * p, G.r[me] -= a * q;
}
/// What a level's cell has once what the level above found is added: 1.8 times that, as equations by sums are stiffer than true ones.
float raised(uint l, uint slot, uint i) {
    const uint me = slot * 64 + i, up = bricks(0)[slot].up;
    if (!(G.d[me] > 0)) return 0;
    return G.z[me] + (up < G.pool ? 1.8 * G.y[up * 64 + in4(2 * (inRegion(bricks(0)[slot], l) & 1) + (un4(i) >> 1))] : 0);
}
groupshared float gZ[512], gD[512], gR[512], gX[512], gY[512], gA[512];
/// Of a level P.a, each brick by itself, there and back over its two colours: on the way down (P.b 0) from nothing, on the way back (1) from that and what the level
/// above found, with those beside it as they were. The one the other's mirror image, as the solve needs it. P.c: goes on first, see `on`.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqRelax(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint l = min(P.a, 10), slot = slotOf(l, inRows(gid.xy));
    if (slot >= G.start[l + 1] || done()) return;
    const uint me = slot * 64 + li;
    if (P.c != 0) on(me);
    const int3 c = un4(li);
    float s = G.r[me], z = 0;
    if (P.b != 0) {
        z = raised(l, slot, li);
        for (int i = 0; i < 6; i++) {
            const int a = i >> 1, by = (i & 1) != 0 ? 1 : -1;
            int3 e = c;
            e[a] += by;
            if (e[a] >= 0 && e[a] < 4) continue;
            const uint o = beside4(slot, e);
            if (o < G.pool) s += G.a[a][by > 0 ? me : o * 64 + in4(e)] * raised(l, o, in4(e));
        }
    }
    gZ[li] = z, gD[li] = G.d[me], gR[li] = s, gX[li] = G.a[0][me], gY[li] = G.a[1][me], gA[li] = G.a[2][me];
    GroupMemoryBarrierWithGroupSync();
    const uint colour = uint(c.x + c.y + c.z) & 1;
    for (uint n = 0; n < 4; n++) {
        if (colour == ((n + P.b) & 1) && gD[li] > 0) {
            float v = gR[li];
            if (c.x > 0) v += gX[li - 1] * gZ[li - 1];
            if (c.x < 3) v += gX[li] * gZ[li + 1];
            if (c.y > 0) v += gY[li - 4] * gZ[li - 4];
            if (c.y < 3) v += gY[li] * gZ[li + 4];
            if (c.z > 0) v += gA[li - 16] * gZ[li - 16];
            if (c.z < 3) v += gA[li] * gZ[li + 16];
            gZ[li] = v / gD[li];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (P.b != 0) G.y[me] = gZ[li]; else G.z[me] = gZ[li];
}
/// What is left on level P.a, to the one above.
[shader("compute")]
[numthreads(8, 1, 1)]
void lqDown(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint l = min(P.a, 10), slot = slotOf(l, inRows(gid.xy));
    if (slot >= G.start[l + 1] || done()) return;
    const Brick b = bricks(0)[slot];
    if (b.up >= G.pool) return;
    const int3 o = corner(int(li));
    float s = 0;
    for (int i = 0; i < 8; i++) {
        const uint j = in4(2 * o + corner(i)), k = slot * 64 + j;
        if (G.d[k] > 0) s += G.r[k] - (G.d[k] * G.z[k] - others(G.z, k, cross(slot, j)));
    }
    G.r[b.up * 64 + in4(2 * (inRegion(b, l) & 1) + o)] = s;
}
/// The first level P.a that has no more than eight bricks, all at once: there and back until little is left to do. P.c as above.
[shader("compute")]
[numthreads(512, 1, 1)]
void lqBottom(uint li : SV_GroupIndex) {
    const uint l = min(P.a, 10), from = G.start[l], all = min(G.start[l + 1] - from, 8) * 64, me = from * 64 + li;
    if (done()) return;
    const bool there = li < all;
    uint at[6];
    float s = 0, d = 0;
    if (there) {
        if (P.c != 0) on(me);
        const Cross k = cross(from + li / 64, li & 63);
        for (int i = 0; i < 6; i++) at[i] = k.at[i] == NONE ? NONE : k.at[i] - from * 64;
        s = G.r[me], d = G.d[me];
        gX[li] = G.a[0][me], gY[li] = G.a[1][me], gA[li] = G.a[2][me];
    }
    gZ[li] = 0;
    GroupMemoryBarrierWithGroupSync();
    const int3 c = un4(li & 63);
    const int colour = (c.x + c.y + c.z) & 1;
    for (int n = 0; n < 48; n++) {
        const int now = n < 24 ? n & 1 : (47 - n) & 1;
        if (there && colour == now && d > 0) {
            float v = s;
            if (at[0] < 512) v += gX[at[0]] * gZ[at[0]];
            if (at[1] < 512) v += gX[li] * gZ[at[1]];
            if (at[2] < 512) v += gY[at[2]] * gZ[at[2]];
            if (at[3] < 512) v += gY[li] * gZ[at[3]];
            if (at[4] < 512) v += gA[at[4]] * gZ[at[4]];
            if (at[5] < 512) v += gA[li] * gZ[at[5]];
            gZ[li] = v / d;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (there) G.y[me] = gZ[li];
}

groupshared float3 gS[64];
/// What the cycle found, by the equations; and a brick's parts of the round's sums: y.r, y.w, and the most that is left.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqApply(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows || done()) return;
    const uint me = slot * 64 + li;
    const float y = G.y[me], r = G.r[me], w = G.d[me] > 0 ? G.d[me] * y - others(G.y, me, cross(slot, li)) : 0;
    G.w[me] = w;
    gS[li] = float3(y * r, y * w, abs(r));
    GroupMemoryBarrierWithGroupSync();
    if (li != 0) return;
    float3 s = 0;
    for (uint i = 0; i < 64; i++) s = float3(s.xy + gS[i].xy, max(s.z, gS[i].z));
    for (uint k = 0; k < 3; k++) G.dots[3 * slot + k] = s[k];
}
/// All bricks' parts together, and what they say of the next round. P.a 0: of the first, for the pressure; 4: for a thick liquid's drag; 5 and 6, as those where it
/// goes on from the turn before, whose "little enough" is still good; 1: of a later one. P.b: how many there are, P.c: from where on; P.d: where a block's own goes, or none: then it is the last.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqAll(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const bool first = P.a != 1;
    if (done()) return;
    const uint base = gid.x * 1024 + li * 16;
    float3 s = 0;
    for (uint i = base; i < min(base + 16, P.b); i++) {
        const uint k = 3 * (P.c + i);
        s = float3(s.x + G.dots[k], s.y + G.dots[k + 1], max(s.z, G.dots[k + 2]));
    }
    gS[li] = s;
    GroupMemoryBarrierWithGroupSync();
    if (li != 0) return;
    s = 0;
    for (uint i = 0; i < 64; i++) s = float3(s.xy + gS[i].xy, max(s.z, gS[i].z));
    if (P.d != NONE) { for (uint k = 0; k < 3; k++) G.dots[3 * (P.d + gid.x) + k] = s[k]; return; }
    float* n = G.num;
    if (first) {
        const uint keeps = P.a == 0 || P.a == 5 ? 8 : 9;
        if (P.a == 0 || P.a == 4) n[keeps] = max(s.z * (P.a == 0 ? 1e-5 : 1e-3), 1e-9);
        n[5] = n[keeps], n[7] = 0;
    } else n[7] += 1;
    const float share = first ? 0 : s.x / n[0], along_ = s.y - (first ? 0 : share * s.x / n[2]);
    n[0] = s.x, n[3] = share, n[2] = along_ > 0 ? s.x / along_ : 0, n[4] = s.z;
    n[6] = s.z <= n[5] || n[7] >= 200 || !(s.x > 0) || !(along_ > 0) ? 1 : 0;
}
