// engine.lens2d.plane: a plane's picture as the lens blurs it, by a disc that is another at every place
// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The picture", 2).
//
// With r(p) the disc's radius at place p of the picture, a linear function, a pixel q sees all p with |p - q| <= r(p), and of
// each r(q) / (pi r(p)^3): an ellipse, whose weights add up to one. It is gone through by rows, along the axis along which r
// changes less: where a row meets the ellipse is a closed form, and so are its whole weight and the slope of that along it.
// The rows' sums come from running sums, which a group of 16 x 16 pixels shares, over cells of its own: of a pixel, or so large
// that the widest disc in it reaches PLANE_REACH of them, made from the finest halving that isn't coarser than half of one.
// So a wide disc is always as many cells across, and those change evenly from tile to tile.
//
// Of a steep plane one tile holds what is sharp and what is very soft. Where a pixel's own disc is but a few of the group's
// cells, it reads for itself, from cells as large as its own disc asks for.
#include "../../cpp/render/world2d/include/palladion/render/world2d/world_layout.h"
#include "../tier1/half16.slang"
#include "plane_levels.slang"

struct LensPlane {
    uint* from;
    uint* to;
    int2 corner;    // of `to`, tiles from the first of `from`
    uint2 tiles;    // of `from`
    uint2 shown;    // of `to`
    uint levels;
    uint coloured;
    float4 disc;    // PLANE_DISC, from the first pixel of `to` on, and PLANE_WIDEST
    uint columns;   // groups in a row of the dispatch
    uint begin;     // the first tile
    uint count;     // and how many
};
[[vk::push_constant]] ConstantBuffer<LensPlane> g;

float4 halves4(uint2 v) { return float4(unpackHalf2(v.x), unpackHalf2(v.y)); }
uint2 packed(float4 v) { return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }

// Up to two cells it's another sum, or an edge that lies between two cells would stay hard: the mean over the disc of the smooth
// curve through the cells (Catmull and Rom's), which spreads nothing itself. The weights of the cells i across and j down, for
// each eighth of a radius from 0: of (0, 0), (1, 0), (1, 1), (2, 0), (2, 1), (2, 2), (3, 0) to (3, 3).
static const float kSmall = 1.5f, kSmallMost = 2.0f;
static const float kSmallDisc[17 * 10] = {
    1.00000f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.98152f, 0.00549f, 0.00002f, -0.00089f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.93068f, 0.02028f, 0.00030f, -0.00316f, -0.00005f, 0.00001f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.85496f, 0.04149f, 0.00135f, -0.00620f, -0.00021f, 0.00003f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.76221f, 0.06605f, 0.00379f, -0.00937f, -0.00055f, 0.00008f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.66022f, 0.09100f, 0.00816f, -0.01210f, -0.00114f, 0.00016f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.55627f, 0.11368f, 0.01476f, -0.01388f, -0.00194f, 0.00025f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.45690f, 0.13195f, 0.02359f, -0.01436f, -0.00287f, 0.00034f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.36765f, 0.14429f, 0.03426f, -0.01330f, -0.00378f, 0.00040f, 0.0f, 0.0f, 0.0f, 0.0f,
    0.29263f, 0.14992f, 0.04595f, -0.01052f, -0.00443f, 0.00039f, -0.00003f, 0.0f, 0.0f, 0.0f,
    0.23259f, 0.14914f, 0.05755f, -0.00577f, -0.00451f, 0.00026f, -0.00027f, -0.00002f, 0.0f, 0.0f,
    0.18601f, 0.14312f, 0.06788f, 0.00082f, -0.00364f, -0.00003f, -0.00080f, -0.00011f, 0.00001f, 0.0f,
    0.15070f, 0.13337f, 0.07595f, 0.00871f, -0.00155f, -0.00048f, -0.00156f, -0.00032f, 0.00004f, 0.0f,
    0.12438f, 0.12142f, 0.08111f, 0.01719f, 0.00189f, -0.00101f, -0.00238f, -0.00067f, 0.00006f, 0.0f,
    0.10492f, 0.10859f, 0.08311f, 0.02552f, 0.00662f, -0.00151f, -0.00308f, -0.00113f, 0.00008f, 0.0f,
    0.09043f, 0.09592f, 0.08210f, 0.03307f, 0.01234f, -0.00175f, -0.00349f, -0.00164f, 0.00007f, 0.0f,
    0.07934f, 0.08420f, 0.07853f, 0.03935f, 0.01861f, -0.00151f, -0.00345f, -0.00209f, 0.0f, 0.00001f
};

