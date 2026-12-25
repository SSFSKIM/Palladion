// Contact. Once a period: which points and faces, edges and edges can meet on their straight ways (find). In every small
// step: how deep each pair is and what pushes and rubs it (touch), added as whole numbers.
#include "scene.slang"
bool meet(Box a, Box b, float m) {                       // two boxes that move and grow evenly
    float t0 = 0, t1 = 1;
    for (int k = 0; k < 3; k++) for (int s = 0; s < 2; s++) {
        const float p = (s == 0 ? a.hi0[k] - b.lo0[k] : b.hi0[k] - a.lo0[k]) + m, q = (s == 0 ? a.hi1[k] - b.lo1[k] : b.hi1[k] - a.lo1[k]) + m;
        if (p < 0 && q < 0) return false;
        if (p < 0) t0 = max(t0, p / (p - q)); else if (q < 0) t1 = min(t1, p / (p - q));
    }
    return t0 <= t1;
}
groupshared float3 gx[256];
groupshared float3 gv[256];
groupshared float3 glo0, ghi0, glo1, ghi1;
[shader("compute")] [numthreads(1, 1, 1)]
void boxes(uint i : SV_DispatchThreadID) {
    if (i >= G.tileN) return;
    const Tile t = tileAt(i); const float T = G.dt * G.subs; let S = now(); Box b; b.lo0 = b.lo1 = 1e30; b.hi0 = b.hi1 = -1e30; b.loose = 0; float3 sum = 0;
    for (uint k = 0; k < t.own + t.rim; k++) { const uint v = k < t.own ? t.own0 + k : G.rim[t.rim0 + k - t.own]; const float3 x = G.X[v]; gx[k] = x; gv[k] = going(v); b.loose = max(b.loose, looseness(v)); }
    for (uint k = 0; k < t.otris; k++) {
        const uint q = G.otri[t.otri0 + k]; const uint3 e = uint3(q, q >> 8, q >> 16) & 255; sum += cross(gx[e.y] - gx[e.x], gx[e.z] - gx[e.x]);
        for (int c = 0; c < 3; c++) { const float3 x = gx[e[c]], y = x + T * gv[e[c]]; b.lo0 = min(b.lo0, x); b.hi0 = max(b.hi0, x); b.lo1 = min(b.lo1, y); b.hi1 = max(b.hi1, y); }
    }
    for (uint k = 0; k < t.own; k++) { const float3 x = gx[k], y = x + T * gv[k]; b.lo0 = min(b.lo0, x); b.hi0 = max(b.hi0, x); b.lo1 = min(b.lo1, y); b.hi1 = max(b.hi1, y); }
    b.axis = normalize(sum + 1e-30); b.cone = 1;
    for (uint k = 0; k < t.otris; k++) { const uint q = G.otri[t.otri0 + k]; const uint3 e = uint3(q, q >> 8, q >> 16) & 255; b.cone = min(b.cone, dot(b.axis, normalize(cross(gx[e.y] - gx[e.x], gx[e.z] - gx[e.x]) + 1e-30))); }
    G.boxes[i] = b;
}
bool beside(uint a, uint b) { for (uint k = 0; k < 16; k++) if (G.near[16 * a + k] == b) return true; return false; }
[shader("compute")] [numthreads(64, 1, 1)]
void pairs(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const uint a = gid.x; if (a >= G.clothTiles) return;
    const Box A = G.boxes[a];
    for (uint b = a + l; b < min(G.tileN, 65536); b += 64) {
        const Box B = G.boxes[b]; if (!meet(A, B, G.gap + A.loose + B.loose)) continue;
        // a piece that is nearly flat can't touch itself, nor its neighbour if both together are
        if (a == b && A.cone > .5) continue;
        if (b < G.clothTiles && a != b && dot(A.axis, B.axis) > .8 && A.cone > .75 && B.cone > .75 && beside(a, b)) continue;
        uint at; InterlockedAdd(G.count[0], 1, at); if (at < G.maxPairs) G.pairs[at] = uint2(a, b);
    }
}
[shader("compute")] [numthreads(1, 1, 1)]
void args() {
    if (P.i.x == 0) { G.count[4] = min(G.count[0], G.maxPairs); G.count[5] = G.count[6] = 1; G.count[1] = max(G.count[1], G.count[0]); G.count[7] = 0; }
    else { G.count[8] = (min(G.count[7], G.maxHits) + 63) / 64; G.count[9] = G.count[10] = 1; G.count[2] = max(G.count[2], G.count[7]); G.count[0] = 0; }
}
// closest places
float3 onFace(float3 p, float3 a, float3 b, float3 c) {
    const float3 ab = b - a, ac = c - a, ap = p - a; const float d1 = dot(ab, ap), d2 = dot(ac, ap); if (d1 <= 0 && d2 <= 0) return float3(1, 0, 0);
    const float3 bp = p - b; const float d3 = dot(ab, bp), d4 = dot(ac, bp); if (d3 >= 0 && d4 <= d3) return float3(0, 1, 0);
    const float vc = d1 * d4 - d3 * d2; if (vc <= 0 && d1 >= 0 && d3 <= 0) { const float v = d1 / (d1 - d3); return float3(1 - v, v, 0); }
    const float3 cp = p - c; const float d5 = dot(ab, cp), d6 = dot(ac, cp); if (d6 >= 0 && d5 <= d6) return float3(0, 0, 1);
    const float vb = d5 * d2 - d1 * d6; if (vb <= 0 && d2 >= 0 && d6 <= 0) { const float w = d2 / (d2 - d6); return float3(1 - w, 0, w); }
    const float va = d3 * d6 - d5 * d4; if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); return float3(0, 1 - w, w); }
    const float n = 1 / (va + vb + vc); return float3(va * n == 0 ? 0 : 1 - vb * n - vc * n, vb * n, vc * n);
}
float2 onEdges(float3 a, float3 b, float3 c, float3 d) {
    const float3 u = b - a, v = d - c, r = a - c; const float A = dot(u, u), E = dot(v, v), f = dot(v, r), c1 = dot(u, r), B = dot(u, v), den = A * E - B * B;
    float s = den > 1e-9 * A * E ? saturate((B * f - c1 * E) / den) : .5, t = (B * s + f) / E;
    if (t < 0) { t = 0; s = saturate(-c1 / A); } else if (t > 1) { t = 1; s = saturate((B - c1) / A); }
    return float2(s, t);
}
uint tileOf(uint v) { return v / 64; }                   // points stand in runs of 64, the bodies' after the cloth's
groupshared uint gid0[256];
groupshared float3 hx[256];
groupshared float3 hv[256];
groupshared uint hid[256];
groupshared uint16_t la[3][256];                         // of tile A and B: points, faces, edges that reach the other's box
groupshared uint16_t lb[3][256];
groupshared uint na[3];
groupshared uint nb[3];
bool gone(uint v) { return v >= G.base && G.away[v - G.base] != 0; }
bool reach(float3 lo, float3 hi, float3 lo1, float3 hi1, Box o, float m) { Box a; a.lo0 = lo; a.hi0 = hi; a.lo1 = lo1; a.hi1 = hi1; return meet(a, o, m); }
void add(uint4 k) { uint at; InterlockedAdd(G.count[7], 1, at); if (at < G.maxHits) { Contact c; c.a = k.x; c.b = k.y; c.c = k.z; c.d = k.w; c.rub = 0; list()[at] = c; } }
void pointFace(uint p, float3 x, float3 vx, uint a, uint b, uint c, float3 A, float3 B, float3 C, float3 va, float3 vb, float3 vc) {
    if (p == a || p == b || p == c) return;
    if (p >= G.cloth && a >= G.cloth) return;
    if (gone(p) || gone(a) || gone(b) || gone(c)) return;
    const float T = G.dt * G.subs, r = G.gap + looseness(p) + max(looseness(a), max(looseness(b), looseness(c))); const float3 q = onFace(x, A, B, C), d = x - (A * q.x + B * q.y + C * q.z); const float go = T * sqrt(max(dot(vx - va, vx - va), max(dot(vx - vb, vx - vb), dot(vx - vc, vx - vc))));
    if (dot(d, d) > (r + go) * (r + go)) return;
    add(uint4(p, a, b, c));
}
void edgeEdge(uint a, uint b, uint c, uint d, float3 A, float3 B, float3 C, float3 D, float3 va, float3 vb, float3 vc, float3 vd) {
    if (a == c || a == d || b == c || b == d) return;
    if (a >= G.cloth && c >= G.cloth) return;
    if (gone(a) || gone(b) || gone(c) || gone(d)) return;
    const float2 s = onEdges(A, B, C, D); const float T = G.dt * G.subs, r = G.gap + max(looseness(a), looseness(b)) + max(looseness(c), looseness(d)); const float3 n = lerp(A, B, s.x) - lerp(C, D, s.y);
    const float go = T * sqrt(max(max(dot(va - vc, va - vc), dot(va - vd, va - vd)), max(dot(vb - vc, vb - vc), dot(vb - vd, vb - vd))));
    if (dot(n, n) > (r + go) * (r + go)) return;
    add(uint4(a | 0x80000000u, b, c, d));
}
[shader("compute")] [numthreads(64, 1, 1)]
void find(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const uint2 pr = G.pairs[gid.x]; const Tile a = tileAt(pr.x), b = tileAt(pr.y); const Box ba = G.boxes[pr.x], bb = G.boxes[pr.y]; let S = now(); const float T = G.dt * G.subs, m = G.gap + ba.loose + bb.loose; const bool same = pr.x == pr.y;
    if (l < 3) { na[l] = 0; nb[l] = 0; }
    for (uint i = l; i < a.own + a.rim; i += 64) { const uint v = i < a.own ? a.own0 + i : G.rim[a.rim0 + i - a.own]; gx[i] = G.X[v]; gv[i] = going(v); gid0[i] = v; }
    for (uint i = l; i < b.own + b.rim; i += 64) { const uint v = i < b.own ? b.own0 + i : G.rim[b.rim0 + i - b.own]; hx[i] = G.X[v]; hv[i] = going(v); hid[i] = v; }
    GroupMemoryBarrierWithGroupSync();
    uint at;
#define TAKE(X, V, IDS, L, N, t, o) \
    for (uint i = l; i < t.own; i += 64) { const float3 x = X[i], y = x + T * V[i]; if (reach(x, x, y, y, o, m)) { InterlockedAdd(N[0], 1, at); L[0][at] = uint16_t(i); } } \
    for (uint i = l; i < t.otris; i += 64) { const uint q = G.otri[t.otri0 + i]; const uint3 e = uint3(q, q >> 8, q >> 16) & 255; const float3 p = X[e.x], q1 = X[e.y], r = X[e.z], p1 = p + T * V[e.x], q2 = q1 + T * V[e.y], r1 = r + T * V[e.z]; \
        if (reach(min(p, min(q1, r)), max(p, max(q1, r)), min(p1, min(q2, r1)), max(p1, max(q2, r1)), o, m)) { InterlockedAdd(N[1], 1, at); L[1][at] = uint16_t(i); } } \
    for (uint i = l; i < t.oedges; i += 64) { const uint q = G.oedge[t.oedge0 + i]; const float3 p = X[q & 255], r = X[q >> 8], p1 = p + T * V[q & 255], r1 = r + T * V[q >> 8]; \
        if (reach(min(p, r), max(p, r), min(p1, r1), max(p1, r1), o, m)) { InterlockedAdd(N[2], 1, at); L[2][at] = uint16_t(i); } }
    TAKE(gx, gv, gid0, la, na, a, bb)
    TAKE(hx, hv, hid, lb, nb, b, ba)
    GroupMemoryBarrierWithGroupSync();
    for (uint k = l; k < na[0] * nb[1]; k += 64) {
        const uint i = la[0][k / nb[1]], q = G.otri[b.otri0 + lb[1][k % nb[1]]]; const uint3 e = uint3(q, q >> 8, q >> 16) & 255;
        pointFace(gid0[i], gx[i], gv[i], hid[e.x], hid[e.y], hid[e.z], hx[e.x], hx[e.y], hx[e.z], hv[e.x], hv[e.y], hv[e.z]);
    }
    if (!same) for (uint k = l; k < nb[0] * na[1]; k += 64) {
        const uint i = lb[0][k / na[1]], q = G.otri[a.otri0 + la[1][k % na[1]]]; const uint3 e = uint3(q, q >> 8, q >> 16) & 255;
        pointFace(hid[i], hx[i], hv[i], gid0[e.x], gid0[e.y], gid0[e.z], gx[e.x], gx[e.y], gx[e.z], gv[e.x], gv[e.y], gv[e.z]);
    }
    for (uint k = l; k < na[2] * nb[2]; k += 64) {
        const uint i = la[2][k / nb[2]], j = lb[2][k % nb[2]]; if (same && i >= j) continue;
        const uint p = G.oedge[a.oedge0 + i], q = G.oedge[b.oedge0 + j]; const uint2 e = uint2(p, p >> 8) & 255, f = uint2(q, q >> 8) & 255;
        edgeEdge(gid0[e.x], gid0[e.y], hid[f.x], hid[f.y], gx[e.x], gx[e.y], hx[f.x], hx[f.y], gv[e.x], gv[e.y], hv[f.x], hv[f.y]);
    }
}
void give(uint v, float3 f) {
    if (v >= G.cloth) return;
    const float3 q = clamp(f / G.quantum, -2e8, 2e8); for (int k = 0; k < 3; k++) InterlockedAdd(G.F[4 * v + k], int(round(q[k])));
}
[shader("compute")] [numthreads(64, 1, 1)]
void touch(uint i : SV_DispatchThreadID) {
    if (i >= min(G.count[7], G.maxHits)) return;
    let L = list(); const Contact k = L[i]; const bool ee = (k.a >> 31) != 0; const uint4 id = uint4(k.a, k.b, k.c, k.d) & 0x7fffffffu; let S = now(); const float3 o = G.X[id.x]; float3 x[4], v[4]; float4 w; uint most = 1; const bool body = id.y >= G.cloth || id.w >= G.cloth || id.x >= G.cloth;
    for (int j = 0; j < 4; j++) { const State s = S[id[j]]; const bool b = id[j] >= G.cloth; x[j] = (G.X[id[j]] - o) + s.u + (b ? s.v * (G.dt * P.sub) : float3(0)); v[j] = s.v; w[j] = b ? 0 : G.w[id[j]]; if (!b) most = max(most, G.many[id[j]]); }
    float4 c; float3 n; bool within, aligned = false;                         // the pair's place is the sum of c times x; n: across it
    if (ee) { const float2 s = onEdges(x[0], x[1], x[2], x[3]); c = float4(1 - s.x, s.x, s.y - 1, -s.y); n = cross(x[1] - x[0], x[3] - x[2]); within = all(s > 0) && all(s < 1); aligned = dot(n, n) < .01 * dot(x[1] - x[0], x[1] - x[0]) * dot(x[3] - x[2], x[3] - x[2]); }   // nearly parallel: across them says nothing and turns over
    else { const float3 q = onFace(x[0], x[1], x[2], x[3]); c = float4(1, -q); n = cross(x[2] - x[1], x[3] - x[1]); within = all(q > 0); }
    const bool known = (k.c >> 31) != 0;
    if (!within || aligned) { if (known) { L[i].b = id.y; L[i].c = id.z; } if (ee && !within) return; }    // a point beside an edge is its faces' business
    const float3 d = x[0] * c.x + x[1] * c.y + x[2] * c.z + x[3] * c.w; float dist; const float nn = dot(n, n);
    if (within && !aligned && nn > 1e-24) {
        n /= sqrt(nn); float side = (k.b >> 31) != 0 ? -1 : 1;
        if (!known) { side = !ee && (id.y >= G.cloth) ? 1 : dot(n, d) < 0 ? -1 : 1; L[i].b = id.y | (side < 0 ? 0x80000000u : 0); L[i].c = id.z | 0x80000000u; }      // a body's faces look outward
        n *= side; dist = dot(n, d); if (dist < -6 * G.gap) return;
    } else { dist = length(d); if (dist < 1e-9) return; n = d / dist; }
    { float roll = 0; for (int j = 0; j < 4; j++) if (id[j] >= G.cloth) roll = max(roll, length(v[j])); const float free = max(0, length(d) - roll * G.dt); if (free < 2 * G.gap) { const uint r = uint(free / (G.gap * 1e-6)); for (int j = 0; j < 4; j++) if (id[j] < G.cloth) InterlockedMin(G.room[id[j]], r); } }
    // a point's share is by all the pairs about to push it, so that they don't all push with full force in the step they meet
    if (dist < 1.25 * G.gap) for (int j = 0; j < 4; j++) if (id[j] < G.cloth) InterlockedAdd(G.F[4 * id[j] + 3], 1);
    if (dist >= G.gap) { if (any(k.rub != 0)) L[i].rub = 0; return; }
    const float iw = dot(c * c, w); if (iw <= 0) return;
    const float me = 1 / iw, share = min(1, 4. / most); const float3 rv = v[0] * c.x + v[1] * c.y + v[2] * c.z + v[3] * c.w; const float vn = dot(rv, n);
    // cloth doesn't bounce: a pair that parts at 2 cm a second is pushed no more
    const float back = 1 - saturate(vn / .02);
    const float f = max(0, share * me / G.dt * (back * G.hard / G.dt * clamp(.25 * G.gap / max(dist, 1e-3 * G.gap), 1, 6) * min(G.gap - dist, 3 * G.gap) - G.soak * vn)); const float3 vt = rv - vn * n;
    // what rubs holds: a spring from where the pair stuck, and a little damping; past friction's limit it slides and the spring goes along
    const float hold = .125 * G.hard * share * me / (G.dt * G.dt), slow = .2 * share * me / G.dt; float3 rub = k.rub - n * dot(k.rub, n) + G.dt * vt, drag = hold * rub + slow * vt; const float s = length(drag), most_ = G.mu * f;
    if (s > most_) { drag *= most_ / s; rub = drag / hold; } L[i].rub = rub;
    const float3 push = n * f - drag;
    for (int j = 0; j < 4; j++) if (w[j] > 0) give(id[j], push * c[j]);
}
// Where a body's skin has folded into itself. A point is left out if the place `P.a.x` metres outside of it lies inside the
// same body: its winding number there, near pieces face by face, far ones as one small magnet each.
float3 posed(uint v) { return P.i.x == 0 ? G.bodyP[v - G.base] : G.bodyP1[v - G.base]; }
uint3 facesOf(const Tile t, uint k) { const uint q = G.otri[t.otri0 + k]; const uint3 e = uint3(q, q >> 8, q >> 16) & 255; uint3 v; for (int c = 0; c < 3; c++) v[c] = e[c] < t.own ? t.own0 + e[c] : G.rim[t.rim0 + e[c] - t.own]; return v; }
[shader("compute")] [numthreads(1, 1, 1)]
void lumps(uint i : SV_DispatchThreadID) {
    const uint k = G.clothTiles + i; if (k >= G.tileN) return;
    const Tile t = tileAt(k); if (t.solid == 0) return;
    Lump l; l.n = 0; l.c = 0; l.r = 0; float w = 0;
    for (uint j = 0; j < t.otris; j++) { const uint3 v = facesOf(t, j); const float3 a = posed(v.x), b = posed(v.y), c = posed(v.z), n = cross(b - a, c - a) * .5; const float s = length(n); l.n += n; l.c += (a + b + c) / 3 * s; w += s; }
    l.c = w > 0 ? l.c / w : posed(t.own0);
    for (uint j = 0; j < t.otris; j++) { const uint3 v = facesOf(t, j); for (int c = 0; c < 3; c++) l.r = max(l.r, distance(posed(v[c]), l.c)); }
    G.lumps[k] = l;
}
[shader("compute")] [numthreads(64, 1, 1)]
void folded(uint i : SV_DispatchThreadID) {
    if (i >= G.bodies) return;
    const uint v = G.base + i, k = tileOf(v), solid = k < G.tileN ? tileAt(k).solid : 0; const float3 at = posed(v); if (solid == 0 || any(at < P.b.xyz) || any(at > P.c.xyz)) { if (P.i.x == 0) G.away[i] = 0; return; }      // P.b, P.c: where the cloth is
    float3 m = 0; for (uint j = G.foff[v], e = min(G.foff[v + 1], j + 64); j < e; j++) { const uint f = 3 * G.fgat[j]; const float3 a = posed(G.faces[f]); m += cross(posed(G.faces[f + 1]) - a, posed(G.faces[f + 2]) - a); }
    const float3 q = at + m / max(length(m), 1e-20) * P.a.x; float w = 0;
    for (uint o = G.clothTiles; o < min(G.tileN, 65536); o++) {
        const Tile t = tileAt(o); if (t.solid != solid || t.otris == 0) continue;
        const Lump l = G.lumps[o]; const float3 d = l.c - q; const float s = length(d);
        if (s > 3 * l.r) { w += dot(l.n, d) / (s * s * s); continue; }
        for (uint j = 0; j < t.otris; j++) { const uint3 f = facesOf(t, j); const float3 a = posed(f.x) - q, b = posed(f.y) - q, c = posed(f.z) - q; const float A = length(a), B = length(b), C = length(c); w += 2 * atan2(dot(a, cross(b, c)), A * B * C + dot(a, b) * C + dot(b, c) * A + dot(c, a) * B); }
    }
    const uint r = w > 2 * 3.14159265f ? 1 : 0; G.away[i] = P.i.x == 0 ? r : max(G.away[i], r);
}
// What a pair remembers goes from period to period by its four points. Which slot it takes hangs on the order, what is found
// there doesn't.
uint slot(uint4 k) { uint h = 0x9e3779b9u; for (int j = 0; j < 4; j++) { h ^= k[j]; h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16; } return h & (G.tableN - 1); }
uint4 name(Contact c) { return uint4(c.a, c.b & 0x7fffffffu, c.c & 0x7fffffffu, c.d); }
[shader("compute")] [numthreads(64, 1, 1)]
void remember(uint i : SV_DispatchThreadID) {
    if (i >= min(G.count[7], G.maxHits)) return;
    const Contact c = last()[i]; if (all(c.rub == 0)) return;
    uint h = slot(name(c)), old;
    for (int n = 0; n < 128; n++) { InterlockedCompareExchange(G.table[h], 0, i + 1, old); if (old == 0) return; h = (h + 1) & (G.tableN - 1); }
    G.count[11] = 1;
}
[shader("compute")] [numthreads(64, 1, 1)]
void recall(uint i : SV_DispatchThreadID) {
    if (i >= min(G.count[7], G.maxHits)) return;
    const uint4 k = name(list()[i]); uint h = slot(k);
    for (int n = 0; n < 128; n++) { const uint j = G.table[h]; if (j == 0) return; const Contact c = last()[j - 1]; if (all(name(c) == k)) { list()[i].rub = c.rub; return; } h = (h + 1) & (G.tableN - 1); }
}
