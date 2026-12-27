// What all kernels of a smoke share: one record of addresses and numbers, as cpp/sim/src/gas/record.h writes it. The method:
// docs/doperpowers/ledgers/2026-12-26-smoke-study.md.
//
// A gas on bricks of 8 x 8 x 8 cells that come and go, in levels: the finest lies about the stuff, each coarser one wraps it a
// brick wider with cells and steps twice as long. A level is whole also beneath the finer one, whose means are written into it;
// what a fine brick lacks at its edge it makes of the coarser one, in space and time. Speeds are in cells a step, which is one
// number for all levels. Every slot and index read from memory is held below its count.
#include "air.slang"
struct V3 { float x, y, z; };  // twelve bytes on every backend, where a float3 has 12 or 16
float3 of(V3 v) { return float3(v.x, v.y, v.z); }
V3 to(float3 v) { V3 o; o.x = v.x, o.y = v.y, o.z = v.z; return o; }

struct Brick { int at[3]; uint level, up, near, nb[27]; };  // near: a bit for each shape that comes near it before bricks are looked at again
struct Shape { uint kind, open; V3 size; float cell; V3 low; uint across[3]; uint coarse, table, fine; };  // of a mesh: where in `grids` its distances are
struct Source { uint shape; float grow, size, unrest; };
struct Pose { float own[12], rate[12]; float scale, none; };  // takes the scene to the shape's space; from a place in the scene its point's speed there, cells a step; metres in one of its lengths
struct Flow { V3 v; float out_, amount, heat, way, none; };   // cells a step
struct Gust { V3 way; float far; float size; uint number; };  // metres a second at the most
struct Air { V3 wind; uint gusts; Gust gust[4]; };

struct Scene {
    // The state.
    float* m0;        // ten a cell of the slots below `flows`: density - 1, speed, second moments (xx yy zz, xy xz yz). Each level's two halves take turns
    float* m1;
    float* s0;        // two a cell of all slots: how much stuff, how hot
    float* s1;
    uint* most;       // nine a brick, float bits: its highest stuff, and how rough it is in each eighth
    // What a step makes for itself.
    float* flow;      // three a cell of the slots below `flows`: the way since the stuff was last carried
    Brick* bricks;
    uint* list;
    uint* count;      // 0 fastest, millionths of a cell a step; 1 numbers that are none
    Air* air;         // of each finest step of the flow, and the end
    Pose* poses;      // of each of these each shape's
    Flow* pours;      // and each source's
    // What never changes.
    Shape* shapes;
    Source* sources;
    float* grids;
    uint* out;
    uint pool, flows, first, ground;  // first: the finest level that has a flow; the finer one has stuff alone
    uint shapeN, sourceN, solids, steps;  // solids: a bit for each shape that it goes round
    float cell, lift, weight;   // metres, of level 0; a step's lift for a kelvin and weight for a unit, cells a step on level `first`
    float les, nu, rate, toCells, soft;  // how the speeds of before are scaled when the step changes; from metres a second; what a kelvin takes off the lift of others
    float up[4];                // three: against what pulls, of length 1
};
struct Push {
    Scene* scene;
    uint start, flip, upOld, mix, b, c, when, none;  // which of the list; of which half its level, and the older of the one above; the finest step
    float cool, thin, dry, none1;                    // of a carrying: what is left of heat and of stuff, and what goes
};
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.scene)
static const uint NONE = 0xffffffff;

float* stuff(uint half) { return (half & 1) != 0 ? G.s1 : G.s0; }
float* moments(uint half) { return (half & 1) != 0 ? G.m1 : G.m0; }
uint inside(int3 c) { return uint((c.x & 7) + 8 * (c.y & 7) + 64 * (c.z & 7)); }
uint at(uint slot, int3 c) { return min(slot, G.pool - 1) * 512 + inside(c); }
uint flowing(uint slot, int3 c) { return min(slot, G.flows - 1) * 512 + inside(c); }
int side(int c) { return c < 0 ? 0 : c > 7 ? 2 : 1; }
uint beside(uint slot, int3 c) { return G.bricks[min(slot, G.pool - 1)].nb[side(c.x) + 3 * side(c.y) + 9 * side(c.z)]; }
int3 place(Brick b) { return int3(b.at[0], b.at[1], b.at[2]); }
float cellOf(uint level) { return G.cell * float(1u << min(level, 20)); }
float3 metres(Brick b, int3 c) { return (float3(place(b) * 8 + c) + .5) * cellOf(b.level); }
float share(int3 o, float3 f) { return (o.x != 0 ? f.x : 1 - f.x) * (o.y != 0 ? f.y : 1 - f.y) * (o.z != 0 ? f.z : 1 - f.z); }
int3 corner(int i) { return int3(i & 1, i >> 1 & 1, i >> 2 & 1); }