static const uint kSide = 16u, kMost = kSide + 2u * PLANE_REACH, kBlock = 8u, kPitch = kMost + 1u;
groupshared float4 sBefore[kMost * kPitch];  // by row: of all cells before each
groupshared float4 sBlock[kMost * ((kMost + kBlock - 1u) / kBlock)];
groupshared uint sDiffers, sFine, sShows, sOpen;
groupshared uint2 sFirst;

// Of row `row` the mean of the cells from a to b, times how far apart those are; from the window's first.
float4 rowSum(uint row, float a, float b, float most) {
    const float2 at = clamp(float2(a, b), 0.0f, most);
    const uint2 i = min(uint2(at), uint(most) - 1u);
    const float2 f = at - float2(i);
    const uint first = row * kPitch;
    return lerp(sBefore[first + i.y], sBefore[first + i.y + 1u], f.y) - lerp(sBefore[first + i.x], sBefore[first + i.x + 1u], f.x);
}
// The half circle's area up to y, over the square of its radius.
float halfCircle(float y) {
    const float u = clamp(y, -1.0f, 1.0f);
    return 0.5f * (u * sqrt(max(1.0f - u * u, 0.0f)) + asin(u));
}
// The blur at `at` of the window, by a disc of `r` cells that grows by `slope` a cell, the first along a row.
float4 blurred(float2 at, float r, float2 slope, uint2 window) {
    const float along = 1.0f - slope.x * slope.x, open = along - slope.y * slope.y;
    const float mid = r * slope.y / open, half_ = r * sqrt(along) / open;  // of the ellipse, over the rows
    const float wide = sqrt(open) / along * half_ * half_;
    const float low_ = max(at.y + mid - half_, 0.0f), high_ = min(at.y + mid + half_, float(window.y));
    float4 sum = float4(0.0f);
    float weight = 0.0f, before = halfCircle((low_ - at.y - mid) / half_);
    for (uint row = uint(low_); row < uint(ceil(high_)); ++row) {
        const float low = max(float(row), low_) - at.y, high = min(float(row) + 1.0f, high_) - at.y, tall = high - low;
        const float after = halfCircle((high - mid) / half_), part = (after - before) * wide;
        before = after;
        if (tall <= 1e-4f) continue;
        const float h = part / tall, own = (r + slope.y * (0.5f * (low + high))) / along, m = own * slope.x;  // half its width, and its middle
        const float ends = max(own * own - slope.x * slope.x * h * h, 1e-6f), w = tall * r / (ends * ends);
        const float x = at.x + m, slant = 3.0f * slope.x * h / own;  // what the weight loses from the middle to the end
        weight += w * own * 2.0f * h;
        if (abs(slant) < 0.02f) sum += (w * own) * rowSum(row, x - h, x + h, float(window.x));
        else {
            const float third = h * (1.0f / 3.0f), by = slant * (2.0f / 3.0f);
            sum += (w * own) * ((1.0f + by) * rowSum(row, x - h, x - third, float(window.x)) + rowSum(row, x - third, x + third, float(window.x)) +
                                (1.0f - by) * rowSum(row, x + third, x + h, float(window.x)));
        }
    }
    return max(sum * (1.0f / weight), float4(0.0f));
}

float4 slightlyBlurred(uint2 at, float r) {
    const float k = min(8.0f * r, 15.999f), f = frac(k);
    const uint low = 10u * uint(k);
    float4 sum = float4(0.0f), least = float4(1e30f), most = float4(0.0f);
    for (int y = -3; y <= 3; ++y) {
        const uint first = uint(int(at.y) + y) * kPitch + at.x - 3u;
        float4 before = sBefore[first];
        for (int x = -3; x <= 3; ++x) {
            const float4 next = sBefore[first + uint(x + 4)];
            const uint i = uint(max(abs(x), abs(y))), j = uint(min(abs(x), abs(y))), w = low + i * (i + 1u) / 2u + j;
            const float4 cell = max(next - before, float4(0.0f));
            sum += lerp(kSmallDisc[w], kSmallDisc[w + 10u], f) * cell;
            if (i <= 1u) least = min(least, cell), most = max(most, cell);
            before = next;
        }
    }
    return clamp(sum, least, most);  // beside an edge the curve goes past what is there
}

