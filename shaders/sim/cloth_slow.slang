// What is done once a period of some 30 to 60 small steps: the places are written anew, bodies and pins get their way for the
// period, the air is felt.
#include "cloth_scene.slang"

[shader("compute")]
[numthreads(64, 1, 1)]
void clothRebase(uint v : SV_DispatchThreadID) {  // exact: what the new place can't hold stays in u. What lies still keeps its bytes
    if (v >= G.cloth) return;
    precise float3 u = of(now()[v].u);
    if (any(abs(u) > 2e-5)) {
        precise const float3 a = placeOf(v), x = a + u, bb = x - a;
        u = (a - (x - bb)) + (u - bb);
        G.X[v] = to(x), now()[v].u = to(u);
    }
    G.from[v] = to(u), G.w[v] = G.free[v];
    if (G.ropes != 0) G.rope[v].far = -1;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void clothBodies(uint i : SV_DispatchThreadID) {
    if (i >= G.bodies || G.bodyOf[i] == ~0u) return;
    const float3 a = bodyAt(i, P.a.y), b = bodyAt(i, P.a.z);
    const uint v = G.base + i;
    State s;
    s.u = to(0), s.v = to((b - a) / P.a.w);
    G.X[v] = to(a), G.S0[v] = s, G.S1[v] = s;
}

// How a hold's space turns and swells in this period, as the straight ways of its points say. So what touches a body at one place is
// told how fast the body would go at another.
[shader("compute")]
[numthreads(64, 1, 1)]
void clothSwing(uint h : SV_DispatchThreadID) {
    if (h >= G.holdN) return;
    const float3 a = heldAt(h, float3(0), P.a.y), b = heldAt(h, float3(0), P.a.z);
    float3 now[3], fast[3];  // the space's axes in the middle of the period, and how they change
    for (int k = 0; k < 3; k++) {
        const float3 e = float3(k == 0, k == 1, k == 2), p = heldAt(h, e, P.a.y) - a, q = heldAt(h, e, P.a.z) - b;
        now[k] = .5 * (p + q), fast[k] = (q - p) / P.a.w;
    }
    const float3 r0 = cross(now[1], now[2]), r1 = cross(now[2], now[0]), r2 = cross(now[0], now[1]);
    const float det = dot(now[0], r0), one = abs(det) > 1e-12 ? 1 / det : 0;
    for (int k = 0; k < 9; k++) G.swing[9 * h + k] = one * (fast[0][k / 3] * r0[k % 3] + fast[1][k / 3] * r1[k % 3] + fast[2][k / 3] * r2[k % 3]);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void clothPins(uint i : SV_DispatchThreadID) {
    if (i >= G.pinN) return;
    const Pin p = G.pins[i];
    const uint h = p.hold;
    if (G.holds[h].strength <= 0) return;
    const float3 e = heldAt(h, of(p.at), P.a.z), x = placeOf(p.point);
    const float slack0 = G.holds[h].slack0, slack1 = G.holds[h].slack1;
    if (slack0 > 0 || slack1 > 0) {
        const float3 b = heldAt(h, of(p.at), P.a.y);
        Rope r;
        r.at = to(b - x), r.v = to((e - b) / P.a.w), r.far = max(lerp(slack0, slack1, P.a.z), 0);
        G.rope[p.point] = r;
        return;
    }
    now()[p.point].v = to(((e - x) - of(now()[p.point].u)) / P.a.w), G.w[p.point] = 0;
}

// Air that goes along with a wind and turns by itself: the curl of a smooth random field, so that none of it is made or lost.
uint hash(uint x) {
    x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
    return x ^ x >> 16;
}
float3 dir(int3 c, uint k) {
    const uint h = hash(uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u ^ k * 2654435761u);
    return float3(h & 1023, h >> 10 & 1023, h >> 20 & 1023) / 511.5 - 1;
}
float3 curl(float3 x, uint k) {
    const int3 c = int3(floor(x));
    const float3 f = x - floor(x), s = f * f * f * (f * (f * 6 - 15) + 10), d = 30 * f * f * (f * (f - 2) + 1);
    float3 gx = 0, gy = 0, gz = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1);
        const float3 r = f - float3(o), w = float3(o.x != 0 ? s.x : 1 - s.x, o.y != 0 ? s.y : 1 - s.y, o.z != 0 ? s.z : 1 - s.z);
        const float3 e = float3(o.x != 0 ? d.x : -d.x, o.y != 0 ? d.y : -d.y, o.z != 0 ? d.z : -d.z);
        const float3 g0 = dir(c + o, k * 3), g1 = dir(c + o, k * 3 + 1), g2 = dir(c + o, k * 3 + 2);
        const float W = w.x * w.y * w.z;
        const float3 dW = float3(e.x * w.y * w.z, w.x * e.y * w.z, w.x * w.y * e.z);
        gx += g0 * W + dW * dot(g0, r), gy += g1 * W + dW * dot(g1, r), gz += g2 * W + dW * dot(g2, r);
    }
    return float3(gz.y - gy.z, gx.z - gz.x, gy.x - gx.y);
}
float3 blows(float3 x) {
    float3 all = 0;
    for (uint i = 0; i < min(G.windN, 4); i++) {
        const Gust g = G.winds[i];
        const float t = P.a.y;
        const float3 w = lerp(of(g.v0), of(g.v1), t);
        const float s = length(w), gust = lerp(g.gust0, g.gust1, t);
        float3 e = 0;
        if (s > 1e-6 && gust > 0) {
            const float3 at = x - lerp(of(g.way0), of(g.way1), t) + float3(0, 0, .37 * lerp(g.stir0, g.stir1, t));
            float a = gust * s * .5, L = g.size;
            for (uint k = 0; k < 4; k++) {
                e += a * curl(at / L, 4 * i + k);
                a *= .7, L *= .5;
            }
        }
        all += w + e;
    }
    return all;
}
// How the layers of a cloth share the wind. What lies in the lee of other cloth close by gets little of it, and all of them together no
// more than one sheet as large as they look from where the wind comes. So each cube of space is told how much cloth lies in it and which
// way that faces, shared out to the eight cubes round each point, and a point in it feels one part in as many as there are layers.
[shader("compute")]
[numthreads(64, 1, 1)]
void clothCrowd(uint v : SV_DispatchThreadID) {
    if (v >= G.cloth) return;
    float3 n = 0;
    float area = 0;
    for (uint j = G.foff[v], e = min(G.foff[v + 1], j + 64); j < e; j++) {
        const uint q = G.fgat[j];
        const float3 a = placeOf(G.faces[3 * q]), m = cross(placeOf(G.faces[3 * q + 1]) - a, placeOf(G.faces[3 * q + 2]) - a);
        n += m, area += length(m) / 6;
    }
    const float s = length(n);
    if (s < 1e-20) return;
    n /= s;
    const float3 goes = clamp(of(now()[v].v), -300, 300) * .1;
    const float k = min(area / (G.crowded * G.crowded), 1.) * 1e6, d[12] = { n.x * n.x, n.y * n.y, n.z * n.z, n.x * n.y, n.x * n.z, n.y * n.z, n.x, n.y, n.z, goes.x, goes.y, goes.z };
    const float3 at = placeOf(v) / G.crowded, f = at - floor(at);
    for (int i = 0; i < 8; i++) {
        const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1);
        const float w = (o.x != 0 ? f.x : 1 - f.x) * (o.y != 0 ? f.y : 1 - f.y) * (o.z != 0 ? f.z : 1 - f.z) * k;
        const uint c = cube(int3(floor(at)) + o);
        for (uint j = 0; j < 12; j++) InterlockedAdd(G.crowd[c + j], int(round(w * d[j])));
    }
}
// How many layers a wind along r meets here. One flat sheet counts as one at the most, wherever it lies among the cubes.
struct Crowd {
    float d[12];
    float3 goes() { return float3(d[9], d[10], d[11]) * (10 / max(d[0] + d[1] + d[2], 1e-9)); }
    float3 faces() { return float3(d[6], d[7], d[8]) / max(d[0] + d[1] + d[2], 1e-9); }  // which way all of it faces: short where it is folded
    float layers(float3 r) {
        const float s = r.x * r.x * d[0] + r.y * r.y * d[1] + r.z * r.z * d[2] + 2 * (r.x * r.y * d[3] + r.x * r.z * d[4] + r.y * r.z * d[5]);
        return sqrt(max(0, s * (d[0] + d[1] + d[2])) / max(dot(r, r), 1e-20));
    }
};
Crowd crowdAt(float3 x) {
    const float3 at = x / G.crowded, f = at - floor(at);
    Crowd o;
    for (uint j = 0; j < 12; j++) o.d[j] = 0;
    for (int i = 0; i < 8; i++) {
        const int3 q = int3(i & 1, i >> 1 & 1, i >> 2 & 1);
        const float w = (q.x != 0 ? f.x : 1 - f.x) * (q.y != 0 ? f.y : 1 - f.y) * (q.z != 0 ? f.z : 1 - f.z) * 1e-6;
        const uint c = cube(int3(floor(at)) + q);
        for (uint j = 0; j < 12; j++) o.d[j] += w * float(G.crowd[c + j]);
    }
    return o;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void clothFeel(uint v : SV_DispatchThreadID) {
    if (v >= G.cloth) return;
    State* S = now();
    float3 f = 0;
    // Seen from the space that it lies in: what of the space's own way it meets as wind, and what it feels of its starts and turns.
    const Space o = G.space;
    const float t = P.a.y, T = P.a.w;
    float3 rx = lerp(float3(o.turn0[0], o.turn0[1], o.turn0[2]), float3(o.turn1[0], o.turn1[1], o.turn1[2]), t);
    float3 ry = lerp(float3(o.turn0[3], o.turn0[4], o.turn0[5]), float3(o.turn1[3], o.turn1[4], o.turn1[5]), t);
    rx = normalize(rx), ry = normalize(ry - rx * dot(rx, ry));
    const float3 rz = cross(rx, ry), x = placeOf(v), sv = of(S[v].v);
    const float3 going = lerp(of(o.v0), of(o.v1), t), spin = lerp(of(o.spin0), of(o.spin1), t);
    float3 more = (of(o.v1) - of(o.v0)) * (P.a.z - t), spun = (of(o.spin1) - of(o.spin0)) * (P.a.z - t);
    if (t == 0) more += of(o.v0) - of(o.before), spun += of(o.spin0) - of(o.spunBefore);
    const float3 w0 = blows(float3(dot(rx, x), dot(ry, x), dot(rz, x)));
    const float3 air = rx * w0.x + ry * w0.y + rz * w0.z - (going + cross(spin, x)), down = of(o.gravity);
    float3 pull = rx * down.x + ry * down.y + rz * down.z - more / T - cross(spin, going) - cross(spun / T, x) - cross(spin, cross(spin, x));
    const float3 c = -T * spin, cv = cross(c, sv);  // Coriolis as the turn that it is, which gives no speed
    pull += 2 / (1 + dot(c, c)) / T * (cv + cross(c, cv));
    // Air can't follow a wave that is short: what meets the cloth as it goes in the large presses on the way that it faces in the
    // large, and what a piece does beside that it feels as it faces itself.
    const Crowd crowd = crowdAt(x);
    const float3 whole = crowd.faces(), meets = air - crowd.goes();
    for (uint j = G.foff[v], e = min(G.foff[v + 1], j + 64); j < e; j++) {
        const uint q = G.fgat[j], a = G.faces[3 * q], b = G.faces[3 * q + 1], d = G.faces[3 * q + 2];
        const float3 n2 = cross(placeOf(b) - placeOf(a), placeOf(d) - placeOf(a));
        const float A = length(n2) * .5;
        const float3 n = n2 / max(2 * A, 1e-20), r = air - (of(S[a].v) + of(S[b].v) + of(S[d].v)) / 3;
        const float s = length(r), blown = dot(meets, lerp(n, whole, G.even)), own = dot(meets - r, n), rn = dot(r, n);
        f += (A / 3 / max(1, crowd.layers(r))) * s * (((G.lean + G.stand * min(abs(blown) / max(s, 1e-9), 1)) * blown - G.airN * own) * n + G.airT * (r - rn * n));
    }
    const float w = G.w[v];
    G.push[v] = to(pull + f * w);
    if (w == 0) G.way[v] = S[v].v;
    // What whips is looked for further out, and what is fast may be about to.
    G.loose[2 * v] = max(.5 * G.slack, max(2 * G.loose[2 * v + 1], .15 * G.dt * G.subs * length(of(G.way[v])))), G.loose[2 * v + 1] = 0;
}
