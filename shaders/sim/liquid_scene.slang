// What all kernels of a liquid share: one record of addresses and numbers, as cpp/sim/src/liquid/record.h writes it. The method:
// docs/doperpowers/specs/2026-12-27-liquids.md and its study's page.
//
// Particles carry the stuff; bricks of 4 x 4 x 4 cells about them carry its speeds, on the faces of the cells, and twice as fine a signed
// distance from the surface, which is kept from step to step. Each brick has a slot; a table over the region says which. Coarser levels, for
// the pressure's solve alone, have bricks of their own behind those of the first.
//
// A wall may be thinner than a cell. So every place of a grid stands for a place outside the walls: itself, or where it lies in one the nearest
// outside. Whatever mixes places asks which of them no wall parts from the one it is for: `links`.
//
// Whatever many threads add to is a whole number, so no order shows. Every slot and index read from memory is held below its count.
struct V3 { float x, y, z; };  // twelve bytes on every backend, where a float3 has 12 or 16
float3 of(V3 v) { return float3(v.x, v.y, v.z); }
V3 to(float3 v) { V3 o; o.x = v.x, o.y = v.y, o.z = v.z; return o; }

struct Shape { uint kind, open; V3 size; float cell; V3 low; uint across[3]; uint coarse, table, fine; };  // of a mesh: where in `grids` its distances are
struct Pose { float own[12], rate[12]; float scale, none; };  // takes the scene to the shape's space; from a place in the scene its point's speed there, metres a second
struct Brick { int at[3]; uint near, up, nb[27]; };           // near: a bit for each shape that comes near it within the step
struct Particle { V3 x; float free; V3 v; float c[9]; };      // free: 1 where it flies by itself, out of the surface that is kept, 2 where it has been let go; c: how its speed changes, a row for each component; of one that flies by itself, c[0]: how large a drop it is drawn as, from 0 to 1
/// Of what keeps its shape (liquid_heap.slang), beside its particle: what it is pushed with by its density, xx yy zz xy yz zx; how much it has been pressed
/// together, 1 as it lay down; how whole it is, and how strong of itself; a number by which it is known, bits;
/// what the wall that it stands on pushes it with, as `s`; and where its pattern lies: where it came from, as far as it went along with those about it.
struct Grain { float s[6]; float J, D, own, name; float push[3], from[3]; };
struct Said { int full, parts, rim; uint tied[3], none[2]; };  // of a brick: how much is in it by the surface, 1/4096 cells, and by its particles, 1/256 of one; places at the surface; the slots below it along each axis, where they hang together with it

struct Point { V3 x, n, v, from; };  // from: of grains, where its pattern lies
/// A thing that the liquid moves (liquid_float.slang): its middle; how fast it goes and turns, with what has pushed it in this step so far; and what a
/// round of the solve would add. share and turns: what one unit of the solve's pushes does to these, as light as it is. own: from its shape's space to
/// the scene, from its middle. rest: what the solve says where the surface about it lies.
struct Afloat { V3 at, v, w, dv, dw; float share, rest, turns[9], own[9]; V3 mid; };
struct Wave { float kx, ky, turns, chop, re, im; uint lot; };  // of a sea: by metres; radians a second; how much further to and fro than up; how high
struct Skin { V3 x, n; uint whose; };  // of its skin, in its shape's space: a place, and outwards, as long as it is large

