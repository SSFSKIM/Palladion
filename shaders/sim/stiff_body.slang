// What stiff bodies are and where they stand, for their own kernels and for those of a cloth that meets them. One record of
// addresses and numbers, as cpp/sim/src/stiff/record.h writes it.
//
// A body stands where it began the period, X and Q, and has gone u and turned by d since, so that the small ways of the small
// steps are kept.
#pragma once
#include "v3.slang"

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
static const uint kSums = 14;  // numbers of a body that what pushes it adds to
struct Motion {
    V3 X;
    float Q[4];     // w x y z: what takes its main axes to the scene's
    V3 u, d;        // d: the sine half of the turn since, along its own axes
    V3 v, w;        // speed; spin along its own axes
    V3 gain, twirl;  // how fast that speed and that spin grew in its last small step
    float S;        // the sum of how fast its pushes would make it swing, squared, of the last small step
    float into;     // the same of those alone that were put into it, were each as stiff as others are
    float step;     // the seconds of its last small step
    float quiet;    // seconds that it has been slow; kRest and more: it rests, and nothing of it changes until it is stirred
};
struct Pose { float r[9]; float go, fast; V3 low, high; };  // the rows of what Q turns; how far it is looked for in this period; how fast its fastest place goes; the box round where that may be
struct Touch { uint a, b, part; float s, held, was, over, back, base; V3 rub; };  // a's part against b's skin. s: where along the part. was: how hard it pushed when both last moved, 0: not at all. held: how long they have touched, 1: kSettle and more, -1: they don't. back: what part of what is in its spring a knock gives back; 2 more until they turn round. rub: how far a was dragged along b since it took hold, in b's axes. over: how deep they were as they began to touch, from where on they push, less and less; below 0 where they came there by themselves. base: of those above 0, how stiff they were
struct Led { uint how; V3 x0, v0, x1, v1; float q0[4], r0[4], q1[4], r1[4]; V3 push, twist; };  // how: 0 loose, 1 led, 2 away

// Two that hold together at `n` places, a tie each, until that takes more than `most` newtons (0: for good). b: 0xFFFFFFFF where that is a place of the run's
// own space. slack: metres by which the places may part before it pulls: a rope. way: which way a breaks from b, in a's space; 0 0 0: any way is alike. slows:
// how much of a turn against each other is lost, a second. eases: how much of a pull goes as it lasts. low and high: a and b, the smaller first; next: one more than the number of the next joint of these two.
struct Joint { uint a, b, from, n; float most, slack, slows, eases; V3 way; uint low, high, next, meets; };
struct Tie { V3 a, b; float K, Sa, Sb; };  // the places, from the bodies' middles along their main axes; how stiff it is; and how fast it makes each swing, squared

struct StiffScene {
    Motion* bodies;
    Touch* hits0;     // the touches, and those of the last period: they take turns
    Touch* hits1;
    uint* count;
    Motion* before;   // as the period began
    Pose* poses;
    int* sums;        // kSums a body: what its pushes come to, three of speed and three of spin, in the fine part and in 65536ths; `S`, and `into`
    uint* stirred;    // of each, whether something woke it
    uint* near;       // of each, how fast the fastest goes that may meet it in this period
    uint* among;      // of each, how many touches it is in
    float* strayed;   // of each, how far it went in the try before this one, where that was further than it was looked for
    uint* pairs;      // two a pair
    uint* table;      // where each touch of the last period lies: a hash of its names gives its number + 1
    Motion* placed;   // as everything was put, for what stays there
    uint* holds;      // of each joint, whether it broke; and then of each tie, how hard it pulled when both last moved, as Touch.was; and then of each, three, by what it has eased
    uint* held;       // that as the period began
    // What never changes.
    Body* body;
    Shape* shapes;
    Part* parts;
    float* grids;
    Joint* joints;
    Tie* ties;
    uint* names;      // where the joints of two bodies are: a hash of these gives one more than the first one's number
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
    uint jointN, tieN, namesN, holdN;  // of joints and ties, of names, and of all that these keep
    float straight;   // metres: a cloth in the same run looks for what it may meet as if everything went straight on, and no place of a body goes further beside that in a period; 0: there is no cloth
};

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
static const float kRest = .4;          // seconds
static const float kUnit = 1.52587890625e-5;  // metres a second squared: the smallest push that is told from none
static const float kRate = 512;         // and the smallest swing, squared

uint howOf(StiffScene* g, uint i) { const uint k = g.roles[i]; return k == 0 ? 0 : g.led[k - 1].how; }
/// Whether pushes move it.
bool freeOf(StiffScene* g, uint i) { const uint how = howOf(g, i); return g.body[i].im > 0 && (how == 0 || how == 3); }
