// Speeds: from the particles to the faces, what pressure has to do, from it to the faces again and on beyond the liquid, and the particles' way.
#include "liquid_scene.slang"

static const float kHolds = .3;      // of the two angles' cosines how much they differ by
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
        [loop] for (uint n = 0; n < (P.a == 0 ? 3 : 1); n++) {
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
/// How far the surface is from each cell, as those see it who stand where it stands. The particles are in the order of their cells.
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
        // More of it in a cell than goes into one is liquid, wherever the surface is: a sheet thinner than a cell has none in sight of its middle, and what
        // comes to it after that would lie in a layer without an end.
        const uint i = slot * 64 + li, many = G.first[i + 1] - G.first[i];
        if (d > -.25 * G.h && float(many) > .3 * G.ppc) {
            float full = 0;
            for (int k = 0; k < 8; k++) full += .125 * saturate(.5 + G.solid[slot * 512 + in8(2 * c + corner(k))] / (.5 * G.h));
            if (float(many) > 1 + 1.25 * G.ppc * full) d = -.25 * G.h;
        }
    }
    G.own[slot * 64 + li] = d;
}

/// How far the surface is, with what lies in a wall or behind one as if the surface met that wall in the angle in which the liquid wets it.
/// `y`: a place, which it changes to the one that is asked; returned is how much deeper the first lies.
float beyond(inout float3 y, float3 x, uint mask, uint when) {
    const float3 z = outside(mask, when, y);
    if (!parted(mask, when, x, z)) { const float d = length(y - z); y = z; return d; }
    const float3 up = wayOut(mask, when, x);
    const float deep = max(0, -dot(y - x, up));
    y += up * deep;
    return deep;
}
/// The surface's curvature, one by metres, positive for a ball of liquid.
float bent(float3 x, uint mask, uint when) {
    const float e = G.h;
    float v[19];
    static const int3 to_[19] = { int3(0), int3(1, 0, 0), int3(-1, 0, 0), int3(0, 1, 0), int3(0, -1, 0), int3(0, 0, 1), int3(0, 0, -1), int3(1, 1, 0), int3(1, -1, 0), int3(-1, 1, 0), int3(-1, -1, 0),
                                  int3(1, 0, 1), int3(1, 0, -1), int3(-1, 0, 1), int3(-1, 0, -1), int3(0, 1, 1), int3(0, 1, -1), int3(0, -1, 1), int3(0, -1, -1) };
    float far;
    const float3 from = outside(mask, when, x, far);
    [loop] for (int i = 0; i < 19; i++) {
        float3 y = x + e * float3(to_[i]);
        const float deep = far > 1.5 * e ? 0 : beyond(y, from, mask, when);
        v[i] = at(0, 3, y, mask, when, 3 * G.h) - deep * G.wets;
    }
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

/// A film on a wall that is thinner than a cell has no pressure of its own, so what holds it is said here: its rim is drawn in by what more surface
/// costs, as far as the liquid doesn't wet that wall, and all of it is held back by the wall it lies on. And wherever a surface ends at a wall it holds
/// on there: a line that goes on meets it in a wider angle than one that goes back.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqFilm(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint id = inRows(gid.xy), slot = id / 3, a = id % 3;
    if (slot >= G.flows) return;
    const Brick b = bricks(0)[slot];
    const int3 c = un4(li), o = c - along(int(a));
    const uint me = slot * 192 + a * 64 + li, lo = beside4(slot, o);
    if (b.near == 0 || G.known0[me] == 0 || lo >= G.flows || (G.faces[me] & (IN_WALL | ALL_WALL)) != 0) return;
    const float e1 = G.own[slot * 64 + li], e0 = G.own[lo * 64 + in4(o)];
    if (min(e0, e1) < -G.h) return;
    const float3 x = placeOf(a, place(b) * 4 + c);
    uint k;
    const float d = wallFar(b.near, 0, x, k);
    if (d > G.h) return;
    const float t = max(float(G.mass[me]) / (kOne * G.ppc), .1) * G.h;  // how thick it is
    const uint i1 = slot * 64 + li, i0 = lo * 64 + in4(o);
    const int wet = (G.first[i1 + 1] != G.first[i1] ? 1 : 0) - (G.first[i0 + 1] != G.first[i0] ? 1 : 0);
    const float w = speedOf(k, 0, x)[a], up = wayOut(b.near, 0, x)[a];
    float v = G.u0[me] - w;
    if (min(e0, e1) < 0) {
        G.u0[me] = w + v * max(0, 1 - G.dt * G.sigma * kHolds / (G.h * G.h) / max(abs(v), 1e-9));
        return;
    }
    const float pull = G.sigma * max(1 - G.wets, 0) * max(1 - up * up, 0);
    v += clamp(G.dt * pull / (t * G.h), 0, sqrt(2 * pull / t)) * wet;
    G.u0[me] = w + v / (1 + G.dt * 3 * max(G.drag, 1e-6) / (t * t));
}

