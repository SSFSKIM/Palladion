// Speeds: from the particles to the faces, what pressure has to do, from it to the faces again and on beyond the liquid, and the particles' way.
#include "liquid_scene.slang"

static const float kOne = 1048576;  // a particle's whole share, as a whole number
groupshared int gV[648], gW[648];

int local6(int3 e) { const int3 k = clamp(e + 1, 0, 5); return k.x + 6 * (k.y + 6 * k.z); }
/// What a brick's particles bring: P.a 0: to the faces, their stuff and its speed; 1: to the middles of the cells, how many they are.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqToFaces(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    for (uint i = li; i < 648; i += 64) gV[i] = 0, gW[i] = 0;
    GroupMemoryBarrierWithGroupSync();
    const Brick b = bricks(0)[slot];
    const int3 base = place(b) * 4;
    const uint when = P.a == 0 ? 0 : G.steps;
    const uint to_ = min(G.first[slot * 64 + 64], G.particles);
    for (uint i = G.first[slot * 64] + li; i < to_; i += 64) {
        const Particle p = parts(0)[i];
        const float keep = P.a == 0 ? 1 - p.free : 1;
        if (keep <= 0) continue;
        const float3 x = of(p.x), v = of(p.v);
        for (uint n = 0; n < (P.a == 0 ? 3 : 1); n++) {
            const uint g = P.a == 0 ? n : 4;
            const float3 q = x / G.h - shiftOf(g), f = q - floor(q);
            const int3 n0 = int3(floor(q));
            const uint seen = b.near != 0 ? about(0, g, x, b.near, when).seen : 255;
            for (int k = 0; k < 8; k++) {
                if ((seen >> k & 1) == 0) continue;
                const int3 m = n0 + corner(k);
                const float w = share(corner(k), f) * keep;
                const uint at6 = n * 216 + local6(m - base);
                InterlockedAdd(gW[at6], int(round(w * kOne)));
                if (P.a == 0) {
                    const float3 d = placeOf(g, m) - x;
                    const float s = v[g] + p.c[3 * g] * d.x + p.c[3 * g + 1] * d.y + p.c[3 * g + 2] * d.z;
                    InterlockedAdd(gV[at6], int(round(w * clamp(s * G.toInt, -4 * kOne, 4 * kOne))));
                }
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i = li; i < 648; i += 64) {
        if (gW[i] == 0) continue;
        const uint j = i % 216;
        const int3 e = int3(j % 6, j / 6 % 6, j / 36) - 1;
        const uint s = beside4(slot, e);
        if (s >= G.flows) continue;
        if (P.a == 0) {
            const uint k = indexOf(i / 216, s, e);
            InterlockedAdd(G.push[k], gV[i]), InterlockedAdd(G.mass[k], gW[i]);
        } else InterlockedAdd(G.mass[indexOf(4, s, e)], gW[i]);
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void lqFaces(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint id = inRows(gid.xy), k = id * 64 + li;
    if (id >= G.flows * 3) return;
    const int m = G.mass[k];
    G.u0[k] = m > 0 ? float(G.push[k]) / float(m) * G.toSpeed : 0;
    G.known0[k] = m > 0 ? 1 : 0;
}
/// How far the surface is from each cell, as those see it who stand where it stands.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqOwn(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    const uint how = G.cells[slot * 64 + li];
    const int3 c = un4(li);
    float d = G.h;
    if ((how & ALL_WALL) == 0) {
        if ((how & (NEAR | IN_WALL)) == 0) {
            d = 0;
            for (int i = 0; i < 8; i++) d += .125 * phi(0)[slot * 512 + in8(2 * c + corner(i))];
        } else {
            const Brick b = bricks(0)[slot];
            // At its middle, though it may lie in a wall, as those places have it that are seen from where it stands: there it is asked how high the surface is.
            d = at(0, 3, placeOf(4, place(b) * 4 + c), b.near, P.a, G.h);
        }
    }
    G.own[slot * 64 + li] = d;
}

/// How far the surface is, with what lies in a wall or behind one as if the surface met that wall in the angle in which the liquid wets it.
float beyond(float3 y, float3 x, uint mask, uint when, float none) {
    const float3 z = outside(mask, when, y);
    if (!parted(mask, when, x, z)) return at(0, 3, z, mask, when, none) - length(y - z) * G.wets;
    const float3 up = wayOut(mask, when, x);
    const float deep = max(0, -dot(y - x, up));
    return at(0, 3, y + up * deep, mask, when, none) - deep * G.wets;
}
/// The surface's curvature, one by metres, positive for a ball of liquid.
float bent(float3 x, uint mask, uint when) {
    const float e = G.h;
    const float none = 3 * G.h;
    float v[19];
    static const int3 to_[19] = { int3(0), int3(1, 0, 0), int3(-1, 0, 0), int3(0, 1, 0), int3(0, -1, 0), int3(0, 0, 1), int3(0, 0, -1), int3(1, 1, 0), int3(1, -1, 0), int3(-1, 1, 0), int3(-1, -1, 0),
                                  int3(1, 0, 1), int3(1, 0, -1), int3(-1, 0, 1), int3(-1, 0, -1), int3(0, 1, 1), int3(0, 1, -1), int3(0, -1, 1), int3(0, -1, -1) };
    const float3 from = outside(mask, when, x);
    const bool alone = mask == 0 || wallFar(mask, when, x) > 1.5 * e;
    for (int i = 0; i < 19; i++) v[i] = alone ? at(0, 3, x + e * float3(to_[i]), mask, when, none) : beyond(x + e * float3(to_[i]), from, mask, when, none);
    const float3 g = float3(v[1] - v[2], v[3] - v[4], v[5] - v[6]) * .5, s = float3(v[1] + v[2], v[3] + v[4], v[5] + v[6]) - 2 * v[0];
    const float xy = .25 * (v[7] - v[8] - v[9] + v[10]), xz = .25 * (v[11] - v[12] - v[13] + v[14]), yz = .25 * (v[15] - v[16] - v[17] + v[18]), l = dot(g, g);
    const float k = (s.x * (g.y * g.y + g.z * g.z) + s.y * (g.x * g.x + g.z * g.z) + s.z * (g.x * g.x + g.y * g.y) - 2 * (xy * g.x * g.y + xz * g.x * g.z + yz * g.y * g.z)) / (l * sqrt(l) + 1e-20 * e);
    return clamp(k, -2, 2) / e;
}
/// What presses at the surface, less than the liquid's weight under a level one: so a level surface makes no speed at all. In the solve's
/// units, dt by density and cell.
float atSurface(float3 q, uint mask) {
    return G.dt / G.h * ((G.sigma > 0 ? G.sigma * bent(q, mask, 0) : 0) + G.gravity * (q.z - G.middle));
}
float ownAt(uint slot, int3 c) { const uint s = beside4(slot, c); return s < G.flows ? G.own[s * 64 + in4(c)] : G.h; }

/// The equations. P.a 0: that nothing flows into or out of a cell; 1: that particles which crowd go apart.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqRows(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    const uint me = slot * 64 + li;
    const int3 c = un4(li);
    const float own = G.own[me];
    float diag = 0, rhs = 0;
    float3 next = 0;
    if (own < 0) {
        const Brick b = bricks(0)[slot];
        bool rim = own > -1.1 * G.h;
        for (int s = 0; s < 6; s++) {
            const int a = s / 2, up = s & 1;
            int3 one = 0;
            one[a] = 1;
            const int3 fc = up != 0 ? c + one : c, other = up != 0 ? c + one : c - one;
            const uint fs = beside4(slot, fc);
            float open = 1, v = 0, wall = 0;
            if (fs < G.flows) {
                const uint k = indexOf(a, fs, fc);
                open = G.open[k], v = G.u0[k], wall = G.wall[k];
            }
            if (P.a == 0) rhs -= (up != 0 ? 1 : -1) * (open * v + (1 - open) * wall);
            if (open <= 0) continue;
            const float e = ownAt(slot, other);
            if (e < 0) {
                diag += open;
                if (up != 0) next[a] = open;
            } else if (P.a == 0) {
                const float to_ = own / (own - e), th = clamp(to_, .05, 1);
                diag += open / th;
                const float3 x = placeOf(4, place(b) * 4 + c);
                rhs += open / th * atSurface(x + (float3(other - c)) * (G.h * saturate(to_)), b.near);
            } else diag += open, rim = true;
        }
        if (P.a != 0) {
            // How many of its reach's places no wall takes, and how many particles are there.
            float full = 1;
            const uint how = G.cells[me];
            if ((how & (NEAR | IN_WALL)) != 0) {
                const float3 x = placeOf(4, place(b) * 4 + c);
                const float3 from = (how & IN_WALL) != 0 ? outside(b.near, G.steps, x) : x;
                full = 0;
                for (int i = 0; i < 64; i++) {
                    const float3 e = (float3(un4(uint(i))) + .5) * .5 - 1;
                    const float3 y = x + e * G.h;
                    const float d = wallFar(b.near, G.steps, y);
                    if (d < -.25 * G.h || parted(b.near, G.steps, d < .02 * G.h ? outside(b.near, G.steps, y) : y, from)) continue;
                    full += (1 - abs(e.x)) * (1 - abs(e.y)) * (1 - abs(e.z)) * saturate(.5 + d / (.5 * G.h));
                }
                full /= 8;  // what the 64 shares come to
            }
            float off = clamp(float(G.mass[indexOf(4, slot, c)]) / (kOne * G.ppc) + (1 - full) - 1, -.5, .5);
            if (rim) off = max(off, 0);
            rhs = off;
        }
        if (P.a != 0 || G.shut[slot] != 0) diag *= 1.001;  // a pool that has no surface may be pressed a hair together: else it has no answer
    }
    G.d[me] = diag, G.r[me] = diag > 0 ? rhs : 0, G.x[me] = 0;  // one with walls all round has nobody to press on
    for (int a = 0; a < 3; a++) G.a[a][me] = next[a];
}
/// The speeds that the pressure leaves (P.a 0), or how far particles are to go (1).
[shader("compute")]
[numthreads(64, 1, 1)]
void lqProject(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint id = inRows(gid.xy), slot = id / 3, a = id % 3;
    if (slot >= G.flows) return;
    const int3 c = un4(li);
    int3 one = 0;
    one[a] = 1;
    const uint k = indexOf(a, slot, c), ls = beside4(slot, c - one);
    const uint hi = slot * 64 + li, lo = min(ls, G.flows - 1) * 64 + in4(c - one);
    const float e = G.own[hi], d = ls < G.flows ? G.own[lo] : G.h, open = G.open[k];
    const float pe = e < 0 ? G.x[hi] : 0, pd = ls < G.flows && d < 0 ? G.x[lo] : 0;
    if (P.a != 0) {
        G.u0[k] = open > 0 && (d < 0 || e < 0) ? -(pe - pd) * G.h : 0;
        return;
    }
    if (open <= 0 || (!(d < 0) && !(e < 0))) { G.known0[k] = 0; return; }
    float by = pe - pd;
    if (!(d < 0) || !(e < 0)) {
        const float to_ = d < 0 ? d / (d - e) : e / (e - d), th = clamp(to_, .05, 1);
        const Brick b = bricks(0)[slot];
        const float3 x = placeOf(4, place(b) * 4 + c);
        const float ps = atSurface(d < 0 ? x + float3(one) * (G.h * (saturate(to_) - 1)) : x - float3(one) * (G.h * saturate(to_)), b.near);
        by = d < 0 ? (ps - pd) / th : (pe - ps) / th;
    }
    G.u0[k] -= by, G.known0[k] = 1;
}
/// Speeds go on beyond the liquid, a place in each round, and round no wall. P.a: which half it reads.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqSpread(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint id = inRows(gid.xy), slot = id / 3, g = id % 3;
    if (slot >= G.flows) return;
    float* u = P.a != 0 ? G.u1 : G.u0; float* v = P.a != 0 ? G.u0 : G.u1;
    uint* k0 = P.a != 0 ? G.known1 : G.known0; uint* k1 = P.a != 0 ? G.known0 : G.known1;
    const int3 c = un4(li);
    const uint me = indexOf(g, slot, c), how = G.faces[me];
    float s = u[me];
    uint k = k0[me];
    if (k == 0 && (how & ALL_WALL) == 0) {
        int m = 0;
        s = 0;
        for (int a = 0; a < 3; a++) {
            int3 one = 0;
            one[a] = 1;
            const uint n1 = beside4(slot, c + one), n0 = beside4(slot, c - one);
            if (n1 < G.flows && (how >> a & 1) != 0) { const uint i = indexOf(g, n1, c + one); if (k0[i] != 0) s += u[i], m++; }
            if (n0 < G.flows) { const uint i = indexOf(g, n0, c - one); if (k0[i] != 0 && (G.faces[i] >> a & 1) != 0) s += u[i], m++; }
        }
        if (m != 0) s /= m, k = 1; else s = 0;
    }
    v[me] = s, k1[me] = k;
}
/// Where a face lies in a wall there is no flow into it: P.a 0 to the other half, 1 all of it back.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqAlong(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint id = inRows(gid.xy), slot = id / 3, g = id % 3;
    if (slot >= G.flows) return;
    const uint me = slot * 192 + g * 64 + li;
    if (P.a != 0) { G.u0[me] = G.u1[me]; return; }
    float s = G.u0[me];
    if ((G.faces[me] & IN_WALL) != 0) {
        const Brick b = bricks(0)[slot];
        const float3 x = outside(b.near, 0, placeOf(g, place(b) * 4 + un4(li)));
        uint k;
        wallFar(b.near, 0, x, k);
        const float3 n = wayOut(b.near, 0, x), v = speedAt(0, x, b.near);
        s = (v + n * dot(speedOf(k, 0, x) - v, n))[g];
    }
    G.u1[me] = s;
}
/// Each particle takes the speed of its place, and goes. One that is free falls by itself.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqMove(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles) return;
    Particle p = parts(0)[i];
    const float3 x0 = of(p.x);
    const uint mask = nearOf(0, x0);
    float3 v = of(p.v) - float3(0, 0, G.gravity * G.dt);
    const float fr = p.free;
    if (fr < 1)
        for (uint g = 0; g < 3; g++) {
            float3 s;
            const float u = mixed(about(0, g, x0, mask, 0), g, s, 0);
            v[g] = lerp(u, v[g], fr);
            for (uint k = 0; k < 3; k++) p.c[3 * g + k] = s[k] * (1 - fr);
        }
    else for (uint k = 0; k < 9; k++) p.c[k] = 0;
    float3 x = x0;
    bool met = false;
    for (uint k = 0; k < min(G.steps, 32); k++) x = stepped(0, x, k, 1, mask, fr >= .5, v, met);
    if (fr >= .5 && met) v = (x - x0) / G.dt;
    if (fr >= .5 && met && G.sigma > 0) {  // a drop on a wall: its rim holds on by as much as the liquid doesn't wet it, against all of its weight
        uint k;
        const float d = G.h / pow(G.ppc, 1. / 3);
        wallFar(mask, G.steps, x, k);
        const float3 w = speedOf(k, G.steps, x), by = v - w;
        v = w + by * max(0, 1 - G.dt * G.sigma * max(1 - G.wets, .1) / (d * d) / max(length(by), 1e-9));
    }
    if (!(dot(v, v) < 1e8) || !(dot(x, x) < 1e10)) { InterlockedAdd(G.count[WRONG], 1); v = 0, x = x0; }
    p.x = to(x), p.v = to(v);
    parts(0)[i] = p;
    InterlockedMax(G.count[FAST], asuint(length(v)));
    const int3 c = int3(floor(x / G.h)) + (1 << 30);
    for (uint k = 0; k < 3; k++) InterlockedMin(G.count[LOW + k], uint(c[k])), InterlockedMax(G.count[LOW + 3 + k], uint(c[k]));
}
/// Those that crowd go apart, by what the second solve found.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqApart(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles) return;
    const float3 x = of(parts(0)[i].x);
    const uint mask = nearOf(0, x), w = G.steps;
    float3 by = float3(at(0, 0, x, mask, w, 0), at(0, 1, x, mask, w, 0), at(0, 2, x, mask, w, 0));
    const float l = length(by);
    if (l > .4 * G.h) by *= .4 * G.h / l;
    float3 y = x + by;
    if (mask != 0) {
        for (int k = 0; k < 2; k++) y = outside(mask, w, y);
        if (parted(mask, w, x, y)) y = x;
    }
    if (!(dot(y, y) < 1e10)) y = x;
    parts(0)[i].x = to(y);
}
