// engine.lens2d.plane: a plane's picture as the lens blurs it, by a disc that is another at every place
// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The picture", 2).
//
// With r(p) the disc's radius at place p of the picture, a linear function, a pixel q sees all p with |p - q| <= r(p), and of
// each r(q) / (pi r(p)^3): an ellipse, whose weights add up to one. It is gone through by rows, along the axis along which r
// changes less: where a row meets the ellipse is a closed form, and so are its whole weight and the slope of that along it.
// The rows' sums come from running sums, which a group of 16 x 16 pixels shares. It takes them from the picture's halving in
// which its disc reaches PLANE_REACH cells at most, and of the coarser ones its own cells are first the blur at their
// middles and then the spline through those.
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

// How large the disc has to be on cells of one, for all to spread as much as one of radius r would by itself: the cells spread
// by themselves, and a disc within a cell doesn't yet. By the second moments of a disc's parts in the cells about its middle.
float onCells(float r) {
    static const float2 at[] = {float2(0.0f, 0.5f), float2(0.36f, 0.55f), float2(0.564f, 0.6f), float2(0.837f, 0.7f), float2(1.019f, 0.8f), float2(1.25f, 1.0f), float2(1.484f, 1.385f)};
    if (r >= 1.484f) return sqrt(r * r - 0.284f);
    uint i = 1u;
    while (r > at[i].x) ++i;
    return lerp(at[i - 1u].y, at[i].y, (r - at[i - 1u].x) / (at[i].x - at[i - 1u].x));
}

static const uint kSide = 16u, kMost = kSide + 2u * PLANE_REACH, kBlock = 8u, kPitch = kMost + 1u;
groupshared float4 sBefore[kMost * kPitch];  // by row: of all cells before each
groupshared float4 sBlock[kMost * ((kMost + kBlock - 1u) / kBlock)];
groupshared float4 sCell[100];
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
// The blur at the middle of cell `at` of the window, by a disc of `r` cells that grows by `slope` a cell, the first along a row.
float4 blurred(uint2 at, float r, float2 slope, uint2 window) {
    const float along = 1.0f - slope.x * slope.x, open = along - slope.y * slope.y;
    const float mid = r * slope.y / open, half_ = r * sqrt(along) / open;  // of the ellipse, over the rows
    const float wide = sqrt(open) / along * half_ * half_;
    const int first = max(int(floor(mid - half_ + 0.5f)), -int(PLANE_REACH)), last = min(int(ceil(mid + half_ - 0.5f)), int(PLANE_REACH));
    float4 sum = float4(0.0f);
    float weight = 0.0f, before = halfCircle((float(first) - 0.5f - mid) / half_);
    for (int j = first; j <= last; ++j) {
        const float after = halfCircle((float(j) + 0.5f - mid) / half_), part = (after - before) * wide;
        before = after;
        const float low = max(float(j) - 0.5f, mid - half_), high = min(float(j) + 0.5f, mid + half_), tall = high - low;
        if (tall <= 1e-5f) continue;
        const float h = part / tall, own = (r + slope.y * (0.5f * (low + high))) / along, m = own * slope.x;  // half its width, and its middle
        const float ends = max(own * own - slope.x * slope.x * h * h, 1e-6f), w = tall * r / (ends * ends);
        const uint row = uint(int(at.y) + j);
        const float x = float(at.x) + 0.5f + m, slant = 3.0f * slope.x * h / own;  // what the weight loses from the middle to the end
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

[shader("compute")]
[numthreads(256, 1, 1)]
void lensPlane(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint slot = group.y * g.columns + group.x, tile = g.begin + slot;
    if (slot >= g.count) return;
    const uint2 own = uint2(tile % g.shown.x, tile / g.shown.x), in = uint2(lane & 15u, lane >> 4);
    const float2 middle = float2(16u * own) + 7.5f;
    const float grows = length(g.disc.xy), past = 7.5f * (abs(g.disc.x) + abs(g.disc.y));
    const float reach = min((abs(dot(g.disc.xyz, float3(middle, 1.0f))) + past) / (1.0f - grows), g.disc.w);  // px that a disc here reaches
    uint level = 0u;
    while (level < g.levels && reach > float(PLANE_REACH) - 0.5f) {
        ++level;
        if (reach <= (float(PLANE_REACH) - 0.5f) * float(1u << level)) break;
    }
    const float cell = float(1u << level);
    const uint side = level == 0u ? kSide : max(kSide >> level, 1u) + 2u;
    const int2 corner = ((16 * (int2(own) + g.corner)) >> int(level)) - (level == 0u ? 0 : 1);  // its first cell, of the picture's
    const uint2 size = levelSize(g.tiles, level), window = uint2(side + 2u * PLANE_REACH);
    const bool turned = abs(g.disc.x) > abs(g.disc.y);
    const uint total = levelFirst(g.tiles, g.levels + 1u);
    const uint blocks = (window.x + kBlock - 1u) / kBlock, row = lane / blocks, block = lane % blocks;
    const uint2 pixel = 16u * own + in;

    [loop] for (uint set = 0u; set <= g.coloured; ++set) {
        uint2* cells = planeCells(g.from, g.tiles) + set * total + levelFirst(g.tiles, level);
        if (lane == 0u) {
            const int2 c = corner - int(PLANE_REACH);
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
                const int2 in_ = int2(int(block * kBlock + i), int(row)) - int(PLANE_REACH), at = corner + (turned ? in_.yx : in_);
                const uint2 v = all(at >= 0) && all(uint2(at) < size) ? cells[uint(at.y) * size.x + uint(at.x)] : uint2(0u);
                differs = differs || any(v != sFirst);
                sum += halves4(v), upTo[i] = sum;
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
            if (lane < side * side) {
                const uint2 at = uint2(lane % side, lane / side);
                // Its middle, in pixels of `to`.
                const float2 q = (float2(corner + int2(at)) + 0.5f) * cell - 0.5f - float2(16 * g.corner);
                float r = dot(g.disc.xyz, float3(q, 1.0f));
                float2 slope = r < 0.0f ? -g.disc.xy : g.disc.xy;
                r = abs(r);
                if (r > g.disc.w) r = g.disc.w, slope = float2(0.0f);
                // On coarser cells the spline and the means spread too, and a pixel's own square less.
                r = level == 0u ? onCells(r) : sqrt(max((r * r + 1.0f / 3.0f) / (cell * cell) - 5.0f / 3.0f, 1.0f));
                const float4 b = blurred(PLANE_REACH + (turned ? at.yx : at), r, turned ? slope.yx : slope, window);
                if (level == 0u) v = b;
                else sCell[lane] = b;
            }
            if (level != 0u) {
                GroupMemoryBarrierWithGroupSync();
                const float2 p = (float2(16 * (int2(own) + g.corner) + int2(in)) + 0.5f) * (1.0f / cell) - float2(corner), low = floor(p), f = p - low - 0.5f;
                const float3 x = float3(0.5f * (0.5f - f.x) * (0.5f - f.x), 0.75f - f.x * f.x, 0.5f * (0.5f + f.x) * (0.5f + f.x));
                const float3 y = float3(0.5f * (0.5f - f.y) * (0.5f - f.y), 0.75f - f.y * f.y, 0.5f * (0.5f + f.y) * (0.5f + f.y));
                uint at = (uint(low.y) - 1u) * side + uint(low.x) - 1u;
                v = float4(0.0f);
                [ForceUnroll] for (uint b = 0u; b < 3u; ++b, at += side) v += y[b] * (x[0] * sCell[at] + x[1] * sCell[at + 1u] + x[2] * sCell[at + 2u]);
            }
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
