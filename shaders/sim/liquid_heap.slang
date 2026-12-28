// What keeps its shape until too much is asked of it, and then flows: sand, snow, mud. Under its yield it is stiff, above it slides; what holds at a
// step's end is asked for, so a step may be as long as a liquid's. The law, and why it is solved so: docs/doperpowers/specs/2026-12-28-heaps.md.
//
// Particles bring their stuff to the corners of the cells; each cell has one stress, six numbers, and pulls at its corners by where its own particles
// are; and where a wall is near up to three places at which it stands on it. Bricks are solved each in a group's memory, in eight colours.
#include "liquid_scene.slang"

static const float kOne = 1048576, kPart = 65536;  // a particle's whole share, as a whole number: at the corners, and of a cell's sums
static const float kLight = 2e-3;                  // so much of a full cell a corner weighs at least
static const float kStands = .2;                   // cells between a wall and the particles that stand on it
static const float kAlike = .7;                    // of two ways out of walls the cosine from which on they are one
// Corners: as cells are numbered, each the lowest of its cell.
float* cornerV(uint i) { return G.u0 + 3 * i; }
float* cornerBy(uint i) { return G.u1 + 3 * i; }
// Cells, by `x`, `s`, `q`, `w`: how much its stuff has been pressed together; how whole and strong it is; how full what it takes up is; how much no wall takes.

/// The mean way in which corner `a` of a cell pulls, by its particles' places; divided by the cell's length.
float3 leans(float m[7], int a) {
    const float3 s = float3((a & 1) != 0 ? 1 : -1, (a & 2) != 0 ? 1 : -1, (a & 4) != 0 ? 1 : -1);
    return s * float3(.25 * m[0] + .5 * s.y * m[2] + .5 * s.z * m[3] + s.y * s.z * m[5], .25 * m[0] + .5 * s.x * m[1] + .5 * s.z * m[3] + s.x * s.z * m[6], .25 * m[0] + .5 * s.x * m[1] + .5 * s.y * m[2] + s.x * s.y * m[4]);
}
float3 pulls(float s[6], float3 b) { return float3(s[0] * b.x + s[3] * b.y + s[5] * b.z, s[3] * b.x + s[1] * b.y + s[4] * b.z, s[5] * b.x + s[4] * b.y + s[2] * b.z); }

/// How far the wall is from each particle that has one near, the way out of it, and how fast it goes there: into the other half's record, that is free now.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqHeapNear(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles) return;
    const float3 x = of(parts(0)[i].x);
    const uint mask = nearOf(0, x);
    float d = 1e6;
    uint k = 0;
    if (mask != 0) d = wallFar(mask, 0, x, k);
    grains(1)[i].s[3] = d;
    if (d > (G.cfl + 1) * G.h) return;
    const float3 n = wayOut(mask, 0, x), w = speedOf(k, 0, x);
    for (uint a = 0; a < 3; a++) grains(1)[i].s[a] = n[a];
    grains(1)[i].s[4] = w.x, grains(1)[i].s[5] = w.y, grains(1)[i].J = w.z, grains(1)[i].D = asfloat(k);
}

/// Where a cell stands on a wall: from its lowest corner, by its length; the way out; how far it may yet go; how fast the wall goes; what it is pushed with; which shape it is; and whether that has pushed it before.
struct Stand { V3 x, n; float gap; V3 w, by; uint whose, held, none; };
Stand* standsOf(uint cell, uint j) { return (Stand*)(G.touch + 48 * cell) + j; }

/// Which of the things that it moves a shape is, or none.
uint movedBy(uint shape) { return G.floatN != 0 && (G.floating >> (shape & 31) & 1) != 0 ? G.which[shape & 31] : NONE; }
uint colourOf(uint slot) { const int3 b = place(bricks(0)[slot]) & 1; return uint(b.x + 2 * b.y + 4 * b.z); }

