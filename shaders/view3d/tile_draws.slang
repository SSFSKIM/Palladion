#pragma once
struct TileShape {
    float4 place[3];
    float2 uv[2][3];
};
struct TileDraw {
    float* matrices;
    float* values;
    uint stride, steps, params, color;
    TileShape shape;
    float over[9], below[9];
    uint pad[2];
    Look look;
};
