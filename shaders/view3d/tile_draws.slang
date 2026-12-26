#pragma once
struct TileShape {
    float4 place[3];
    float2 uv[2][3];
};
struct TileDraw {
    float* matrices;
    float* values;
    uint stride, steps, params, pad;
    TileShape shape;
    float over[9], below[9];
    uint own[5], align;
    Look look;
};
