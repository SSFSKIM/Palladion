// What bloom and halation spread (finish.h, "The spread"): from the small picture of what glows (palladion/glow_source.slang) to
// one picture of light that the finish adds, on a coarse grid that finish_picture.slang reads by a cubic spline.
//
//   csGlowSource  the small picture, of a frame's composed light: for frames whose last drawing step doesn't write it
//   csSplat       each cell's light onto the grid of the narrow widths, by a spline of the fourth degree about the light's own
//                 centre, so that it moves with the light by any fraction of a pixel
//   csDown        a grid from one of cells a quarter as large
//   csBlurAcross  the narrow widths, across
//   csBlur        a wide width, on its coarse grid
//   csGather      the narrow widths, down; all of them together, and what the picture's edge took
//   csVeilWide    of a veil (finish.h, "The veil"), all that is wider than a cell of its coarse grid
//   csVeil        the rest of it on its own grid, and both together
//   csGrain       the frame's tile of grain
//
// Every width is a Gaussian's: each step adds a known variance, and the blur on a grid is what is left of the width's. The
// kernels vanish at their grid's own frequency, or a light's glow would change as it moves across the cells.
#include "palladion/glow_source.slang"
#include "palladion/look_light.slang"
#include "../regions/overlay_record.slang"
#include "../regions/overlay_over.slang"
#include "../regions/overlay_lamp.slang"
import palladion.graph.forms;

static const int PAD = 2;
static const uint REACH = 12u;
static const uint VEIL_WIDE = 8u;

struct Kernel {  // from the middle out; x of red, green and blue, y of the fourth number
    uint reach, pad;
    float2 at[REACH + 1u];
};
struct Spread {
    uint2 extent;    // the picture, px
    uint2 cells;     // the small picture's records
    int2 grid[3];    // the cells inside the picture of the narrow grid, and of those 4 and 16 times as coarse
    uint cell;       // px of the narrow grid's
    float bloom;
    float halation;
    uint pad;
    float2 across[5];  // 1 / (sqrt 2 times each width in the narrow grid's cells), x: bloom's 5, 22, 95 and halation's 7, 20
    Kernel narrow, middle, wide;
};
// A veil's, which begins as the other does, so that its light goes onto its grids by the same steps.
struct Veil {
    uint2 extent, cells;
    int2 grid[3];           // of its cells, and of those 4 times as coarse
    uint cell;
    float amount;
    uint look;              // 0: none, or 1 more than look_light.slang's
    float perPixel;         // a pixel's size there, one unit ahead of the eye
    float rest;             // of all widths past the last of `wide`
    uint pad;
    float2 wide[VEIL_WIDE];  // each width: what the squared angle in degrees is multiplied by in its power of e, and its height for light over one steradian
    Kernel narrow;          // its two narrow widths, one in x and one in y, each with its share
};

uint2 padded(int2 grid) { return uint2(grid + 2 * PAD); }
float4 kept(float4 v) { return float4(formHalf(v.x), formHalf(v.y), formHalf(v.z), formHalf(v.w)); }

// ---- The small picture

