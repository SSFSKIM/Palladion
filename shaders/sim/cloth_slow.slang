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

float3 along(float3 p0, float3 v0, float3 p1, float3 v1, float h, float t) {
    const float t2 = t * t, t3 = t2 * t;
    return p0 + (p1 - p0) * (3 * t2 - 2 * t3) + (v0 * (t3 - 2 * t2 + t) + v1 * (t3 - t2)) * h;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void clothBodies(uint i : SV_DispatchThreadID) {
    if (i >= G.bodies) return;
    const float3 p0 = of(G.bodyP[i]), v0 = of(G.bodyV[i]), p1 = of(G.bodyP1[i]), v1 = of(G.bodyV1[i]);
    const float3 a = along(p0, v0, p1, v1, P.a.x, P.a.y), b = along(p0, v0, p1, v1, P.a.x, P.a.z);
    const uint v = G.base + i;
    State s;
    s.u = to(0), s.v = to((b - a) / P.a.w);
    G.X[v] = to(a), G.S0[v] = s, G.S1[v] = s;
}

float3 heldAt(uint h, float3 q, float t) {  // all points of a hold by the same mix of its rows
    const float t2 = t * t, t3 = t2 * t;
    float m[12];
    for (uint k = 0; k < 12; k++) {
        const float a = G.holds[h].at0[k];
        m[k] = a + (G.holds[h].at1[k] - a) * (3 * t2 - 2 * t3) + (G.holds[h].rate0[k] * (t3 - 2 * t2 + t) + G.holds[h].rate1[k] * (t3 - t2)) * P.a.x;
    }
    return float3(m[0] * q.x + m[1] * q.y + m[2] * q.z + m[3], m[4] * q.x + m[5] * q.y + m[6] * q.z + m[7], m[8] * q.x + m[9] * q.y + m[10] * q.z + m[11]);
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
    for (uint j = G.foff[v], e = min(G.foff[v + 1], j + 64); j < e; j++) {
        const uint q = G.fgat[j], a = G.faces[3 * q], b = G.faces[3 * q + 1], d = G.faces[3 * q + 2];
        const float3 n2 = cross(placeOf(b) - placeOf(a), placeOf(d) - placeOf(a));
        const float A = length(n2) * .5;
        const float3 n = n2 / max(2 * A, 1e-20), r = air - (of(S[a].v) + of(S[b].v) + of(S[d].v)) / 3;
        const float s = length(r), rn = dot(r, n);
        f += (A / 3) * (G.airN * s * rn * n + G.airT * s * (r - rn * n));
    }
    const float w = G.w[v];
    G.push[v] = to(pull + f * w);
    if (w == 0) G.way[v] = S[v].v;
    // What whips is looked for further out, and what is fast may be about to.
    G.loose[2 * v] = max(.5 * G.slack, max(2 * G.loose[2 * v + 1], .15 * G.dt * G.subs * length(of(G.way[v])))), G.loose[2 * v + 1] = 0;
}
