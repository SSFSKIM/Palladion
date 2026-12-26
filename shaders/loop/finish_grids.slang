// What the kernels of the finish's spread share (finish_spread.slang, finish_veil.slang): their blocks, what they are pushed, and how a
// coarse grid is read from a finer one. They are two modules because Metal gives every kernel of a module all of its memory of a group.
#pragma once
import palladion.graph.forms;
import palladion.gpu.push;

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
