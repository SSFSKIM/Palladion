// The solve: conjugate gradients, prepared by a cycle over levels whose equations are sums of the finer ones', so that thin walls, slits and drops
// need no case of their own. Once the rest is small enough whatever is still to come does nothing.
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
/// One colour of a level's cells. P.a: level, P.b: colour, P.c: nothing is known yet.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqSmooth(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint l = min(P.a, 10), slot = slotOf(l, inRows(gid.xy));
    if (slot >= G.start[l + 1] || done()) return;
    const int3 c = un4(li);
    const uint me = slot * 64 + li;
    const bool mine = ((c.x + c.y + c.z) & 1) == int(P.b);
    if (P.c != 0) { G.z[me] = mine && G.d[me] > 0 ? G.r[me] / G.d[me] : 0; return; }
    if (mine && G.d[me] > 0) G.z[me] = (G.r[me] + others(G.z, me, cross(slot, li))) / G.d[me];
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
/// And back: what the level above found.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqUp(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint l = min(P.a, 10), slot = slotOf(l, inRows(gid.xy));
    if (slot >= G.start[l + 1] || done()) return;
    const Brick b = bricks(0)[slot];
    const uint me = slot * 64 + li;
    if (b.up >= G.pool || !(G.d[me] > 0)) return;
    G.z[me] += 1.8 * G.z[b.up * 64 + in4(2 * (inRegion(b, l) & 1) + (un4(li) >> 1))];
}
groupshared float gZ[64], gD[64], gR[64], gX[64], gY[64], gA[64];
/// The coarsest level is one brick: there and back until nothing is left to do.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqBottom(uint li : SV_GroupIndex) {
    const uint slot = G.start[G.levels - 1], me = slot * 64 + li;
    if (done()) return;
    gZ[li] = 0, gD[li] = G.d[me], gR[li] = G.r[me], gX[li] = G.a[0][me], gY[li] = G.a[1][me], gA[li] = G.a[2][me];
    GroupMemoryBarrierWithGroupSync();
    const int3 c = un4(li);
    const int colour = (c.x + c.y + c.z) & 1;
    for (int n = 0; n < 40; n++) {
        const int now = n < 20 ? n & 1 : (39 - n) & 1;
        if (colour == now && gD[li] > 0) {
            float s = gR[li];
            if (c.x > 0) s += gX[li - 1] * gZ[li - 1];
            if (c.x < 3) s += gX[li] * gZ[li + 1];
            if (c.y > 0) s += gY[li - 4] * gZ[li - 4];
            if (c.y < 3) s += gY[li] * gZ[li + 4];
            if (c.z > 0) s += gA[li - 16] * gZ[li - 16];
            if (c.z < 3) s += gA[li] * gZ[li + 16];
            gZ[li] = s / gD[li];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    G.z[me] = gZ[li];
}

groupshared float gS[64];
void told(uint slot, uint li, float v, bool most) {  // a brick's part of a sum over all, or of the most
    gS[li] = v;
    GroupMemoryBarrierWithGroupSync();
    if (li != 0) return;
    float s = 0;
    for (uint i = 0; i < 64; i++) s = most ? max(s, gS[i]) : s + gS[i];
    G.dots[slot] = s;
}
/// P.a 0: the most of what is asked. 1: z.r. 2: q = A s, and s.q. 3: on along the way, and the most that is left. 4: the next way.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqVectors(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy), me = min(slot, G.flows - 1) * 64 + li;
    float v = 0;
    if (slot < G.flows && !(done() && P.a != 0)) {
        if (P.a == 0) v = abs(G.r[me]);
        else if (P.a == 1) v = G.z[me] * G.r[me];
        else if (P.a == 2) {
            const float q = G.d[me] > 0 ? G.d[me] * G.s[me] - others(G.s, me, cross(slot, li)) : 0;
            G.q[me] = q, v = q * G.s[me];
        } else if (P.a == 3) {
            const float r = G.r[me] - G.num[2] * G.q[me];
            G.x[me] += G.num[2] * G.s[me], G.r[me] = r, v = abs(r);
        } else G.s[me] = G.z[me] + (G.num[3] != 0 ? G.num[3] * G.s[me] : 0);
    }
    if (P.a != 4) told(min(slot, G.flows - 1), li, v, P.a == 0 || P.a == 3);
}
/// All bricks' parts together. P.a: as above, and to begin with: 4, as 0 for a thick liquid's drag; 5 and 6, as 0 and 4 where it goes on from the turn
/// before, whose "little enough" is still good; P.b: how many there are, P.c: from where on; P.d: where a block's own goes, or none: then it is the last.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqAll(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const bool first = P.a == 0 || P.a >= 4, most = first || P.a == 3;
    const uint base = gid.x * 1024 + li * 16;
    float s = 0;
    for (uint i = base; i < min(base + 16, P.b); i++) { const float v = G.dots[P.c + i]; s = most ? max(s, v) : s + v; }
    gS[li] = s;
    GroupMemoryBarrierWithGroupSync();
    if (li != 0 || (done() && !first)) return;
    s = 0;
    for (uint i = 0; i < 64; i++) s = most ? max(s, gS[i]) : s + gS[i];
    if (P.d != NONE) { G.dots[P.d + gid.x] = s; return; }
    float* n = G.num;
    if (first) {
        const uint keeps = P.a == 0 || P.a == 5 ? 8 : 9;
        if (P.a == 0 || P.a == 4) n[keeps] = max(s * (P.a == 0 ? 1e-5 : 1e-4), 1e-9);
        n[4] = s, n[5] = n[keeps], n[6] = s <= n[5] ? 1 : 0, n[7] = 0, n[1] = 0;
    }
    else if (P.a == 1) n[3] = n[1] != 0 ? s / n[1] : 0, n[0] = s, n[6] = s > 0 ? 0 : 1;
    else if (P.a == 2) n[2] = s > 0 ? n[0] / s : 0, n[1] = n[0], n[6] = s > 0 ? 0 : 1;
    else n[4] = s, n[7] += 1, n[6] = s <= n[5] || n[7] >= 200 ? 1 : 0;
}