groupshared int gP[375], gM[125];
groupshared uint gCrowd;
bool nearer(uint i, uint j) {  // of two particles, by nothing but where they are
    const float a = grains(1)[i].s[3], b = grains(1)[j].s[3];
    if (a != b) return a < b;
    const float3 x = of(parts(0)[i].x), y = of(parts(0)[j].x);
    if (x.x != y.x) return x.x < y.x;
    if (x.y != y.y) return x.y < y.y;
    return x.z < y.z;
}
void stand(uint slot, uint cell, int3 at_, uint lo, uint hi) {
    const float reach = (G.cfl + .3) * G.h;
    float3 were[3];
    for (uint j = 0; j < 3; j++) {
        uint best = NONE;
        for (uint i = lo; i < hi; i++) {
            const Grain g = grains(1)[i];
            if (g.s[3] > reach) continue;
            const float3 n = float3(g.s[0], g.s[1], g.s[2]);
            bool other = true;
            for (uint k = 0; k < j; k++) other = other && dot(n, were[k]) < kAlike;
            if (other && (best == NONE || nearer(i, best))) best = i;
        }
        Stand* to_ = standsOf(cell, j);
        if (best == NONE) { to_->whose = NONE; return; }
        const Grain b = grains(1)[best];
        const float3 nb = float3(b.s[0], b.s[1], b.s[2]);
        int all = 0, far = 0;
        int3 x = 0, n = 0, w = 0;
        for (uint i = lo; i < hi; i++) {
            const Grain g = grains(1)[i];
            if (g.s[3] > reach) continue;
            const float3 m = float3(g.s[0], g.s[1], g.s[2]);
            const float t = saturate(1 - (g.s[3] - b.s[3]) / (.4 * G.h)) * kPart;
            if (dot(m, nb) < kAlike || t <= 0) continue;
            all += int(round(t)), far += int(round(t * clamp(g.s[3] / G.h, -4, 4)));
            x += int3(round(t * clamp(of(parts(0)[i].x) / G.h - float3(at_), 0, 1))), n += int3(round(t * m)), w += int3(round(clamp(float3(g.s[4], g.s[5], g.J) / G.toSpeed, -8, 8) * t));
        }
        float most = 0;
        int3 by = 0;
        for (int turn = 0; turn < 2; turn++)
            for (uint i = lo; i < hi; i++) {
                const Grain g = grains(1)[i];
                const float t = saturate(1 - (g.s[3] - b.s[3]) / (.4 * G.h)) * kPart;
                if (g.s[3] > reach || dot(float3(g.s[0], g.s[1], g.s[2]), nb) < kAlike || t <= 0) continue;
                const Grain has = grains(0)[i];
                const float3 q = float3(has.push[0], has.push[1], has.push[2]);
                if (turn == 0) most = max(most, max(abs(q.x), max(abs(q.y), abs(q.z)))); else if (most > 0) by += int3(round(q / most * t));
            }
        const float one = 1 / float(max(all, 1));
        const float3 m = float3(n) * one;
        Stand s;
        were[j] = m / max(length(m), 1e-6);
        s.x = to(float3(x) * one), s.n = to(were[j]), s.gap = max(float(far) * one - kStands, 0) * G.h, s.w = to(float3(w) * one * G.toSpeed), s.by = to(float3(by) * (one * most * G.dt / G.h)), s.whose = asuint(b.D), s.held = most > 0 ? 1 : 0, s.none = 0;
        *to_ = s;
        if (movedBy(s.whose) != NONE) InterlockedAdd(G.tied[8 * movedBy(s.whose) + colourOf(slot)], 1);  // those that push it at once share its weight
    }
}
/// What a brick's particles bring to its corners, a thread for each cell; and what each cell is to know of its own.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqHeapOut(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    for (uint i = li; i < 375; i += 64) gP[i] = 0;
    for (uint i = li; i < 125; i += 64) gM[i] = 0;
    if (li == 0) gCrowd = 0;
    GroupMemoryBarrierWithGroupSync();
    const Brick b = bricks(0)[slot];
    const int3 l = un4(li), at_ = place(b) * 4 + l;
    const uint me = slot * 64 + li, lo = G.first[me], hi = min(G.first[me + 1], G.particles);
    int m[7], sq[3], st[6];
    for (int t = 0; t < 7; t++) m[t] = 0;
    for (int t = 0; t < 3; t++) sq[t] = 0;
    for (int t = 0; t < 6; t++) st[t] = 0;
    int whole = 0;
    float most = 0;
    for (uint i = lo; i < hi; i++) {
        const Particle p = parts(0)[i];
        const Grain g = grains(0)[i];
        const float3 x = of(p.x), v0 = of(p.v), X = clamp(x / G.h - float3(at_) - .5, -.5, .5);
        const float w[7] = { 1, X.x, X.y, X.z, X.x * X.y, X.y * X.z, X.z * X.x };
        for (int t = 0; t < 7; t++) m[t] += int(round(g.J * w[t] * kPart));
        for (int t = 0; t < 3; t++) sq[t] += int(round(g.J * X[t] * X[t] * kPart));
        for (int t = 0; t < 6; t++) most = max(most, abs(g.s[t]));
        whole += int(round(g.D * g.own * kPart));
        for (int k = 0; k < 8; k++) {
            const int3 e = l + corner(k);
            const float f = share(corner(k), X + .5);
            const float3 d = float3(at_ + corner(k)) * G.h - x;
            const uint j = uint(e.x + 5 * (e.y + 5 * e.z));
            InterlockedAdd(gM[j], int(round(f * kOne)));
            for (uint a = 0; a < 3; a++) {
                const float s = v0[a] + p.c[3 * a] * d.x + p.c[3 * a + 1] * d.y + p.c[3 * a + 2] * d.z;
                InterlockedAdd(gP[3 * j + a], int(round(f * clamp(s * G.toInt, -4 * kOne, 4 * kOne))));
            }
        }
    }
    const uint n = hi - lo;
    const float one = 1 / (kPart * G.ppc), mean = n > 0 ? 1 / float(n) : 0;
    for (int t = 0; t < 7; t++) G.moment[me * 8 + t] = float(m[t]) * one;
    G.moment[me * 8 + 7] = float(n) / G.ppc;
    if (n > 0) {
        if (most > 0)
            for (uint i = lo; i < hi; i++)
                for (int t = 0; t < 6; t++) st[t] += int(round(grains(0)[i].s[t] / most * kPart));
        for (int t = 0; t < 6; t++) G.stress[me * 6 + t] = float(st[t]) / kPart * mean * most * G.dt / G.h;
        float open = 1, box = 1;
        if (b.near != 0) {
            open = 0;
            for (int k = 0; k < 8; k++) open += .125 * saturate(.5 + G.solid[slot * 512 + in8(2 * l + corner(k))] / (.5 * G.h));
            open = max(open, .1);
        }
        const float M = float(m[0]) * one;
        for (int t = 0; t < 3; t++) {
            const float mid = float(m[1 + t]) / max(float(m[0]), 1);
            box *= min(sqrt(max(12 * (float(sq[t]) / max(float(m[0]), 1) - mid * mid), 0) + .25), 1);
        }
        G.x[me] = float(m[0]) / kPart * mean, G.s[me] = float(whole) / kPart * mean, G.q[me] = M / max(min(box, open), .1), G.w[me] = open;
        if (M > G.crowd * open) InterlockedOr(gCrowd, 1);
        if (b.near != 0) stand(slot, me, at_, lo, hi);
    }
    GroupMemoryBarrierWithGroupSync();
    if (li == 0) G.shut[slot] = gCrowd;
    for (uint i = li; i < 125; i += 64) {
        if (gM[i] == 0) continue;
        const int3 e = int3(i % 5, i / 5 % 5, i / 25);
        const uint s = beside4(slot, e);
        if (s >= G.flows) continue;
        const uint k = s * 64 + in4(e);
        InterlockedAdd(G.mass[k], gM[i]);
        for (uint a = 0; a < 3; a++) InterlockedAdd(G.push[3 * k + a], gP[3 * i + a]);
    }
}
/// How fast each corner goes as it comes to the step's end by its weight and by what the cells about it were pushed with at the end of the last.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqHeapCorners(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    const uint me = slot * 64 + li;
    const int3 c = un4(li);
    const int m = G.mass[me];
    float3 v = 0;
    float light = 0;
    if (m > 0) {
        v = float3(G.push[3 * me], G.push[3 * me + 1], G.push[3 * me + 2]) / float(m) * G.toSpeed;
        light = 1 / max(float(m) / (kOne * G.ppc), kLight);
        v.z -= G.gravity * G.dt;
        for (int a = 0; a < 8; a++) {
            const int3 e = c - corner(a);
            const uint s = beside4(slot, e);
            if (s >= G.flows) continue;
            const uint k = s * 64 + in4(e);
            if (G.first[k + 1] == G.first[k]) continue;
            float mo[7], st[6];
            for (int t = 0; t < 7; t++) mo[t] = G.moment[k * 8 + t];
            for (int t = 0; t < 6; t++) st[t] = G.stress[k * 6 + t];
            v -= pulls(st, leans(mo, a)) * light;
        }
    }
    const uint near = bricks(0)[slot].near;
    for (uint a = 0; a < 3; a++) cornerV(me)[a] = v[a], cornerBy(me)[a] = 0;
    G.own[me] = light, G.wall[me] = near != 0 ? wallFar(near, 0, float3(place(bricks(0)[slot]) * 4 + c) * G.h) : 1e6;
    G.r[me] = 0;
}

