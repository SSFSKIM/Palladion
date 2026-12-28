// cpp's view3d::DrawEnds: where the ends of a view's part of the shutter have a draw whose motion follows from no matrix.
#pragma once
struct Ends {
    float4 clip[4];         // the draw's matrix to clip, column after column
    float4 from[4], to[4];  // object space to (x px, y px, 1, depth) times w
    float3 originHigh;      // of copies: all three from the scene's space about this origin, and whether the view turns front faces round
    uint mirrored;
    float3 originLow;
    uint extent;  // the raster target: width | height << 16
};
