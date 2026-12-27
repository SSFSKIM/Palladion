// What all kernels of stiff bodies share. The method: docs/doperpowers/ledgers/2026-12-27-stiff-study.md. Whatever many threads
// add to is a whole number, so no order shows.
#include "stiff_body.slang"
// Counts: 0 pairs, 1 and 2 the most of pairs and touches, 7 touches, 11 the table was too small; from when on something was not to go on: 3 a step too
// long, 4 a body that strayed, 5 a list that ran over; 6 periods that are done; 8 the fastest swing, times the step's length, squared; 9 bodies awake, or while it is tried, still where they were put;
// 10 the fastest speed; 12 bodies that are no numbers; 13 the deepest; 14 how many places touch; 15 the touches of the last period; 16 a place of a body went further beside its straight way than a cloth looked for
static const uint HARD = 3, STRAY = 4, OVER = 5, DONE = 6, SWING = 8, AWAKE = 9, FAST = 10, WRONG = 12, DEEP = 13, NEAR = 14, LAST = 15, BENT = 16;

struct Push {
    StiffScene* g;
    uint turn, which, at, last;  // which list is this period's; the number of the small step, over all that are sent at once, from 1; whether it is the period's last
    float a[4];                  // a step's seconds, and where in it the period begins and ends, 0 to 1
};
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.g)

static const float kSlow = 1.5e-3;      // metres a second, of any place of it
static const float kStir = 5e-3;        // what comes by faster wakes it,
static const float kLoad = .5;          // and what pushes it harder or less than it did by so much, metres a second squared
static const uint kAcross = 65535;      // groups along one axis of a dispatch: some cards take no more
uint inRows(uint2 id) { return id.x + 64 * kAcross * id.y; }

// Whether something went wrong before the small step `at`: the rest of what was sent does nothing then.
bool halted() { return P.at > min(G.count[HARD], min(G.count[STRAY], G.count[OVER])); }

Touch* list() { return P.turn != 0 ? G.hits1 : G.hits0; }
Touch* last() { return P.turn != 0 ? G.hits0 : G.hits1; }

uint howOf(uint i) { return howOf(P.g, i); }
bool free(uint i) { return freeOf(P.g, i); }

/// Its speeds live between the small steps, so what pushes it now lasts from the middle of the last one to the middle of this. Where this one is as long
/// as the last and the scene pushes as it did, that is a whole step. Else the last one is ended by what pushed then, and the speeds are those of now.
/// How long what pushes now does so, then.
float caughtUp(inout Motion m) {
    if (m.step == G.dt && !(P.which == 0 && P.a[1] == 0)) return G.dt;
    m.v = to(of(m.v) + of(m.gain) * (.5 * m.step)), m.w = to(of(m.w) + of(m.twirl) * (.5 * m.step));
    return .5 * G.dt;
}

// ---- Shapes ----------------------------------------------------------------------------------------------------------