struct Scene {
    // The state, in two halves: what was before the last move, and what is.
    Particle* p0; Particle* p1;
    float* phi0; float* phi1;        // 512 a brick, metres
    Brick* bricks0; Brick* bricks1;
    uint* table0; uint* table1;      // of each level's places the slot
    uint* far0; uint* far1;          // 512 a brick: what `links` say of the surface's places
    // What a step makes for itself.
    float* u0; float* u1;            // 192 a brick: speeds on the faces below each cell, all x, then y, then z
    uint* known0; uint* known1;      // of each, whether it is one
    int* push; int* mass;            // 192 a brick: what particles bring to the faces; 64 a brick of the last: to the middles
    uint* faces;                     // 192 a brick: `links` of the faces
    uint* cells;                     // 64 a brick: and of the cells
    float* open; float* wall;        // 192 a brick: how open a face is, and how fast the wall there goes
    float* solid;                    // 512 a brick: how far the walls are
    float* own;                      // 64 a brick: the surface's distance where a cell stands
    float* d; float* a[3];           // 64 a brick of every level: the equations' diagonal, and what goes to the next cell along each axis
    float* z; float* y; float* r;    // and of every level what the cycle finds on its way down and back, and is asked
    float* x; float* s; float* q; float* w;  // 64 a brick: what is sought; the way; that, and `y`, by the equations
    float* work;                     // 512 a brick
    uint* first;                     // of each cell its first particle; one more behind
    uint* tally;                     // of each cell how many
    uint* key;                       // of each particle its cell
    uint* sums;                      // of the running sum of the table's marks, or the bricks' particles
    uint* tops;                      // and of its blocks
    float* dots;                     // three numbers a brick, its parts of sums over all
    float* num;                      // the solve's numbers: 0 y.r, 2 how far along the way, 3 share of the last way, 4 the most that is left, 5 where that is little enough, 6 done, 7 rounds, 8 and 9 what was little enough for the pressure and for the drag
    uint* count;
    Said* said;
    float* give;                     // of each brick how far its surface is to go outwards
    uint* shut;                      // and whether it belongs to a pool that has no surface
    float* before;                   // 192 a brick, of a thick liquid: the speeds as its particles brought them; and as much again for its solve
    Point* point; uint* face;        // what is drawn: its points, and three numbers a face
    // Of things that the liquid moves.
    uint* whose;                     // 192 a brick: which of them the wall at a face is, or none
    Afloat* floats;
    int* pulls;                      // 48 of each, that many threads add to: by threes, see `tell`
    uint* tied;                      // bricks that touch one, and which: 24 bits and 8
    uint* turns;                     // how many of these, as a dispatch wants it
    // What each step is given.
    Pose* poses;
    float* sea;                      // of an open sea about it: how its columns stand, see `Sea`
    float2* foam;                    // twice for each cell of the sheet that lies over its box: how much foam covers it, and how young that is
    // Of what keeps its shape, see liquid_heap.slang.
    Grain* grains0; Grain* grains1;
    float* stress;                   // 6 a cell, by its density, times dt / h
    float* moment;                   // 8 a cell: how much is in it, 1 a full one; that by its place in the cell from its middle, x, y, z, x y, y z, z x; and how many particles, 1 a full one
    float* touch;                    // 48 a cell: where it stands on walls
    // What never changes.
    Shape* shapes;
    float* grids;
    Skin* skin;
    Wave* waves;
    uint* out;
    int org0[3], org1[3];            // the region's first brick, in its two halves
    uint dims[36];                   // of each level how many bricks along each axis
    uint wide[3];                    // and of the first level in the half before
    uint half;                       // which half is the one that is
    uint level[12];                  // where in the table each level begins, and behind the last its end
    uint start[12];                  // of each level its first slot
    uint levels, particles, most;    // the particles that there are, and that there is room for
    uint pool, flows, was;           // slots that there is room for, of all levels; those of the first; and in the half before
    uint shapeN, solids, steps;      // solids: a bit for each shape that it goes round; the parts of a step
    float h, dt, sheet, ppc;         // metres; seconds; how thick half a sheet is; particles in a full cell
    float toInt, toSpeed;            // a speed to a whole number, and back
    float gravity, middle, sigma, wets;  // how hard it pulls downwards, metres a second squared; how high the liquid's middle is; tension by density; the cosine
                                     // of the angle in which its surface meets a wall: 1, it creeps over all; -1, it draws up into a ball
    float drag;                      // how thick it is by its density, square metres a second
    float dense, cfl;
    uint turn;                       // which half of the particles is the one that is
    V3 low, high;                    // what goes beyond these is let go
    uint floatN, floating, skinN;    // things that it moves; a bit for each shape that is one; the places on their skins
    uint which[32];                  // of each shape, the which of them it is
    // Where it is a part of an open sea (liquid_sea.slang): cells from box0 to before box1 are worked out, those beside and beneath are the sea's.
    uint seas;                       // 0: it lies in vessels
    int box0[3], box1[3];
    int seen0[2], seen1[2];          // of these the ones that are drawn
    int seaOrg[2];                   // the first column, by twos of cells
    uint seaWide[2];
    uint waveN, ring, ringLow;       // waves; cells at the sides and at the bottom that are the sea's as every step ends
    float stands, seaDeep, reachDown; // how high the sea stands at rest; how deep it is; and how deep what is asked of it goes
    float ease, easeLow, back;       // how wide its rim is, metres, at the sides and at the bottom; how fast what is there becomes the sea's, one by seconds
    float amount[12], seconds[12];   // of each lot of waves
    float drift[2];                  // how far it has gone as a whole, metres
    float driftBy[2];                // and how fast
    // Of what keeps its shape: strengths by its density, metres squared a second squared.
    uint heap;                       // whether it does
    float friction, cohesion, pull, cap, hard, brittle;
    float wallFriction, clings;      // of a wall; and how much of `pull` it holds on there with
    float close, crowd, lies, none;  // how full it is when it begins to push; and when its particles are moved apart; the speed below which it lies still
};
struct Push {
    Scene* scene;
    uint a, b, c, d;
};
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.scene)
static const uint NONE = 0xffffffff;
static const uint kAcross = 65535;  // groups along one axis of a dispatch: some cards take no more
uint inRows(uint2 id) { return id.x + kAcross * id.y; }
/// Of a group of 4 x 4 x 4 places, eight to a brick: whose it is and which of its places; false behind the last. A Mac's cards take no 512 threads in a group.
bool anEighth(uint2 id, uint3 l, out uint slot, out int3 c) {
    const uint n = inRows(id);
    slot = n / 8, c = int3(n & 1, n >> 1 & 1, n >> 2 & 1) * 4 + int3(l);
    return slot < G.flows;
}

