// What is done once a period of some 30 to 60 small steps: the places are written anew, bodies and pins get their way for
// the period, the air is felt.
#include "scene.slang"
[shader("compute")] [numthreads(64, 1, 1)]
void rebase(uint v : SV_DispatchThreadID) {               // exact: what the new place can't hold stays in u
    if (v >= G.cloth) return;
    State s = now()[v]; if (any(abs(s.u) > 2e-5)) { const float3 a = G.X[v], b = s.u, x = a + b, bb = x - a; s.u = (a - (x - bb)) + (b - bb); G.X[v] = x; now()[v] = s; }
    G.from[v] = s.u;
}
float3 along(float3 p0, float3 v0, float3 p1, float3 v1, float h, float t) {
    const float t2 = t * t, t3 = t2 * t; return p0 + (p1 - p0) * (3 * t2 - 2 * t3) + (v0 * (t3 - 2 * t2 + t) + v1 * (t3 - t2)) * h;
}
// P.a: the step's seconds, where in it the period begins and ends (0 to 1), the period's seconds
[shader("compute")] [numthreads(64, 1, 1)]
void bodies(uint i : SV_DispatchThreadID) {
    if (i >= G.bodies) return;
    const float3 p0 = G.bodyP[i], v0 = G.bodyV[i], p1 = G.bodyP1[i], v1 = G.bodyV1[i]; const float3 a = along(p0, v0, p1, v1, P.a.x, P.a.y), b = along(p0, v0, p1, v1, P.a.x, P.a.z);
    const uint v = G.base + i; G.X[v] = a; State s; s.u = 0; s.v = (b - a) / P.a.w; G.S0[v] = s; G.S1[v] = s;
}
struct Pin { uint v; uint body; };                       // a cloth's point that goes with a body's
[shader("compute")] [numthreads(64, 1, 1)]
void pins(uint i : SV_DispatchThreadID) {
    if (i >= P.i.x) return;
    const Pin p = ((Pin*)(uint64_t(P.i.y) | uint64_t(P.i.z) << 32))[i]; State s = now()[p.v]; const uint b = G.base + p.body; const float3 e = G.X[b] + G.S0[b].v * P.a.w;
    s.v = (e - G.X[p.v] - s.u) / P.a.w; now()[p.v] = s;
}
uint hash(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ x >> 16; }
float3 dir(int3 c, uint k) { uint h = hash(uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u ^ k * 2654435761u); return float3(h & 1023, h >> 10 & 1023, h >> 20 & 1023) / 511.5 - 1; }
float3 curl(float3 x, uint k) {                          // the curl of a smooth random field, by its slopes
    const int3 c = int3(floor(x)); const float3 f = x - floor(x), s = f * f * f * (f * (f * 6 - 15) + 10), d = 30 * f * f * (f * (f - 2) + 1); float3 gx = 0, gy = 0, gz = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1); const float3 r = f - float3(o), w = float3(o.x != 0 ? s.x : 1 - s.x, o.y != 0 ? s.y : 1 - s.y, o.z != 0 ? s.z : 1 - s.z), e = float3(o.x != 0 ? d.x : -d.x, o.y != 0 ? d.y : -d.y, o.z != 0 ? d.z : -d.z);
        const float3 g0 = dir(c + o, k * 3), g1 = dir(c + o, k * 3 + 1), g2 = dir(c + o, k * 3 + 2); const float W = w.x * w.y * w.z; const float3 dW = float3(e.x * w.y * w.z, w.x * e.y * w.z, w.x * w.y * e.z);
        gx += g0 * W + dW * dot(g0, r); gy += g1 * W + dW * dot(g1, r); gz += g2 * W + dW * dot(g2, r);
    }
    return float3(gz.y - gy.z, gx.z - gz.x, gy.x - gx.y);
}
float3 blows(float3 x, float t) {
    float3 w = G.wind; const float s = length(w); if (s < 1e-6 || G.gust == 0) return w;
    float a = G.gust * s * .5, L = G.gustSize; float3 e = 0;
    for (uint k = 0; k < 4; k++) { e += a * curl((x - w * t) / L + float3(0, 0, .37 * t * s * G.gust / L), k); a *= .7; L *= .5; }
    return w + e;
}
[shader("compute")] [numthreads(64, 1, 1)]
void feel(uint v : SV_DispatchThreadID) {
    if (v >= G.cloth) return;
    let S = now(); float3 f = 0, face = 0, met = 0; float whole = 0; const float3 x = G.X[v]; const float3 air = blows(x, P.t);
    for (uint j = G.foff[v], e = min(G.foff[v + 1], j + 64); j < e; j++) {
        const uint t = G.fgat[j]; const uint a = G.faces[3 * t], b = G.faces[3 * t + 1], c = G.faces[3 * t + 2];
        const float3 n2 = cross(G.X[b] - G.X[a], G.X[c] - G.X[a]); const float A = length(n2) * .5; const float3 n = n2 / max(2 * A, 1e-20);
        const float3 r = air - (S[a].v + S[b].v + S[c].v) / 3; const float s = length(r), rn = dot(r, n);
        met -= A / 3 * dot(n, air - (G.way[a] + G.way[b] + G.way[c]) / 3) * n;
        face += n2 * .5; whole += A;
        f += (A / 3) * (G.airN * (G.thick > 0 ? max(abs(rn), G.calmer * s) : s) * rn * n + G.airT * s * (r - rn * n));      // where the air goes round by itself, only what comes across drags
    }
    const float3 f1 = face / max(whole, 1e-20) * sqrt(G.air[v]);      // where the cloth is crumpled its faces' ways cancel, and it takes less along
    // a sheet that turns while it moves changes how much air it moves: its speed gives way, so that this neither makes nor loses energy
    { const float3 f0 = G.face1[v]; const float3 u = S[v].v; const float a0 = dot(f0, u), a1 = dot(f1, u), e = dot(u, u); G.turn[v] = e > 0 && G.w[v] > 0 ? sqrt((e + a0 * a0 / (1 - dot(f0, f0))) / (e + a1 * a1 / (1 - dot(f1, f1)))) : 1; }
    G.face1[v] = f1; G.stirs[v] = met; { const float3 r = air - G.way[v], n = f1 / max(length(f1), 1e-20); G.slip[v] = r - n * dot(r, n); }
    G.push[v] = G.gravity + f * G.w[v]; if (G.w[v] == 0) G.way[v] = S[v].v;
    G.loose[v] = float2(max(.5 * G.slack, max(2 * G.loose[v].y, .15 * G.dt * G.subs * length(G.way[v]))), 0);      // what whips is looked for further out, and what is fast may be about to
    if (P.a.w > 0) { const float d = distance(x, P.b.xyz); if (d < P.b.w) G.push[v] += P.c.xyz * (1 - d / P.b.w); }
}