// ---- The solve, a brick in a group -------------------------------------------------------------------------------------------
groupshared float3 gV[125];
groupshared float gLight[125], gS[384], gMo[448];
groupshared float4 gOf[64];
uint cornerAt(int3 e) { return uint(e.x + 5 * (e.y + 5 * e.z)); }
void moments(uint c, out float m[7]) { for (uint t = 0; t < 7; t++) m[t] = gMo[7 * c + t]; }
/// Whether it is this brick's turn, of eight.
bool turnOf(uint slot, uint colour) {
    if (slot >= G.flows || G.first[slot * 64] == G.first[slot * 64 + 64]) return false;
    return colourOf(slot) == colour;
}
/// One cell's stress, as near as its corners say it now, held to what it bears.
void yields(uint cell, int3 c, float m[7]) {
    float e[6] = { 0, 0, 0, 0, 0, 0 }, old[6], t[6];
    float w = 0;
    bool full = false;
    for (int a = 0; a < 8; a++) {
        const uint k = cornerAt(c + corner(a));
        const float3 b = leans(m, a), u = gV[k];
        w += dot(b, b) * gLight[k], full = full || (gLight[k] > 0 && gLight[k] < 3.33);
        e[0] += b.x * u.x, e[1] += b.y * u.y, e[2] += b.z * u.z, e[3] += .5 * (b.x * u.y + b.y * u.x), e[4] += .5 * (b.y * u.z + b.z * u.y), e[5] += .5 * (b.z * u.x + b.x * u.z);
    }
    if (!(w > 1e-9)) return;
    const float4 how = gOf[cell];
    const float J = how.x, whole = how.y, tight = how.z, one = max(m[0], .05), units = G.dt / G.h;
    // Of what is looser than dense how far it may yet close before it pushes.
    const float at_ = full ? tight : m[0], gap = at_ < G.close ? (G.close / max(at_, .02) - 1) * G.h / G.dt : 0;
    const float im = 1 / w, grown = exp(clamp(G.hard * (1 - J), 0, 20)), held = (G.brittle > 0 ? whole : min(tight, 1)) * grown * units;
    const float cap = min(G.cap * grown, 1e9) * units, pull = held * G.pull, own = held * G.cohesion;
    for (int i = 0; i < 6; i++) old[i] = gS[6 * cell + i];
    const float tr = e[0] + e[1] + e[2], p0 = -(old[0] + old[1] + old[2]) / 3, p = clamp(p0 - im * (tr + gap * one), -pull, cap);
    float q2 = 0;
    for (int i = 0; i < 6; i++) {
        t[i] = old[i] + (i < 3 ? p0 : 0) + im * (e[i] - (i < 3 ? tr / 3 : 0));
        q2 += (i < 3 ? 1 : 2) * t[i] * t[i];
    }
    const float q = sqrt(.5 * q2), y = max(G.friction * max(p + pull, 0) + own, 0);
    if (q > y) {
        // Above its yield it slides, against its thickness.
        const float nu = 2 * G.drag * units / G.h * one, to_ = y + (q - y) * nu / (nu + im);
        for (int i = 0; i < 6; i++) t[i] *= to_ / q;
    }
    float d[6];
    for (int i = 0; i < 6; i++) {
        if (i < 3) t[i] -= p;
        d[i] = t[i] - old[i], gS[6 * cell + i] = t[i];
    }
    for (int a = 0; a < 8; a++) { const uint k = cornerAt(c + corner(a)); gV[k] -= pulls(d, leans(m, a)) * gLight[k]; }
}
/// Where a cell stands on a wall it doesn't go into it, and slides on it no more easily than their friction lets it. `first`: it begins with what
/// the wall bore at the end of the last step.
void stands(uint slot, uint cell, int3 c, bool first) {
    const uint me = slot * 64 + cell;
    for (uint j = 0; j < 3; j++) {
        Stand* s = standsOf(me, j);
        if (s->whose == NONE) return;
        const float3 x = of(s->x), n = of(s->n);
        float w = 0;
        float3 u = 0;
        for (int a = 0; a < 8; a++) {
            const uint k = cornerAt(c + corner(a));
            const float f = share(corner(a), x);
            w += f * f * gLight[k], u += f * gV[k];
        }
        if (!(w > 1e-9)) continue;
        // Of a thing that it moves: how fast that goes here now, and by how much it gives way along the way out and aside.
        const uint b = movedBy(s->whose);
        float3 goes = of(s->w), arm = 0;
        float out_ = w, aside = w;
        if (b != NONE) {
            const Afloat f = G.floats[b];
            arm = (float3(place(bricks(0)[slot]) * 4 + c) + x) * G.h - of(f.at), goes = of(f.v) + cross(of(f.w), arm);
            const float many = float(max(G.tied[8 * b + colourOf(slot)], 1)), one = dot(cross(arm, n), by9(f.turns, cross(arm, n)));
            float all = 0;
            for (int a = 0; a < 3; a++) { const float3 t = cross(arm, float3(along(a))); all += dot(t, by9(f.turns, t)); }
            out_ += many * (f.share + one), aside += many * (f.share + all - one);
        }
        const float cling = G.clings * G.pull * G.dt / G.h * saturate(1 - s->gap / ((s->held != 0 ? .5 : .1) * G.h));  // what only comes near isn't drawn over; what it holds is let go half a cell off
        const float3 was = first ? 0 : of(s->by);
        float3 by = of(s->by);
        if (!first) {
            const float3 rel = u - goes;
            const float rn = dot(rel, n);
            by -= n * ((rn + s->gap / G.dt) / out_) + (rel - n * rn) / aside;
        }
        const float up = max(dot(by, n), -cling);
        float3 side = by - n * dot(by, n);
        const float l = length(side), most = G.wallFriction * (up + cling);
        if (l > most) side *= most / l;
        by = n * up + side;
        s->by = to(by);
        if (b != NONE) {
            const float3 back_ = was - by, twist = cross(arm, back_);
            for (uint k = 0; k < 3; k++) tell(kPulls * b + 3 * k, back_[k]), tell(kPulls * b + 9 + 3 * k, twist[k]);
        }
        for (int a = 0; a < 8; a++) { const uint k = cornerAt(c + corner(a)); gV[k] += (by - was) * (share(corner(a), x) * gLight[k]); }
    }
}
/// P.a: which colour's bricks; P.b: how often each has been solved; P.c: how often it goes over its cells.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqHeapSolve(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (!turnOf(slot, P.a)) return;
    const uint base = slot * 64;
    const bool near = bricks(0)[slot].near != 0;
    for (uint i = li; i < 125; i += 64) {
        const int3 e = int3(i % 5, i / 5 % 5, i / 25);
        const uint s = beside4(slot, e), k = s * 64 + in4(e);
        gLight[i] = s < G.flows ? G.own[k] : 0;
        gV[i] = s < G.flows ? float3(cornerV(k)[0], cornerV(k)[1], cornerV(k)[2]) : 0;
    }
    for (uint t = 0; t < 7; t++) gMo[7 * li + t] = G.moment[(base + li) * 8 + t];
    for (uint t = 0; t < 6; t++) gS[6 * li + t] = G.stress[(base + li) * 6 + t];
    gOf[li] = float4(G.x[base + li], G.s[base + li], G.q[base + li], G.w[base + li]);
    const uint times = clamp(P.c, 1, 8);
    [loop] for (uint in_ = 0; in_ < times; in_++)
        [loop] for (uint colour = 0; colour < 8; colour++) {
            GroupMemoryBarrierWithGroupSync();
            if (li >= 8) continue;
            const int3 c = corner(int((in_ & 1) != 0 ? 7 - colour : colour)) + 2 * corner(int(li));
            const uint cell = in4(c);
            if (G.first[base + cell] == G.first[base + cell + 1]) continue;
            float m[7];
            moments(cell, m);
            if (near && P.b == 0 && in_ == 0) stands(slot, cell, c, true);
            yields(cell, c, m);
            if (near) stands(slot, cell, c, false);
        }
    GroupMemoryBarrierWithGroupSync();
    if (G.first[base + li] != G.first[base + li + 1]) for (uint t = 0; t < 6; t++) G.stress[(base + li) * 6 + t] = gS[6 * li + t];
    for (uint i = li; i < 125; i += 64) {
        const int3 e = int3(i % 5, i / 5 % 5, i / 25);
        const uint s = beside4(slot, e), k = s * 64 + in4(e);
        if (s < G.flows && gLight[i] > 0) for (uint a = 0; a < 3; a++) cornerV(k)[a] = gV[i][a];
    }
}
/// Where particles crowd they are moved apart, and nothing gets faster by it: a pressure alone, that opens. As above.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqHeapApart(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (!turnOf(slot, P.a) || G.shut[slot] == 0) return;
    const uint base = slot * 64;
    for (uint i = li; i < 125; i += 64) {
        const int3 e = int3(i % 5, i / 5 % 5, i / 25);
        const uint s = beside4(slot, e), k = s * 64 + in4(e);
        gLight[i] = s < G.flows && G.wall[k] > 0 ? G.own[k] : 0;
        gV[i] = s < G.flows ? float3(cornerBy(k)[0], cornerBy(k)[1], cornerBy(k)[2]) : 0;
    }
    for (uint t = 0; t < 7; t++) gMo[7 * li + t] = G.moment[(base + li) * 8 + t];
    gS[li] = G.r[base + li];
    [loop] for (uint in_ = 0; in_ < 2; in_++)
        [loop] for (uint colour = 0; colour < 8; colour++) {
            GroupMemoryBarrierWithGroupSync();
            if (li >= 8) continue;
            const int3 c = corner(int((in_ & 1) != 0 ? 7 - colour : colour)) + 2 * corner(int(li));
            const uint cell = in4(c);
            if (G.first[base + cell] == G.first[base + cell + 1]) continue;
            const float full = gMo[7 * cell] / max(G.w[base + cell], .1);
            if (full < G.crowd) continue;
            float m[7];
            moments(cell, m);
            float w = 0, tr = 0;
            for (int a = 0; a < 8; a++) { const uint k = cornerAt(c + corner(a)); const float3 b = leans(m, a); w += dot(b, b) * gLight[k], tr += dot(b, gV[k]); }
            if (!(w > 1e-9)) continue;
            const float want = min((full - G.crowd) * .3, .15) * G.h * m[0], p = max(gS[cell] - (tr - want) / w, 0), d = p - gS[cell];
            gS[cell] = p;
            for (int a = 0; a < 8; a++) { const uint k = cornerAt(c + corner(a)); gV[k] += leans(m, a) * (d * gLight[k]); }
        }
    GroupMemoryBarrierWithGroupSync();
    G.r[base + li] = gS[li];
    for (uint i = li; i < 125; i += 64) {
        const int3 e = int3(i % 5, i / 5 % 5, i / 25);
        const uint s = beside4(slot, e), k = s * 64 + in4(e);
        if (s < G.flows && gLight[i] > 0) for (uint a = 0; a < 3; a++) cornerBy(k)[a] = gV[i][a];
    }
}
/// Each particle takes its place's speed, its cell's stress, and what became of it; and goes.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqHeapMove(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles) return;
    Particle p = parts(0)[i];
    if (p.free >= 2) return;
    Grain g = grains(0)[i];
    const float3 x0 = of(p.x), q = x0 / G.h;
    const int3 c = int3(floor(q));
    const float3 f = q - float3(c);
    const uint slot = min(slotAt(0, 0, c >> 2), G.flows - 1);
    const Brick b = bricks(0)[slot];
    const int3 l = c - place(b) * 4;
    float3 v = 0, by = 0;
    float3 slope[3] = { 0, 0, 0 };
    for (int a = 0; a < 8; a++) {
        const int3 o = corner(a);
        const uint s = beside4(slot, l + o), k = s * 64 + in4(l + o);
        if (s >= G.flows) continue;
        const float3 u = float3(cornerV(k)[0], cornerV(k)[1], cornerV(k)[2]), e = float3(cornerBy(k)[0], cornerBy(k)[1], cornerBy(k)[2]);
        const float3 w = float3(o.x != 0 ? f.x : 1 - f.x, o.y != 0 ? f.y : 1 - f.y, o.z != 0 ? f.z : 1 - f.z);
        const float3 d = float3((o.x != 0 ? 1 : -1) * w.y * w.z, (o.y != 0 ? 1 : -1) * w.x * w.z, (o.z != 0 ? 1 : -1) * w.x * w.y) / G.h;
        const float s8 = w.x * w.y * w.z;
        v += s8 * u, by += s8 * e;
        for (uint t = 0; t < 3; t++) slope[t] += u[t] * d;
    }
    const uint cell = slot * 64 + in4(l);
    const float units = G.h / G.dt;
    float st[6];
    float was = 0, is_ = 0, wasBy = 0;
    for (uint t = 0; t < 6; t++) was += g.s[t] * g.s[t], st[t] = G.stress[cell * 6 + t] * units, is_ += st[t] * st[t];
    for (uint a = 0; a < 3; a++) wasBy += g.push[a] * g.push[a];
    // The next step begins with this one's stress, but not with a blow's: that is gone by then, and what is left of it would throw things up.
    const float least = 40 * G.h, keeps = min(1, (1.5 * sqrt(was) + least) / max(sqrt(is_), 1e-9));
    for (uint t = 0; t < 6; t++) g.s[t] = st[t] * keeps;
    // And what the wall pushes it with: that of the place in its cell whose way out is most like its own.
    float3 push = 0;
    if (b.near != 0) {
        const Grain has = grains(1)[i];
        float best = kAlike;
        for (uint j = 0; j < 3 && has.s[3] < (G.cfl + .3) * G.h; j++) {
            Stand* s = standsOf(cell, j);
            if (s->whose == NONE) break;
            const float a = dot(of(s->n), float3(has.s[0], has.s[1], has.s[2]));
            if (a > best) best = a, push = of(s->by) * units;
        }
    }
    push *= min(1, (1.5 * sqrt(wasBy) + least) / max(length(push), 1e-9));
    for (uint a = 0; a < 3; a++) g.push[a] = push[a];
    const float div = slope[0].x + slope[1].y + slope[2].z, full = G.moment[cell * 8] / max(G.w[cell], .1), press = -(st[0] + st[1] + st[2]) / 3;
    const float cap = min(G.cap * exp(clamp(G.hard * (1 - g.J), 0, 20)), 1e9);
    const bool packs = G.cap < 1e8;
    // What is pressed at its cap stays pressed: it takes the room that it has got.
    if (packs && full > 1 && press > .5 * cap) g.J = max(g.J / min(full, 1.5), .3);
    float sheared = 0;  // by this step
    {
        const float e[6] = { slope[0].x - div / 3, slope[1].y - div / 3, slope[2].z - div / 3, .5 * (slope[0].y + slope[1].x), .5 * (slope[1].z + slope[2].y), .5 * (slope[0].z + slope[2].x) };
        float s2 = 0;
        for (int t = 0; t < 6; t++) s2 += (t < 3 ? 2 : 4) * e[t] * e[t];
        sheared = max((sqrt(s2) + 3 * max(div, 0)) * G.dt - 2e-4, 0);
    }
    if (G.brittle > 0) {
        // It falls apart where it bears no more, and not where it is only shaken, by its cell's strength as `yields` has it. What is pressed hard gives way
        // without that, as snow under a boot and a ball where it lands.
        float q2 = 0;
        for (int t = 0; t < 6; t++) { const float a = st[t] + (t < 3 ? press : 0); q2 += (t < 3 ? 1 : 2) * a * a; }
        const float held = G.s[cell] * exp(clamp(G.hard * (1 - G.x[cell]), 0, 20)), pull = max(held * G.pull, 1e-9), bears = max(G.friction * max(press + pull, 0) + held * G.cohesion, 1e-9);
        const float gives = smoothstep(.85, .98, max(sqrt(.5 * q2) / bears, -press / pull));
        g.D *= exp(-min(G.brittle * sheared * gives * saturate(1 - press / max(G.cohesion, 1e-6)), 30));
        if (packs && press > .3 * cap && full > .9) g.D = min(g.D + 8 * G.dt, 1);
    }
    const float far = length(by);
    if (far > .25 * G.h) by *= .25 * G.h / far;
    by *= smoothstep(1, 4, length(v) / G.lies);  // where it lies still it stays as it is, or each would move the next for ever
    // What hardly moves lies still. A step begins without its speed then, and gives it one again where nothing holds it.
    if (length(v) < G.lies) { v = 0; for (uint t = 0; t < 3; t++) slope[t] = 0; }
    float3 x = x0;
    bool met = false;
    if (any(v != 0) || any(by != 0) || b.near != 0) {
        x = gone(0, x0, 1, b.near, true, v + by / G.dt, met);
        if (met) {
            uint k;
            wallFar(b.near, G.steps, x, k);
            const float3 n = wayOut(b.near, G.steps, x);
            v -= n * min(dot(v - speedOf(k, G.steps, x), n), 0);
        }
    }
    for (uint t = 0; t < 3; t++) for (uint a = 0; a < 3; a++) p.c[3 * t + a] = slope[t][a];
    if (!(length(v) * G.dt < 64 * G.h) || !(dot(x, x) < 1e10)) {
        v = of(p.v), x = x0;
        for (uint k = 0; k < 9; k++) p.c[k] = 0;
        for (uint k = 0; k < 6; k++) g.s[k] = 0;
        for (uint k = 0; k < 3; k++) g.push[k] = 0;
        if (!(dot(v, v) < 1e8)) { InterlockedAdd(G.count[WRONG], 1); v = 0, p.free = 3; }
    }
    // Its pattern goes along with it, and turns with what goes as one piece. Where stuff flows it would be drawn out to threads: there it comes to lie where the stuff is.
    const float loses = 1 - exp(-min(sheared, 30));
    for (uint a = 0; a < 3; a++) g.from[a] += (x[a] - g.from[a]) * loses;
    p.x = to(x), p.v = to(v);
    const bool lost = any(x < of(G.low)) || any(x > of(G.high));
    if (lost) p.free = 2, InterlockedAdd(G.count[GONE], 1);
    parts(0)[i] = p, grains(0)[i] = g;
    if (lost) return;
    InterlockedMax(G.count[FAST], asuint(length(v)));
    const int3 k1 = int3(floor(x / G.h)) + (1 << 30);
    for (uint k = 0; k < 3; k++) InterlockedMin(G.count[LOW + k], uint(k1[k])), InterlockedMax(G.count[LOW + 3 + k], uint(k1[k]));
}