// Counts: 0 the fastest particle, float bits; 1 to 6 the cells between which they are, plus 2^30; 7 numbers that are none; 8 and on: of each level its first slot, and behind the last how many there are; 21 the particles let go
static const uint FAST = 0, LOW = 1, WRONG = 7, SLOTS = 8, BLIND = 20, GONE = 21;

float share(int3 o, float3 f) { return (o.x != 0 ? f.x : 1 - f.x) * (o.y != 0 ? f.y : 1 - f.y) * (o.z != 0 ? f.z : 1 - f.z); }
int3 corner(int i) { return int3(i & 1, i >> 1 & 1, i >> 2 & 1); }
#include "shape_far.slang"

// ---- Halves: `o` is 0 for what is, 1 for what was -------------------------------------------------------------------------
Particle* parts(uint o) { return ((G.turn ^ o) & 1) != 0 ? G.p1 : G.p0; }  // these take turns of their own, as they are put in order
Grain* grains(uint o) { return ((G.turn ^ o) & 1) != 0 ? G.grains1 : G.grains0; }
float* phi(uint o) { return ((G.half ^ o) & 1) != 0 ? G.phi1 : G.phi0; }
Brick* bricks(uint o) { return ((G.half ^ o) & 1) != 0 ? G.bricks1 : G.bricks0; }
uint* table(uint o) { return ((G.half ^ o) & 1) != 0 ? G.table1 : G.table0; }
uint* fars(uint o) { return ((G.half ^ o) & 1) != 0 ? G.far1 : G.far0; }
int3 origin(uint o) { return ((G.half ^ o) & 1) != 0 ? int3(G.org1[0], G.org1[1], G.org1[2]) : int3(G.org0[0], G.org0[1], G.org0[2]); }
uint slots(uint o) { return o != 0 ? G.was : G.flows; }

uint3 dimsOf(uint l) { const uint k = 3 * min(l, 11); return uint3(G.dims[k], G.dims[k + 1], G.dims[k + 2]); }
/// Which slot a brick has, by its place on its level: of the first in the scene, of the others from the region's corner on.
uint slotAt(uint o, uint l, int3 b) {
    const int3 e = l == 0 ? b - origin(o) : b;
    const uint3 n = o != 0 ? uint3(G.wide[0], G.wide[1], G.wide[2]) : dimsOf(l);
    if (any(e < 0) || any(uint3(e) >= n)) return NONE;
    return table(o)[G.level[min(l, 11)] + uint(e.x) + n.x * (uint(e.y) + n.y * uint(e.z))];
}
int3 place(Brick b) { return int3(b.at[0], b.at[1], b.at[2]); }
int3 inRegion(Brick b, uint l) { return l == 0 ? place(b) - origin(0) : place(b); }
uint in4(int3 c) { return uint((c.x & 3) + 4 * (c.y & 3) + 16 * (c.z & 3)); }
uint in8(int3 c) { return uint((c.x & 7) + 8 * (c.y & 7) + 64 * (c.z & 7)); }
int3 un4(uint i) { return int3(i & 3, i >> 2 & 3, i >> 4 & 3); }
int3 un8(uint i) { return int3(i & 7, i >> 3 & 7, i >> 6 & 7); }
int side4(int c) { return c < 0 ? 0 : c > 3 ? 2 : 1; }
/// The slot beside a brick of what is, for a cell counted from its first one, from -4 to 7.
uint beside4(uint slot, int3 c) { return bricks(0)[min(slot, G.pool - 1)].nb[side4(c.x) + 3 * side4(c.y) + 9 * side4(c.z)]; }