struct SourcePush {
    uint3* records;
    uint width, height;
    uint row0, rows;  // the chunk, in cells
    float level;
    float exposure;
    uint4* overlay;       // where it may be brighter than white: the overlay over an even background or layers in the world
    uint4* overlayTiles;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<SourcePush> gSource;

float3 lightAt(uint2 xy) {
    const float3 shown = gSource.picture.Load(int3(int2(xy), 0)).rgb;
    if (gSource.overlay == nullptr || !(max(max(shown.x, shown.y), shown.z) > 1.0 / 128.0)) return shown;
    const uint4 record = overlayRecord(gSource.overlay, gSource.overlayTiles, xy, gSource.width);
    const float2 ba = unpackHalf2(record.y);
    return lampLight(gSource.overlay, gSource.overlayTiles, int2(xy), int2(int(gSource.width), int(gSource.height)), float3(unpackHalf2(record.x), ba.x), ba.y, shown);
}

void source<let VEIL : bool>(uint3 t) {
    const uint across = (gSource.width + 3u) / 4u;
    if (t.x >= across || t.y >= gSource.rows) return;
    const uint2 cell = uint2(t.x, gSource.row0 + t.y);
    GlowCell sum = GlowCell(), veil = GlowCell();
    for (uint k = 0; k < 16u; ++k) {
        const uint2 at = uint2(k & 3u, k >> 2u), xy = cell * 4u + at;
        if (any(xy >= uint2(gSource.width, gSource.height))) continue;
        const float3 light = lightAt(xy) * gSource.exposure;
        sum.add(at, glowOf(light, gSource.level));
        if (VEIL) veil.add(at, glareOf(light, light));
    }
    gSource.records[cell.y * across + cell.x] = sum.record();
    if (VEIL) gSource.records[((gSource.height + 3u) / 4u + cell.y) * across + cell.x] = veil.record();
}
[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowSource(uint3 t : SV_DispatchThreadID) { source<false>(t); }
[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowSourceVeil(uint3 t : SV_DispatchThreadID) { source<true>(t); }

// ---- Onto the narrow grid

struct GridPush {
    Spread* spread;
    uint3* records;
    uint from, to;     // which grids, 0 to 2
    DescriptorHandle<Texture2D<float4>> veil;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<Texture2D<float4>> middle;
    DescriptorHandle<Texture2D<float4>> wide;
    DescriptorHandle<RWTexture2D<float4>> output;
    DescriptorHandle<Texture2D<float4>> near;
};
[[vk::push_constant]] ConstantBuffer<GridPush> g;

// The spline of the fourth degree and its first two derivatives, at x cells from its middle.
float3 spline4(float x) {
    const float a = abs(x), s = x < 0.0 ? -1.0 : 1.0;
    if (a < 0.5) return float3(115.0 / 192.0 - a * a * (0.625 - 0.25 * a * a), s * a * (a * a - 1.25), 3.0 * a * a - 1.25);
    if (a < 1.5) return float3((55.0 + a * (20.0 - a * (120.0 - a * (80.0 - 16.0 * a)))) * (1.0 / 96.0),
                               s * (20.0 - a * (240.0 - a * (240.0 - 64.0 * a))) * (1.0 / 96.0),
                               (-240.0 + a * (480.0 - 192.0 * a)) * (1.0 / 96.0));
    const float b = max(2.5 - a, 0.0);
    return float3(b * b * b * b * (1.0 / 24.0), s * b * b * b * (-1.0 / 6.0), 0.5 * b * b);
}

// A group's cells of the source, brought together to cells of the splat's own scale where its grid is coarser than theirs.
static const uint TAKEN = 12u;
groupshared float4 takenLight[TAKEN * TAKEN];
groupshared float4 takenPlace[TAKEN * TAKEN];   // the centre, px from the cell's middle; its spread across and down
groupshared float takenBoth[TAKEN * TAKEN];

void take(uint slot, int2 cell, int ratio) {
    float4 light = float4(0.0);
    float weight = 0.0;
    float2 first = float2(0.0);
    float3 second = float3(0.0);
    for (int j = 0; j < ratio; ++j)
        for (int i = 0; i < ratio; ++i) {
            const int2 at = cell * ratio + int2(i, j);
            if (any(at < 0) || any(at >= int2(g.spread.cells))) continue;
            const GlowLight one = unpackGlow(g.records[uint(at.y) * g.spread.cells.x + uint(at.x)]);
            const float w = max(max(max(one.mean.x, one.mean.y), one.mean.z), 0.0) + one.mean.w;
            const float2 p = one.centre + (float2(float(i), float(j)) - 0.5 * float(ratio - 1)) * 4.0;
            light += one.mean;
            weight += w;
            first += w * p;
            second += w * (one.spread + float3(p * p, p.x * p.y));
        }
    const float2 centre = weight > 0.0 ? first / weight : float2(0.0);
    const float3 spread = weight > 0.0 ? second / weight - float3(centre * centre, centre.x * centre.y) : float3(0.0);
    takenLight[slot] = light * (1.0 / float(ratio * ratio));
    takenPlace[slot] = float4(centre, spread.xy);
    takenBoth[slot] = spread.z;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSplat(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    // The splat's scale is a source cell, or a grid cell where that is larger. A grid of half cells takes from half as many.
    const bool fine = g.spread.cell < GLOW_CELL;
    const int ratio = fine ? 1 : int(g.spread.cell / GLOW_CELL);
    const int2 corner = int2(group.xy) * 8 - PAD;  // the group's first cell of the grid, in the picture's count
    const int2 from = fine ? (corner >> 1) - 3 : corner - 2;
    [ForceUnroll]
    for (uint k = 0; k < 3u; ++k) {
        const uint slot = lane + 64u * k;
        if (slot < TAKEN * TAKEN) take(slot, from + int2(int(slot % TAKEN), int(slot / TAKEN)), ratio);
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(t.xy >= padded(g.spread.grid[0]))) return;
    const float scale = float(max(g.spread.cell, GLOW_CELL)), per = 1.0 / scale;
    const int2 cell = int2(t.xy) - PAD;
    const float2 here = (float2(cell) + 0.5) * float(g.spread.cell);
    const int2 first = (fine ? (cell >> 1) - 3 : cell - 2) - from;
    const int count = fine ? 7 : 5;
    float4 sum = float4(0.0);
    for (int j = 0; j < count; ++j)
        for (int i = 0; i < count; ++i) {
            const int2 at = first + int2(i, j);
            if (any(at >= int(TAKEN))) continue;
            const uint slot = uint(at.y) * TAKEN + uint(at.x);
            const float4 light = takenLight[slot], place = takenPlace[slot];
            const float2 d = (here - ((float2(from + at) + 0.5) * scale + place.xy)) * per;
            const float3 x = spline4(d.x), y = spline4(d.y);
            const float w = x.x * y.x + per * per * (0.5 * (place.z * x.z * y.x + place.w * x.x * y.z) + takenBoth[slot] * x.y * y.y);
            sum += light * w;
        }
    g.output[t.xy] = kept(sum);
}

// ---- Between the grids

// Two halvings by 1 3 3 1, in one.
static const float DOWN[5] = { 1.0 / 64.0, 3.0 / 64.0, 6.0 / 64.0, 10.0 / 64.0, 12.0 / 64.0 };
[shader("compute")]
[numthreads(8, 8, 1)]
void csDown(uint3 t : SV_DispatchThreadID) {
    const int2 has = int2(padded(g.spread.grid[g.from]));
    if (any(t.xy >= padded(g.spread.grid[g.to]))) return;
    const int2 first = (int2(t.xy) - PAD) * 4 + PAD - 3;
    float4 sum = float4(0.0);
    for (int j = 0; j < 10; ++j) {
        const int y = first.y + j;
        if (y < 0 || y >= has.y) continue;
        float4 row = float4(0.0);
        for (int i = 0; i < 10; ++i) {
            const int x = first.x + i;
            if (x >= 0 && x < has.x) row += DOWN[min(i, 9 - i)] * g.input.Load(int3(x, y, 0));
        }
        sum += DOWN[min(j, 9 - j)] * row;
    }
    g.output[t.xy] = kept(sum);
}

float4 weighed(float2 k, float4 v) { return float4(v.rgb * k.x, v.a * k.y); }

[shader("compute")]
[numthreads(16, 4, 1)]
void csBlurAcross(uint3 t : SV_DispatchThreadID) {
    const int2 has = int2(padded(g.spread.grid[0]));
    if (any(int2(t.xy) >= has)) return;
    const int reach = int(g.spread.narrow.reach);
    float4 sum = float4(0.0);
    for (int i = -reach; i <= reach; ++i) {
        const int x = int(t.x) + i;
        if (x >= 0 && x < has.x) sum += weighed(g.spread.narrow.at[abs(i)], g.input.Load(int3(x, int(t.y), 0)));
    }
    g.output[t.xy] = kept(sum);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csBlur(uint3 t : SV_DispatchThreadID) {
    const int2 has = int2(padded(g.spread.grid[g.from]));
    if (any(int2(t.xy) >= has)) return;
    Kernel k = g.spread.middle;
    if (g.from == 2u) k = g.spread.wide;
    const int reach = int(k.reach);
    float4 sum = float4(0.0);
    for (int j = -reach; j <= reach; ++j) {
        const int y = int(t.y) + j;
        if (y < 0 || y >= has.y) continue;
        float4 row = float4(0.0);
        for (int i = -reach; i <= reach; ++i) {
            const int x = int(t.x) + i;
            if (x >= 0 && x < has.x) row += weighed(k.at[abs(i)], g.input.Load(int3(x, y, 0)));
        }
        sum += weighed(k.at[abs(j)], row);
    }
    g.output[t.xy] = kept(sum);
}

// ---- All together

// How four cells read a place t past the second of them (finish.h, glow_read): a cubic spline, a little wider.
float4 readWeights(float t) {
    const float u = 1.0 - t;
    return float4(u * u * u * (1.0 / 6.0), 2.0 / 3.0 - t * t * (1.0 - 0.5 * t), 2.0 / 3.0 - u * u * (1.0 - 0.5 * u), t * t * t * (1.0 / 6.0)) +
           (1.0 / 24.0) * float4(u, 3.0 * t - 2.0, 1.0 - 3.0 * t, t);
}
// A coarse grid at a cell of the narrow one, `ratio` of whose cells make one of its own.
float4 readUp(DescriptorHandle<Texture2D<float4>> of, int2 grid, int2 cell, float ratio) {
    const int2 last = int2(padded(grid)) - 1;
    const float2 at = (float2(cell) + 0.5) / ratio - 0.5 + float(PAD), low = floor(at);
    const float4 wx = readWeights(at.x - low.x), wy = readWeights(at.y - low.y);
    const int2 first = int2(low) - 1;
    float4 sum = float4(0.0);
    for (int j = 0; j < 4; ++j) {
        float4 row = float4(0.0);
        for (int i = 0; i < 4; ++i) row += wx[i] * of.Load(int3(clamp(first + int2(i, j), int2(0), last), 0));
        sum += wy[j] * row;
    }
    return sum;
}
// The error function of x of either sign, to 5e-4 (Abramowitz and Stegun, 7.1.27).
float erf(float x) {
    const float a = abs(x), d = 1.0 + a * (0.278393 + a * (0.230389 + a * (0.000972 + a * 0.078108))), q = d * d;
    const float v = 1.0 - 1.0 / (q * q);
    return x < 0.0 ? -v : v;
}
// How much of a width's Gaussian about a cell lies inside the picture.
float insideOf(float2 at, float2 extent, float per) {
    const float2 low = at * per, high = (extent - at) * per;
    return max(0.25 * (erf(low.x) + erf(high.x)) * (erf(low.y) + erf(high.y)), 1e-3);
}

// ---- The veil

#define gVeil (*(Veil*)g.spread)

// Which cells of the coarse grid have light, a bit each: few of them do, and only those are asked.
static const uint MASK_WORDS = 2400u;  // of a picture 16384 px on a side
groupshared uint lit[MASK_WORDS];

[shader("compute")]
[numthreads(8, 8, 1)]
void csVeilWide(uint3 t : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const int2 has = int2(padded(gVeil.grid[1]));
    const uint across = uint(has.x + 31) / 32u, all = uint(has.x * has.y);
    for (uint w = lane; w < MASK_WORDS; w += 64u) lit[w] = 0u;
    GroupMemoryBarrierWithGroupSync();
    for (uint c = lane; c < all; c += 64u) {
        const uint2 at = uint2(c % uint(has.x), c / uint(has.x));
        const uint word = at.y * across + at.x / 32u;
        if (word < MASK_WORDS && any(g.input.Load(int3(int2(at), 0)).rgb != 0.0)) InterlockedOr(lit[word], 1u << (at.x & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(int2(t.xy) >= has)) return;
    // Directions from the eye, so that the angles are the lens's own whatever it takes in.
    const float cell = float(gVeil.cell * 4u), per = gVeil.perPixel;
    const float2 first = ((0.5 - float(PAD)) * cell - 0.5 * float2(gVeil.extent)) * per;
    const float3 here = normalize(float3(first + float2(t.xy) * cell * per, 1.0));
    const float area = cell * per * cell * per;
    float3 sum = float3(0.0);
    for (uint word = 0u; word < min(uint(has.y) * across, MASK_WORDS); ++word)
        for (uint left = lit[word]; left != 0u; left &= left - 1u) {
            const int2 at = int2(int(word % across * 32u + firstbitlow(left)), int(word / across));
            const float3 light = g.input.Load(int3(at, 0)).rgb;
            const float3 to = float3(first + float2(at) * cell * per, 1.0);
            const float one = rsqrt(dot(to, to));
            const float3 off = to * one - here;
            const float chord = dot(off, off);
            const float angle = chord * (1.0 + chord * (1.0 / 12.0 + chord * (1.0 / 90.0))) * (57.29577951 * 57.29577951);  // squared, degrees
            float k = gVeil.rest;
            for (uint i = 0; i < VEIL_WIDE; ++i) k += gVeil.wide[i].y * exp2(-gVeil.wide[i].x * angle);
            sum += light * (k * area * one * one * one);
        }
    g.output[t.xy] = kept(float4(sum, 1.0));
}

// The two narrow widths go across and then down within a group, which has its cells and those round them.
static const int VEIL_REACH = 9, VEIL_SIDE = 8 + 2 * VEIL_REACH;
groupshared float3 veilCells[VEIL_SIDE * VEIL_SIDE];
groupshared float3 veilAcross[2][8 * VEIL_SIDE];

[shader("compute")]
[numthreads(8, 8, 1)]
void csVeil(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 in_ : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const int2 has = int2(padded(gVeil.grid[0])), corner = int2(group.xy) * 8 - VEIL_REACH;
    const int reach = min(int(gVeil.narrow.reach), VEIL_REACH);
    for (int c = int(lane); c < VEIL_SIDE * VEIL_SIDE; c += 64) {
        const int2 at = corner + int2(c % VEIL_SIDE, c / VEIL_SIDE);
        veilCells[c] = all(at >= 0) && all(at < has) ? g.input.Load(int3(at, 0)).rgb : float3(0.0);
    }
    GroupMemoryBarrierWithGroupSync();
    for (int r = int(lane); r < 8 * VEIL_SIDE; r += 64) {
        const int at = r / 8 * VEIL_SIDE + VEIL_REACH + r % 8;
        float3 one = float3(0.0), two = float3(0.0);
        for (int i = -reach; i <= reach; ++i) {
            one += gVeil.narrow.at[abs(i)].x * veilCells[at + i];
            two += gVeil.narrow.at[abs(i)].y * veilCells[at + i];
        }
        veilAcross[0][r] = one;
        veilAcross[1][r] = two;
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(int2(t.xy) >= has)) return;
    float3 sum = float3(0.0);
    for (int j = -reach; j <= reach; ++j) {
        const int at = (int(in_.y) + VEIL_REACH + j) * 8 + int(in_.x);
        sum += gVeil.narrow.at[abs(j)].x * veilAcross[0][at] + gVeil.narrow.at[abs(j)].y * veilAcross[1][at];
    }
    float3 veil = gVeil.amount * (sum + readUp(g.wide, gVeil.grid[1], int2(t.xy) - PAD, 4.0).rgb);
    if (gVeil.look != 0u) veil = lookLight(gVeil.look - 1u, srgbInScene(veil));
    g.output[t.xy] = kept(float4(veil, 1.0));
}

// The veil at a cell of the narrow grid, `from` of which make one of the veil's along each axis.
float3 readVeil(int2 cell) {
    const uint of = g.spread.cell * g.from;
    return readUp(g.veil, int2((g.spread.extent + of - 1u) / of), cell, float(g.from)).rgb;
}

void gather<let VEIL : bool>(uint3 t) {
    const int2 has = int2(padded(g.spread.grid[0]));
    if (any(int2(t.xy) >= has)) return;
    const int reach = int(g.spread.narrow.reach);
    float4 narrow = float4(0.0);
    for (int j = -reach; j <= reach; ++j) {
        const int y = int(t.y) + j;
        if (y >= 0 && y < has.y) narrow += weighed(g.spread.narrow.at[abs(j)], g.input.Load(int3(int(t.x), y, 0)));
    }
    const int2 cell = int2(t.xy) - PAD;
    const float4 middle = readUp(g.middle, g.spread.grid[1], cell, 4.0);
    const float3 wide = readUp(g.wide, g.spread.grid[2], cell, 16.0).rgb;
    // Past the picture's edge there is no light to spread, and near it a bright picture would darken. What is missing there is
    // taken to be as bright as the widest width's mean of the picture: an even picture stays as it is, and a lamp that touches
    // the edge does not flare.
    const float2 at = float2(cell) + 0.5, extent = float2(g.spread.extent) / float(g.spread.cell);
    float inside[5];
    for (uint i = 0; i < 5u; ++i) inside[i] = insideOf(at, extent, g.spread.across[i].x);
    const float3 past = wide / inside[2];
    const float pastHot = middle.a / inside[4];
    const float3 bloom = (0.40 * (narrow.rgb + (1.0 - inside[0]) * past) + 0.33 * (middle.rgb + (1.0 - inside[1]) * past)) + 0.27 * (wide + (1.0 - inside[2]) * past);
    const float hot = 0.7 * (narrow.a + (1.0 - inside[3]) * pastHot) + 0.3 * (middle.a + (1.0 - inside[4]) * pastHot);
    float3 all = g.spread.bloom * bloom + (g.spread.halation * hot) * float3(1.0, 0.22, 0.04);
    if (VEIL) all += readVeil(cell);
    // What bloom takes of the light near there: the grid's before any width, whose spline has the variance 5/12 of a cell of its source.
    const float3 near = g.near.Load(int3(int2(t.xy), 0)).rgb;
    const float own = max(max(near.r, near.g), near.b) / insideOf(clamp(at, 0.5, extent - 0.5), extent, 1.0954451 / float(max(GLOW_CELL / g.spread.cell, 1u)));
    g.output[t.xy] = kept(float4(all, own));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 t : SV_DispatchThreadID) { gather<false>(t); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csGatherVeil(uint3 t : SV_DispatchThreadID) { gather<true>(t); }
