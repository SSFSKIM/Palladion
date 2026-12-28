// The form of a gas (smoke, steam, dust): what stands in its two samples round the frame's moment (cpp/ir/include/palladion/ir/
// field_block.h), worked out for that moment, so that a gas is walked through, lit and throws shadows as a cloud of soft mist does
// (cloud.slang). Each sample is carried along its own flow to the moment and the two are mixed, as a SampledField's are
// (package/palladion/shader.slang). A frame's shutter is open for a while: what stands in a cell is the mean of what goes through it by then.
//
// It lies in the picture of the clouds' forms, in bricks of 8 x 8 x 8 cells where there may be some, and coarser ones where it is
// smooth (cpp/render/view3d/include/palladion/render/view3d/gas.h, GasForm). A brick is 9 slices beside each other, of 10 x 10
// texels each: its cells with one more round them, and each texel has its own slice's number and the next one's. Before them stands what
// finds them, in two steps: slices of a texel a group of 4 x 4 x 4 blocks, which says where the texels of its blocks stand, or below 0 how many groups it is to
// one that has some; and those, which brick each block is in, or below 0 how many blocks it is to one (CloudShapes.inBrick).
#include "gas_bricks.slang"
static const uint kSide = GAS_SIDE + 2u, kSlice = kSide * kSide, kMade = kSlice * kSide;  // the cells that are worked out for a brick
static const uint kNodes = 4u;  // a side: where the flow is asked for, in the middle of its pieces of 4 cells
static const uint kMostInstants = 32u;  // of a shutter
static const uint kTurns = 6u;          // instants from which on the samples take turns
static const float kApart = 1.5;         // cells from one to the next: what it holds is two wide at the least, so no gaps are seen
static const uint kThreads = 256u;  // each with four of the cells: a Mac gives a kernel of so many registers no group of 512
static const uint kNoBrick = 0xffffffffu, kEmptyBrick = 0xfffffffeu, kBrick = 8u, kCells = kBrick * kBrick * kBrick;  // of the samples (field_block.h)