// ---- Walls ----------------------------------------------------------------------------------------------------------------
/// How far the nearest wall is, of those in `mask`, at one of the step's parts; an open sheet is as thick as it has to be.
float wallFar(uint mask, uint when, float3 x, out uint which) {
    float d = 1e6;
    which = 0;
    for (uint k = 0; k < min(G.shapeN, 32); k++)
        if ((mask >> k & 1) != 0) {
            float e = farFrom(k, when, x);
            if (G.shapes[k].open != 0) e = abs(e) - G.sheet;
            if (e < d) d = e, which = k;
        }
    return d;
}
float wallFar(uint mask, uint when, float3 x) { uint k; return mask == 0 ? 1e6 : wallFar(mask, when, x, k); }
// What asks for it several times does so in one place of its code, in a loop: a driver takes it in anew at each, and many shapes are much code.
float3 apart(int i) { float3 e = 0; e[i >> 1] = (i & 1) != 0 ? -1 : 1; return e; }  // of six, one each way along each axis
float3 wayOut(uint mask, uint when, float3 x) {
    float3 g = 0;
    [loop] for (int i = 0; i < 6; i++) g += apart(i) * wallFar(mask, when, x + .02 * G.h * apart(i));
    const float l = length(g);
    return l > 1e-12 ? g / l : float3(0, 0, 1);
}
/// Whether a wall is between two places that lie outside of all.
bool parted(uint mask, uint when, float3 a, float3 b) {
    const float l = length(b - a);
    if (mask == 0 || l < 1e-7) return false;
    float s = 0;
    [loop] for (int i = 0;; i++) {
        const bool last = i == 40 || s >= l;
        const float d = wallFar(mask, when, last ? b : a + (b - a) * (s / l));
        if (d < 0) return true;
        if (last || d > l - s) return false;
        s += max(d, .1 * G.h);
    }
    return false;
}
/// A place, or where it lies in a wall the nearest outside; `d`: how far from the wall it was.
float3 outside(uint mask, uint when, float3 x, out float d) {
    d = 1e6;
    if (mask == 0) return x;
    const float least = .02 * G.h;
    float3 g = 0;
    [loop] for (int i = -1; i < 6; i++) {
        const float3 e = i < 0 ? 0 : apart(i);
        const float to_ = wallFar(mask, when, x + least * e);
        if (i >= 0) g += e * to_; else if ((d = to_) >= least) return x;
    }
    const float l = length(g);
    return x + (l > 1e-12 ? g / l : float3(0, 0, 1)) * (least - d);
}
float3 outside(uint mask, uint when, float3 x) { float d; return outside(mask, when, x, d); }

// ---- Grids: 0, 1, 2 the faces across x, y, z; 3 the surface's places; 4 the cells; 5 the surface's places once more, for `work` -------------------------------------------
// Of `links`: bits 0 to 2, that no wall is between this place and the next along x, y, z; 3, that it lies in a wall and stands outside of it;
// 4, that there is nothing but wall; 5, that a wall is near.
static const uint IN_WALL = 8, ALL_WALL = 16, NEAR = 32;
float sizeOf(uint g) { return g == 3 || g == 5 ? .5 * G.h : G.h; }
float3 shiftOf(uint g) { return float3(g == 0 ? 0 : .5, g == 1 ? 0 : .5, g == 2 ? 0 : .5); }
float3 placeOf(uint g, int3 n) { return (float3(n) + shiftOf(g)) * sizeOf(g); }
/// Of a place of a grid, known by its number along each axis, where it lies in memory.
uint indexOf(uint g, uint slot, int3 n) { return g < 3 ? slot * 192 + 64 * g + in4(n) : g == 3 || g == 5 ? slot * 512 + in8(n) : slot * 64 + in4(n); }
uint linksOf(uint o, uint g, uint i) { return g < 3 ? G.faces[i] : g == 3 || g == 5 ? fars(o)[i] : G.cells[i]; }
float valueOf(uint o, uint g, uint i) { return g < 3 ? G.u0[i] : g == 3 ? phi(o)[i] : g == 5 ? G.work[i] : G.own[i]; }