float share(int3 o, float3 f) { return (o.x != 0 ? f.x : 1 - f.x) * (o.y != 0 ? f.y : 1 - f.y) * (o.z != 0 ? f.z : 1 - f.z); }
/// What a mesh's grid says at a place inside of it, and how that changes: `fine` near the skin.
float told(Shape s, float3 x, out float3 way, out bool fine) {
    const uint3 n = uint3(s.across[0], s.across[1], s.across[2]);
    const float3 q = clamp((x - of(s.low)) / s.cell, 0, float3(n * 8));
    const uint3 b = min(uint3(q) / 8, n - 1);
    float3 f = q - float3(b * 8);
    const uint at = asuint(G.grids[s.table + b.x + n.x * (b.y + n.y * b.z)]);
    uint3 c = b, wide = n + 1;
    uint from = s.coarse;
    float side = 8 * s.cell;
    fine = at != 0xFFFFFFFFu;
    if (fine) c = min(uint3(f), 7), f -= float3(c), wide = 9, from = s.fine + 729 * at, side = s.cell;
    else f /= 8;
    float v[8];
    for (int i = 0; i < 8; i++) {
        const uint3 e = c + uint3(i & 1, i >> 1 & 1, i >> 2 & 1);
        v[i] = s.by * G.grids[from + e.x + wide.x * (e.y + wide.y * e.z)];
    }
    const float2 x0 = lerp(float2(v[0], v[4]), float2(v[1], v[5]), f.x), x1 = lerp(float2(v[2], v[6]), float2(v[3], v[7]), f.x);
    const float y0 = lerp(x0.x, x1.x, f.y), y1 = lerp(x0.y, x1.y, f.y);
    way.x = lerp(lerp(v[1] - v[0], v[3] - v[2], f.y), lerp(v[5] - v[4], v[7] - v[6], f.y), f.z) / side;
    way.y = lerp(x1.x - x0.x, x1.y - x0.y, f.z) / side;
    way.z = (y1 - y0) / side;
    return lerp(y0, y1, f.z);
}
float3 unit(float3 a) { const float l = dot(a, a); return l > 1e-30 ? a / sqrt(l) : float3(0, 0, 1); }
/// How far a place is from a shape's skin, metres, below 0 inside, and which way leads away from it.
float farFrom(Shape s, float3 x, out float3 way) {
    if (s.kind == 0 || s.kind == 4) {  // a ball; a rod: one that is drawn along z
        if (s.kind == 4) x.z -= clamp(x.z, -s.size.y, s.size.y);
        way = dot(x, x) > 1e-30 ? unit(x) : float3(1, 0, 0);
        return length(x) - s.size.x;
    }
    if (s.kind != 3) {  // a can, a box
        const float across = length(x.xy);
        const float3 side = float3(x.x < 0 ? -1 : 1, x.y < 0 ? -1 : 1, x.z < 0 ? -1 : 1);
        const float3 q = s.kind == 1 ? float3(across - s.size.x, -1e9, abs(x.z) - s.size.y) : abs(x) - of(s.size), o = max(q, 0);
        const float l = length(o), in = max(q.x, max(q.y, q.z));
        float3 g = l > 0 ? o / l : q.x == in ? float3(1, 0, 0) : q.y == in ? float3(0, 1, 0) : float3(0, 0, 1);
        if (s.kind == 1) g = float3(g.x * (across > 0 ? x.xy / across : float2(1, 0)), g.z * side.z); else g *= side;
        way = g;
        return l > 0 ? l : in;
    }
    bool fine;
    const float3 low = of(s.low), high = low + 8 * s.cell * float3(s.across[0], s.across[1], s.across[2]), y = clamp(x, low, high);
    const bool inside = all(x == y);
    float d = told(s, y, way, fine);
    way = unit(way);
    if (inside && (fine || d < 0)) return d;
    // Further off, a grid's own numbers are coarse: from what is nearest there, which lies where they are fine.
    float3 near = y - way * d;
    for (int i = 0; i < 2; i++) {
        float3 g;
        const float3 z = near + way * (1.5 * s.cell);
        const float e = told(s, z, g, fine);
        near = z - unit(g) * e, way = unit(x - near);
    }
    return length(x - near);
}
float3 placeOn(Part p, float s) { return p.bend > 0 ? of(p.c) + of(p.u) * cos(p.bend * s) + of(p.v) * sin(p.bend * s) : of(p.c) + of(p.u) * s; }
bool drawn(Part p) { return p.u.x != 0 || p.u.y != 0 || p.u.z != 0; }
Part partOf(Shape s, uint k) {
    Part p = G.parts[s.parts + min(k, s.partN - 1)];
    p.c = to(of(p.c) * s.by), p.u = to(of(p.u) * s.by), p.v = to(of(p.v) * s.by), p.r *= s.by;
    return p;
}
/// What a body looks like, as large as it is.
Shape shapeOf(Body b) {
    Shape s = G.shapes[b.shape];
    const float by = b.size;
    s.by = by, s.size = to(of(s.size) * by), s.cell *= by, s.low = to(of(s.low) * by), s.soft *= by, s.reach *= by, s.from = to(of(s.from) * by), s.till = to(of(s.till) * by);
    return s;
}
float reachOf(uint i) { const Body b = G.body[i]; return G.shapes[b.shape].reach * b.size; }

// ---- What a push does, of a touch or of a tie ------------------------------------------------------------------------

static const float kBase = 3000 * 3000;  // how fast two bodies swing on the first touch, squared
static const float kLoss = .7;           // of what brings a swing to rest the fastest

/// How easily a push at r from a body's middle moves that place its own way.
float yields(Body b, float r[9], float3 d, float3 arm, float3 way) {
    float3 l = back(r, cross(arm, way));
    l += turned(-d, l);
    return b.im + dot(l * l, of(b.ii));
}
void give(uint i, float3 speed, float3 spin) {  // metres a second squared; of the spin, at its furthest place
    const float share = 2.1e9 / max(G.among[i], 1);
    const float q[6] = { speed.x, speed.y, speed.z, spin.x, spin.y, spin.z };
    for (uint k = 0; k < 6; k++) {
        const float v = round(q[k] / kUnit);
        if (v == 0) continue;
        if (abs(v) <= share) {
            InterlockedAdd(G.sums[kSums * i + k], int(v));
        } else {  // in two parts, and so no sum runs over
            const float high = floor(clamp(v / 65536, -share, share));
            InterlockedAdd(G.sums[kSums * i + k], int(clamp(v - high * 65536, 0, 65535)));
            InterlockedAdd(G.sums[kSums * i + 6 + k], int(high));
        }
    }
}

// ---- What holds bodies together --------------------------------------------------------------------------------------

uint nameOf(uint a, uint b) {
    uint h = 0x9E3779B9u;
    h ^= a, h ^= h >> 16, h *= 0x7FEB352Du, h ^= h >> 15, h *= 0x846CA68Bu, h ^= h >> 16;
    h ^= b, h ^= h >> 16, h *= 0x7FEB352Du, h ^= h >> 15, h *= 0x846CA68Bu, h ^= h >> 16;
    return h;
}
/// Whether a joint holds two bodies, a the smaller number, so that they don't touch each other.
bool holdTogether(uint a, uint b) {
    if (G.namesN == 0) return false;
    for (uint h = nameOf(a, b) & (G.namesN - 1); G.names[h] != 0; h = (h + 1) & (G.namesN - 1)) {
        uint k = G.names[h];
        if (G.joints[k - 1].low != a || G.joints[k - 1].high != b) continue;
        for (; k != 0; k = G.joints[k - 1].next)
            if (G.joints[k - 1].meets == 0 && G.holds[k - 1] == 0) return true;
        return false;
    }
    return false;
}
