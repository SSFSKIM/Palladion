// One small step of the cloth, a tile of 64 points at a time: a group reads its points and their rim, works out faces and
// hinges in its own memory, gathers and moves its own points. Nothing is added up across groups, so no order shows.
#include "scene.slang"
#ifndef MOST_POINTS
#define MOST_POINTS 224
#define MOST_FACES 224
#define MOST_HINGES 400
#endif
groupshared float3 gx[MOST_POINTS];
groupshared float3 gv[MOST_POINTS];
groupshared float3 gf[2 * MOST_FACES];
groupshared float3 gh[MOST_HINGES];

[shader("compute")] [numthreads(64, 1, 1)]
void move(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const Tile t = tileAt(gid.x); let S = now(); const float3 o = G.X[t.own0];
    for (uint i = l; i < min(t.own + t.rim, MOST_POINTS); i += 64) {
        const uint v = i < t.own ? t.own0 + i : G.rim[t.rim0 + i - t.own];
        const State s = S[v]; gx[i] = (G.X[v] - o) + s.u; gv[i] = s.v;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i = l; i < min(t.tris, MOST_FACES); i += 64) {
        const uint q = G.tri[t.tri0 + i]; const uint a = q & 255, b = q >> 8 & 255, c = q >> 16 & 255; const Face f = G.face[t.tri0 + i];
        const float3 x1 = gx[b] - gx[a], x2 = gx[c] - gx[a], v1 = gv[b] - gv[a], v2 = gv[c] - gv[a];
        const float3 Fu = x1 * f.inv.x + x2 * f.inv.z, Fv = x1 * f.inv.y + x2 * f.inv.w, Gu = v1 * f.inv.x + v2 * f.inv.z, Gv = v1 * f.inv.y + v2 * f.inv.w;
        const float lu = max(length(Fu), 1e-9), lv = max(length(Fv), 1e-9); const float3 nu = Fu / lu, nv = Fv / lv;
        const float eu = lu - 1, ev = lv - 1, sh = dot(nu, nv);
        const float ku = eu < 0 ? G.kWarp * G.squeeze : G.kWarp, kv = ev < 0 ? G.kWeft * G.squeeze : G.kWeft;
        const float3 pu = nu * ku * (eu + G.damp * dot(nu, Gu)), pv = nv * kv * (ev + G.damp * dot(nv, Gv));
        const float ss = G.kShear * (sh + G.damp * (dot(Gu, nv) + dot(Gv, nu)));
        const float3 Pu = pu + ss * (nv - sh * nu), Pv = pv + ss * (nu - sh * nv);
        gf[2 * i] = -f.area * (Pu * f.inv.x + Pv * f.inv.y); gf[2 * i + 1] = -f.area * (Pu * f.inv.z + Pv * f.inv.w);
    }
    for (uint i = l; i < min(t.hins, MOST_HINGES); i += 64) {
        const uint q = G.hin[t.hin0 + i]; const float4 c = G.fold[t.hin0 + i].c; const uint4 k = uint4(q, q >> 8, q >> 16, q >> 24) & 255; const float b = G.foldDamp;
        // the four weights sum to 0, so three differences do
        gh[i] = (gx[k.x] - gx[k.w] + b * (gv[k.x] - gv[k.w])) * c.x + (gx[k.y] - gx[k.w] + b * (gv[k.y] - gv[k.w])) * c.y + (gx[k.z] - gx[k.w] + b * (gv[k.z] - gv[k.w])) * c.z;
    }
    GroupMemoryBarrierWithGroupSync();
    if (l >= t.own) return;
    const uint v = t.own0 + l; State s = S[v]; const float w = G.w[v]; if (P.sub == 0) s.v *= G.turn[v];
    if (w > 0) {
        float3 f = 0; const uint e0 = G.off[t.off0 + l], e = min(G.off[t.off0 + l + 1], e0 + 256);
        for (uint j = e0; j < e; j++) {
            const uint q = G.gat[t.gat0 + j], i = q & 1023, k = q >> 10 & 3;
            if ((q & 4096) != 0) f -= G.fold[t.hin0 + i].c[k] * gh[i];
            else f += k == 0 ? -(gf[2 * i] + gf[2 * i + 1]) : gf[2 * i + k - 1];
        }
        const float3 c = float3(G.F[4 * v], G.F[4 * v + 1], G.F[4 * v + 2]) * G.quantum;
        float3 a = w * (f + c) + G.push[v]; const float3 n = G.face1[v]; a -= n * dot(n, a);      // a sheet can't move across its face without the air on both sides
        s.v += G.dt * a;
    }
    { const float a = length(s.v); s.v *= a > 0 ? max(0, 1 - G.still * G.dt / a) : 0; }
    if (G.calm > 0) { const float a = length(s.v); if (a > G.calm && w > 0) s.v *= G.calm / a; }
    // no point goes further in a step than .45 of the way to the nearest thing: two sides that come together so never meet
    const uint r = G.room[v]; if (r != ~0u && w > 0) { const float far = .45 * (r * (G.gap * 1e-6)), go = G.dt * length(s.v); if (go > far) s.v *= far / go; }
    G.room[v] = ~0u; G.many[v] = G.F[4 * v + 3]; for (uint k = 0; k < 4; k++) G.F[4 * v + k] = 0;
    s.u += G.dt * s.v; next()[v] = s;
    // Pairs were looked for as if everything went straight on, and `loose` to its side. Two things that were not found lie
    // further apart than the gap and both their loosenesses, so while each stays within its own and half the gap they can't
    // have met. A point that doesn't has the frame done again with shorter periods.
    { const float off = distance(s.u - G.from[v], G.way[v] * (G.dt * (P.sub + 1))); if (off > G.loose[v].y) G.loose[v].y = off; if (w > 0 && off > .5 * G.gap + G.loose[v].x) G.count[3] = 1; }
    if (P.sub + 1 == G.subs) G.way[v] = (s.u - G.from[v]) / (G.dt * G.subs);
}