/// The eight places round x: which are there and no wall parts from it, with their values and shares.
struct Eight { float w[8], v[8]; int3 n0; float3 f; uint seen; };
static bool byOpen = false;  // faces count for as much as they are open: a slit has little say in how fast all goes that is about it
Eight about(uint o, uint g, float3 x, uint mask, uint when) {
    Eight e;
    const float s = sizeOf(g);
    const float3 q = x / s - shiftOf(g);
    e.n0 = int3(floor(q)), e.f = q - floor(q), e.seen = 0;
    const int by = g == 3 || g == 5 ? 3 : 2;
    const int3 b0 = e.n0 >> by;
    uint how[8];
    uint last = NONE;
    int3 lastAt = int3(0x7fffffff);
    bool walls = false;
    for (int i = 0; i < 8; i++) {
        const int3 n = e.n0 + corner(i), b = n >> by;
        if (any(b != lastAt)) last = slotAt(o, 0, b), lastAt = b;
        e.w[i] = share(corner(i), e.f), e.v[i] = g == 3 || g == 5 ? 3 * G.h : 0, how[i] = 0;
        if (last >= slots(o)) continue;
        const uint k = indexOf(g, last, n);
        how[i] = linksOf(o, g, k), e.v[i] = valueOf(o, g, k);
        if (byOpen && g < 3) e.w[i] *= max(G.open[k], .02);
        if ((how[i] & ALL_WALL) == 0) e.seen |= 1u << i;
        walls = walls || (how[i] & (NEAR | IN_WALL | ALL_WALL)) != 0;
    }
    if (!walls || mask == 0 || e.seen == 0) return e;
    // One of them that it sees, the nearest first, and then what hangs together with that.
    float3 from = x;
    uint left = e.seen, got = 0;
    [loop] for (int turn = -1; turn < 8 && left != 0 && got == 0; turn++) {
        int most = 0;
        float3 y = x;
        if (turn >= 0) {
            float w = -1;
            for (int i = 0; i < 8; i++) if ((left >> i & 1) != 0 && e.w[i] > w) w = e.w[i], most = i;
            left &= ~(1u << most);
            y = placeOf(g, e.n0 + corner(most));
        }
        if (turn < 0 || (how[most] & IN_WALL) != 0) y = outside(mask, when, y);
        if (turn < 0) from = y; else if (!parted(mask, when, from, y)) got = 1u << most;
    }
    for (int turn = 0; turn < 3; turn++)
        for (int i = 0; i < 8; i++)
            for (int a = 0; a < 3; a++)
                if ((i >> a & 1) == 0 && (how[i] >> a & 1) != 0) {
                    const uint two = 1u << i | 1u << (i | 1 << a);
                    if ((got & two) != 0) got |= two;
                }
    e.seen &= got;
    return e;
}
/// What a grid holds at a place, by those of the eight about it that it sees. Exact for what changes evenly.
float mixed(Eight e, uint g, out float3 slope, float none) {
    float W = 0, m = 0;
    slope = 0;
    if (e.seen == 255) {
        for (int i = 0; i < 8; i++) {
            const int3 o = corner(i);
            const float3 k = float3(o.x != 0 ? e.f.x : 1 - e.f.x, o.y != 0 ? e.f.y : 1 - e.f.y, o.z != 0 ? e.f.z : 1 - e.f.z);
            m += e.w[i] * e.v[i], slope += float3((o.x != 0 ? 1 : -1) * k.y * k.z, (o.y != 0 ? 1 : -1) * k.x * k.z, (o.z != 0 ? 1 : -1) * k.x * k.y) * e.v[i];
        }
        slope /= sizeOf(g);
        return m;
    }
    float3 mid = 0;
    float lo = 1e30, hi = -1e30;
    for (int i = 0; i < 8; i++) if ((e.seen >> i & 1) != 0) W += e.w[i], m += e.w[i] * e.v[i], mid += e.w[i] * float3(corner(i)), lo = min(lo, e.v[i]), hi = max(hi, e.v[i]);
    if (e.seen == 0) return none;
    if (W < 1e-4) {  // it sees none but the furthest
        W = 0, m = 0;
        for (int i = 0; i < 8; i++) if ((e.seen >> i & 1) != 0) W += 1, m += e.v[i];
        return m / W;
    }
    m /= W, mid /= W;
    float3 D = 1e-3 * W, O = 0, r = 0;
    for (int i = 0; i < 8; i++) if ((e.seen >> i & 1) != 0) {
        const float3 d = float3(corner(i)) - mid;
        r += e.w[i] * (e.v[i] - m) * d, D += e.w[i] * d * d, O += e.w[i] * float3(d.x * d.y, d.x * d.z, d.y * d.z);
    }
    const float c0 = D.y * D.z - O.z * O.z, c1 = O.y * O.z - O.x * D.z, c2 = O.x * O.z - D.y * O.y, det = D.x * c0 + O.x * c1 + O.y * c2;
    const float c3 = O.x * O.y - D.x * O.z;
    float3 k = float3(c0 * r.x + c1 * r.y + c2 * r.z, c1 * r.x + (D.x * D.z - O.y * O.y) * r.y + c3 * r.z, c2 * r.x + c3 * r.y + (D.x * D.y - O.x * O.x) * r.z) / max(det, 1e-12);
    k = clamp(k, -2 * (hi - lo), 2 * (hi - lo));  // two places that lie nearly in one line with it say little of how it leans
    if (g < 3) {
        // Speeds go from the particles to here and back in every step. So none is made faster than the fastest it is made of, neither where it is asked
        // nor, by how it leans, at any place that a particle gives it back to: in a corner between two walls it would feed itself.
        for (int i = 0; i < 8; i++) if ((e.seen >> i & 1) != 0) {
            const float there = dot(k, float3(corner(i)) - mid), room = max(there > 0 ? hi - m : m - lo, 0);
            if (abs(there) > room) k *= room / abs(there);
        }
        const float fast = max(abs(lo), abs(hi)), more = .5 * (hi - lo);
        slope = k / G.h;
        return clamp(m + dot(k, e.f - mid), max(lo - more, -fast), min(hi + more, fast));
    }
    // No further beyond what is about it than half of what that differs by.
    const float by = dot(k, e.f - mid), most = max(by > 0 ? hi + .5 * (hi - lo) - m : m - lo + .5 * (hi - lo), 0);
    const float part = abs(by) > most ? most / abs(by) : 1;
    slope = k * part / sizeOf(g);
    return m + by * part;
}
float at(uint o, uint g, float3 x, uint mask, uint when, float none) { float3 s; return mixed(about(o, g, x, mask, when), g, s, none); }
/// The same of a grid's faces where no wall is near and all eight are there, in half the reads.
bool openAt(uint o, uint g, float3 x, out float v) {
    const float3 q = x / G.h - shiftOf(g), f = q - floor(q);
    const int3 n0 = int3(floor(q));
    uint last = NONE;
    int3 lastAt = int3(0x7fffffff);
    v = 0;
    for (int i = 0; i < 8; i++) {
        const int3 n = n0 + corner(i), b = n >> 2;
        if (any(b != lastAt)) last = slotAt(o, 0, b), lastAt = b;
        if (last >= slots(o)) return false;
        v += share(corner(i), f) * G.u0[last * 192 + 64 * g + in4(n)];
    }
    return true;
}
float3 speedAt(uint o, float3 x, uint mask) {
    float3 v = 0;
    bool open = mask == 0;
    [loop] for (uint g = 0; g < 3 && open; g++) open = openAt(o, g, x, v[g]);
    if (!open) [loop] for (uint g = 0; g < 3; g++) v[g] = at(o, g, x, mask, 0, 0);
    return v;
}
/// The shapes that come near a place: those of its brick, or where there is none of all.
uint nearOf(uint o, float3 x) {
    const uint s = slotAt(o, 0, int3(floor(x / (4 * G.h))));
    return s < slots(o) ? bricks(o)[s].near : G.solids;
}
/// Where a place goes that goes along with the nearest wall from one of the step's parts to another.
float3 carried(uint mask, float3 x, uint from, uint into, float reach) {
    if (mask == 0 || from == into) return x;
    uint k;
    if (wallFar(mask, from, x, k) >= reach) return x;
    const float t = (float(into) - float(from)) * G.dt / float(max(G.steps, 1));
    const float3 v = speedOf(k, from, x);
    return x + .5 * t * (v + speedOf(k, into, x + t * v));
}
/// How far what lies at a place goes within `s` seconds by the grid's speeds, as they were at the step's part 0; its third order (Ralston's).
float3 went(uint o, float3 x, float s, uint k, uint mask, float reach) {
    float3 v = 0, by = 0;
    [loop] for (int i = 0; i < 3; i++) {
        v = speedAt(o, carried(mask, x + v * (s * (i == 2 ? .75 : .5)), k, 0, reach), mask);
        by += v * (float(i + 2) / 9);
    }
    return by * s;
}
/// From a place at one of the step's parts, of `s` seconds, to where the liquid there goes in the next one, or came from (n = -1). No wall is crossed.
/// Speeds are those of the step's beginning, in the half `o`; or `flies` it by its own.
float3 stepped(uint o, float3 x, uint k, int n, float s, uint mask, bool flies, float3 own, inout bool met) {
    const float reach = 4 * G.h, skin = .02 * G.h;
    const uint into = uint(int(k) + n);
    float3 by = own * s;
    if (!flies) by = went(o, x, n * s, k, mask, reach);
    float3 end = x + by, y = x;
    if (mask == 0) return end;
    // Up to the wall, then along it: three times at most. How near it is is asked at one place: at the end of all, then on the way, then once more at the end.
    const float near_ = length(by) + G.h;
    [loop] for (int turn = -1; turn < 3; turn++) {
        const float3 way = end - y;
        const float l = length(way);
        if (turn >= 0 && l < 1e-7) break;
        float g = 0, d = 0;
        bool hit = false;
        [loop] for (int i = turn < 0 ? 48 : 0; i <= 48; i++) {
            const bool last = i == 48 || g >= l;
            d = wallFar(mask, into, last ? end : y + way * (g / l));
            if (last) break;
            if (d < .5 * skin) { hit = true; break; }
            g += max(d, .02 * G.h);
        }
        if (turn < 0) {
            if (d > near_) return end;
            y = outside(mask, into, carried(mask, x, k, into, reach));
            continue;
        }
        if (!hit && d >= .5 * skin) return end;
        met = true;
        const float3 z = y + way * (clamp(g - .02 * G.h, 0, l) / l);
        const float3 up = wayOut(mask, into, z);
        y = outside(mask, into, z);
        const float3 rest = end - y;
        end = y + rest + up * max(0, -dot(rest, up));
    }
    [loop] for (int i = 0; i < 2; i++) y = outside(mask, into, y);
    return y;
}

