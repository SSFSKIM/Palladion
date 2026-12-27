// What thick liquids do beside flowing: each part drags on the next. The speeds on the faces are those that leave the least of what they differ
// from what they were, by weight, and of what the liquid's shearing and stretching takes, all of it (Batty and Bridson 2008), so that nothing
// drags on it at the air and it folds and coils; at a wall it stands with the wall. Solved together with the pressure in turns, by the same rounds
// (liquid_solve.slang), whose numbers the same lqAll counts.
//
// It lies in what is free at that time: `u0` the speeds, `u1` what is left, `push` the way, `known1` the equations' diagonal; `known0` what is asked of each
// (liquid_flow.slang, lqAsk) and then the way by the equations; the second half of `before` what is left, by its diagonal and then by the equations.
#include "liquid_scene.slang"

float* way() { return (float*)G.push; }
float* its() { return (float*)G.known0; }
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
groupshared float3 gT[192];
/// P.a 0: the rows' diagonal, and what is asked less what the speeds as they are give already. 1: on along the way by what the last round said, and the next
/// way. 2: what is left, each by its diagonal, by the equations, and the brick's parts of the round's sums (liquid_solve.slang, lqApply); the most that is left, as a speed.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqDrag(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows || (G.num[6] != 0 && P.a != 0)) return;
    const int3 c = un4(li);
    if (P.a == 1) {
        const float b = G.num[3], t = G.num[2];
        for (int a = 0; a < 3; a++) {
            const uint me = slot * 192 + 64 * a + li;
            const float d = diagonal()[me];
            if (d <= 0) continue;
            const float p = G.u1[me] / d + (b != 0 ? b * way()[me] : 0), q = turned()[me] + (b != 0 ? b * its()[me] : 0);
            way()[me] = p, its()[me] = q, G.u0[me] += t * p, G.u1[me] -= t * q;
        }
        return;
    }
    [loop] for (int a = 0; a < 3; a++) {
        const uint me = slot * 192 + 64 * a + li;
        const Row r = rowOf(slot, a, c);
        const bool there = r.diag > 1e-3 * (1 + 8 * thick());  // next to none there: what rounding leaves would never be little enough
        float s = 0;
        for (int i = 0; i < 14; i++) if (r.at[i] != NONE) {
            const uint k = r.at[i];
            const float d = P.a == 0 ? 1 : diagonal()[k];
            s += r.by[i] * (P.a == 0 ? G.u0[k] : d > 0 ? G.u1[k] / d : 0);
        }
        float3 v = 0;
        if (P.a == 0) {
            diagonal()[me] = there ? r.diag : 0;
            G.u1[me] = there ? ((float*)G.known0)[me] + r.given - r.diag * G.u0[me] + s : 0;
        } else if (there) {
            const float left = G.u1[me], y = left / r.diag, w = left - s;
            turned()[me] = w, v = float3(y * left, y * w, abs(y));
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
