// Contact of a cloth with itself and with bodies. Once a period: which points and faces, edges and edges can meet on their
// straight ways (clothFind). In every small step: how deep each pair is and what pushes and rubs it (clothTouch), added as
// whole numbers. Before a step: where a body's skin has folded into itself and is no obstacle (clothFolded).
#include "cloth_scene.slang"

// ---- Which tiles come near -------------------------------------------------------------------------------------------

bool meet(Box a, Box b, float m) {  // two boxes that move and grow evenly
    const float3 al0 = of(a.lo0), ah0 = of(a.hi0), al1 = of(a.lo1), ah1 = of(a.hi1), bl0 = of(b.lo0), bh0 = of(b.hi0), bl1 = of(b.lo1), bh1 = of(b.hi1);
    float t0 = 0, t1 = 1;
    for (int k = 0; k < 3; k++) for (int s = 0; s < 2; s++) {
        const float p = (s == 0 ? ah0[k] - bl0[k] : bh0[k] - al0[k]) + m, q = (s == 0 ? ah1[k] - bl1[k] : bh1[k] - al1[k]) + m;
        if (p < 0 && q < 0) return false;
        if (p < 0) t0 = max(t0, p / (p - q));
        else if (q < 0) t1 = min(t1, p / (p - q));
    }
    return t0 <= t1;
}
groupshared float3 gx[256];
groupshared float3 gv[256];

[shader("compute")]
[numthreads(1, 1, 1)]
void clothBoxes(uint i : SV_DispatchThreadID) {
    if (i >= G.tileN) return;
    const Tile t = tileAt(i);
    const float T = G.dt * G.subs;
    float3 lo0 = 1e30, hi0 = -1e30, lo1 = 1e30, hi1 = -1e30, sum = 0;
    float loose = 0;
    for (uint k = 0; k < t.own + t.rim; k++) {
        const uint v = k < t.own ? t.own0 + k : G.rim[t.rim0 + k - t.own];
        gx[k] = placeOf(v), gv[k] = going(v), loose = max(loose, looseness(v));
    }
    for (uint k = 0; k < t.otris; k++) {
        const uint3 e = bytes3(G.otri[t.otri0 + k]);
        sum += cross(gx[e.y] - gx[e.x], gx[e.z] - gx[e.x]);
        for (int c = 0; c < 3; c++) {
            const float3 x = gx[e[c]], y = x + T * gv[e[c]];
            lo0 = min(lo0, x), hi0 = max(hi0, x), lo1 = min(lo1, y), hi1 = max(hi1, y);
        }
    }
    for (uint k = 0; k < t.own; k++) {
        const float3 x = gx[k], y = x + T * gv[k];
        lo0 = min(lo0, x), hi0 = max(hi0, x), lo1 = min(lo1, y), hi1 = max(hi1, y);
    }
    const float3 axis = normalize(sum + 1e-30);
    float cone = 1;
    for (uint k = 0; k < t.otris; k++) {
        const uint3 e = bytes3(G.otri[t.otri0 + k]);
        cone = min(cone, dot(axis, normalize(cross(gx[e.y] - gx[e.x], gx[e.z] - gx[e.x]) + 1e-30)));
    }
    if (!all(abs(lo0) < 1e5) || !all(abs(hi0) < 1e5) || !all(abs(lo1) < 1e5) || !all(abs(hi1) < 1e5)) lo0 = lo1 = 1e30, hi0 = hi1 = -1e30;  // no numbers: near nothing, not near everything
    Box b;
    b.lo0 = to(lo0), b.hi0 = to(hi0), b.lo1 = to(lo1), b.hi1 = to(hi1), b.axis = to(axis), b.cone = cone, b.loose = loose;
    G.boxes[i] = b;
}

