//! targets spirv
// What the paths of a node of engine.light_sum were told, made into the ways that those of the next one take (traced_learned.slang).
//   csRecall  what the nodes before were told, as this one's beginning: half of it, as what they were told lacks the light that met
//             more things than there were nodes
//   csLearn   how the ways of each cell are to lie
#include "common/palladion/even_numbers.slang"
#include "light/lamps.slang"
#include "view3d/traced_learned.slang"
#include "view3d/traced_lit.slang"

struct Learn {
    Heard* before;         // null: there is no node before
    Heard* now;
    Cell* cells;
    Beams* beamsBefore;
    Beams* beamsNow;
    float* falls;          // how the rays from lamps are to lie: sums up to and with each beam, the last one 1; or all 0
    uint part;             // which node of the picture it is
    float power;
};
[[vk::push_constant]] ConstantBuffer<Learn> g;
static const uint kRows = 512u;
static const uint kEnough = 4096u;   // of what a part of the square is told, that much is kept

[shader("compute")]
[numthreads(64, 1, 1)]
void csRecall(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    const uint at = group.y * kRows + group.x;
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
        gLight[k] = g.power == 0.0 ? sqrt(max((gSquare[k] + mean * mean) / float(gCount[k] + 1u), one * one)) : pow(one, g.power);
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
        o.light = mean, o.heard = heard;
    }
    g.cells[at] = o;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csRecallBeams(uint3 id : SV_DispatchThreadID) {
    uint light = 0u, name = 0u;
    if (g.beamsBefore != nullptr) light = g.beamsBefore->light[id.x] / 2u, name = g.beamsBefore->name[id.x];
    g.beamsNow->light[id.x] = light, g.beamsNow->name[id.x] = light != 0u ? name : 0u;
}
static const uint kSumming = 256u;
groupshared float gSums[kSumming];
[shader("compute")]
[numthreads(kSumming, 1, 1)]
void csLearnBeams(uint index : SV_GroupIndex) {
    const uint each = kBeams / kSumming;
    float mine = 0.0;
    for (uint k = 0u; k < each; ++k) mine += sqrt(float(g.beamsNow->light[index * each + k]));
    gSums[index] = mine;
    GroupMemoryBarrierWithGroupSync();
    if (index == 0u)
        for (uint k = 1u; k < kSumming; ++k) gSums[k] += gSums[k - 1u];
    GroupMemoryBarrierWithGroupSync();
    const float all = gSums[kSumming - 1u];
    float sum = index != 0u ? gSums[index - 1u] : 0.0;
    for (uint k = 0u; k < each; ++k) {
        sum += sqrt(float(g.beamsNow->light[index * each + k]));
        g.falls[index * each + k] = all > 0.0 ? (index * each + k + 1u == kBeams ? 1.0 : min(sum / all, 1.0)) : 0.0;
    }
}