/// All parts of a step, forth (n = 1) or back; in one where no wall is near.
float3 gone(uint o, float3 x, int n, uint mask, bool flies, float3 own, inout bool met) {
    if (mask != 0) {  // is one so near that it matters?
        uint k;
        const uint when = n > 0 ? 0 : G.steps;
        const float d = wallFar(mask, when, x, k);
        if (d > (G.toSpeed + length(speedOf(k, when, x))) * G.dt + 2 * G.h) mask = 0;
    }
    const uint parts = mask == 0 ? 1 : clamp(G.steps, 1, 32);
    [loop] for (uint k = 0; k < parts; k++) x = stepped(o, x, n > 0 ? k : parts - k, n, G.dt / float(parts), mask, flies, own, met);
    return x;
}

// ---- Of things that it moves (liquid_float.slang) ---------------------------------------------------------------------------
/// How fast the wall at a face goes, along the face's axis.
float wallOf(uint k, int a, int3 n) {
    const uint b = G.floatN != 0 ? G.whose[k] : NONE;
    if (b >= G.floatN) return G.wall[k];
    return (of(G.floats[b].v) + cross(of(G.floats[b].w), placeOf(a, n) - of(G.floats[b].at)))[a];
}

static const uint kPulls = 48;
/// Adds to one of a float's sums. In whole numbers of 2^-40, by sixteen bits, the next sixteen and all above them, so that no order shows and nothing runs over.
void tell(uint at_, float v) {
    const float q = v * 1099511627776.0, up = trunc(q / 4294967296.0), rest = q - up * 4294967296.0, next = trunc(rest / 65536);
    InterlockedAdd(G.pulls[at_], int(rest - next * 65536)), InterlockedAdd(G.pulls[at_ + 1], int(next)), InterlockedAdd(G.pulls[at_ + 2], int(up));
}
float told(uint at_) { return float(G.pulls[at_ + 2]) / 256 + (float(G.pulls[at_ + 1]) / 16777216 + float(G.pulls[at_]) / 1099511627776.0); }
float3 told3(uint b, uint k) { const uint i = kPulls * b + 3 * k; return float3(told(i), told(i + 3), told(i + 6)); }
float3 by9(float m[9], float3 v) { return float3(m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z, m[6] * v.x + m[7] * v.y + m[8] * v.z); }

