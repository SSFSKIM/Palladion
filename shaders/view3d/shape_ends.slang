// Where the corners of what changes its shape are at the ends of a view's part of the shutter: for the raster (shape.slang), and for a
// pixel whose triangle is known (bent.slang).
#pragma once
struct Ends {
    float4 clip[4];         // the draw's matrix to clip, column after column
    float4 from[4], to[4];  // object space to (x px, y px, 1, depth) times w
    float3 originHigh;      // of copies: all three from the scene's space about this origin, and whether the view turns front faces round
    uint mirrored;
    float3 originLow;
    uint extent;  // the raster target: width | height << 16
};
float4 ended(float3 p, float4 rows[4]) {
    const float4 q = float4(p, 1.0);
    return float4(dot(rows[0], q), dot(rows[1], q), dot(rows[2], q), dot(rows[3], q));
}
struct Mesh { uint* vertices; uint* indices; };  // shade.slang's
float3 cornerAt(float* points, uint i) { return float3(points[6u * i], points[6u * i + 1u], points[6u * i + 2u]); }
bool isThere(float3 p) { return abs(p.x) + abs(p.y) + abs(p.z) < 1e30; }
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
