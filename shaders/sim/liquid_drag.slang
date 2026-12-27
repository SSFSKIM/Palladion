// What thick liquids do beside flowing: each part drags on the next. The speeds on the faces are those that leave the least of what they differ
// from what they were, by weight, and of what the liquid's shearing and stretching takes, all of it (Batty and Bridson 2008), so that nothing
// drags on it at the air and it folds and coils; at a wall it stands with the wall. Solved together with the pressure in turns: P.a's
// order is the pressure's own (liquid_solve.slang), and its numbers are counted by the same lqAll.
//
// It lies in what is free at that time: `u0` the speeds, `u1` what is left, `push` the way, the second half of `before` that by the equations, `known1`
// their diagonal, `known0` what is asked of each (liquid_flow.slang, lqAsk).
#include "liquid_scene.slang"

float* way() { return (float*)G.push; }
float* asked() { return G.before + G.flows * 192; }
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
float those(Row r, float* q) {
    float s = 0;
    for (int i = 0; i < 14; i++) if (r.at[i] != NONE) s += r.by[i] * q[r.at[i]];
    return s;
}
groupshared float gT[192];
void told3(uint slot, uint li, float3 v, bool most) {
    gT[li] = v.x, gT[64 + li] = v.y, gT[128 + li] = v.z;
    GroupMemoryBarrierWithGroupSync();
    if (li != 0) return;
    float s = 0;
    for (uint i = 0; i < 192; i++) s = most ? max(s, gT[i]) : s + gT[i];
    G.dots[slot] = s;
}
/// P.a 0: the rows' diagonal, what is asked less what the speeds as they are give already; and the most of it, as a speed. 1: z.r. 2: the way by
/// the equations, and how much of it lies along the way. 3: on along it, and the most that is left. 4: the next way.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqDrag(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    const int3 c = un4(li);
    float3 v = 0;
    if (slot < G.flows && !(G.num[6] != 0 && P.a != 0))
        for (int a = 0; a < 3; a++) {
            const uint me = slot * 192 + 64 * a + li;
            if (P.a == 0) {
                const Row r = rowOf(slot, a, c);
                diagonal()[me] = r.diag > 1e-6 ? r.diag : 0;
                float left = 0;
                if (r.diag > 1e-6) left = ((float*)G.known0)[me] + r.given - r.diag * G.u0[me] + those(r, G.u0);
                G.u1[me] = left, way()[me] = 0;
                v[a] = r.diag > 1e-6 ? abs(left) / r.diag : 0;
                continue;
            }
            const float d = diagonal()[me];
            if (d <= 0) continue;
            if (P.a == 1) v[a] = G.u1[me] * G.u1[me] / d;
            else if (P.a == 2) { const float q = d * way()[me] - those(rowOf(slot, a, c), way()); asked()[me] = q, v[a] = q * way()[me]; }
            else if (P.a == 3) { G.u0[me] += G.num[2] * way()[me]; const float r = G.u1[me] - G.num[2] * asked()[me]; G.u1[me] = r, v[a] = abs(r) / d; }
            else way()[me] = G.u1[me] / d + (G.num[3] != 0 ? G.num[3] * way()[me] : 0);
        }
    if (P.a != 4) told3(min(slot, G.flows - 1), li, v, P.a == 0 || P.a == 3);
}
