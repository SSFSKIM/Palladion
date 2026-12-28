// The surface that is kept, and how it and the particles hold each other to what is true.
#include "liquid_scene.slang"

float3 placeP(Brick b, int3 c) { return placeOf(3, place(b) * 8 + c); }
/// Between 64 places, held between the eight nearest: finer than between eight, for where no wall is near.
float smoothAt(uint o, float3 x, float none) {
    const float s = .5 * G.h;
    const float3 q = x / s - .5, f = q - floor(q);
    const int3 n0 = int3(floor(q));
    float3 w[4];
    w[0] = -.5 * f + f * f - .5 * f * f * f, w[1] = 1 - 2.5 * f * f + 1.5 * f * f * f, w[2] = .5 * f + 2 * f * f - 1.5 * f * f * f, w[3] = -.5 * f * f + .5 * f * f * f;
    float v = 0, lo = 1e30, hi = -1e30;
    uint slot = NONE;
    int3 last = int3(0x7fffffff);
    for (int i = 0; i < 64; i++) {
        const int3 e = int3(i & 3, i >> 2 & 3, i >> 4), n = n0 + e - 1, b = n >> 3;
        if (any(b != last)) slot = slotAt(o, 0, b), last = b;
        const float p = slot < slots(o) ? phi(o)[slot * 512 + in8(n)] : none;
        v += p * w[e.x].x * w[e.y].y * w[e.z].z;
        if (all(e == 1 || e == 2)) lo = min(lo, p), hi = max(hi, p);
    }
    return clamp(v, lo - .1 * s, hi + .1 * s);
}
/// The surface goes with the liquid: each place of what is asks where its liquid was. The speeds are still those of the bricks before.
[shader("compute")]
[numthreads(4, 4, 4)]
void lqCarry(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 at_;
    if (!anEighth(gid.xy, l, slot, at_)) return;
    const Brick b = bricks(0)[slot];
    const float none = 3 * G.h;
    float3 x = placeP(b, at_);
    const uint k = slot * 512 + in8(at_);
    if (b.near != 0 && wallFar(b.near, G.steps, x) < 0) { phi(0)[k] = none; return; }
    {  // so far from any surface that none comes here in a step
        const int3 n = place(b) * 8 + at_;
        const uint s = slotAt(1, 0, n >> 3);
        const float v = s < slots(1) ? phi(1)[s * 512 + in8(n)] : 0;
        if (abs(v) > (G.cfl + 2) * G.h) { phi(0)[k] = v; return; }
    }
    bool met = false;
    x = gone(1, x, -1, b.near, false, 0, met);
    const float d = at(1, 3, x, b.near, 0, none);
    const bool rough = abs(d) > 2 * G.h || (b.near != 0 && wallFar(b.near, 0, x) < 1.8 * G.h);
    phi(0)[k] = rough ? d : smoothAt(1, x, none);
}
/// Which particles are out of the surface. One that comes out is told how large a drop it is, by where it does, and keeps that.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqFree(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles) return;
    const float3 x = of(parts(0)[i].x);
    const float d = at(0, 3, x, nearOf(0, x), G.steps, 3 * G.h), t = saturate((d / G.h - .2) / .3), fr = t * t * (3 - 2 * t);
    if ((fr >= 1) != (parts(0)[i].free >= 1)) {
        uint3 k = asuint(x) * 1664525u + 1013904223u;
        k.x += k.y * k.z, k.y += k.z * k.x, k.z += k.x * k.y, k ^= k >> 16, k.x += k.y * k.z;
        for (uint j = 0; j < 9; j++) parts(0)[i].c[j] = 0;
        if (fr >= 1) parts(0)[i].c[0] = float(k.x >> 12) / 1048576;
    }
    parts(0)[i].free = fr;
    if (fr > .01) InterlockedAdd(G.tally[min(slotAt(0, 0, int3(floor(x / (4 * G.h)))), G.flows - 1)], 1);  // of a brick: how many
}
groupshared int gHow[512], gMass[512], gLean[1536], gMany[512], gLine[512];
groupshared uint gTied[384];  // of 16 places along each axis, the first four before the brick's: which no wall parts from the next along x; then y; then z
/// Of the 6 x 6 x 6 places round the eight that a particle sees, the first of those at n0 (from the brick's first): which hang together with one that it sees, from each to
/// the next and never back. A layer's 36 places in a word.
void hangs(int3 n0, uint seen, out uint64_t s[6]) {
    uint64_t t[18];
    for (int z = 0; z < 6; z++) {
        for (int a = 0; a < 3; a++) {
            t[6 * a + z] = 0;
            for (int y = 0; y < 6; y++) {
                const int3 c = n0 + int3(-2, y - 2, z - 2) + 4;  // among the 16 of each axis
                if (any(c.yz < 0) || any(c.yz > 15)) continue;
                const uint row = gTied[a * 128 + (c.y >> 1) + 8 * c.z] >> (16 * (c.y & 1)) & 0xffff;
                t[6 * a + z] |= uint64_t((c.x < 0 ? row << -c.x : row >> c.x) & 63) << (6 * y);
            }
        }
        s[z] = 0;
        for (int i = 0; i < 4 && (z == 2 || z == 3); i++) if ((seen >> (4 * (z - 2) + i) & 1) != 0) s[z] |= uint64_t(1) << (2 + (i & 1) + 6 * (2 + (i >> 1)));
    }
    const uint64_t left = 0x0c30c30c3ull, right = 0xc30c30c30ull, low = 0xfffull, high = 0xfff000000ull;
    for (int turn = 0; turn < 2; turn++) {
        for (int z = 0; z < 6; z++) {
            uint64_t v = s[z];
            for (int n = 0; n < 2; n++) v |= ((v & t[z]) << 1 & right) | (v >> 1 & t[z] & left);
            for (int n = 0; n < 2; n++) v |= ((v & t[6 + z]) << 6 & high) | (v >> 6 & t[6 + z] & low);
            s[z] = v;
        }
        s[4] |= s[3] & t[15], s[5] |= s[4] & t[16], s[1] |= s[2] & t[13], s[0] |= s[1] & t[12];
    }
}
/// A particle to the places of a brick in its reach. `u`: where it is, in places from the brick's first; y: in metres; from, way: where the piece of a
/// thread begins that it is, from it, and to its end, in places; line: how much it is one, of 256; of what is thin how much it is out of the surface.
void bring(uint slot, Brick b, float3 y, float3 u, float3 from, float3 way, int line) {
    const float R = 1.5 * G.h;
    const float3 u0 = u + from, u1 = u0 + way;
    const float along2 = dot(way, way);
    const int3 lo = max(int3(ceil(min(u0, u1) - 3)), 0), hi = min(int3(floor(max(u0, u1) + 3)), 7);
    if (any(hi < lo)) return;
    int3 n0 = 0;
    uint64_t hang[6];
    const bool wall = b.near != 0 && wallFar(b.near, G.steps, y) < R;
    if (wall) { const Eight eight = about(0, 3, y, b.near, G.steps); n0 = eight.n0 - place(b) * 8; hangs(n0, eight.seen, hang); }
    for (int z = lo.z; z <= hi.z; z++) for (int w = lo.y; w <= hi.y; w++) for (int v = lo.x; v <= hi.x; v++) {
        const uint to_ = in8(int3(v, w, z));
        const float3 off = u0 - float3(v, w, z), d = (along2 > 0 ? off + way * saturate(-dot(off, way) / along2) : off) / 3;  // by its reach
        const float g = dot(d, d);
        if (g >= 1 || gHow[to_] == 0) continue;
        // No wall is between them where none is as near to the one as the other is.
        if (wall && gHow[to_] == 2 && G.solid[slot * 512 + to_] < sqrt(g) * R) {
            const int3 e = int3(v, w, z) - n0 + 2;
            if (any(e < 0) || any(e > 5) || (hang[e.z] >> (e.x + 6 * e.y) & 1) == 0) continue;
        }
        const float m = (1 - g) * (1 - g) * (1 - g) * 65536;
        const int3 by = int3(round(d * m));
        InterlockedAdd(gMass[to_], int(m)), InterlockedAdd(gLean[3 * to_], by.x), InterlockedAdd(gLean[3 * to_ + 1], by.y), InterlockedAdd(gLean[3 * to_ + 2], by.z);
        if (g < 1 / 2.25) InterlockedAdd(gMany[to_], 1), InterlockedAdd(gLine[to_], line);
    }
}
/// What a place has then.
float mended(uint slot, Brick b, int3 l, bool some) {
    const uint li = in8(l), k = slot * 512 + li, how = fars(0)[k];
    const float a = phi(0)[k], R = 1.5 * G.h;
    if ((how & ALL_WALL) != 0 || beyondAt(3, place(b) * 8 + l)) return a;
    if (some && gHow[li] != 0 && gMass[li] > 0) {
        const float m = float(gMany[li]), r0 = G.h * pow(.2387324 / G.ppc, 1. / 3), r1 = P.b != 0 && ropes() ? max(r0, .4 * G.h) : r0;  // no thread is thinner than the places can show
        // A thread is as thick as so many in a length of it make it.
        const float line = m > 0 && ropes() ? float(gLine[li]) / (256 * m) : 0;
        const float r = lerp(r1 * (1 + .15 * min(1, m / 8.)), clamp(sqrt(m / (6.9 * G.ppc)) * G.h, r1, G.h), line);
        // Of what is thin one that is hardly out of the surface is as good as in it: alone it would be drawn as a bead on it.
        const float out_ = P.b == 1 && !ropes() ? min(1, float(gLine[li]) / 230) : 1;
        const float skin = length(float3(gLean[3 * li], gLean[3 * li + 1], gLean[3 * li + 2])) / float(gMass[li]) * R - r;
        if ((P.b == 1 || line > .3 || m > G.dense * 4.18879 * G.ppc) && skin < a) return lerp(a, skin, out_);
    }
    if (a > 0) return a;
    const int3 c0 = (place(b) * 8 + l) >> 1;
    for (int i = 0; i < 27; i++) {
        const int3 c = c0 + int3(i % 3, i / 3 % 3, i / 9) - 1;
        const uint q = beside4(slot, c - place(b) * 4);
        if (q >= G.flows) continue;
        const uint e = q * 64 + in4(c);
        if (G.first[e + 1] != G.first[e]) return a;
    }
    return .3 * G.h;
}
/// Where free ones are dense they are liquid again, and where no particle is left there is none. P.b 1: as it is drawn, into `work`: a skin
/// about all that fly together. 2: of what is thick, whose threads are a skin about their pieces here too: they would tear where the surface that is kept is too coarse for them. Each particle of the brick and round it is brought to the places in its reach; two places a thread.
[shader("compute")]
[numthreads(8, 8, 4)]
void lqMend(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint i0 : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    const Brick b = bricks(0)[slot];
    uint some = 0;
    for (int i = 0; i < 27; i++) if (b.nb[i] < G.flows) some |= G.tally[b.nb[i]];
    if (some != 0) {
        for (uint li = i0; li < 512; li += 256) {
            const uint how = fars(0)[slot * 512 + li];
            gHow[li] = (how & ALL_WALL) != 0 || phi(0)[slot * 512 + li] <= -.3 * G.h ? 0 : b.near != 0 && (how & (NEAR | IN_WALL)) != 0 ? 2 : 1;
            if (li < 384) gTied[li] = 0;
            gMass[li] = 0, gMany[li] = 0, gLine[li] = 0, gLean[3 * li] = 0, gLean[3 * li + 1] = 0, gLean[3 * li + 2] = 0;
        }
        GroupMemoryBarrierWithGroupSync();
        if (b.near != 0)
            for (uint i = i0; i < 4096; i += 256) {
                const int3 e = int3(i & 15, i >> 4 & 15, i >> 8) - 4;
                const uint q = b.nb[(e.x < 0 ? 0 : e.x > 7 ? 2 : 1) + 3 * (e.y < 0 ? 0 : e.y > 7 ? 2 : 1) + 9 * (e.z < 0 ? 0 : e.z > 7 ? 2 : 1)];
                const uint t = q < G.flows ? fars(0)[q * 512 + in8(e)] : 7;
                for (uint k = 0; k < 3; k++) if ((t >> k & 1) != 0) InterlockedOr(gTied[k * 128 + (i >> 5)], 1u << (i & 31));
            }
        GroupMemoryBarrierWithGroupSync();
        const int rim = P.b != 0 && ropes() ? 3 : 2, wide = 4 + 2 * rim;  // a piece of a thread reaches further
        for (int i = i0; i < wide * wide * wide; i += 256) {
            const int3 c = int3(i % wide, i / wide % wide, i / (wide * wide)) - rim;
            const uint q = beside4(slot, c);
            if (q >= G.flows) continue;
            const uint e = q * 64 + in4(c);
            for (uint j = G.first[e]; j < min(G.first[e + 1], G.particles); j++) {
                if ((P.b != 0 ? parts(1) : parts(0))[j].free < .01 || (P.b != 0 && G.key[j] != 0)) continue;  // one that flies alone is drawn as a ball
                const Particle to_ = parts(1)[j];
                const float line = P.b == 0 ? 0 : ropes() ? to_.c[6] : to_.free;  // of what is thin: how much it is out of the surface
                const bool piece = P.b == 1 || line > 0;
                const float3 y = of(piece ? to_.x : parts(0)[j].x);
                const float3 low = piece ? float3(to_.c[0], to_.c[1], to_.c[2]) : 0, high = piece ? float3(to_.c[3], to_.c[4], to_.c[5]) : 0;
                bring(slot, b, y, y / (.5 * G.h) - .5 - float3(place(b) * 8), low / (.5 * G.h), (high - low) / (.5 * G.h), int(line * 256));
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    for (int half = 0; half < 2; half++) { const int3 c = int3(l) + int3(0, 0, 4 * half); G.work[slot * 512 + in8(c)] = mended(slot, b, c, some != 0); }
}
/// `work` is what is; P.a 1: held to the distances that places have in bricks about the surface.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqTake(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i < G.flows * 512) phi(0)[i] = G.work[i];
}

groupshared int gFull, gRim;
groupshared uint gOpen;
/// How much is in a brick, by the surface and by its particles, and which of those beside it hang together with it.
[shader("compute")]
[numthreads(8, 8, 4)]
void lqSaid(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    if (li == 0) gFull = 0, gRim = 0, gOpen = 0;
    GroupMemoryBarrierWithGroupSync();
    for (uint k = slot * 512 + li; k < slot * 512 + 512; k += 256) {
        const float e = .5 * G.h, a = phi(0)[k];
        if (beyondAt(3, place(bricks(0)[slot]) * 8 + un8(k % 512))) continue;
        if (G.solid[k] > 0) InterlockedAdd(gFull, int(round(saturate(.5 - a / e) * 512))), InterlockedAdd(gRim, abs(a) < .5 * e ? 1 : 0);
    }
    if (li < 192) {  // the faces below its cells, where they are its own lowest
        const uint c = li / 64;
        const int3 q = un4(li & 63);
        int3 one = 0;
        one[c] = 1;
        const uint n = beside4(slot, q - one);
        if (q[c] == 0 && n < G.flows && G.own[slot * 64 + (li & 63)] < .5 * G.h && G.own[n * 64 + in4(q - one)] < .5 * G.h && G.open[slot * 192 + li] > 0) InterlockedOr(gOpen, 1u << c);
    }
    GroupMemoryBarrierWithGroupSync();
    if (li != 0) return;
    float n = 0;
    for (uint i = G.first[slot * 64]; i < min(G.first[slot * 64 + 64], G.particles); i++) n += round((1 - parts(0)[i].free) * 256);
    Said s;
    s.full = gFull, s.parts = int(n), s.rim = gRim, s.none[0] = 0, s.none[1] = 0;
    s.tied[0] = (gOpen & 1) != 0 ? bricks(0)[slot].nb[12] : NONE, s.tied[1] = (gOpen & 2) != 0 ? bricks(0)[slot].nb[10] : NONE, s.tied[2] = (gOpen & 4) != 0 ? bricks(0)[slot].nb[4] : NONE;
    G.said[slot] = s;
}
/// Each pool gets back what it lacks, or gives what it has too much: its surface goes that far outwards.
[shader("compute")]
[numthreads(4, 4, 4)]
void lqGive(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 at_;
    if (!anEighth(gid.xy, l, slot, at_)) return;
    const uint k = slot * 512 + in8(at_);
    if (abs(phi(0)[k]) < 2 * G.h) phi(0)[k] -= G.give[slot];
}
/// Into the walls: what it is at the nearest place outside, so that it meets them squarely. To `work`. P.a: at which of the step's parts.
[shader("compute")]
[numthreads(4, 4, 4)]
void lqInto(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 at_;
    if (!anEighth(gid.xy, l, slot, at_)) return;
    const Brick b = bricks(0)[slot];
    const uint k = slot * 512 + in8(at_);
    const float d = G.solid[k];
    float v = phi(0)[k];
    if (d < 0) {
        v = 3 * G.h;
        if (d >= -2.5 * G.h) {
            const float3 x = placeP(b, at_);
            const float3 y = x + wayOut(b.near, P.a, x) * (-d + .25 * G.h);
            Eight e = about(0, 3, y, b.near, P.a);
            // By what is outside alone: those that lie in walls are what is sought.
            for (int i = 0; i < 8; i++) {
                const int3 n = e.n0 + corner(i);
                const uint s = slotAt(0, 0, n >> 3);
                if (s < G.flows && G.solid[s * 512 + in8(n)] < 0) e.seen &= ~(1u << i);
            }
            float3 s;
            v = mixed(e, 3, s, 3 * G.h);
        }
    }
    G.work[k] = v;
}
/// A place beside, or none: what a wall parts from it isn't.
bool joined(uint slot, int3 c, int a, int by, out uint k) {
    int3 e = c;
    e[a] += by;
    const int3 o = int3(e.x < 0 ? -1 : e.x > 7 ? 1 : 0, e.y < 0 ? -1 : e.y > 7 ? 1 : 0, e.z < 0 ? -1 : e.z > 7 ? 1 : 0) + 1;
    const uint s = bricks(0)[slot].nb[o.x + 3 * o.y + 9 * o.z];
    k = s * 512 + in8(e);
    if (s >= G.flows) return false;
    return (fars(0)[by > 0 ? slot * 512 + in8(c) : k] >> a & 1) != 0;
}
static const float kNoGrain = 1e9;
float grain(float v) { return v == kNoGrain ? 0 : v; }
float bends(uint slot, int3 c, uint k, float* v) {  // how much it is out of the line between those beside it
    const float me = grain(v[k]);
    float b = 0;
    for (int a = 0; a < 3; a++) {
        uint lo, hi;
        const bool l = joined(slot, c, a, -1, lo), h = joined(slot, c, a, 1, hi);
        b += .25 * (2 * me - (l ? grain(v[lo]) : me) - (h ? grain(v[hi]) : me));
    }
    return b;
}
/// What is finer than the flow's cells no pull and no tension of theirs can move, and it would stand on the surface for ever, a grain in the mirror; in nature its
/// own thickness stills so small a wave at once. P.a 0: into `work` how far each place is out of line with those beside it; 1: what of that is out of
/// line again is taken away, by the share P.b (a float's bits): all of a wave a cell long, next to nothing of one of four cells. Not where a sheet or a
/// thread is so thin that its other side is within a cell.
[shader("compute")]
[numthreads(4, 4, 4)]
void lqCalm(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 c;
    if (!anEighth(gid.xy, l, slot, c)) return;
    const uint k = slot * 512 + in8(c);
    float* d = phi(0);
    if (P.a != 0) {
        if (G.work[k] != kNoGrain) d[k] -= asfloat(P.b) * bends(slot, c, k, G.work);
        return;
    }
    G.work[k] = kNoGrain;
    if (abs(d[k]) > 1.5 * G.h || (fars(0)[k] & (IN_WALL | ALL_WALL)) != 0) return;
    float3 g = 0;
    for (int a = 0; a < 3; a++) {
        // Two places on either side, as far as no wall is between.
        float v[2];
        uint far = 0;
        for (int u = 0; u < 2; u++) {
            uint i = k, next;
            for (int n = 0; n < 2; n++) {
                if (!joined(i / 512, un8(i % 512), a, 2 * u - 1, next)) break;
                i = next, far++;
            }
            v[u] = d[i];
        }
        g[a] = far == 0 ? 0 : (v[1] - v[0]) / (float(far) * .5 * G.h);
    }
    if (dot(g, g) > .64) G.work[k] = bends(slot, c, k, d);
}
/// Distances anew. P.a 0: beside the surface, from where it lies between two places, exact for one that is flat; else nearer and nearer from there on,
/// from `phi` to `work` (1) or back (2).
[shader("compute")]
[numthreads(4, 4, 4)]
void lqDistance(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 c;
    if (!anEighth(gid.xy, l, slot, c)) return;
    const uint k = slot * 512 + in8(c);
    float* from = P.a == 2 ? G.work : phi(0); float* to_ = P.a == 2 ? phi(0) : G.work;
    const float e = .5 * G.h, most = 6 * G.h, v = from[k];
    if (P.a == 0) {
        float3 g = 0;
        bool beside = false;
        for (int a = 0; a < 3; a++) {
            uint i;
            const float lo = joined(slot, c, a, -1, i) ? from[i] : v, hi = joined(slot, c, a, 1, i) ? from[i] : v;
            const bool ol = (lo < 0) != (v < 0), oh = (hi < 0) != (v < 0);
            beside = beside || ol || oh;
            g[a] = max(abs(hi - lo) * .5, max(ol ? abs(v - lo) : 0, oh ? abs(hi - v) : 0));  // the larger on either side, so that a sheet's middle isn't taken for flat
        }
        const float s = length(g) / e;
        to_[k] = beside ? (s > 1e-6 ? clamp(v / s, -1.8 * e, 1.8 * e) : v) : v < 0 ? -most : most;
        return;
    }
    const float sg = v < 0 ? -1 : 1;
    float3 m;
    for (int a = 0; a < 3; a++) {
        uint i;
        const float lo = joined(slot, c, a, -1, i) ? sg * from[i] : 1e6, hi = joined(slot, c, a, 1, i) ? sg * from[i] : 1e6;
        m[a] = min(lo, hi);
    }
    if (any(m < 0)) { to_[k] = v; return; }  // it lies beside the surface: that was exact
    if (m.x > m.y) m = m.yxz;
    if (m.y > m.z) m = m.xzy;
    if (m.x > m.y) m = m.yxz;
    float d = m.x + e;
    if (d > m.y) {
        d = .5 * (m.x + m.y + sqrt(max(0, 2 * e * e - (m.x - m.y) * (m.x - m.y))));
        if (d > m.z) { const float s = m.x + m.y + m.z; d = (s + sqrt(max(0, s * s - 3 * (dot(m, m) - e * e)))) / 3; }
    }
    to_[k] = sg * min(d, sg * v);
}