struct Mom { float r; float3 u, d, o; };  // xx yy zz; xy xz yz
float3 off(float3 u) { return float3(u.x * u.y, u.x * u.z, u.y * u.z); }
Mom going(float3 u) { Mom m; m.r = 0, m.u = u, m.d = u * u, m.o = off(u); return m; }
float3 windAt(uint when) { return of(G.air[min(when, G.steps)].wind); }
Mom read(uint half, uint i) {
    float* p = moments(half) + 10 * i;
    Mom m;
    m.r = p[0], m.u = float3(p[1], p[2], p[3]), m.d = float3(p[4], p[5], p[6]), m.o = float3(p[7], p[8], p[9]);
    return m;
}
void write(uint half, uint i, Mom m) {
    float* p = moments(half) + 10 * i;
    p[0] = m.r;
    for (uint j = 0; j < 3; j++) p[1 + j] = m.u[j], p[4 + j] = m.d[j], p[7 + j] = m.o[j];
}
/// Where a cell c (-1 to 8) of a brick lies among those of the brick above it.
float3 above(Brick b, int3 c) { return (float3((place(b) & 1) * 8 + c) + .5) * .5 - .5; }
int lowest(Brick b) { return G.ground != 0 && (b.at[2] >> 1) == 0 ? 0 : -100; }
/// What the coarser level holds there, mixed of eight cells, half of it the older with `mix`. The part of the second moments that
/// isn't the speed's own is half as large in steps half as long.
Mom coarser(Brick b, int3 c, uint old, uint mix, uint when) {
    const float3 p = above(b, c), f = p - floor(p);
    const int3 q = int3(floor(p));
    const int z0 = lowest(b);
    Mom s;
    s.r = 0, s.u = 0, s.d = 0, s.o = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = corner(i);
        int3 e = q + o;
        e.z = max(e.z, z0);
        const float w = share(o, f);
        const uint n = beside(b.up, e);
        Mom m = going(windAt(when));
        if (n != NONE) {
            m = read(old, flowing(n, e));
            if (mix != 0) {
                const Mom l = read(old ^ 1, flowing(n, e));
                m.r = .5 * (m.r + l.r), m.u = .5 * (m.u + l.u), m.d = .5 * (m.d + l.d), m.o = .5 * (m.o + l.o);
            }
        }
        s.r += w * m.r, s.u += w * m.u, s.d += w * (m.d - m.u * m.u), s.o += w * (m.o - off(m.u));
    }
    s.d = s.u * s.u + .5 * s.d, s.o = off(s.u) + .5 * s.o;
    return s;
}
float2 coarserStuff(Brick b, int3 c, uint half) {
    const float3 p = above(b, c), f = p - floor(p);
    const int3 q = int3(floor(p));
    const int z0 = lowest(b);
    float2 s = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = corner(i);
        int3 e = q + o;
        e.z = max(e.z, z0);
        const uint n = beside(b.up, e);
        if (n == NONE) continue;
        const uint k = 2 * at(n, e);
        s += share(o, f) * float2(stuff(half)[k], stuff(half)[k + 1]);
    }
    return s;
}

// ---- Shapes ----------------------------------------------------------------------------------------------------------

float3 rows(float r[12], float3 x) {
    return float3(r[0] * x.x + r[1] * x.y + r[2] * x.z + r[3], r[4] * x.x + r[5] * x.y + r[6] * x.z + r[7], r[8] * x.x + r[9] * x.y + r[10] * x.z + r[11]);
}
/// A mesh's distances: everywhere at the corners of pieces of 8 cells, and at every cell's in the pieces near its skin.
float meshFar(Shape s, float3 x) {
    const float3 across = float3(s.across[0], s.across[1], s.across[2]), q = (x - of(s.low)) / s.cell, h = clamp(q, 0, across * 8);
    const uint3 n = uint3(s.across[0], s.across[1], s.across[2]), b = min(uint3(h) / 8, n - 1);
    float3 f = h - float3(b * 8);
    const uint fine = asuint(G.grids[s.table + b.x + n.x * (b.y + n.y * b.z)]);
    uint3 c = b, wide = n + 1;
    uint from = s.coarse;
    if (fine != NONE) c = min(uint3(f), 7), f -= float3(c), wide = 9, from = s.fine + 729 * fine;
    else f /= 8;
    float d = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = corner(i);
        const uint3 e = c + uint3(o);
        d += share(o, f) * G.grids[from + e.x + wide.x * (e.y + wide.y * e.z)];
    }
    return d + length(q - h) * s.cell;
}
/// How far a place in the scene is from a shape's skin, metres, below 0 inside.
float farFrom(uint k, uint when, float3 x) {
    const Shape s = G.shapes[k];
    Pose* p = G.poses + (min(when, G.steps) * G.shapeN + k);
    const float3 y = rows(p->own, x);
    float d;
    if (s.kind == 0) d = length(y) - s.size.x;
    else if (s.kind == 3) d = meshFar(s, y);
    else {
        const float3 q = s.kind == 1 ? float3(length(y.xy) - s.size.x, abs(y.z) - s.size.y, -1e9) : abs(y) - of(s.size);
        d = length(max(q, 0)) + min(max(q.x, max(q.y, q.z)), 0);
    }
    return d * p->scale;
}
float3 speedOf(uint k, uint when, float3 x) { return rows(G.poses[min(when, G.steps) * G.shapeN + k].rate, x); }
/// The body that a place lies in, or nearer than `skin` to, + 1; 0: none. An open sheet has a thickness of its own.
uint bodyAt(uint near, uint when, float3 x, float skin, float sheet) {
    const uint mask = near & G.solids;
    if (mask == 0) return 0;
    for (uint k = 0; k < min(G.shapeN, 32); k++)
        if ((mask >> k & 1) != 0) {
            const float d = farFrom(k, when, x);
            if (G.shapes[k].open != 0 ? abs(d) < sheet : d < skin) return k + 1;
        }
    return 0;
}
/// How much of a cell of `h` metres at x a source fills.
float fills(uint k, uint when, float3 x, float h) {
    const Source s = G.sources[k];
    const float d = farFrom(s.shape, when, x);
    return saturate((s.grow - (G.shapes[s.shape].open != 0 ? abs(d) : d)) / h + .5);
}
float3 ownPlace(uint shape, uint when, float3 x) {  // in metres
    Pose* p = G.poses + (min(when, G.steps) * G.shapeN + shape);
    return rows(p->own, x) * p->scale;
}
