// What all kernels of a cloth share: one record of addresses and numbers, as cpp/sim/src/cloth/record.h writes it (the two are
// kept in step by its test). The method: docs/doperpowers/ledgers/2026-12-25-cloth-study.md.
//
// A cloth's points stand in tiles of 64; bodies' points stand behind them, from a whole tile on. A place is X + u: X is
// written anew once a period, so that u keeps the small ways of the small steps. Whatever many threads add to is a whole
// number, so no order shows.
#include "stiff_body.slang"

struct State { V3 u, v; };  // from the place at the period's start; speed
struct Tile { uint own0, own, rim0, rim, tri0, tris, hin0, hins, off0, gat0, otri0, otris, oedge0, oedges, none[2]; };
struct Fold { float c[4]; };           // a hinge's four weights times the root of its stiffness
struct Face { float inv[4]; float area; };  // of the pattern: rows of its inverse; m2, times its layers
struct Box { V3 lo0, hi0, lo1, hi1, axis; float cone, loose; };
struct Lump { V3 n, c; float r; };     // a body's piece from afar: its area times its normals, its middle, how far it reaches
struct Contact { uint a, b, c, d; V3 rub; };  // bit 31 of a: edges; of b: the side, of c: that a side is known. rub: how far it was dragged along since it stuck
struct Pin {
    uint point, hold;  // a point of the cloth, which of the holds has it,
    V3 at;             // and its place in that one's space,
    uint led;          // or one more than where it stands behind the bodies' points, for one that is led by what bends; bit 31: of a stiff body in the same run, which, as bodyOf has it
    float far;         // metres that it may be from there before it is held, beside the hold's slack
};
struct Hold { float at0[12], rate0[12], at1[12], rate1[12]; float strength, slack0, slack1; };  // rows of a space at both ends of a step, and how fast they change; metres that it gives way, 0 none
struct Rope { V3 at, v; float far; };  // of a point on a rope: from its place to where the rope's end is at the period's start, how fast that goes, the rope's length; below 0: on none
struct Gust { V3 v0, v1, way0, way1; float stir0, stir1, gust0, gust1, size; };  // a wind at both ends of a step, along the scene's axes: its speed, how far its air has gone past the cloth's space, how far its lumps have changed, how much of its speed they are, metres of the largest
// The space that the cloth lies in, as it goes through the scene. Speeds and spins are along its own axes, `before` those with which
// the last step ended, so that a start without a run-up is felt. turn: rows of what takes its axes to the scene's.
struct Space { V3 gravity, before, v0, v1, spunBefore, spin0, spin1; float turn0[9], turn1[9]; };

