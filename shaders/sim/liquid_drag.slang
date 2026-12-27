// What thick liquids do beside flowing: each part drags on the next. The speeds on the faces are those that leave the least of what they differ
// from what they were, by weight, and of what the liquid's shearing and stretching takes, all of it (Batty and Bridson 2008), so that nothing
// drags on it at the air and it folds and coils; at a wall it stands with the wall. Solved together with the pressure in turns, by the same rounds
// (liquid_solve.slang), whose numbers the same lqAll counts.
//
// It lies in what is free at that time: `u0` the speeds, `u1` what is left, `push` the way, `known1` the equations' diagonal; `known0` what is asked of each
// (liquid_flow.slang, lqAsk) and then the way by the equations; `phi(1)`, which the step before is done with, what each brick by itself makes of what
// is left; the second half of `before` that by the equations.
#include "liquid_scene.slang"

float* way() { return (float*)G.push; }
float* its() { return (float*)G.known0; }
float* found() { return phi(1); }
float* turned() { return G.before + G.flows * 192; }
float* diagonal() { return (float*)G.known1; }
float thick() { return G.dt * G.drag / (G.h * G.h); }

/// What is about a face: its own weight and the eleven parts in which the liquid drags on it, each as a sum over faces.
struct Row { uint at[14]; float by[14]; float diag, given; };
/// The row of face c across a: whose speeds count for how much. One that lies in a wall, or in no liquid, has none.
Row rowOf(uint slot, int a, int3 c) {
    Row r;
    for (int i = 0; i < 14; i++) r.at[i] = NONE, r.by[i] = 0;
    r.diag = 0, r.given = 0;
    const uint me = slot * 192 + 64 * a + in4(c);
    const uint how = G.faces[me];
    if ((how & (IN_WALL | ALL_WALL)) != 0) return r;
    const float k = thick(), w = G.wall[me];
    r.diag = G.work[slot * 512 + kFaces + 64 * a + in4(c)];
    // Faces in a wall are given; what is parted from it by one drags as the wall does.
    int m = 0;
    for (int u = 0; u < 2; u++) {  // stretching along a: the cells on its two sides
        const int3 o = u != 0 ? c + along(a) : c - along(a), cell = u != 0 ? c : c - along(a);
        const float v = 2 * k * workAt(slot, 0, cell);
        if (v <= 0) continue;
        r.diag += v;
        const uint s = beside4(slot, o);
        const uint i = s < G.flows ? s * 192 + 64 * a + in4(o) : NONE;
        const bool open = u != 0 ? (how >> a & 1) != 0 : i != NONE && (G.faces[i] >> a & 1) != 0;
        if (i == NONE) { r.diag -= v; continue; }
        if (!open || (G.faces[i] & (IN_WALL | ALL_WALL)) != 0) { r.given += v * (open ? G.wall[i] : w); continue; }
        r.at[m] = i, r.by[m] = v, m++;
    }
    for (int n = 1; n < 3; n++) {  // shearing with b: the edges on its two sides, along the third
        const int b = (a + n) % 3, e = 3 - a - b;
        for (int u = 0; u < 2; u++) {
            const int3 at_ = u != 0 ? c + along(b) : c, o = u != 0 ? c + along(b) : c - along(b);
            const float v = k * workAt(slot, kEdges + 64 * e, at_);
            if (v <= 0) continue;
            const uint s = beside4(slot, o);
            const uint i = s < G.flows ? s * 192 + 64 * a + in4(o) : NONE;
            if (i == NONE) continue;
            // The two across it, of the other direction: at the edge, and one back along a.
            const int3 p1 = at_, p0 = at_ - along(a);
            const uint s1 = beside4(slot, p1), s0 = beside4(slot, p0);
            const uint i1 = s1 < G.flows ? s1 * 192 + 64 * b + in4(p1) : NONE, i0 = s0 < G.flows ? s0 * 192 + 64 * b + in4(p0) : NONE;
            const bool open = u != 0 ? (how >> b & 1) != 0 : (G.faces[i] >> b & 1) != 0;
            const bool across = i1 != NONE && i0 != NONE && (G.faces[i0] >> a & 1) != 0;
            r.diag += v;
            if (!open) { r.given += v * w; continue; }
            if ((G.faces[i] & (IN_WALL | ALL_WALL)) != 0) r.given += v * G.wall[i]; else r.at[m] = i, r.by[m] = v, m++;
            if (!across) continue;
            const float t = u != 0 ? v : -v;  // of the edge above it takes, of that below it gives
            if ((G.faces[i1] & (IN_WALL | ALL_WALL)) != 0) r.given += t * G.wall[i1]; else r.at[m] = i1, r.by[m] = t, m++;
            if ((G.faces[i0] & (IN_WALL | ALL_WALL)) != 0) r.given -= t * G.wall[i0]; else r.at[m] = i0, r.by[m] = -t, m++;
        }
    }
    return r;
}
groupshared float gCell[64], gEdge[192], gLeft[192], gGot[192], gDiag[192];  // of a brick: how much liquid drags in each cell, and about each edge
groupshared uint gHow[192];
bool openTo(int i, int a) { return (gHow[i] >> a & 1) != 0; }
/// What is left, by each brick alone: there and back over the faces' six kinds, two of each direction, so that a drag that reaches over several cells in a step
/// is found in few rounds. The one half the other's mirror image, as the solve needs it. P.b 1: goes on first along the way by what the last round said, and makes the next way.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqAlone(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows || G.num[6] != 0) return;
    const float k = thick(), b = G.num[3], t = G.num[2];
    gCell[li] = 2 * k * G.work[slot * 512 + li];
    for (int a = 0; a < 3; a++) {
        const uint i = 64 * a + li, me = slot * 192 + i;
        const float d = diagonal()[me];
        gDiag[i] = d, gGot[i] = 0, gLeft[i] = 0, gEdge[i] = k * G.work[slot * 512 + kEdges + i], gHow[i] = G.faces[me];
        if (d <= 0) continue;
        float left = G.u1[me];
        if (P.b != 0) {
            const float p = found()[me] + (b != 0 ? b * way()[me] : 0), q = turned()[me] + (b != 0 ? b * its()[me] : 0);
            way()[me] = p, its()[me] = q, G.u0[me] += t * p, G.u1[me] = left = left - t * q;
        }
        gLeft[i] = left;
    }
    GroupMemoryBarrierWithGroupSync();
    const int3 c = un4(li);
    const int odd = (c.x + c.y + c.z) & 1, m = int(li);
    static const int kStep[3] = { 1, 4, 16 };
    for (int n = 0; n < 11; n++) {
        const int now = n < 6 ? n : 10 - n, a = now / 2, me = 64 * a + m, A = kStep[a];
        if ((now & 1) == odd && gDiag[me] > 0) {
            float s = gLeft[me];
            // The stretching of the cells on its two sides, then the shearing about the edges on its four.
            if (c[a] < 3 && openTo(me, a)) s += gCell[m] * gGot[me + A];
            if (c[a] > 0 && openTo(me - A, a)) s += gCell[m - A] * gGot[me - A];
            for (int j = 1; j < 3; j++) {
                const int b = (a + j) % 3, B = kStep[b], e = 64 * (3 - a - b), o = 64 * b + m;
                if (c[b] > 0 && openTo(me - B, b)) {
                    const float v = gEdge[e + m];
                    s += v * gGot[me - B];
                    if (c[a] > 0 && openTo(o - A, a)) s += v * (gGot[o - A] - gGot[o]);
                }
                if (c[b] < 3 && openTo(me, b)) {
                    const float v = gEdge[e + m + B];
                    s += v * gGot[me + B];
                    if (c[a] > 0 && openTo(o + B - A, a)) s += v * (gGot[o + B] - gGot[o + B - A]);
                }
            }
            gGot[me] = s / gDiag[me];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    for (uint i = li; i < 192; i += 64) found()[slot * 192 + i] = gGot[i];
}
groupshared float3 gT[192];
/// P.a 0: the rows' diagonal, and what is asked less what the speeds as they are give already. 1: what lqAlone made of what is left, by the equations, and the
/// brick's parts of the round's sums (liquid_solve.slang, lqApply); the most that is left, as a speed.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqDrag(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows || (G.num[6] != 0 && P.a != 0)) return;
    const int3 c = un4(li);
    [loop] for (int a = 0; a < 3; a++) {
        const uint me = slot * 192 + 64 * a + li;
        const Row r = rowOf(slot, a, c);
        const bool there = r.diag > 1e-3 * (1 + 8 * thick());  // next to none there: what rounding leaves would never be little enough
        float s = 0;
        for (int i = 0; i < 14; i++) if (r.at[i] != NONE) s += r.by[i] * (P.a == 0 ? G.u0[r.at[i]] : found()[r.at[i]]);
        float3 v = 0;
        if (P.a == 0) {
            diagonal()[me] = there ? r.diag : 0;
            G.u1[me] = there ? ((float*)G.known0)[me] + r.given - r.diag * G.u0[me] + s : 0;
        } else if (there) {
            const float left = G.u1[me], y = found()[me], w = r.diag * y - s;
            turned()[me] = w, v = float3(y * left, y * w, abs(left / r.diag));
        }
        gT[64 * a + li] = v;
    }
    if (P.a == 0) return;
    GroupMemoryBarrierWithGroupSync();
    if (li != 0) return;
    float3 s = 0;
    for (uint i = 0; i < 192; i++) s = float3(s.xy + gT[i].xy, max(s.z, gT[i].z));
    for (uint k = 0; k < 3; k++) G.dots[3 * slot + k] = s[k];
}