float4 cellAt(uint2* cells, uint2 size, int2 at) {
    return all(at >= 0) && all(uint2(at) < size) ? halves4(cells[uint(at.y) * size.x + uint(at.x)]) : float4(0.0f);
}
// The blur of a pixel by its own reads: at `pixel` of the picture, by a disc of r px that grows by `slope` a pixel. `first`: the
// picture's cells, of all levels.
float4 byItself(uint2* first, int2 pixel, float r, float2 slope) {
    const float small = saturate((kSmallMost - r) / (kSmallMost - kSmall));
    float4 v = float4(0.0f);
    if (small > 0.0f) {
        const float k = min(8.0f * r, 15.999f), f = frac(k);
        const uint low = 10u * uint(k);
        const uint2 size = levelSize(g.tiles, 0u);
        float4 sum = float4(0.0f), least = float4(1e30f), most = float4(0.0f);
        for (int y = -3; y <= 3; ++y)
            for (int x = -3; x <= 3; ++x) {
                const uint i = uint(max(abs(x), abs(y))), j = uint(min(abs(x), abs(y))), w = low + i * (i + 1u) / 2u + j;
                const float4 cell = cellAt(first, size, pixel + int2(x, y));
                sum += lerp(kSmallDisc[w], kSmallDisc[w + 10u], f) * cell;
                if (i <= 1u) least = min(least, cell), most = max(most, cell);
            }
        v = small * clamp(sum, least, most);
    }
    if (small < 1.0f) {
        const uint level = min(uint(log2(max(0.5f * r, 1.0f)) + 1e-4f), g.levels);  // from two to four of its cells
        const float cell = float(1u << level), open = 1.0f - dot(slope, slope);
        const uint2 size = levelSize(g.tiles, level);
        uint2* cells = first + levelFirst(g.tiles, level);
        // As `blurred` has it: what a cell spreads, and the soft edge below as much again, is of the disc.
        const float own = sqrt(max((max(r, kSmall) * max(r, kSmall) + 1.0f / 3.0f) / (cell * cell) - 2.0f / 3.0f, 0.5f));
        const float2 at = (float2(pixel) + 0.5f) / cell - 0.5f, mid = at + (own / open) * slope;
        // The ellipse is longer by 1 / sqrt(open) along the slope than across.
        const float2 half_ = (own / open) * sqrt(open + slope * slope) + 1.0f;
        const int2 a = int2(ceil(mid - half_)), b = int2(floor(mid + half_));
        float4 sum = float4(0.0f);
        float weight = 0.0f;
        for (int y = a.y; y <= b.y; ++y)
            for (int x = a.x; x <= b.x; ++x) {
                const float2 d = float2(float(x), float(y)) - at;
                const float there = own + dot(slope, d), in = saturate(there + 0.5f - length(d));
                if (in <= 0.0f || there <= 0.0f) continue;
                const float w = in / (there * there * there);
                weight += w, sum += w * cellAt(cells, size, int2(x, y));
            }
        v += (1.0f - small) * sum * (1.0f / max(weight, 1e-20f));
    }
    return v;
}