// Air as a flow without friction that a thin sheet parts: where the sheet pushes q metres a second of air across itself, the
// potential jumps by 1 / pi times the integral of q / r, and the pressure on it is the density times how fast that changes
// for air that slides along. So long waves take much air along and short ones little, and air that runs along a wave drives
// it on: a flag flutters by itself. Pieces two thirds of `thick` wide; what is shorter than `thick` goes with the points (`carried`).
[shader("compute")] [numthreads(1, 1, 1)]
void gather(uint i : SV_DispatchThreadID) {
    if (i >= G.stirN) return;
    const uint a = i * G.run, e = min(a + min(G.run, 1024), G.cloth); Stir s; s.q = 0; s.c = 0; for (uint v = a; v < e; v++) { s.q += G.stirs[v]; s.c += G.X[v]; } s.c /= max(e - a, 1); G.stir[i] = s;
}
[shader("compute")] [numthreads(64, 1, 1)]
void press(uint v : SV_DispatchThreadID) {
    if (v >= G.cloth) return;
    const float3 x = G.X[v], f1 = G.face1[v]; const float l = length(f1); if (l < 1e-12) return; const float3 n = f1 / l; float jump = 0; float3 slope = 0;
    for (uint i = 0; i < min(G.stirN, 65536); i++) { const Stir s = G.stir[i]; const float3 d = x - s.c; const float r2 = dot(d, d) + G.thick * G.thick, r = sqrt(r2), a = dot(s.q, n) / r; jump += a; slope -= d * (a / r2); }
    jump /= 3.14159265f; slope /= 3.14159265f; const float3 old = G.flow[v]; const float T = G.dt * G.subs, late = 1 - exp(-T / .004);      // the change is felt 4 ms late: it hangs on itself
    const float rate = old.z == 0 ? 0 : lerp(old.y, (jump - old.x) / T, late); G.flow[v] = float3(jump, rate, 1);
    float area = 0; for (uint j = G.foff[v], e = min(G.foff[v + 1], j + 64); j < e; j++) { const uint t = 3 * G.fgat[j]; const float3 a = G.X[G.faces[t]]; area += length(cross(G.X[G.faces[t + 1]] - a, G.X[G.faces[t + 2]] - a)) / 6; }
    G.push[v] -= n * (1.2 * area * G.w[v] * (rate + dot(G.slip[v], slope)));
}