struct Scene {
    // What the state is. S0 and S1 take turns in the small steps.
    State* S0;
    State* S1;
    V3* X;
    uint* many;       // how many pairs were about to push a point in the last small step
    V3* way;          // each cloth point's mean speed over the last period, by which it is taken to go on: the momentary one quivers
    float* loose;     // two a cloth point: how far off its straight way it is looked for, and how far it went off so far in this period
    Contact* hits0;   // the pairs, and those of the last period: they take turns
    Contact* hits1;
    V3* stored;       // where the points were in the last sample that was stored
    uint* count;      // 0 pairs, 1 and 2 the most of pairs and hits, 3 a point went astray, 7 hits, 11 the table was too small, 12 the fastest, 13 the farthest from `stored`, squared, 14 points that are no numbers
    // What a step makes for itself.
    int* F;           // contact's push and how many gave it, and kWide for each that gave it in two parts; four a point
    V3* push;         // what a period keeps: gravity, air
    float* w;         // 1 / mass, 0 of what is held
    V3* from;         // where in u each cloth point began the period
    uint* room;       // two a cloth point: how far the nearest body is from what the point belongs to, in millionths of the gap and a few more, and how far other cloth
    uint* pairs;      // two a pair of tiles
    uint* table;      // where each pair of the last period lies: a hash of its four points gives its number + 1
    Box* boxes;
    Lump* lumps;
    Rope* rope;       // of each cloth point
    int* crowd;       // twelve a cube of space, in millionths of a side of it: how much cloth lies there and which way it faces, a symmetric 3 x 3 of areas times normals twice; the sum of areas times normals; that of areas times speeds, a tenth as finely
    int* ride;        // eight a cloth point: how the bodies near it go, each as much as it is near, and how much that is in all; and so the cloth that is very near together with it
    float* swing;     // nine a hold: the 3 x 3 that takes a way from one place of its space to another to how much faster the other goes
    uint* away;       // of a body's point, 1: its skin has folded into itself there in this step, no obstacle
    float* wound;     // of a body's point, how often the skin winds round the place outside of it, as far as it is added up
    uint* span;       // the box round the cloth as a step begins, low and high as `rank` has them, and its fastest point's speed, squared
    uint* among;      // of each cloth point, how many of this period's pairs it is in
    int* wide;        // three a cloth point: whole 65536ths of the pushes that are given in two parts
    uint* tied;       // of each cloth point, one more than which of the pins ties it to a stiff body in this period
    int* eases;       // six a cloth point, where it meets stiff bodies: how much less it gives way to a push, the closer it is held; in kEase of a point's mass, a symmetric 3 x 3
    // What never changes.
    float* free;      // 1 / mass of each point that nothing holds
    Tile* tiles;
    uint* rim;
    uint* tri;
    uint* hin;
    uint* off;        // halves of a word, as `gat` and `oedge`
    uint* gat;
    uint* otri;
    uint* oedge;
    uint* near;
    Face* face;
    Fold* fold;
    uint* faces;      // the cloth's and then the bodies', three points each
    uint* fgat;       // of each point its faces
    uint* foff;
    Pin* pins;
    // What a step is given.
    Hold* holds;
    V3* bodyP;        // the bodies' points, each in the space of its own body: at the step's beginning, and where one bends, how
    V3* bodyV;        // fast it goes there, and both at the end
    V3* bodyP1;
    V3* bodyV1;
    uint* bodyOf;     // of each, which of the holds takes it to the cloth's space; bit 31: its skin is open, so both its sides are outside; ~0: there is no such point.
                      // bit 30: of a stiff body in the same run, which, and its points are told from its middle, along its main axes
    uint* turns;      // arguments of indirect dispatches: 0 by pairs, 4 by hits
    uint* out;        // a sample in the common form, but its head
    StiffScene* stiff;
    uint tableN, points, cloth, tileN, clothTiles, bodies, maxPairs, maxHits, base, subs, pinN, windN, ropes, bends, holdN, spare;
    float kWarp, kWeft, kShear, squeeze, damp, foldDamp;  // N/m; how much less it resists being pressed; seconds
    float dt;
    float gap, slack, mu, hard, soak;  // contact: metres kept, looked ahead, friction, stiffness and damping as shares
    float airN, airT;                  // half the air's density times a plate's numbers, across at a small angle, and along
    float lean, stand;                 // half the air's density times how a wind presses on a sheet: by the angle, and by its square
    float crowded, even;               // metres: the side of a cube of `crowd`; how much of the wind goes by what the cloth is in the large
    float quantum, still, calm;        // contact's smallest push. still: what cloth loses by rubbing in itself, m/s2 against its way whatever its speed. calm: the fastest a point may go, 0 no limit
    float rub;                         // the share of all speed that goes in a second, while what it hangs from is brought to where a story begins
    uint waits;                        // 1: the stiff bodies don't move yet, however fast they will begin
    float beat, mass;                  // the small step that contact's stiffness goes by, however short they are; a point's
    float home[12];                    // rows of what takes this space to the one that samples lie in
    Space space;
    Gust winds[4];
};
struct Push {
    Scene* g;
    uint flip, sub, turn, which;
    uint first, end;  // tiles that a dispatch of several goes over
    float4 a;  // the step's seconds, where in it the period begins and ends (0 to 1), the period's seconds
    float4 b, c;
};
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.g)