[shader("compute")]
[numthreads(256, 1, 1)]
void lensPlane(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint slot = group.y * g.columns + group.x, tile = g.begin + slot;
    if (slot >= g.count) return;
    const uint2 own = uint2(tile % g.shown.x, tile / g.shown.x), in = uint2(lane & 15u, lane >> 4);
    const float2 middle = float2(16u * own) + 7.5f;
    const float grows = length(g.disc.xy), past = 7.5f * (abs(g.disc.x) + abs(g.disc.y));
    const float reach = min((abs(dot(g.disc.xyz, float3(middle, 1.0f))) + past) / (1.0f - grows), g.disc.w);  // px that a disc here reaches
    const float cell = max(reach * (1.0f / (float(PLANE_REACH) - 0.5f)), 1.0f);  // px
    const uint level = min(uint(log2(cell) + 1e-4f), g.levels);
    const float side = cell / float(1u << level);  // of the halving's cells, from 1 up to 2
    const uint2 size = levelSize(g.tiles, level), window = uint2(min(uint(ceil(float(kSide) / cell)) + 2u * PLANE_REACH, kMost));
    const int2 start = 16 * (int2(own) + g.corner);  // the tile's first pixel, in the picture
    const float2 corner = float2(start) / float(1u << level) - float(PLANE_REACH) * side;  // the window's, in the halving's cells
    const bool turned = abs(g.disc.x) > abs(g.disc.y);
    const uint total = levelFirst(g.tiles, g.levels + 1u);
    const uint blocks = (window.x + kBlock - 1u) / kBlock, row = lane / blocks, block = lane % blocks;
    const uint2 pixel = 16u * own + in;

    [loop] for (uint set = 0u; set <= g.coloured; ++set) {
        uint2* cells = planeCells(g.from, g.tiles) + set * total + levelFirst(g.tiles, level);
        if (lane == 0u) {
            const int2 c = int2(floor(corner + 0.5f * side));
            sFirst = all(c >= 0) && all(uint2(c) < size) ? cells[uint(c.y) * size.x + uint(c.x)] : uint2(0u);
            sDiffers = 0u;
            if (set == 0u) sFine = 0u, sShows = 0u, sOpen = 0u;
        }
        GroupMemoryBarrierWithGroupSync();
        float4 upTo[kBlock];
        const uint many = row < window.y ? min(kBlock, window.x - block * kBlock) : 0u;
        if (many > 0u) {
            float4 sum = float4(0.0f);
            bool differs = false;
            for (uint i = 0u; i < many; ++i) {
                const uint2 in_ = uint2(block * kBlock + i, row), at = turned ? in_.yx : in_;
                const float2 low = corner + float2(at) * side, high = low + side;
                const int2 from = int2(floor(low + 1e-3f)), to = int2(ceil(high - 1e-3f));
                float4 v = float4(0.0f);
                for (int y = from.y; y < to.y; ++y)
                    for (int x = from.x; x < to.x; ++x) {
                        const uint2 one = x >= 0 && y >= 0 && uint(x) < size.x && uint(y) < size.y ? cells[uint(y) * size.x + uint(x)] : uint2(0u);
                        differs = differs || any(one != sFirst);
                        const float2 part = min(high, float2(float(x), float(y)) + 1.0f) - max(low, float2(float(x), float(y)));
                        v += (side == 1.0f ? 1.0f : part.x * part.y) * halves4(one);
                    }
                if (side != 1.0f) v *= 1.0f / (side * side);
                sum += v, upTo[i] = sum;
            }
            sBlock[row * blocks + block] = sum;
            if (differs) InterlockedOr(sDiffers, 1u);
        }
        GroupMemoryBarrierWithGroupSync();
        float4 v = halves4(sFirst);
        if (sDiffers != 0u) {
            if (many > 0u) {
                float4 before = float4(0.0f);
                for (uint b = 0u; b < block; ++b) before += sBlock[row * blocks + b];
                const uint at = row * kPitch + block * kBlock;
                if (block == 0u) sBefore[at] = before;
                for (uint i = 0u; i < many; ++i) sBefore[at + i + 1u] = before + upTo[i];
            }
            GroupMemoryBarrierWithGroupSync();
            float r = dot(g.disc.xyz, float3(float2(pixel), 1.0f));
            float2 slope = r < 0.0f ? -g.disc.xy : g.disc.xy;
            r = abs(r);
            if (r > g.disc.w) r = g.disc.w, slope = float2(0.0f);
            const float2 at = (float2(in) + 0.5f) / cell + float(PLANE_REACH), place = turned ? at.yx : at;
            const float small = cell == 1.0f ? saturate((kSmallMost - r) / (kSmallMost - kSmall)) : 0.0f;
            const float alone = cell > 1.0f ? saturate(3.0f - r / (0.75f * cell)) : 0.0f;  // up to one and a half of the group's cells, and none from two and a quarter on
            v = float4(0.0f);
            if (small > 0.0f) v = small * slightlyBlurred(uint2(place), r);
            // The cells spread by themselves, and stand for the pixel's square.
            if (small < 1.0f && alone < 1.0f) v += (1.0f - small) * blurred(place, sqrt(max((max(r, kSmall) * max(r, kSmall) + 1.0f / 3.0f) / (cell * cell) - 2.0f / 3.0f, 0.5f)), turned ? slope.yx : slope, window);
            if (alone > 0.0f) v = lerp(v, byItself(planeCells(g.from, g.tiles) + set * total, start + int2(in), r, slope), alone);
            // The weights add up to one but for their rounding.
            if (set == 0u) v.w = v.w > 1.0f - 1.0f / 2048.0f ? 1.0f : v.w;
            else v = select(v > 1.0f - 1.0f / 2048.0f, float4(1.0f), v);
        }
        const uint2 written = packed(v);
        planeCells(g.to, g.shown)[set * 256u * g.shown.x * g.shown.y + pixel.y * 16u * g.shown.x + pixel.x] = written;
        if (any(v != 0.0f)) InterlockedOr(sShows, 1u);
        if (sDiffers != 0u) InterlockedOr(sFine, 1u);
        if (set == g.coloured && any((set == 0u ? v.www : v.xyz) < 1.0f)) InterlockedOr(sOpen, 1u);
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane == 0u) g.to[tile] = sShows == 0u ? 0u : SEEN_SHOWS | (sFine != 0u ? SEEN_FINE : 0u) | (sOpen == 0u ? SEEN_HIDES : 0u);
}
