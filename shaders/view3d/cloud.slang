// The clouds of a frame (scene::Cloud) as a kernel has them: how thick each is by itself, in a grid of its own.
#pragma once
struct Cloud {
    float4 own[3];    // rows: from the view's world to its grid's cells, of which the first begins at 0
    float3 colour;    // its light where nothing lights it but itself, exposed
    float thick;      // what a metre of it takes, where it is thickest
    uint3 cells;
    uint perRow;      // slices beside each other in the picture that holds the grid
    uint2 at;         // where they begin there
    float metres;     // a cell's side, in the view's world
    float pad0;
};
// A grid's cells hold how thick it is there, 0 to 1, and how many cells it is at least to where it begins.
struct CloudShapes {
    float2 one;       // 1 / the picture's size
    DescriptorHandle<Texture2D<float2>> grids;
    DescriptorHandle<SamplerState> linear;
    float2 at(Cloud c, float3 g) {
        const float z = clamp(g.z - 0.5, 0.0, float(c.cells.z) - 1.0), k = min(floor(z), float(c.cells.z) - 2.0);
        const float2 in = clamp(g.xy, 0.5, float2(c.cells.xy) - 0.5) + float2(c.at);
        const uint a = uint(k), b = a + 1u;
        const float2 cell = float2(c.cells.xy);
        const float2 u = (in + cell * float2(float(a % c.perRow), float(a / c.perRow))) * one, v = (in + cell * float2(float(b % c.perRow), float(b / c.perRow))) * one;
        return lerp(grids.SampleLevel(linear, u, 0.0), grids.SampleLevel(linear, v, 0.0), z - k);
    }
};
