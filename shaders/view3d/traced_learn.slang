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
    if (index == 0u) {
        uint2 told = 0u;
        if (g.before != nullptr) told = uint2(g.before[at].back, g.before[at].paths) / 2u;
        g.now[at].back = told.x, g.now[at].paths = told.y;
    }
    for (uint k = index; k < kWays; k += 64u) {
        uint3 told = 0u;
        if (g.before != nullptr) told = uint3(g.before[at].light[k], g.before[at].square[k], g.before[at].count[k]);
        if (g.part < 8u) told /= 2u;
        while (told.z > kEnough) told /= 2u;
        g.now[at].light[k] = told.x, g.now[at].square[k] = told.y, g.now[at].count[k] = told.z;
    }
}

groupshared float gLight[kWays];
groupshared float gSquare[kWays];
groupshared uint gCount[kWays];
[shader("compute")]
[numthreads(64, 1, 1)]
void csLearn(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    const uint at = group.y * kRows + group.x;
    for (uint k = index; k < kWays; k += 64u) gCount[k] = g.now[at].count[k], gLight[k] = float(g.now[at].light[k]) / kHeardUnit, gSquare[k] = float(g.now[at].square[k]) / kSquareUnit;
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
        o.light = (float(g.now[at].back) / kBackUnit + mean * kSure) / (float(g.now[at].paths) + kSure), o.heard = heard;
    }
    g.cells[at] = o;
}