/// How much liquid is in each cell, about each edge and each face, by the surface's places; and no pressure yet.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqFull(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    const int3 c = un4(li);
    for (uint g = 0; g < 7; g++) {
        // The first of the eight places about it: a cell's own, half a cell lower along what crosses an edge, and along what a face looks to.
        const int3 low = g == 0 ? int3(0) : g < 4 ? along(int(g) - 1) - 1 : -along(int(g) - 4);
        float s = 0;
        for (int i = 0; i < 8; i++) {
            const int3 n = 2 * c + low + corner(i);
            const uint q = beside4(slot, n >> 1);
            if (q < G.flows) s += saturate(.5 - phi(0)[q * 512 + in8(n)] / (.5 * G.h));
        }
        G.work[slot * 512 + 64 * g + li] = s / 8;
    }
    G.work[slot * 512 + kSoFar + li] = 0;
}

/// Of a thick liquid: P.a 0: the speeds that its particles brought are kept in `before`. 1: what its drag's solve is asked, by weight: those, and
/// what the pressure so far does, that of the surface too. 2: the pressure that was found is added to it.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqAsk(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    if (P.a == 2) { G.work[slot * 512 + kSoFar + li] += G.x[slot * 64 + li]; return; }
    const int3 c = un4(li);
    for (int a = 0; a < 3; a++) {
        const uint me = slot * 192 + 64 * a + li;
        if (P.a == 0) { G.before[me] = G.u0[me]; continue; }
        float s = G.work[slot * 512 + kFaces + 64 * a + li] * G.before[me];
        if (P.b != 0) {
            const int3 o = c - along(a);
            const float v1 = G.work[slot * 512 + li], v0 = workAt(slot, 0, o);
            if (v0 > 0 || v1 > 0) {
                const Brick b = bricks(0)[slot];
                const float ps = v0 == v1 ? 0 : atSurface(placeOf(a, place(b) * 4 + c), b.near);
                const float p1 = ownAt(slot, c) < 0 ? G.work[slot * 512 + kSoFar + li] : ps, p0 = ownAt(slot, o) < 0 ? workAt(slot, kSoFar, o) : ps;
                s += v0 * (p0 - ps) - v1 * (p1 - ps);
            }
        }
        ((float*)G.known0)[me] = s;
    }
}
/// The equations. P.a 0: that nothing flows into or out of a cell (P.b 1: the surface's pressure has been at work already); 1: that particles which crowd go apart.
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
    const int3 first = place(bricks(0)[slot]) * 4;
    if (own < 0 && !beyond(first + c)) {
        const Brick b = bricks(0)[slot];
        bool sea = false;
        bool rim = own > -1.1 * G.h;
        [loop] for (int s = 0; s < 6; s++) {
            const int a = s / 2, up = s & 1;
            int3 one = 0;
            one[a] = 1;
            const int3 fc = up != 0 ? c + one : c, other = up != 0 ? c + one : c - one;
            const uint fs = beside4(slot, fc);
            float open = 1, v = 0, wall = 0;
            if (fs < G.flows) {
                const uint k = indexOf(a, fs, fc);
                open = G.open[k], v = G.u0[k], wall = P.a == 0 && open < 1 ? wallOf(k, a, place(bricks(0)[slot]) * 4 + fc) : 0;
            }
            if (P.a == 0) rhs -= (up != 0 ? 1 : -1) * (open * v + (1 - open) * wall);
            if (open <= 0) continue;
            const float e = ownAt(slot, other);
            if (e < 0 && beyond(first + other)) {
                sea = true;
                if (P.a != 0) { diag += open; continue; }
                const float3 x = placeOf(4, first + c);
                const float y = yields(a);
                diag += open * y, rhs += open * pressBeyond(0, placeOf(4, first + other), x, a);
            } else if (e < 0) {
                diag += open;
                if (up != 0) next[a] = open;
            } else if (P.a == 0) {
                const float to_ = own / (own - e), th = clamp(to_, .05, 1);
                diag += open / th;
                const float3 x = placeOf(4, place(b) * 4 + c);
                if (P.b == 0) rhs += open / th * atSurface(x + (float3(other - c)) * (G.h * saturate(to_)), b.near);
            } else diag += open, rim = true;
        }
        if (P.a != 0) {
            // How many of its reach's places no wall takes, how many of those are in the surface, and how many particles are there.
            float full = 1, in_ = 0;
            const uint how = G.cells[me];
            const bool near = (how & (NEAR | IN_WALL)) != 0;
            if (near || rim) {
                const float3 x = placeOf(4, place(b) * 4 + c);
                const float3 from = near && (how & IN_WALL) != 0 ? outside(b.near, G.steps, x) : x;
                full = 0;
                [loop] for (int i = 0; i < 64; i++) {
                    const float3 e = (float3(un4(uint(i))) + .5) * .5 - 1;
                    float part = (1 - abs(e.x)) * (1 - abs(e.y)) * (1 - abs(e.z));
                    if (near) {
                        float d;
                        const float3 z = outside(b.near, G.steps, x + e * G.h, d);
                        if (d < -.25 * G.h || parted(b.near, G.steps, z, from)) continue;
                        part *= saturate(.5 + d / (.5 * G.h));
                    }
                    full += part;
                    if (!rim) continue;
                    const int3 n = 2 * c - 1 + un4(uint(i));
                    const uint q = beside4(slot, n >> 1);
                    if (q < G.flows) in_ += part * saturate(.5 - phi(0)[q * 512 + in8(n)] / (.5 * G.h));
                }
                full /= 8, in_ /= 8;  // what the 64 shares come to
            }
            const float there = float(G.mass[indexOf(4, slot, c)]) / (kOne * G.ppc);
            float off = clamp(there + (1 - full) - 1, -.5, .5);
            // Beside the surface it is to be as full as the surface says, or liquid without a particle would stand there still, as if frozen. A
            // sheet that is drawn out is no fuller for that.
            if (rim) off = max(off, 0) + clamp(there - in_, -.5, 0);
            rhs = sea ? 0 : off;  // beside the sea's water nobody has counted what is beyond
        }
        if (P.a != 0 || G.shut[slot] != 0) diag *= 1.001;  // a pool that has no surface may be pressed a hair together: else it has no answer
    }
    G.d[me] = diag, G.r[me] = diag > 0 ? rhs : 0, G.x[me] = 0;  // one with walls all round has nobody to press on
    for (int a = 0; a < 3; a++) G.a[a][me] = next[a];
}
/// The speeds that the pressure leaves (P.a 0; P.b as above), or how far particles are to go (1).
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
    float pe = e < 0 ? G.x[hi] : 0, pd = ls < G.flows && d < 0 ? G.x[lo] : 0;
    const int3 at_ = place(bricks(0)[slot]) * 4 + c;
    const bool be = beyond(at_), bd = beyond(at_ - one);
    if (be || bd) {
        if (be && bd) { if (P.a != 0) G.u0[k] = 0; return; }  // it goes as the sea does
        if (P.a == 0) {
            if ((be ? d : e) >= 0) return;
            const float3 xe = placeOf(4, at_), xd = placeOf(4, at_ - one);
            if (be && e < 0) pe = pressBeyond(pd, xe, xd, int(a)); else if (bd && d < 0) pd = pressBeyond(pe, xd, xe, int(a));
        }
    }
    if (P.a != 0) {
        G.u0[k] = open > 0 && (d < 0 || e < 0) ? -(pe - pd) * G.h : 0;
        return;
    }
    if (open <= 0) { G.known0[k] = 0; return; }
    if (!(d < 0) && !(e < 0)) {  // no pressure is known there: what particles brought to it falls, where nothing beside it knows better
        G.known0[k] = G.mass[k] > 0 ? 2 : 0;
        if (a == 2 && P.b == 0 && G.mass[k] > 0) {
            G.u0[k] -= G.gravity * G.dt;
            if (G.drag > 0) G.before[k] -= G.gravity * G.dt;
        }
        return;
    }
    float by = pe - pd;
    if (!(d < 0) || !(e < 0)) {
        const float to_ = d < 0 ? d / (d - e) : e / (e - d), th = clamp(to_, .05, 1);
        const Brick b = bricks(0)[slot];
        const float3 x = placeOf(4, place(b) * 4 + c);
        const float ps = P.b != 0 ? 0 : atSurface(d < 0 ? x + float3(one) * (G.h * (saturate(to_) - 1)) : x - float3(one) * (G.h * saturate(to_)), b.near);
        by = d < 0 ? (ps - pd) / th : (pe - ps) / th;
    }
    G.u0[k] -= by, G.known0[k] = 1;
}
/// Speeds go on beyond the liquid, a place in each round, and round no wall; those that only particles say (2) where nothing beside them is
/// known. P.a: which half it reads.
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
    if (k != 1 && (how & ALL_WALL) == 0) {
        float m = 0;
        const float own = s;
        s = 0;
        for (int a = 0; a < 3; a++) {
            int3 one = 0;
            one[a] = 1;
            const uint n1 = beside4(slot, c + one), n0 = beside4(slot, c - one);
            if (n1 < G.flows && (how >> a & 1) != 0) { const uint i = indexOf(g, n1, c + one); if (k0[i] == 1) { const float w = max(G.open[i], .02); s += w * u[i], m += w; } }
            if (n0 < G.flows) { const uint i = indexOf(g, n0, c - one); if (k0[i] == 1 && (G.faces[i] >> a & 1) != 0) { const float w = max(G.open[i], .02); s += w * u[i], m += w; } }
        }
        if (m > 0) s /= m, k = 1; else if (k == 2) s = own, k = 1; else s = 0;
    }
    v[me] = s, k1[me] = k;
}
/// What particles are told of a face that a wall takes a part of: how fast its liquid goes in the part that is open, and in the rest as what is
/// about it goes, but not into the wall. Through a slit it may have to go many times as fast as all about it; told that, the particles beside the slit
/// would bring it to the next step's wider faces, and so on without an end. P.a 0 to the other half, 1 all of it back.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqAlong(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint id = inRows(gid.xy), slot = id / 3, g = id % 3;
    if (slot >= G.flows) return;
    const uint me = slot * 192 + g * 64 + li;
    if (P.a != 0) { G.u0[me] = G.u1[me]; return; }
    float s = G.u0[me];
    const float open = G.open[me];
    if ((G.faces[me] & IN_WALL) != 0 || open < .999) {
        const Brick b = bricks(0)[slot];
        const float3 x = outside(b.near, 0, placeOf(g, place(b) * 4 + un4(li)));
        uint k;
        wallFar(b.near, 0, x, k);
        byOpen = true;
        const float3 n = wayOut(b.near, 0, x), v = speedAt(0, x, b.near);
        const float3 w = speedOf(k, 0, x);
        const float t = G.dt * G.drag / (G.h * G.h);  // a thick one stands with it altogether
        s = lerp(lerp(v + n * dot(w - v, n), w, t / (t + 1))[g], s, open);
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
        [loop] for (uint g = 0; g < 3; g++) {
            float3 s;
            const float u = mixed(about(0, g, x0, mask, 0), g, s, 0);
            v[g] = lerp(u, v[g], fr);
            for (uint k = 0; k < 3; k++) p.c[3 * g + k] = s[k] * (1 - fr);
        }
    else p.c[1] += G.dt;  // how long it flies
    float3 x = x0;
    bool met = false;
    x = gone(0, x, 1, mask, fr >= .5, v, met);
    if (fr >= .5 && met) {
        uint k;
        const float d = G.h / pow(G.ppc, 1. / 3);
        wallFar(mask, G.steps, x, k);
        const float3 w = speedOf(k, G.steps, x);
        // As it went, but no faster than it came and the wall goes: what it was put out of a wall, or out of the wedge between two, is no speed.
        const float most = length(v) + length(w);
        v = (x - x0) / G.dt;
        v *= min(1, most / max(length(v), 1e-9));
        // A drop on a wall: its rim holds on by as much as the liquid doesn't wet it, against all of its weight.
        const float3 by = v - w;
        if (G.sigma > 0) v = w + by * max(0, 1 - G.dt * G.sigma * max(1 - G.wets, .1) / (d * d) / max(length(by), 1e-9));
        v = w + (v - w) / (1 + G.dt * 3 * G.drag / (d * d));
    }
    // Steps are a few cells long: what is told to go sixty-four was told by next to nothing, and goes on as it went.
    if (!(length(v) * G.dt < 64 * G.h) || !(dot(x, x) < 1e10)) {
        v = of(p.v), x = x0;
        for (uint k = 0; k < 9; k++) p.c[k] = 0;
        if (!(dot(v, v) < 1e8)) { InterlockedAdd(G.count[WRONG], 1); v = 0, p.free = 3; }
    }
    bool lost = any(x < of(G.low)) || any(x > of(G.high));
    if (G.seas != 0) {
        // The rim is filled anew in every step; and what flew out over the sea is the sea's when it falls into it.
        const int3 c = int3(floor(x / G.h));
        const bool rim = any(c.xy < int2(G.box0[0], G.box0[1]) + int(G.ring)) || any(c.xy >= int2(G.box1[0], G.box1[1]) - int(G.ring)) || c.z < G.box0[2] + int(G.ringLow);
        if (rim) lost = lost || p.free < 1 || seaAt(x).far < 0;
    }
    p.x = to(x), p.v = to(v);
    if (lost) p.free = 2, InterlockedAdd(G.count[GONE], 1);
    parts(0)[i] = p;
    if (lost) return;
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
    float3 by;
    [loop] for (uint g = 0; g < 3; g++) by[g] = at(0, g, x, mask, w, 0);
    const float l = length(by);
    if (l > .4 * G.h) by *= .4 * G.h / l;
    // What has come to the surface but is still out of it goes into it, or it would lie there as a bead for ever, held by what is still about it and too
    // far out to be a part of it. No further than half a cell: a thread would be drawn into its own middle, and tear.
    const float fr = parts(0)[i].free;
    if (fr > 0 && fr < 1) {
        float3 up;
        const float d = mixed(about(0, 3, x + by, mask, w), 3, up, 3 * G.h), s = length(up);
        if (d > 0 && d < .5 * G.h && s > .3) by -= up / s * min(d + .15 * G.h, .8 * G.h);
    }
    float3 y = x + by;
    if (mask != 0) {
        [loop] for (int k = 0; k < 2; k++) y = outside(mask, w, y);
        if (parted(mask, w, x, y)) y = x;
    }
    if (!(dot(y, y) < 1e10)) y = x;
    parts(0)[i].x = to(y);
}