bool beside(uint a, uint b) {
    for (uint k = 0; k < 16; k++)
        if (G.near[16 * a + k] == b) return true;
    return false;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void clothPairs(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const uint a = P.first + gid.x;
    if (a >= G.clothTiles) return;
    const Box A = G.boxes[a];
    for (uint b = a + l; b < min(G.tileN, 65536); b += 64) {
        const Box B = G.boxes[b];
        if (!meet(A, B, G.gap + A.loose + B.loose)) continue;
        // A piece that is nearly flat can't touch itself, nor its neighbour if both together are.
        if (a == b && A.cone > .5) continue;
        if (b < G.clothTiles && a != b && dot(of(A.axis), of(B.axis)) > .8 && A.cone > .75 && B.cone > .75 && beside(a, b)) continue;
        uint at;
        InterlockedAdd(G.count[0], 1u, at);
        if (at < G.maxPairs) G.pairs[2 * at] = a, G.pairs[2 * at + 1] = b;
    }
}
static const uint kAcross = 65535;  // groups along one axis of a dispatch: some cards take no more
uint inRows(uint2 id) { return id.x + 64 * kAcross * id.y; }
// P.which 0: the pairs of tiles are known; 1: those of points and faces, edges and edges.
[shader("compute")]
[numthreads(1, 1, 1)]
void clothArgs() {
    const uint o = 4 * P.which, all = P.which == 0 ? G.count[0] : G.count[7];
    // What the step goes on to after something ran over or strayed is no cloth, and says nothing of how long a list has to be.
    const bool over = G.count[1] > G.maxPairs || G.count[2] > G.maxHits || (G.count[3] != 0 && G.subs > 1);  // periods of one step are taken as they come
    const uint groups = over ? 0 : P.which == 0 ? min(all, G.maxPairs) : (min(all, G.maxHits) + 63) / 64;
    G.turns[o] = min(groups, kAcross), G.turns[o + 1] = max((groups + kAcross - 1) / kAcross, 1), G.turns[o + 2] = 1;
    if (!over) G.count[1 + P.which] = max(G.count[1 + P.which], all);
    G.count[P.which == 0 ? 7 : 0] = 0;
}

// ---- Which points and faces, edges and edges -------------------------------------------------------------------------

float3 onFace(float3 p, float3 a, float3 b, float3 c) {  // the shares of the closest place
    const float3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return float3(1, 0, 0);
    const float3 bp = p - b;
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return float3(0, 1, 0);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        const float v = d1 / (d1 - d3);
        return float3(1 - v, v, 0);
    }
    const float3 cp = p - c;
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return float3(0, 0, 1);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        const float w = d2 / (d2 - d6);
        return float3(1 - w, 0, w);
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return float3(0, 1 - w, w);
    }
    // These are differences of fourth powers of the sides, which on a face two metres long are millimetres off. The rest of the
    // way, along the face, is small and so told exactly.
    float v = vb / (va + vb + vc), w = vc / (va + vb + vc);
    const float3 n = cross(ab, ac), r = ap - v * ab - w * ac;
    v = max(v + dot(cross(r, ac), n) / dot(n, n), 0), w = max(w + dot(cross(ab, r), n) / dot(n, n), 0);
    if (!(v + w < 1)) return v + w > 1 ? float3(0, v / (v + w), w / (v + w)) : float3(0, .5, .5);  // beside it after all, and a sliver has no inside
    return float3(1 - v - w, v, w);
}
float2 onEdges(float3 a, float3 b, float3 c, float3 d) {
    const float3 u = b - a, v = d - c, r = a - c;
    const float A = dot(u, u), E = dot(v, v), f = dot(v, r), c1 = dot(u, r), B = dot(u, v), den = A * E - B * B;
    float s = den > 1e-9 * A * E ? saturate((B * f - c1 * E) / den) : .5, t = (B * s + f) / E;
    if (t < 0) t = 0, s = saturate(-c1 / A);
    else if (t > 1) t = 1, s = saturate((B - c1) / A);
    else if (s > 0 && s < 1 && den > 1e-4 * A * E) {  // as in onFace
        const float3 d = r + u * s - v * t;
        const float ud = dot(u, d), vd = dot(v, d);
        s = saturate(s + (B * vd - E * ud) / den), t = saturate(t + (A * vd - B * ud) / den);
    }
    return float2(s, t);
}

groupshared uint gName[256];
groupshared float3 hx[256];
groupshared float3 hv[256];
groupshared uint hName[256];
groupshared uint gList[768];  // of tile A and B: points, faces, edges that reach the other's box
groupshared uint hList[768];
groupshared uint gMany[3];
groupshared uint hMany[3];

