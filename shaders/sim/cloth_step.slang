// One small step of a cloth, a tile of 64 points at a time: a group reads its points and their rim, works out faces and
// hinges in its own memory, gathers and moves its own points. Nothing is added up across groups, so no order shows.
#include "cloth_scene.slang"
static const uint kPoints = 224, kFaces = 224, kHinges = 400;  // cpp/sim/src/cloth/tiles.h refuses a tile with more
groupshared float3 gx[kPoints];
groupshared float3 gv[kPoints];
groupshared float3 gf[2 * kFaces];
groupshared float3 gh[kHinges];

/// What a push makes of a point's way where it is held between things: `e` as `eases` has it, `w` 1 / its mass.
float3 eased(int e[6], float w, float3 a) {
    const float k = G.mass * kEase * w;
    const float x = 1 + k * float(e[0]), y = 1 + k * float(e[1]), z = 1 + k * float(e[2]), xy = k * float(e[3]), xz = k * float(e[4]), yz = k * float(e[5]);
    // By its Cholesky's factors: they lose nothing where it is held ten thousand times as hard one way as the others.
    const float A = 1 / x, p = xy * A, q = xz * A, B = 1 / max(y - p * xy, 1), r = (yz - p * xz) * B, C = 1 / max(z - q * xz - r * (yz - p * xz), 1);
    const float b1 = a.y - p * a.x, c1 = a.z - q * a.x - r * b1;
    const float vz = c1 * C, vy = b1 * B - r * vz, vx = a.x * A - p * vy - q * vz;
    return float3(vx, vy, vz);
}
/// What the cloth does to a stiff body at a place that is tied to it; `swing`: how much more of that a metre brings.
void pulls(uint o, float3 arm, float3 f, float swing) {
    InterlockedMax(G.stiff.stirred[o], 1u);
    if (G.waits != 0 || !freeOf(G.stiff, o)) return;
    const Body b = G.stiff.body[o];
    const float3 l = twistOf(o, arm, f);
    const float s = dot(f, f), yields = b.im + (s > 0 ? dot(l * l, of(b.ii)) / s : 0);
    InterlockedAdd(G.stiff.sums[13 * o + 12], int(min(swing * yields / kRate, 2.1e9 / max(G.stiff.among[o], 1))));
    giveBody(o, f * b.im, l * of(b.ii) * (G.stiff.shapes[b.shape].reach * b.size));
}
void moved<let Both : bool>(uint3 gid, uint l) {
    const Tile t = tileAt(gid.x);
    State* S = now();
    const float3 o = placeOf(t.own0);
    for (uint i = l; i < min(t.own + t.rim, kPoints); i += 64) {
        const uint v = i < t.own ? t.own0 + i : G.rim[t.rim0 + i - t.own];
        const State s = S[v];
        gx[i] = (placeOf(v) - o) + of(s.u), gv[i] = of(s.v);
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i = l; i < min(t.tris, kFaces); i += 64) {
        const uint3 k = min(bytes3(G.tri[t.tri0 + i]), kPoints - 1);
        const Face f = G.face[t.tri0 + i];
        const float3 x1 = gx[k.y] - gx[k.x], x2 = gx[k.z] - gx[k.x], v1 = gv[k.y] - gv[k.x], v2 = gv[k.z] - gv[k.x];
        const float3 Fu = x1 * f.inv[0] + x2 * f.inv[2], Fv = x1 * f.inv[1] + x2 * f.inv[3];
        const float3 Gu = v1 * f.inv[0] + v2 * f.inv[2], Gv = v1 * f.inv[1] + v2 * f.inv[3];
        const float lu = max(length(Fu), 1e-9), lv = max(length(Fv), 1e-9);
        const float3 nu = Fu / lu, nv = Fv / lv;
        const float eu = lu - 1, ev = lv - 1, sh = dot(nu, nv);
        const float ku = eu < 0 ? G.kWarp * G.squeeze : G.kWarp, kv = ev < 0 ? G.kWeft * G.squeeze : G.kWeft;
        // A weave stretches easily until its threads lie straight, and then two and a half times as hard.
        const float3 pu = nu * ku * (eu + 1.5 * max(0, eu - .02) + G.damp * dot(nu, Gu)), pv = nv * kv * (ev + 1.5 * max(0, ev - .02) + G.damp * dot(nv, Gv));
        const float ss = G.kShear * (sh + G.damp * (dot(Gu, nv) + dot(Gv, nu)));
        const float3 Pu = pu + ss * (nv - sh * nu), Pv = pv + ss * (nu - sh * nv);
        gf[2 * i] = -f.area * (Pu * f.inv[0] + Pv * f.inv[1]), gf[2 * i + 1] = -f.area * (Pu * f.inv[2] + Pv * f.inv[3]);
    }
    for (uint i = l; i < min(t.hins, kHinges); i += 64) {
        const uint q = G.hin[t.hin0 + i];
        const Fold c = G.fold[t.hin0 + i];
        const uint4 k = min(uint4(q, q >> 8, q >> 16, q >> 24) & 255, kPoints - 1);
        const float b = G.foldDamp;
        // The four weights sum to 0, so three differences do.
        gh[i] = (gx[k.x] - gx[k.w] + b * (gv[k.x] - gv[k.w])) * c.c[0] + (gx[k.y] - gx[k.w] + b * (gv[k.y] - gv[k.w])) * c.c[1] +
                (gx[k.z] - gx[k.w] + b * (gv[k.z] - gv[k.w])) * c.c[2];
    }
    GroupMemoryBarrierWithGroupSync();
    if (l >= t.own) return;
    const uint v = t.own0 + l;
    const float w = G.w[v];
    float3 su = of(S[v].u), sv = of(S[v].v);
    const uint tie = Both ? G.tied[v] : 0;
    uint by = 0;                    // the body that it is tied to, where on it, from its middle, and where that is as the small step ends, and the rope between
    float3 arm = 0, end = 0;
    float rope = 0;
    if (tie != 0) {
        const Pin p = G.pins[min(tie, G.pinN) - 1];
        by = p.led & 0x7FFFFFFF, arm = armTo(of(p.at), by);
        end = (of(G.stiff.bodies[by].X) - placeOf(v)) + of(G.stiff.bodies[by].u) + arm + G.dt * (speedOf(by) + cross(spinOf(by), arm));
        rope = p.far + lerp(G.holds[p.hold].slack0, G.holds[p.hold].slack1, P.a.z);
    }
    if (w > 0 || tie != 0) {
        float3 f = 0;
        const uint e0 = half(G.off, t.off0 + l), e = min(half(G.off, t.off0 + l + 1), e0 + 256);
        for (uint j = e0; j < e; j++) {
            const uint q = half(G.gat, t.gat0 + j), i = q & 1023, k = q >> 10 & 3;
            if ((q & 4096) != 0) {
                if (i < kHinges) f -= G.fold[t.hin0 + i].c[k] * gh[i];
            } else if (i < kFaces) f += k == 0 ? -(gf[2 * i] + gf[2 * i + 1]) : gf[2 * i + k - 1];
        }
        const int3 pushed = int3(G.F[4 * v], G.F[4 * v + 1], G.F[4 * v + 2]);
        float3 c = float3(pushed);
        if (G.F[4 * v + 3] >= kWide) c = float3((pushed >> 16) + int3(G.wide[3 * v], G.wide[3 * v + 1], G.wide[3 * v + 2])) * 65536 + float3(pushed & 0xFFFF);
        c *= G.quantum;
        if (w <= 0) {  // held by a body: that gets all that pulls at it here
            sv = (end - su) / G.dt;
            // But for its own weight: with that it falls as the body does, which knows nothing of being the heavier for it.
            pulls(by, arm, f + c + (of(G.push[v]) - of(G.stiff.gravity)) / max(G.free[v], 1e-30), G.kWarp + G.kWeft);
        } else {
            int held[6];
            if (Both) {
                for (int k = 0; k < 6; k++) held[k] = G.eases[6 * v + k];
                sv += eased(held, w, G.dt * (w * (f + c) + of(G.push[v])));
            } else sv += G.dt * (w * (f + c) + of(G.push[v]));
            const float a = length(sv);
            sv *= a > 0 ? max(0, 1 - G.still * G.dt / a) : 0;
            sv *= 1 - G.rub * G.dt;
            if (G.calm > 0 && a > G.calm) sv *= G.calm / a;
            if (G.ropes != 0) {  // a rope pulls once it is stretched out, and never pushes
                const Rope r = G.rope[v];
                const float3 a = of(r.at) + of(r.v) * (G.dt * (P.sub + 1)), d = su + G.dt * sv - a;
                const float far = length(d);
                if (r.far >= 0 && far > r.far) sv = (a + d * (r.far / far) - su) / G.dt;
            }
            if (tie != 0) {  // on a rope to a body: as above, and the body gets what the rope takes from it
                const float3 d = su + G.dt * sv - end;
                const float far = length(d);
                if (far > rope) {
                    const float3 less = d * ((rope / far - 1) / G.dt);
                    sv += less;
                    pulls(by, arm, -less / (w * G.dt), 1 / (w * G.dt * G.dt));
                }
            }
            // No point goes further in a step than .45 of the way to the nearest thing, seen from how the two go together: two sides that
            // come together so never meet, a body doesn't run over what it is about to push, and layers that are wrung tight turn as one.
            // Bodies have the last word. What they do is given, and a point between them and other cloth would else be led through them.
            for (int k = 1; k >= 0; k--) {
                const uint r = G.room[2 * v + k];
                if (r == ~0u) continue;
                int* go = G.ride + 8 * v + 4 * k;
                const float3 ride = go[3] > 0 ? float3(go[0], go[1], go[2]) * (100 * kRide / float(go[3])) : 0;
                const float far = .45 * (r * (G.gap * 1e-6));
                if (Both && r < 1000000 && max(held[0], max(held[1], held[2])) > 0) {
                    // What a cup presses on a table is a tenth of the gap from both and slides on as fast as it is pulled: only the way across is so short.
                    const float one = 1 / (float(held[0]) + float(held[1]) + float(held[2]));
                    const float3 rel = sv - ride, across = one * float3(float(held[0]) * rel.x + float(held[3]) * rel.y + float(held[4]) * rel.z, float(held[3]) * rel.x + float(held[1]) * rel.y + float(held[5]) * rel.z, float(held[4]) * rel.x + float(held[5]) * rel.y + float(held[2]) * rel.z);
                    const float way = G.dt * length(across);
                    if (way > far) sv -= across * (1 - far / way);
                    continue;
                }
                const float way = G.dt * length(sv - ride);
                if (way > far) sv = ride + (sv - ride) * (far / way);
            }
        }
    }
    G.room[2 * v] = ~0u, G.room[2 * v + 1] = ~0u, G.many[v] = uint(G.F[4 * v + 3]) & 0xFFFFu;
    if (G.F[4 * v + 3] >= kWide)
        for (uint k = 0; k < 3; k++) G.wide[3 * v + k] = 0;
    for (uint k = 0; k < 4; k++) G.F[4 * v + k] = 0, G.ride[8 * v + k] = 0, G.ride[8 * v + 4 + k] = 0;
    if (Both)
        for (uint k = 0; k < 6; k++) G.eases[6 * v + k] = 0;
    su += G.dt * sv;
    State s;
    s.u = to(su), s.v = to(sv);
    next()[v] = s;
    // Pairs were looked for as if everything went straight on, and `loose` to its side. Two things that were not found lie
    // further apart than the gap and both their loosenesses, so while each stays within its own and half the gap they can't
    // have met. A point that doesn't has the step done again with shorter periods.
    const float3 gone = su - of(G.from[v]);
    const float off = length(gone - of(G.way[v]) * (G.dt * (P.sub + 1)));
    if (off > G.loose[2 * v + 1]) G.loose[2 * v + 1] = off;
    if (w > 0 && off > .5 * G.gap + G.loose[2 * v] && G.count[1] <= G.maxPairs && G.count[2] <= G.maxHits) G.count[3] = 1;
    if (P.sub + 1 == G.subs) G.way[v] = to(gone / (G.dt * G.subs));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void clothMove(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) { moved<false>(gid, l); }
// Beside stiff bodies in the same run.
[shader("compute")]
[numthreads(64, 1, 1)]
void clothMoveBoth(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) { moved<true>(gid, l); }
