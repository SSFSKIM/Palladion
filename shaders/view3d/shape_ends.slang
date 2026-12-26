// What a draw that changes its shape is drawn and worked out with (cpp's view3d::DrawEnds): shape.slang's raster, and bent.slang.
#pragma once
struct Ends {
    float4 clip[4];         // the draw's matrix to clip, column after column
    float4 from[4], to[4];  // object space to (x px, y px, 1, depth) times w
    float3 originHigh;      // of copies: all three from the scene's space about this origin, and whether the view turns front faces round
    uint mirrored;
    float3 originLow;
    uint extent;  // the raster target: width | height << 16
};
struct Place { float turn[9], high[3], low[3]; uint word; };  // places.slang's
// Where a place puts a point, from the origin; false where the copy is not there at that step.
bool placed(Ends* ends, Place* places, uint place, float3 p, inout float3 to) {
    const Place at = places[place];
    float3 x = float3(at.turn[0], at.turn[1], at.turn[2]), y = float3(at.turn[3], at.turn[4], at.turn[5]), z = float3(at.turn[6], at.turn[7], at.turn[8]);
    if (all(x == 0.0) && all(y == 0.0) && all(z == 0.0)) return false;
    precise float3 high = float3(at.high[0], at.high[1], at.high[2]) - ends->originHigh;
    precise float3 low = float3(at.low[0], at.low[1], at.low[2]) - ends->originLow;
    precise float3 middle = high + low;
    to = x * p.x + y * p.y + z * p.z + middle;
    return true;
}