struct Gas {
    uint* was; uint* is;     // the samples before the moment and after it; the same at one of them
    float3 low; float cell;  // metres: where blocks are counted from, and a cell's side
    uint3 groups; uint perRow;  // of blocks
    uint2 at;                // where those begin in the picture
    float opens, closes;     // the shutter: seconds since the one sample
    float2 per;              // what a number of either is of the most
    float step;              // seconds from the one sample to the other
    uint finer;              // looks a side in a cell: 2 where it holds more than one of the samples'
    uint bricks, row;        // how many, and in which row of the picture's they begin
    uint blocks, blocksRow;  // how many groups have some, and where theirs begin
};
struct Push {
    Gas* gas;
    uint4* brick;  // the first block of each: x | y << 16, z | level << 16; and halves, how what comes by there goes where neither sample says so
    uint* tops;    // a group's: which of those that have some; or 0x80000000 and how many groups it is to one
    uint* words;   // of each of these its 64 blocks': which brick, times 8, and its level; or 0x80000000 and how many blocks it is to one
    DescriptorHandle<WTexture2D<float2>> form;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

// ---- A sample (field_block.h): its head in words ----
static const uint kLevels = 7u, kChannels = 8u, kCell = 9u, kFastest = 10u, kTableAt = 20u, kRangesAt = 22u, kCellsAt = 24u, kFlowAt = 26u, kLevel = 30u;
uint* streamOf(uint* b, uint at) { return b + b[at] / 4u; }  // a sample has fewer than 2^32 bytes (gas.cpp)
float cellOf(uint* b, uint level) { return asfloat(b[kCell]) * float(1u << level); }
uint brickAt(uint* b, uint level, int3 brick) {
    uint* l = b + kLevel + 8u * level;
    const int3 p = brick - int3(int(l[0]), int(l[1]), int(l[2])), n = int3(int(l[3]), int(l[4]), int(l[5]));
    if (any(p < 0) || any(p >= n)) return kNoBrick;
    return streamOf(b, kTableAt)[l[6] + uint(p.x + n.x * (p.y + n.y * p.z))];
}
float numberIn(uint* b, uint brick, uint3 in) {
    if (brick == kEmptyBrick) return 0.0;
    const uint of = brick * b[kChannels], at = of * kCells + in.x + kBrick * (in.y + kBrick * in.z);
    uint* range = streamOf(b, kRangesAt) + 2u * of;
    return asfloat(range[0]) + float(streamOf(b, kCellsAt)[at / 4u] >> (8u * (at & 3u)) & 255u) * asfloat(range[1]);
}
int3 floorOf(int3 cell) { return cell >> 3; }
// Of the cell round a place, by the finest level that has it from this one on.
float nearest(uint* b, uint level, float3 place) {
    [loop] for (; level < b[kLevels]; ++level) {
        const int3 c = int3(floor(place / cellOf(b, level)));
        const uint brick = brickAt(b, level, floorOf(c));
        if (brick != kNoBrick) return numberIn(b, brick, uint3(c & 7));
    }
    return 0.0;
}
// Mixed of the eight cells round it in this level; what a level hasn't there the next one has, by its cell's middle.
float mixedLast(uint* b, uint level, float3 place) {
    const float cell = cellOf(b, level);
    const float3 q = place / cell - 0.5, f = frac(q);
    const int3 first = int3(floor(q));
    float sum = 0.0;
    [loop] for (uint k = 0u; k < 8u; ++k) {
        const uint3 far = uint3(k & 1u, k >> 1u & 1u, k >> 2u);
        const float3 w = select(far != 0u, f, 1.0 - f);
        if (w.x * w.y * w.z > 0.0) sum += w.x * w.y * w.z * nearest(b, level, (float3(first + int3(far)) + 0.5) * cell);
    }
    return sum;
}
float coarser(uint* b, uint level, float3 place) {
    [loop] for (; level < b[kLevels]; ++level)
        if (brickAt(b, level, floorOf(int3(floor(place / cellOf(b, level))))) != kNoBrick) return mixedLast(b, level, place);
    return 0.0;
}
// The same, and what the next level has there is mixed too: a slope goes on over the edge of a finer brick.
float mixed(uint* b, uint level, float3 place) {
    const float cell = cellOf(b, level);
    const float3 q = place / cell - 0.5, f = frac(q);
    const int3 first = int3(floor(q));
    const uint one = brickAt(b, level, floorOf(first));
    const bool inside = all((first & 7) < 7);
    if (inside && one == kEmptyBrick) return 0.0;
    float sum = 0.0;
    [loop] for (uint k = 0u; k < 8u; ++k) {
        const uint3 far = uint3(k & 1u, k >> 1u & 1u, k >> 2u);
        const float3 w = select(far != 0u, f, 1.0 - f);
        const int3 c = first + int3(far);
        const uint brick = inside ? one : brickAt(b, level, floorOf(c));
        const float by = w.x * w.y * w.z;
        if (by > 0.0) sum += by * (brick != kNoBrick ? numberIn(b, brick, uint3(c & 7)) : coarser(b, level + 1u, (float3(c) + 0.5) * cell));
    }
    return sum;
}
// field_block.h, field_at.
float numberAt(uint* b, float3 place) {
    [loop] for (uint level = 0u; level < b[kLevels]; ++level)
        if (brickAt(b, level, floorOf(int3(floor(place / cellOf(b, level))))) != kNoBrick) return mixed(b, level, place);
    return 0.0;
}
// The speed there, metres a second: of pieces of 4 x 4 x 4 cells, mixed of the eight round it.
float3 speedIn(uint* b, uint brick, uint3 piece) {
    const uint at = 3u * (8u * brick + piece.x + 2u * (piece.y + 2u * piece.z));
    uint* flow = streamOf(b, kFlowAt);
    int3 v;
    for (uint k = 0u; k < 3u; ++k) v[k] = int(flow[(at + k) / 2u] << (((at + k) & 1u) != 0u ? 0u : 16u)) >> 16;
    return float3(v) * (asfloat(b[kFastest]) / 32767.0);
}
// In w 1, or 0 where the sample has no brick there and so says nothing of it.
float4 speedJust(uint* b, float3 place) {
    const bool stands = b[kFlowAt] == 0u;  // all of it
    [loop] for (uint level = 0u; level < b[kLevels]; ++level) {
        const float piece = 4.0 * cellOf(b, level);
        if (brickAt(b, level, int3(floor(place / (2.0 * piece)))) >= kEmptyBrick) continue;
        if (stands) return float4(0.0, 0.0, 0.0, 1.0);
        const float3 q = place / piece - 0.5, f = frac(q);
        const int3 first = int3(floor(q));
        float3 sum = float3(0);
        float all = 0.0;
        [loop] for (uint k = 0u; k < 8u; ++k) {
            const uint3 far = uint3(k & 1u, k >> 1u & 1u, k >> 2u);
            const float3 w = select(far != 0u, f, 1.0 - f);
            const int3 p = first + int3(far);
            const uint brick = brickAt(b, level, p >> 1);
            if (brick >= kEmptyBrick) continue;
            const float by = w.x * w.y * w.z;
            sum += by * speedIn(b, brick, uint3(p & 1)), all += by;
        }
        if (all > 0.0) return float4(sum / all, 1.0);
    }
    return float4(0);
}
// Or as in the brick that is asked for, if that is by its edge: what is left there goes along with the rest and doesn't stay behind.
float4 speedAt(uint* b, float3 place, float3 inside) {
    const float4 there = speedJust(b, place);
    return there.w > 0.0 || all(place == inside) ? there : speedJust(b, inside);
}

groupshared float3 gsWas[kNodes * kNodes * kNodes], gsIs[kNodes * kNodes * kNodes];
groupshared float gsMade[kMade];
groupshared uint gsFast;  // the fastest of those nodes, in cells of the brick a second, times 64
// Between the flow's nodes: `at` in cells of the brick.
float3 between(uint which, float3 at) {
    const float3 q = (at + 2.0) / 4.0, o = clamp(floor(q), 0.0, float(kNodes) - 2.0), f = q - o;
    float3 sum = float3(0);
    for (uint k = 0u; k < 8u; ++k) {
        const uint3 far = uint3(k & 1u, k >> 1u & 1u, k >> 2u), n = uint3(o) + far;
        const float3 w = select(far != 0u, f, 1.0 - f);
        const uint i = n.x + kNodes * (n.y + kNodes * n.z);
        sum += w.x * w.y * w.z * (which == 0u ? gsWas[i] : gsIs[i]);
    }
    return sum;
}
[shader("compute")]
[numthreads(kThreads, 1, 1)]
void csGas(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const Gas h = *g.gas;
    const uint asked = group.x + 1024u * group.y, which = min(asked, h.bricks - 1u);
    const bool there = asked < h.bricks;  // else the last row of groups is longer than what there is, and this one does nothing
    const uint4 stands = g.brick[which];
    const uint level = stands.y >> 16u;
    const float cell = h.cell * float(1u << level);
    const float3 low = h.low + float3(uint3(stands.x & 0xffffu, stands.x >> 16u, stands.y & 0xffffu)) * (float(GAS_SIDE) * h.cell);
    const float2 share = saturate(float2(h.opens, h.closes) / h.step);  // of the way between the samples
    const bool ofWas = share.x < 1.0, ofIs = share.y > 0.0, moves = h.opens != 0.0 || h.closes != 0.0;
    if (i == 0u) gsFast = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (there && i < kNodes * kNodes * kNodes) {
        const float3 node = 4.0 * float3(uint3(i % kNodes, i / kNodes % kNodes, i / (kNodes * kNodes))) - 2.0;
        const float3 place = low + node * cell, inside = low + clamp(node, 2.0, float(GAS_SIDE) - 2.0) * cell;
        const float4 was = moves && ofWas ? speedAt(h.was, place, inside) : float4(0), is = moves && ofIs ? speedAt(h.is, place, inside) : float4(0);
        // Where the one hasn't come yet, or has gone, what is there goes as the other says.
        const float3 by = float3(unpackHalf2x16ToFloat(stands.z), unpackHalf2x16ToFloat(stands.w).x);
        gsWas[i] = was.w > 0.0 ? was.xyz : is.w > 0.0 ? is.xyz : by, gsIs[i] = is.w > 0.0 ? is.xyz : gsWas[i];
        InterlockedMax(gsFast, uint(min(max(length(gsWas[i]), length(gsIs[i])) / cell, 1e6) * 64.0));
    }
    GroupMemoryBarrierWithGroupSync();
    // So many instants of the shutter that nothing leaves gaps as it goes from one to the next.
    const float open = h.closes - h.opens;
    const uint often = uint(clamp(ceil(float(gsFast) / 64.0 * open / kApart), 1.0, float(kMostInstants)));
    const uint finer = level == 0u ? h.finer : 1u;
    // Where it goes far the two samples, which hold the same stuff, take turns, each with the weight that it has in all of the instants.
    const bool turns = often >= kTurns;
    float2 all = float2(0), taken = float2(0);
    for (uint m = 0u; m < often; ++m) {
        const float mix = saturate((h.opens + open * (float(m) + 0.5) / float(often)) / h.step);
        const float2 has = float2(1.0 - mix, mix);
        all += has, taken += turns ? ((m & 1u) == 0u ? float2(has.x, 0.0) : float2(0.0, has.y)) : has;
    }
    const float2 by = h.per / float(often) * select(taken > 0.0, all / max(taken, 1e-9), float2(0));
    for (uint k = i; there && k < kMade; k += kThreads) {
        const float3 corner = float3(uint3(k % kSide, k / kSide % kSide, k / kSlice)) - 1.0;
        float2 sum = float2(0);
        for (uint n = 0u; n < finer * finer * finer; ++n) {
            const float3 at = corner + (float3(uint3(n % finer, n / finer % finer, n / (finer * finer))) + 0.5) / float(finer), place = low + at * cell;
            const float3 wasWay = between(0u, at), isWay = between(1u, at);
            [loop] for (uint m = 0u; m < often; ++m) {
                const float t = h.opens + open * (float(m) + 0.5) / float(often), mix = saturate(t / h.step);
                if (mix < 1.0 && (!turns || (m & 1u) == 0u)) sum.x += (1.0 - mix) * numberAt(h.was, place - t * wasWay);
                if (mix > 0.0 && (!turns || (m & 1u) != 0u)) sum.y += mix * numberAt(h.is, place + (h.step - t) * isWay);
            }
        }
        gsMade[k] = dot(sum, by) / float(finer * finer * finer);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 to = gasBrick(which, h.row);
    for (uint e = i; there && e < kSlice * (kSide - 1u); e += kThreads) {
        const uint2 t = uint2(e % kSide, e / kSide % kSide);
        const uint slice = e / kSlice;
        g.form.Store(to + uint2(slice * kSide + t.x, t.y), float2(gsMade[e], gsMade[e + kSlice]));
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csGasGroups(uint2 t : SV_DispatchThreadID) {
    const Gas h = *g.gas;
    const uint2 slice = t / h.groups.xy, in = t % h.groups.xy;
    const uint z = slice.x + h.perRow * slice.y;
    if (slice.x >= h.perRow || z >= h.groups.z) return;
    const uint word = g.tops[in.x + h.groups.x * (in.y + h.groups.y * z)];
    g.form.Store(h.at + t, (word & 0x80000000u) != 0u ? float2(-float(word & 15u), 0.0) : float2(float(word % GAS_GROUPS), float(h.blocksRow + word / GAS_GROUPS)));
}
[shader("compute")]
[numthreads(4, 4, 4)]
void csGasBlocks(uint3 group : SV_GroupID, uint3 in : SV_GroupThreadID) {
    const Gas h = *g.gas;
    const uint which = group.x + GAS_GROUPS * group.y;
    if (which >= h.blocks) return;
    const uint word = g.words[64u * which + in.x + 4u * (in.y + 4u * in.z)];
    g.form.Store(gasBlock(uint2(group.x, h.blocksRow + group.y), in), (word & 0x80000000u) != 0u ? float2(-float(word & 15u), 0.0) : gasWord(word >> 3u, word & 7u, h.row));
}
