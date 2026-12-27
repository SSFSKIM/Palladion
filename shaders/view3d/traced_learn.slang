//! targets spirv
// What the paths of a node of engine.light_sum were told, made into the ways that those of the next one take (traced_learned.slang).
//   csRecall  what the nodes before were told, as this one's beginning: half of it, as what they were told lacks the light that met
//             more things than there were nodes
//   csLearn   how the ways of each cell are to lie
import palladion.gpu.push;
#include "common/palladion/even_numbers.slang"
#include "light/lamps.slang"
#include "view3d/traced_learned.slang"

struct Learn {
    [MayBeNull] Heard* before;         // null: there is no node before
    Heard* now;
    Cell* cells;
    uint part;             // which node of the picture it is
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Learn> g;
static const uint kRows = 512u;
static const uint kEnough = 4096u;   // of what a part of the square is told, that much is kept
static const float kSure = 512.0;    // the mean by parts counts as much as so many paths

[shader("compute")]
[numthreads(64, 1, 1)]
void csRecall(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    const uint at = group.y * kRows + group.x;
    Heard* before = g.before;
    if (index == 0u) {
        uint2 back = 0u;
        uint paths = 0u;
        if (before != nullptr) back = halved(uint2(before[at].back, before[at].backOver)), paths = before[at].paths / 2u;
        g.now[at].back = back.x, g.now[at].backOver = back.y, g.now[at].paths = paths;
    }
    for (uint k = index; k < kWays; k += 64u) {
        uint2 light = 0u, square = 0u;
        uint count = 0u;
        if (before != nullptr) light = uint2(before[at].light[k], before[at].over[k] & 0xffffu), square = uint2(before[at].square[k], before[at].over[k] >> 16), count = before[at].count[k];
        for (bool less = g.part < 8u; less || count > kEnough; less = false) light = halved(light), square = halved(square), count /= 2u;
        g.now[at].light[k] = light.x, g.now[at].square[k] = square.x, g.now[at].over[k] = light.y | square.y << 16, g.now[at].count[k] = count;
    }
}

groupshared float gLight[kWays];
groupshared float gSquare[kWays];
groupshared uint gCount[kWays];
[shader("compute")]
[numthreads(64, 1, 1)]
void csLearn(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    const uint at = group.y * kRows + group.x;
    for (uint k = index; k < kWays; k += 64u) {
        const uint over = g.now[at].over[k];
        gCount[k] = g.now[at].count[k], gLight[k] = together(uint2(g.now[at].light[k], over & 0xffffu)) / kHeardUnit, gSquare[k] = together(uint2(g.now[at].square[k], over >> 16)) / kSquareUnit;
    }
    GroupMemoryBarrierWithGroupSync();
    if (index != 0u) return;
    Cell o = {};
    float heard = 0.0, met = 0.0, mean = 0.0;
    for (uint k = 0u; k < kWays; ++k)
        if (gCount[k] != 0u) heard += float(gCount[k]), met += 1.0, mean += gLight[k] / float(gCount[k]);
    mean = met > 0.0 ? mean / met : 0.0;
    float rows[kWaysAcross], all = 0.0;
    for (uint k = 0u; k < kWays; ++k) {
        const float one = (gLight[k] + mean) / float(gCount[k] + 1u);  // one way more than there were, which finds the mean
        gLight[k] = sqrt(max((gSquare[k] + mean * mean) / float(gCount[k] + 1u), one * one));
        if (k % kWaysAcross == 0u) rows[k / kWaysAcross] = 0.0;
        rows[k / kWaysAcross] += gLight[k];
        all += gLight[k];
    }
    if (all > 0.0) {
        float down = 0.0;
        for (uint row = 0u; row < kWaysAcross; ++row) {
            down += rows[row];
            o.rows[row / 2u] |= (row + 1u == kWaysAcross ? 0xffffu : min(uint(down / all * 65535.0 + .5), 0xffffu)) << 16u * (row & 1u);
            float across = 0.0;
            for (uint k = 0u; k < kWaysAcross; ++k) {
                across += gLight[row * kWaysAcross + k];
                o.ways[(row * kWaysAcross + k) / 2u] |= (k + 1u == kWaysAcross ? 0xffffu : min(uint(across / rows[row] * 65535.0 + .5), 0xffffu)) << 16u * (k & 1u);
            }
        }
        // By parts it has little noise, but light gets on by one thing in each node; in a white room with a small window it would take
        // dozens of them. What came back to whole paths has all of it.
        o.light = (together(uint2(g.now[at].back, g.now[at].backOver)) / kBackUnit + mean * kSure) / (float(g.now[at].paths) + kSure), o.heard = heard;
    }
    g.cells[at] = o;
}