// No kernel loops over a number from memory without a ceiling: a wrong one must give a wrong cloth and not a card that hangs.
// What a tile has at most is what tiles.h says, and as many as a group's memory holds.
Tile tileAt(uint i) {
    Tile t = G.tiles[i];
    t.own = min(t.own, 64), t.rim = min(t.rim, 256 - t.own), t.tris = min(t.tris, 1023), t.hins = min(t.hins, 1023);
    t.otris = min(t.otris, 256), t.oedges = min(t.oedges, 256);
    return t;
}
uint half(uint* p, uint i) { return p[i / 2] >> 16 * (i & 1) & 0xFFFFu; }
uint3 bytes3(uint q) { return uint3(q, q >> 8, q >> 16) & 255; }
Contact* list() { return P.turn != 0 ? G.hits1 : G.hits0; }
Contact* last() { return P.turn != 0 ? G.hits0 : G.hits1; }
State* now() { return P.flip != 0 ? G.S1 : G.S0; }
State* next() { return P.flip != 0 ? G.S0 : G.S1; }
float3 placeOf(uint v) { return of(G.X[v]); }
float looseness(uint v) { return v < G.cloth ? G.loose[2 * v] : .5 * G.slack; }
uint holdOf(uint i) { return G.bodyOf[i] & 0x3FFFFFFFu; }
bool stiffAt(uint v) { return (G.bodyOf[v - G.base] >> 30 & 1) != 0; }  // of a body's point
bool openAt(uint v) { return (G.bodyOf[v - G.base] >> 31) != 0; }
float3 along(float3 p0, float3 v0, float3 p1, float3 v1, float h, float t) {
    const float t2 = t * t, t3 = t2 * t;
    return p0 + (p1 - p0) * (3 * t2 - 2 * t3) + (v0 * (t3 - 2 * t2 + t) + v1 * (t3 - t2)) * h;
}
float3 heldAt(uint h, float3 q, float t) {  // t: where in the step, 0 to 1. All points of a hold by the same mix of its rows
    const float t2 = t * t, t3 = t2 * t;
    float m[12];
    for (uint k = 0; k < 12; k++) {
        const float a = G.holds[h].at0[k];
        m[k] = a + (G.holds[h].at1[k] - a) * (3 * t2 - 2 * t3) + (G.holds[h].rate0[k] * (t3 - 2 * t2 + t) + G.holds[h].rate1[k] * (t3 - t2)) * P.a.x;
    }
    return float3(m[0] * q.x + m[1] * q.y + m[2] * q.z + m[3], m[4] * q.x + m[5] * q.y + m[6] * q.z + m[7], m[8] * q.x + m[9] * q.y + m[10] * q.z + m[11]);
}
float3 bentAt(uint i, float t) { return G.bends == 0 ? of(G.bodyP[i]) : along(of(G.bodyP[i]), of(G.bodyV[i]), of(G.bodyP1[i]), of(G.bodyV1[i]), P.a.x, t); }
float3 bodyAt(uint i, float t) {
    return heldAt(holdOf(i), bentAt(i, t), t);
}
static const int kCrowd = 32;  // cubes along each axis before they come round again: some five times the cloth's own side
uint cube(int3 c) { return 12 * uint((c.x & (kCrowd - 1)) + kCrowd * ((c.y & (kCrowd - 1)) + kCrowd * (c.z & (kCrowd - 1)))); }
/// Where a place of a stiff body, along its main axes, is at the moment, from the body's middle; and a point of one.
float3 armTo(float3 own, uint body) { return rows(G.stiff.poses[body].r, own) + rows(G.stiff.poses[body].r, turned(of(G.stiff.bodies[body].d), own)); }
float3 armOf(uint v, uint body) { return armTo(of(G.bodyP[v - G.base]), body); }
/// How it turns, along the axes of the cloth's space.
float3 spinOf(uint body) {
    const float3 w = of(G.stiff.bodies[body].w), d = of(G.stiff.bodies[body].d);
    return G.waits != 0 ? float3(0) : rows(G.stiff.poses[body].r, w + turned(d, w));
}
float3 speedOf(uint body) { return G.waits != 0 ? float3(0) : of(G.stiff.bodies[body].v); }
/// What moves such a body, taken together: a change of its speed, and of its spin along its own axes by how large it is. As stiff_touch.slang's give.
void giveBody(uint i, float3 speed, float3 spin) {
    const float share = 2.1e9 / max(G.stiff.among[i], 1);
    const float q[6] = { speed.x, speed.y, speed.z, spin.x, spin.y, spin.z };
    for (uint k = 0; k < 6; k++) {
        const float v = round(q[k] / kUnit);
        if (v == 0) continue;
        if (abs(v) <= share) {
            InterlockedAdd(G.stiff.sums[kSums * i + k], int(v));
        } else {
            const float high = floor(clamp(v / 65536, -share, share));
            InterlockedAdd(G.stiff.sums[kSums * i + k], int(clamp(v - high * 65536, 0, 65535)));
            InterlockedAdd(G.stiff.sums[kSums * i + 6 + k], int(high));
        }
    }
}
/// A turn about an arm from its middle, along its main axes.
float3 twistOf(uint o, float3 arm, float3 f) {
    const float3 l = back(G.stiff.poses[o].r, cross(arm, f));
    return l + turned(-of(G.stiff.bodies[o].d), l);
}
/// That a spring pulls at such a body so and so hard for every metre: how much faster that has it swing, squared.
void swings(uint o, float3 arm, float3 n, float spring) {
    if (G.waits != 0 || !freeOf(G.stiff, o)) return;
    const Body b = G.stiff.body[o];
    const float3 l = twistOf(o, arm, n);
    InterlockedAdd(G.stiff.sums[kSums * o + 12], int(min(spring * (b.im + dot(l * l, of(b.ii))) / kRate, 2.1e9 / max(G.stiff.among[o], 1))));
}
static const float kEase = .015625;
static const float kRide = 1e-3;  // m/s
static const int kWide = 65536;
float3 going(uint v) { return v < G.cloth ? of(G.way[v]) : of(G.S0[v].v); }