// ---- Of thick liquids (liquid_drag.slang) ----------------------------------------------------------------------------------
/// So thick that no drop comes off it and nothing in it goes 1 m/s over a cell by itself: honey, syrup.
bool ropes() { return G.heap == 0 && G.drag > G.h; }
// In each brick's 512 of `work`, while speeds are made: how full each cell is, by 64; of each edge along x, y, z what is about it; about each
// face; and the pressure so far.
static const uint kEdges = 64, kFaces = 256, kSoFar = 448;
int3 along(int a) { int3 e = 0; e[a] = 1; return e; }
float workAt(uint slot, uint from, int3 c) { const uint s = beside4(slot, c); return s < G.flows ? G.work[s * 512 + from + in4(c)] : 0; }

// ---- An open sea about it (liquid_sea.slang) --------------------------------------------------------------------------------
static const uint kDepths = 8;  // at which each column says what the sea does there
/// Of the sea at a place: how far above its surface it is, along what is steepest; how fast it goes there; how much higher than at rest the water stands that
/// presses there.
struct Sea { float far; float3 v; float up; };
bool beyond(int3 c) { return G.seas != 0 && (any(c.xy < int2(G.box0[0], G.box0[1])) || any(c.xy >= int2(G.box1[0], G.box1[1])) || c.z < G.box0[2]); }
bool beyondAt(uint g, int3 n) { return beyond(g == 3 || g == 5 ? n >> 1 : n); }  // of a surface's or a cell's place
float* columnOf(int2 i) {
    const int2 e = clamp(i, 0, int2(G.seaWide[0], G.seaWide[1]) - 1);
    return G.sea + 5 * kDepths * (uint(e.x) + G.seaWide[0] * uint(e.y));
}
Sea seaAt(float3 x) {
    const float2 q = x.xy / (2 * G.h) - float2(G.seaOrg[0], G.seaOrg[1]), f = q - floor(q);
    const int2 i0 = int2(floor(q));
    float top[4];
    Sea s;
    s.v = 0, s.up = 0;
    [ForceUnroll] for (int i = 0; i < 4; i++) {
        float* c = columnOf(i0 + int2(i & 1, i >> 1));
        const float w = ((i & 1) != 0 ? f.x : 1 - f.x) * ((i >> 1) != 0 ? f.y : 1 - f.y);
        top[i] = c[0];
        uint j = 0;
        while (j + 2 < kDepths && x.z < c[5 * (j + 1)]) j++;
        float* a = c + 5 * j; float* b = a + 5;
        const float t = saturate((a[0] - x.z) / max(a[0] - b[0], 1e-9));
        s.v += w * lerp(float3(a[1], a[2], a[3]), float3(b[1], b[2], b[3]), t), s.up += w * lerp(a[4], b[4], t);
    }
    const float2 lean = float2(lerp(top[1] - top[0], top[3] - top[2], f.y), lerp(top[2] - top[0], top[3] - top[1], f.x)) / (2 * G.h);
    s.far = (x.z - lerp(lerp(top[0], top[1], f.x), lerp(top[2], top[3], f.x), f.y)) / sqrt(1 + dot(lean, lean));
    return s;
}
/// How much a place of its rim is the sea's: 1 at its outside and in what every step leaves to the sea, 0 where the rim begins.
float rimAt(float3 x) {
    const float2 lo = (x.xy / G.h - float2(G.box0[0], G.box0[1])) - G.ring, hi = (float2(G.box1[0], G.box1[1]) - x.xy / G.h) - G.ring;
    const float side = min(min(lo.x, lo.y), min(hi.x, hi.y)) * G.h, low = (x.z / G.h - float(G.box0[2]) - G.ringLow) * G.h;
    return saturate(max(1 - side / G.ease, 1 - low / G.easeLow));
}
/// What part of the way to the sea's a place of the rim goes in a step.
float easedAt(float3 x) { const float w = rimAt(x); return w >= 1 ? 1 : 1 - exp(-G.dt * G.back * w * w); }
/// The pressure that the sea has at a place, as `atSurface` counts it.
float seaPress(Sea s) { return G.dt / G.h * G.gravity * (G.stands + s.up - G.middle); }
/// Of the pressure beyond the box what isn't the sea's own: what is pressed inside dies away outside, by the square of how far it is and more, as there is
/// nothing there to press against but water without an end and a surface above it. Across a face along `a`.
float yields(int a) {
    const float far = a == 2 ? G.stands / G.h - G.box0[2] : .5 * (G.box1[a] - G.box0[a]), b = 2.5 / max(far, 1);
    return b / (1 + b);
}
/// The pressure of a cell beyond, `x`, next to one inside, `y`, that has p.
float pressBeyond(float p, float3 x, float3 y, int a) { return seaPress(seaAt(x)) + (1 - yields(a)) * (p - seaPress(seaAt(y))); }
