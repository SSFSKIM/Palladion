// What all kernels of stiff bodies share: one record of addresses and numbers, as cpp/sim/src/stiff/record.h writes it. The
// method: docs/doperpowers/ledgers/2026-12-27-stiff-study.md.
//
// A body stands where it began the period, X and Q, and has gone u and turned by d since, so that the small ways of the small
// steps are kept. Whatever many threads add to is a whole number, so no order shows.
struct V3 { float x, y, z; };  // twelve bytes on every backend, where a float3 has 12 or 16
float3 of(V3 v) { return float3(v.x, v.y, v.z); }
V3 to(float3 v) { V3 o; o.x = v.x, o.y = v.y, o.z = v.z; return o; }

struct Body { V3 i, ii; float m, im; uint shape; float mu, bounce, roll, size; };  // how it resists turning about its main axes, and 1 / that; `size`: how many times as large as its shape says
struct Shape {
    uint kind;
    float by;       // how large it is of what the grids and parts say: 1 as it is kept, a body's size by shapeOf
    V3 size;
    float cell;
    V3 low;
    uint across[3], coarse, table, fine;  // where in `grids`
    uint parts, partN;
    float soft, reach;
    V3 from, till;                        // the box round it
};
struct Part { V3 c, u, v; float r, bend, much; };  // a ball, or one drawn along a line or an arc (cpp/sim/src/stiff/solid.h)
struct Motion {
    V3 X;
    float Q[4];     // w x y z: what takes its main axes to the scene's
    V3 u, d;        // d: the sine half of the turn since, along its own axes
    V3 v, w;        // speed; spin along its own axes
    float S;        // the sum of how fast its pushes would make it swing, squared, of the last small step
    float quiet;    // seconds that it has been slow; kRest and more: it rests, and nothing of it changes until it is stirred
};
struct Pose { float r[9]; float go, fast; V3 low, high; };  // the rows of what Q turns; how far it is looked for in this period; how fast its fastest place goes; the box round where that may be
struct Touch { uint a, b, part; float s, held, was, over, back; V3 rub; };  // a's part against b's skin. s: where along the part. was: how hard it pushed when both last moved, 0: not at all. held: how long they have touched, 1: kSettle and more, -1: they don't. back: what part of its push a knock gives back once they part; 2 more until then. rub: how far a was dragged along b since it took hold, in b's axes. over: how deep it already was when they were put there, of which less and less is let be
struct Led { uint how; V3 x0, v0, x1, v1; float q0[4], r0[4], q1[4], r1[4]; V3 push, twist; };  // how: 0 loose, 1 led, 2 away

struct Scene {
    Motion* bodies;
    Touch* hits0;     // the touches, and those of the last period: they take turns
    Touch* hits1;
    uint* count;
    Motion* before;   // as the period began
    Pose* poses;
    int* sums;        // thirteen a body: what its pushes come to, three of speed and three of spin, in the fine part and in 65536ths; and `S`
    uint* stirred;    // of each, whether something woke it
    uint* near;       // of each, how fast the fastest goes that may meet it in this period
    uint* among;      // of each, how many touches it is in
    float* strayed;   // of each, how far it went in the try before this one, where that was further than it was looked for
    uint* pairs;      // two a pair
    uint* table;      // where each touch of the last period lies: a hash of its names gives its number + 1
    Motion* placed;   // as everything was put, for what stays there
    // What never changes.
    Body* body;
    Shape* shapes;
    Part* parts;
    float* grids;
    // What a step is given.
    uint* roles;      // of each body, one more than where in `led` it is; 0: nothing leads it and nothing pushes it but others
    Led* led;
    uint* turns;      // arguments of indirect dispatches: 0 by pairs, 4 by touches
    uint bodyN, tableN, maxPairs, maxHits;
    V3 gravity;
    float dt, T;      // a small step, a period
    float allow;
    uint most;        // 1: steps are as short as they get, and are taken as they come
    uint wake;        // 1: what rests is stirred as the step begins
    uint trying;      // 1: before the story, to see what stays where it was put
};
// Counts: 0 pairs, 1 and 2 the most of pairs and touches, 7 touches, 11 the table was too small; from when on something was not to go on: 3 a step too
// long, 4 a body that strayed, 5 a list that ran over; 6 periods that are done; 8 the fastest swing, times the step's length, squared; 9 bodies awake, or while it is tried, still where they were put;
// 10 the fastest speed; 12 bodies that are no numbers; 13 the deepest; 14 how many places touch; 15 the touches of the last period
static const uint HARD = 3, STRAY = 4, OVER = 5, DONE = 6, SWING = 8, AWAKE = 9, FAST = 10, WRONG = 12, DEEP = 13, NEAR = 14, LAST = 15;

struct Push {
    Scene* g;
    uint turn, which, at, last;  // which list is this period's; the number of the small step, over all that are sent at once, from 1; whether it is the period's last
    float a[4];                  // a step's seconds, and where in it the period begins and ends, 0 to 1
};
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.g)

static const float kRest = .4;          // seconds
static const float kSlow = 1.5e-3;      // metres a second, of any place of it
static const float kStir = 5e-3;        // what comes by faster wakes it,
static const float kLoad = .5;          // and what pushes it harder or less than it did by so much, metres a second squared
static const float kUnit = 1.52587890625e-5;  // metres a second squared: the smallest push that is told from none
static const float kRate = 512;         // and the smallest swing, squared
static const uint kAcross = 65535;      // groups along one axis of a dispatch: some cards take no more
uint inRows(uint2 id) { return id.x + 64 * kAcross * id.y; }

// Whether something went wrong before the small step `at`: the rest of what was sent does nothing then.
bool halted() { return P.at > min(G.count[HARD], min(G.count[STRAY], G.count[OVER])); }

Touch* list() { return P.turn != 0 ? G.hits1 : G.hits0; }
Touch* last() { return P.turn != 0 ? G.hits0 : G.hits1; }

float3 rows(float r[9], float3 x) { return float3(r[0] * x.x + r[1] * x.y + r[2] * x.z, r[3] * x.x + r[4] * x.y + r[5] * x.z, r[6] * x.x + r[7] * x.y + r[8] * x.z); }
float3 back(float r[9], float3 x) { return float3(r[0] * x.x + r[3] * x.y + r[6] * x.z, r[1] * x.x + r[4] * x.y + r[7] * x.z, r[2] * x.x + r[5] * x.y + r[8] * x.z); }
/// By how much a small turn moves a place.
float3 turned(float3 d, float3 x) {
    const float w = sqrt(max(1 - dot(d, d), 0));
    const float3 c = cross(d, x);
    return 2 * (w * c + cross(d, c));
}
float4 times(float4 a, float4 b) {  // w x y z
    return float4(a.x * b.x - a.y * b.y - a.z * b.z - a.w * b.w, a.x * b.y + a.y * b.x + a.z * b.w - a.w * b.z, a.x * b.z - a.y * b.w + a.z * b.x + a.w * b.y, a.x * b.w + a.y * b.z - a.z * b.y + a.w * b.x);
}
uint howOf(uint i) { const uint k = G.roles[i]; return k == 0 ? 0 : G.led[k - 1].how; }
/// Whether pushes move it.
bool free(uint i) { const uint how = howOf(i); return G.body[i].im > 0 && (how == 0 || how == 3); }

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
    if (s.kind == 0) { way = unit(x); return length(x) - s.size.x; }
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