bool gone(uint v) { return v >= G.base && G.away[v - G.base] != 0; }
bool reach(float3 lo, float3 hi, float3 lo1, float3 hi1, Box o, float m) {
    Box a;
    a.lo0 = to(lo), a.hi0 = to(hi), a.lo1 = to(lo1), a.hi1 = to(hi1), a.axis = to(0), a.cone = 0, a.loose = 0;
    return meet(a, o, m);
}
void add(uint4 k) {
    uint at;
    InterlockedAdd(G.count[7], 1u, at);
    if (at >= G.maxHits) return;
    Contact c;
    c.a = k.x, c.b = k.y, c.c = k.z, c.d = k.w, c.rub = to(0);
    list()[at] = c;
}
float fastest(float3 a, float3 b) { return dot(a - b, a - b); }
void pointFace(uint p, float3 x, float3 vx, uint3 f, float3 A, float3 B, float3 C, float3 va, float3 vb, float3 vc) {
    if (any(f == p)) return;
    if (p >= G.cloth && f.x >= G.cloth) return;
    if (gone(p) || gone(f.x) || gone(f.y) || gone(f.z)) return;
    const float r = G.gap + looseness(p) + max(looseness(f.x), max(looseness(f.y), looseness(f.z)));
    const float3 q = onFace(x, A, B, C), d = x - (A * q.x + B * q.y + C * q.z);
    const float go = G.dt * G.subs * sqrt(max(fastest(vx, va), max(fastest(vx, vb), fastest(vx, vc))));
    if (dot(d, d) > (r + go) * (r + go)) return;
    add(uint4(p, f));
}
void edgeEdge(uint2 e, uint2 f, float3 A, float3 B, float3 C, float3 D, float3 va, float3 vb, float3 vc, float3 vd) {
    if (e.x == f.x || e.x == f.y || e.y == f.x || e.y == f.y) return;
    if (e.x >= G.cloth && f.x >= G.cloth) return;
    if (gone(e.x) || gone(e.y) || gone(f.x) || gone(f.y)) return;
    const float2 s = onEdges(A, B, C, D);
    const float r = G.gap + max(looseness(e.x), looseness(e.y)) + max(looseness(f.x), looseness(f.y));
    const float3 n = lerp(A, B, s.x) - lerp(C, D, s.y);
    const float go = G.dt * G.subs * sqrt(max(max(fastest(va, vc), fastest(va, vd)), max(fastest(vb, vc), fastest(vb, vd))));
    if (dot(n, n) > (r + go) * (r + go)) return;
    add(uint4(e.x | 0x80000000u, e.y, f));
}
[shader("compute")]
[numthreads(64, 1, 1)]
void clothFind(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const uint ta = G.pairs[2 * gid.x], tb = G.pairs[2 * gid.x + 1];
    const Tile a = tileAt(ta), b = tileAt(tb);
    const Box ba = G.boxes[ta], bb = G.boxes[tb];
    const float T = G.dt * G.subs, m = G.gap + ba.loose + bb.loose;
    const bool same = ta == tb;
    if (l < 3) gMany[l] = 0, hMany[l] = 0;
    for (uint i = l; i < a.own + a.rim; i += 64) {
        const uint v = i < a.own ? a.own0 + i : G.rim[a.rim0 + i - a.own];
        gx[i] = placeOf(v), gv[i] = going(v), gName[i] = v;
    }
    for (uint i = l; i < b.own + b.rim; i += 64) {
        const uint v = i < b.own ? b.own0 + i : G.rim[b.rim0 + i - b.own];
        hx[i] = placeOf(v), hv[i] = going(v), hName[i] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    uint at;
#define TAKE(X, V, L, N, t, o)                                                                                                     \
    for (uint i = l; i < t.own; i += 64) {                                                                                         \
        const float3 x = X[i], y = x + T * V[i];                                                                                   \
        if (reach(x, x, y, y, o, m)) { InterlockedAdd(N[0], 1u, at); L[at] = i; }                                                  \
    }                                                                                                                              \
    for (uint i = l; i < t.otris; i += 64) {                                                                                       \
        const uint3 e = bytes3(G.otri[t.otri0 + i]);                                                                               \
        const float3 p = X[e.x], q = X[e.y], r = X[e.z], p1 = p + T * V[e.x], q1 = q + T * V[e.y], r1 = r + T * V[e.z];            \
        if (reach(min(p, min(q, r)), max(p, max(q, r)), min(p1, min(q1, r1)), max(p1, max(q1, r1)), o, m)) {                       \
            InterlockedAdd(N[1], 1u, at); L[256 + at] = i;                                                                         \
        }                                                                                                                          \
    }                                                                                                                              \
    for (uint i = l; i < t.oedges; i += 64) {                                                                                      \
        const uint e = half(G.oedge, t.oedge0 + i);                                                                                \
        const float3 p = X[e & 255], r = X[e >> 8], p1 = p + T * V[e & 255], r1 = r + T * V[e >> 8];                               \
        if (reach(min(p, r), max(p, r), min(p1, r1), max(p1, r1), o, m)) { InterlockedAdd(N[2], 1u, at); L[512 + at] = i; }        \
    }
    TAKE(gx, gv, gList, gMany, a, bb)
    TAKE(hx, hv, hList, hMany, b, ba)
#undef TAKE
    GroupMemoryBarrierWithGroupSync();
    for (uint k = l; k < gMany[0] * hMany[1]; k += 64) {
        const uint i = gList[k / hMany[1]];
        const uint3 e = bytes3(G.otri[b.otri0 + hList[256 + k % hMany[1]]]);
        pointFace(gName[i], gx[i], gv[i], uint3(hName[e.x], hName[e.y], hName[e.z]), hx[e.x], hx[e.y], hx[e.z], hv[e.x], hv[e.y], hv[e.z]);
    }
    if (!same) for (uint k = l; k < hMany[0] * gMany[1]; k += 64) {
        const uint i = hList[k / gMany[1]];
        const uint3 e = bytes3(G.otri[a.otri0 + gList[256 + k % gMany[1]]]);
        pointFace(hName[i], hx[i], hv[i], uint3(gName[e.x], gName[e.y], gName[e.z]), gx[e.x], gx[e.y], gx[e.z], gv[e.x], gv[e.y], gv[e.z]);
    }
    for (uint k = l; k < gMany[2] * hMany[2]; k += 64) {
        const uint i = gList[512 + k / hMany[2]], j = hList[512 + k % hMany[2]];
        if (same && i >= j) continue;
        const uint p = half(G.oedge, a.oedge0 + i), q = half(G.oedge, b.oedge0 + j);
        const uint2 e = uint2(p & 255, p >> 8), f = uint2(q & 255, q >> 8);
        edgeEdge(uint2(gName[e.x], gName[e.y]), uint2(hName[f.x], hName[f.y]), gx[e.x], gx[e.y], hx[f.x], hx[f.y], gv[e.x], gv[e.y], hv[f.x], hv[f.y]);
    }
}

// ---- What a pair does in a small step --------------------------------------------------------------------------------

static const float kParts = .02;   // metres a second: cloth doesn't bounce, and a pair that parts so fast is pushed no more
static const float kSlows = .005;  // seconds: how much of a rub's speed is lost beside stiff bodies

// As much as goes into 32 bits when all the pairs that a point is in push it one way: a sum that ran over would push it the other way.
float mostOf(uint v) { return 2.1e9 / max(G.among[v], 1); }
// A push that is more is put down in two parts, what it has of whole 65536ths and the rest, and so no sum is another for it.
void give(uint v, float3 f) {
    const float share = mostOf(v), most = G.among[v] > 30000 ? share : 5e8;  // of so many even the parts would not fit
    const int3 q = int3(round(clamp(f / G.quantum, -most, most)));
    const bool parts = any(abs(q) > int(share));
    for (int k = 0; k < 3; k++) {
        InterlockedAdd(G.F[4 * v + k], parts ? q[k] & 0xFFFF : q[k]);
        if (parts) InterlockedAdd(G.wide[3 * v + k], q[k] >> 16);
    }
    if (parts) InterlockedAdd(G.F[4 * v + 3], kWide);
}
float3 skin(uint v) {  // which way it faces at a point, of a body
    float3 n = 0;
    for (uint j = G.foff[v], e = min(G.foff[v + 1], j + 64); j < e; j++) {
        const uint f = 3 * G.fgat[j];
        const float3 a = placeOf(G.faces[f]);
        n += cross(placeOf(G.faces[f + 1]) - a, placeOf(G.faces[f + 2]) - a);
    }
    return normalize(n + 1e-30);
}
/// What a pair does that a stiff body may lean on, or that lies between two. Such a body weighs ten thousand times what a point of cloth does, and
/// so the push hangs on nothing but how near the two are and how fast they part, never on how many push or how long a step is: whatever a body is given
/// by that comes out of nothing. It grows without end as they come together, and carries any load. And the points of the cloth give way to it as far
/// as they would by the step's end (`eases`), not as they do at its beginning: one that is held between a cup and a table swings a hundred times in a step.
void between(uint4 id, float4 c, float3 n, float dist, float3 v[4], float4 w, inout float3 rub, uint o, float3 q, float bare) {
    const bool body = o != ~0u, free = body && G.waits == 0 && freeOf(G.stiff, o);
    float iw = 0, yields = 0, mu = G.mu;
    for (int j = 0; j < 4; j++)
        if (id[j] < G.cloth) iw += c[j] * c[j] * (w[j] > 0 ? w[j] : 1 / G.mass);  // one that is held bears as the others do
    float3 arm = 0;
    Body b;
    if (body) {
        b = G.stiff.body[o];
        mu = sqrt(mu * b.mu);
        arm = q;
        if (free) {
            const float3 l = twistOf(o, arm, n);
            yields = b.im + dot(l * l, of(b.ii));
        }
    }
    const bool fixed = body || id.x >= G.cloth || id.w >= G.cloth;
    const float h = G.dt, gap = G.gap, A = bare * G.hard / (G.beat * G.beat) / (iw + yields);
    const float3 rv = v[0] * c.x + v[1] * c.y + v[2] * c.z + v[3] * c.w;
    const float vn = dot(rv, n), near = clamp(.25 * gap / max(dist, 1e-5 * gap), 1, dist > 0 ? 1e4 : 6);
    const float3 vt = rv - vn * n;
    // What slides past an edge comes and goes across it as fast as it slides. What it was pushed back by as it came it has to get as it goes, or every
    // row of a cloth that is pulled from under a cup would drag the cup along.
    const float parts = kParts + length(vt);
    const float f0 = A * near * min(gap - dist, 3 * gap), f = f0 * (1 - saturate(vn / parts)), K = near > 1 && dist > 0 ? A * near * gap / dist : A;
    rub = rub - n * dot(rub, n) + h * vt;
    // A spring that has gone a quarter of the gap when it slides, whatever the load; what it loses lets a body come to rest on it.
    const float limit = mu * f, hold = max(.125 * A, 4 * limit / gap), slow = hold * kSlows;
    float3 drag = hold * rub + slow * vt;
    const float s = length(drag), slips = s > limit ? limit / s : 1;
    drag *= slips;
    if (slips < 1) rub = drag / hold;
    const float3 push = n * f - drag;
    const float across = vn < parts ? h * h * K + h * f0 / max(parts, parts - vn) : 0, along = h * (h * hold + slow) * slips;
    const float unit = 1 / (G.mass * kEase);
    for (int j = 0; j < 4; j++) {
        if (w[j] <= 0) {
            if (id[j] < G.cloth && G.tied[id[j]] != 0) {  // it hands that on to the body that it is tied to, and with that how fast it makes it swing
                give(id[j], push * c[j]);
                const Pin p = G.pins[min(G.tied[id[j]], G.pinN) - 1];
                swings(p.led & 0x7FFFFFFF, armTo(of(p.at), p.led & 0x7FFFFFFF), n, (K + hold) * c[j] * c[j]);
            }
            continue;
        }
        give(id[j], push * c[j]);
        const float much = abs(c[j]) * (fixed ? 1 : 2) * unit, more = min(mostOf(id[j]), 1e9), a = much * along, d = much * (across - along);
        const float e[6] = { a + d * n.x * n.x, a + d * n.y * n.y, a + d * n.z * n.z, d * n.x * n.y, d * n.x * n.z, d * n.y * n.z };
        const float most = max(e[0], max(e[1], e[2])), by = most > more ? more / most : 1;
        for (uint k = 0; k < 6; k++) InterlockedAdd(G.eases[6 * id[j] + k], int(round(e[k] * by)));
    }
    if (!body) return;
    InterlockedMax(G.stiff.stirred[o], 1u);
    if (!free) return;
    const float reach = G.stiff.shapes[b.shape].reach * b.size;
    swings(o, arm, n, K + hold);
    const float3 back3 = id.x >= G.cloth ? push : -push;
    giveBody(o, back3 * b.im, twistOf(o, arm, back3) * of(b.ii) * reach);
}
void touched<let Both : bool>(uint2 id2) {
    const uint i = inRows(id2);
    if (i >= min(G.count[7], G.maxHits)) return;
    Contact* L = list();
    State* S = now();
    const Contact k = L[i];
    const bool edges = (k.a >> 31) != 0;
    const uint4 id = uint4(k.a, k.b, k.c, k.d) & 0x7FFFFFFFu;
    const float3 o = placeOf(id.x);
    float3 x[4], v[4];
    float4 w;
    uint most = 1, stiff = ~0u;
    float3 arms[4];
    for (int j = 0; j < 4; j++) {
        if (Both && id[j] >= G.cloth && stiffAt(id[j])) {
            stiff = holdOf(id[j] - G.base), arms[j] = armOf(id[j], stiff);
            v[j] = speedOf(stiff) + cross(spinOf(stiff), arms[j]);
            x[j] = (of(G.stiff.bodies[stiff].X) - o) + of(G.stiff.bodies[stiff].u) + arms[j], w[j] = 0;
            continue;
        }
        const State s = S[id[j]];
        const bool body = id[j] >= G.cloth;
        v[j] = of(s.v), x[j] = (placeOf(id[j]) - o) + of(s.u) + (body ? v[j] * (G.dt * P.sub) : float3(0));
        w[j] = body ? 0 : G.w[id[j]];
        if (!body) most = max(most, G.many[id[j]]);
    }
    float4 c;  // the pair's place is the sum of c times x
    float3 n;  // across it
    bool within, aligned = false;
    if (edges) {
        const float2 s = onEdges(x[0], x[1], x[2], x[3]);
        const float3 e = x[1] - x[0], f = x[3] - x[2];
        c = float4(1 - s.x, s.x, s.y - 1, -s.y), n = cross(e, f), within = all(s > 0) && all(s < 1);
        aligned = dot(n, n) < .01 * dot(e, e) * dot(f, f);  // nearly parallel: across them says nothing and turns over
    } else {
        const float3 q = onFace(x[0], x[1], x[2], x[3]);
        c = float4(1, -q), n = cross(x[2] - x[1], x[3] - x[1]), within = all(q > 0);
    }
    const bool known = (k.c >> 31) != 0;
    if (!within || aligned) {
        if (known) L[i].b = id.y, L[i].c = id.z;
        if (edges && !within) return;  // a point beside an edge is its faces' business
    }
    const float3 d = x[0] * c.x + x[1] * c.y + x[2] * c.z + x[3] * c.w;
    const float nn = dot(n, n);
    float dist;
    if (within && !aligned && nn > 1e-24) {
        n /= sqrt(nn);
        float side = (k.b >> 31) != 0 ? -1 : 1;
        if (!known) {
            side = !edges && id.y >= G.cloth && !openAt(id.y) ? 1 : dot(n, d) < 0 ? -1 : 1;  // a closed body's faces look outward
            const uint2 on = id.x < G.cloth ? id.zw : edges ? id.xy : id.xx;
            if ((edges || id.x >= G.cloth) && on.x >= G.cloth && !openAt(on.x)) {  // and so do its edges and points, where it is clear which way that is
                const float faces = dot(n, normalize(skin(on.x) + skin(on.y) + 1e-20)) * (id.x >= G.cloth ? -1 : 1);
                if (abs(faces) > .3) side = sign(faces);
            }
            L[i].b = id.y | (side < 0 ? 0x80000000u : 0), L[i].c = id.z | 0x80000000u;
        }
        n *= side, dist = dot(n, d);
        // Further behind a body's face is the other side of a thin plate, and not a place that anything got to.
        if (dist < (id.x >= G.cloth || id.w >= G.cloth ? -1 : -6) * G.gap) return;
    } else {
        dist = length(d);
        if (dist < 1e-9) return;
        n = d / dist;
    }
    const bool body = id.x >= G.cloth || id.w >= G.cloth, across = within && !aligned && nn > 1e-24, lost = body && across && dist < 0;
    // Where a cloth is tied to a body it lies on that one's skin, or right between that and the next, which touch each other by themselves: there it is no
    // more than a mark on the body. The nearer a place is to that the less it is pushed, and the less its other points move it as they go.
    float bare = 1;  // the part of it that is tied to none
    if (Both && body) {
        float own = 0, tied = 0;
        for (int j = 0; j < 4; j++) {
            if (id[j] >= G.cloth) continue;
            own += abs(c[j]);
            if (w[j] <= 0 && G.tied[id[j]] != 0) tied += abs(c[j]);
        }
        bare = 1 - tied / max(own, 1e-9);
        if (bare <= 1e-3) {
            if (any(of(k.rub) != 0)) L[i].rub = to(0);
            return;
        }
    }
    const float room = (lost ? .1 * G.gap : across ? min(abs(dist), length(d)) : length(d)) / bare;
    if (room < 2 * G.gap) {
        const bool a = id.x >= G.cloth, b = id.w >= G.cloth;
        const uint r = uint(room / (G.gap * 1e-6)) + 8, kind = a || b ? 0 : 1;  // nothing is ever held for good
        float3 goes = 0;
        float much = 0;
        if (a || b || room < .5 * G.gap) {  // how the body goes, or the two sides together; what is nearest counts most
            float3 of0 = 0, of1 = 0;
            for (int j = 0; j < 4; j++)
                if (c[j] > 0) of0 += c[j] * v[j]; else of1 -= c[j] * v[j];
            goes = a ? of0 : b ? of1 : .5 * (of0 + of1);
            if (lost) goes += n * ((a ? -.045 : .045) * G.gap / G.dt);  // what did get into a body comes out, and goes no further in
            much = clamp(G.gap * G.gap / max(room * room, 1e-20), 1, 100);
        }
        const float3 spin = Both && stiff != ~0u ? spinOf(stiff) : float3(0);
        float* W = (a || b) && !(Both && stiff != ~0u) ? G.swing + 9 * holdOf(id[a ? 0 : 3] - G.base) : G.swing;
        const float3 q = a ? x[0] * c.x + (edges ? x[1] * c.y : 0) : -(x[3] * c.w + x[2] * c.z + (edges ? 0 : x[1] * c.y));  // where the body is touched
        for (int j = 0; j < 4; j++)
            if (id[j] < G.cloth) {
                InterlockedMin(G.room[2 * id[j] + kind], r);
                if (much == 0) continue;
                float3 there = goes;
                if (Both && stiff != ~0u) there += cross(spin, x[j] - q);
                else if (a || b) there += float3(dot(float3(W[0], W[1], W[2]), x[j] - q), dot(float3(W[3], W[4], W[5]), x[j] - q), dot(float3(W[6], W[7], W[8]), x[j] - q));
                const float quick = min(100, mostOf(id[j]) * kRide / 100);
                const int4 ride = int4(int3(round(clamp(there, -quick, quick) / kRide * much)), int(much * 100));
                for (int e = 0; e < 4; e++) InterlockedAdd(G.ride[8 * id[j] + 4 * kind + e], ride[e]);
            }
    }
    // A point's share is by all the pairs about to push it, so that they don't all push with full force in the step they meet.
    if (dist < 1.25 * G.gap)
        for (int j = 0; j < 4; j++)
            if (id[j] < G.cloth) InterlockedAdd(G.F[4 * id[j] + 3], 1);
    float3 rub = of(k.rub);
    if (dist >= G.gap) {
        if (any(rub != 0)) L[i].rub = to(0);
        return;
    }
    if (Both) {
        float3 at = 0;  // where the body is touched, from its middle
        if (stiff != ~0u)
            for (int j = 0; j < 4; j++)
                if (id[j] >= G.cloth) at += abs(c[j]) * arms[j];
        between(id, c, n, dist, v, w, rub, stiff, at, bare);
        L[i].rub = to(rub);
        return;
    }
    // The pair is as heavy as what it takes to part it. But no point of it is ever to go faster than the pair is to part: where all its
    // others are held and the place lies close by one of them, it would be thrown as many times as far as its share is small.
    const float4 part = abs(c) * w;
    const float iw = max(dot(c * c, w), max(max(part.x, part.y), max(part.z, part.w)));
    if (iw <= 0) return;
    const float me = 1 / iw, share = min(1, 4. / most);
    const float3 rv = v[0] * c.x + v[1] * c.y + v[2] * c.z + v[3] * c.w;
    const float vn = dot(rv, n);
    // Cloth doesn't bounce: a pair that parts at 2 cm a second is pushed no more.
    const float back = 1 - saturate(vn / .02), near = clamp(.25 * G.gap / max(dist, 1e-3 * G.gap), 1, body && dist > 0 ? 100 : 6);
    const float f = max(0, share * me / G.dt * (back * G.hard / G.dt * near * min(G.gap - dist, 3 * G.gap) - G.soak * vn));
    // What rubs holds: a spring from where the pair stuck, and a little damping; past friction's limit it slides and the
    // spring goes along.
    const float3 vt = rv - vn * n;
    const float hold = .125 * G.hard * share * me / (G.dt * G.dt), slow = .2 * share * me / G.dt, limit = G.mu * f;
    rub = rub - n * dot(rub, n) + G.dt * vt;
    float3 drag = hold * rub + slow * vt;
    const float s = length(drag);
    if (s > limit) drag *= limit / s, rub = drag / hold;
    L[i].rub = to(rub);
    const float3 push = n * f - drag;
    for (int j = 0; j < 4; j++)
        if (w[j] > 0) give(id[j], push * c[j]);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void clothTouch(uint2 id2 : SV_DispatchThreadID) { touched<false>(id2); }
[shader("compute")]
[numthreads(64, 1, 1)]
void clothTouchBoth(uint2 id2 : SV_DispatchThreadID) { touched<true>(id2); }

// ---- What a pair remembers -------------------------------------------------------------------------------------------
// It goes from period to period by its four points. Which slot it takes hangs on the order, what is found there doesn't.

uint slot(uint4 k) {
    uint h = 0x9E3779B9u;
    for (int j = 0; j < 4; j++) h ^= k[j], h ^= h >> 16, h *= 0x7FEB352Du, h ^= h >> 15, h *= 0x846CA68Bu, h ^= h >> 16;
    return h & (G.tableN - 1);
}
uint4 name(Contact c) { return uint4(c.a, c.b & 0x7FFFFFFFu, c.c & 0x7FFFFFFFu, c.d); }
[shader("compute")]
[numthreads(64, 1, 1)]
void clothRemember(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i >= min(G.count[7], G.maxHits)) return;
    const Contact c = last()[i];
    if (all(of(c.rub) == 0)) return;
    uint h = slot(name(c)), old;
    for (int n = 0; n < 128; n++) {
        InterlockedCompareExchange(G.table[h], 0u, i + 1, old);
        if (old == 0) return;
        h = (h + 1) & (G.tableN - 1);
    }
    G.count[11] = 1;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void clothRecall(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i >= min(G.count[7], G.maxHits)) return;
    const uint4 k = name(list()[i]);
    for (int j = 0; j < 4; j++) {
        const uint v = k[j] & 0x7FFFFFFFu;
        if (v >= G.cloth) continue;
        InterlockedAdd(G.among[v], 1);
        if (G.stiff != nullptr && G.tied[v] != 0) InterlockedAdd(G.stiff.among[G.pins[min(G.tied[v], G.pinN) - 1].led & 0x7FFFFFFF], 1);  // which is told how it swings
    }
    const uint o = (k.x & 0x7FFFFFFFu) >= G.cloth ? k.x & 0x7FFFFFFFu : k.w;
    if (o >= G.cloth && stiffAt(o)) InterlockedAdd(G.stiff.among[holdOf(o - G.base)], 1);
    uint h = slot(k);
    for (int n = 0; n < 128; n++) {
        const uint j = G.table[h];
        if (j == 0) return;
        const Contact c = last()[j - 1];
        if (all(name(c) == k)) {
            list()[i].rub = c.rub;
            return;
        }
        h = (h + 1) & (G.tableN - 1);
    }
}

// ---- Where a body's skin has folded into itself ----------------------------------------------------------------------
// A point is left out if the place P.b.x metres outside of it lies inside the same body: its winding number there, near pieces face by
// face, far ones as one small magnet each. Told before the step, at its beginning and its end (P.which 0 and 1): clothBodies has gone
// over the whole step, so S0 has the way from the one to the other. One body at a time.

uint rank(float x) { const uint b = asuint(x); return (b >> 31) != 0 ? ~b : b | 0x80000000u; }  // in their order as whole numbers
float ranked(uint r) { return asfloat((r >> 31) != 0 ? r & 0x7FFFFFFFu : ~r); }
[shader("compute")]
[numthreads(64, 1, 1)]
void clothSpan(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const uint v = 64 * gid.x + l, u = v < G.cloth ? v : 0;
    gx[l] = placeOf(u) + of(now()[u].u), gv[l] = of(G.way[u]);
    GroupMemoryBarrierWithGroupSync();
    if (l != 0) return;
    float3 low = gx[0], high = gx[0];
    float fast = 0;
    for (uint i = 0; i < 64; i++) low = min(low, gx[i]), high = max(high, gx[i]), fast = max(fast, dot(gv[i], gv[i]));
    for (uint k = 0; k < 3; k++) InterlockedMin(G.span[k], rank(low[k])), InterlockedMax(G.span[3 + k], rank(high[k]));
    InterlockedMax(G.span[6], rank(fast));
}

float3 posed(uint v) { return placeOf(v) + float(P.which) * of(G.S0[v].v); }
uint3 facesOf(Tile t, uint k) {
    const uint3 e = bytes3(G.otri[t.otri0 + k]);
    uint3 v;
    for (int c = 0; c < 3; c++) v[c] = e[c] < t.own ? t.own0 + e[c] : G.rim[t.rim0 + e[c] - t.own];
    return v;
}
[shader("compute")]
[numthreads(1, 1, 1)]
void clothLumps(uint i : SV_DispatchThreadID) {
    const uint k = P.first + i;
    if (k >= min(G.tileN, P.end)) return;
    const Tile t = tileAt(k);
    float3 across = 0, middle = 0;
    float w = 0, r = 0;
    for (uint j = 0; j < t.otris; j++) {
        const uint3 v = facesOf(t, j);
        const float3 a = posed(v.x), b = posed(v.y), c = posed(v.z), n = cross(b - a, c - a) * .5;
        const float s = length(n);
        across += n, middle += (a + b + c) / 3 * s, w += s;
    }
    middle = w > 0 ? middle / w : posed(t.own0);
    for (uint j = 0; j < t.otris; j++) {
        const uint3 v = facesOf(t, j);
        for (int c = 0; c < 3; c++) r = max(r, distance(posed(v[c]), middle));
    }
    Lump l;
    l.n = to(across), l.c = to(middle), l.r = r;
    G.lumps[k] = l;
}
// The body's points from P.sub on, over its tiles from P.first to before P.end. P.c.x: these are the first of them; P.c.y: the last.
[shader("compute")]
[numthreads(64, 1, 1)]
void clothFolded(uint d : SV_DispatchThreadID) {
    const uint i = P.sub + d, v = G.base + i;
    if (i >= G.bodies || G.bodyOf[i] == ~0u) return;
    // Far from where the cloth is or may get to, what the skin does is all the same.
    const float3 a0 = placeOf(v), a1 = a0 + of(G.S0[v].v);
    const float far = .05 + 2 * P.a.x * sqrt(ranked(G.span[6]));
    const float3 low = float3(ranked(G.span[0]), ranked(G.span[1]), ranked(G.span[2])) - far, high = float3(ranked(G.span[3]), ranked(G.span[4]), ranked(G.span[5])) + far;
    if (any(max(a0, a1) < low) || any(min(a0, a1) > high)) {
        G.away[i] = 0;
        return;
    }
    const float3 at = posed(v);
    float3 m = 0;
    for (uint j = G.foff[v], e = min(G.foff[v + 1], j + 64); j < e; j++) {
        const uint f = 3 * G.fgat[j];
        const float3 a = posed(G.faces[f]);
        m += cross(posed(G.faces[f + 1]) - a, posed(G.faces[f + 2]) - a);
    }
    const float3 q = at + m / max(length(m), 1e-20) * P.b.x;
    float w = P.c.x != 0 ? 0 : G.wound[i];
    for (uint o = P.first; o < min(min(G.tileN, P.end), P.first + 65536); o++) {
        const Tile t = tileAt(o);
        const Lump l = G.lumps[o];
        const float3 d = of(l.c) - q;
        const float s = length(d);
        if (s > 3 * l.r) {
            w += dot(of(l.n), d) / (s * s * s);
            continue;
        }
        for (uint j = 0; j < t.otris; j++) {
            const uint3 f = facesOf(t, j);
            const float3 a = posed(f.x) - q, b = posed(f.y) - q, c = posed(f.z) - q;
            const float A = length(a), B = length(b), C = length(c);
            w += 2 * atan2(dot(a, cross(b, c)), A * B * C + dot(a, b) * C + dot(b, c) * A + dot(c, a) * B);
        }
    }
    G.wound[i] = w;
    if (P.c.y == 0) return;
    const uint r = w > 2 * 3.14159265f ? 1 : 0;  // more than half round it
    G.away[i] = P.which == 0 ? r : max(G.away[i], r);
}
