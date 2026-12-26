// Fixture only (view3d/tests/formula_hits_gpu_test.cpp): what a formula answers at given places, and where movedHit takes given lines.
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "surface_place.slang"
#include "formula_place.slang"

struct Ask {
    float from[3], way[3];
    float uv[2], low[2], high[2], aside[2];
    float t, along, pixel, side;
    uint moment, steps;
};
struct Told {
    uint what, asked;
    float uv[2], t;
    float normal[3];
    float other[3];  // the same point at the other of two moments
};
struct Check {
    Shaded* shaded;
    float* places;  // u and v of each
    Ask* asks;
    float* leaves;  // `stride` a moment
    uint* aux;
    float* stand;   // the columns of a matrix without its last row
    float* told;    // csPlaces: nine floats a place; csMoved: Told
    uint count, stride;
};
[[vk::push_constant]] ConstantBuffer<Check> g;

struct Formula : ISurfacePlace {
    SurfacePlace place(float2 uv, uint moment) { return formulaPlace(uv, g.leaves + moment * g.stride, g.aux); }
};
float3 three(float* v) { return float3(v[0], v[1], v[2]); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csPlaces(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.count) return;
    const SurfacePlace p = Formula().place(float2(g.places[2 * id.x], g.places[2 * id.x + 1]), 0u);
    for (uint a = 0u; a < 3u; ++a) g.told[9 * id.x + a] = p.at[a], g.told[9 * id.x + 3 + a] = p.u[a], g.told[9 * id.x + 6 + a] = p.v[a];
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csMoved(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.count) return;
    const Ask a = g.asks[id.x];
    Placed stand = {};
    stand.x = three(g.stand), stand.y = three(g.stand + 3), stand.z = three(g.stand + 6), stand.at = three(g.stand + 9), stand.side = 1.0;
    Stood<Formula> surface = { Formula(), stand };
    const Line sight = { float3(a.from[0], a.from[1], a.from[2]), float3(a.way[0], a.way[1], a.way[2]) };
    const MayMove may = { float2(a.low[0], a.low[1]), float2(a.high[0], a.high[1]), float2(a.aside[0], a.aside[1]), a.along, a.pixel, a.side };
    const MovedHit hit = movedHit<Stood<Formula>>(surface, a.moment, sight, float2(a.uv[0], a.uv[1]), a.t, may, a.steps);
    const float3 other = samePointAt<Stood<Formula>>(surface, hit.uv, 1u - a.moment);
    Told o;
    o.what = uint(hit.what), o.asked = hit.asked, o.uv[0] = hit.uv.x, o.uv[1] = hit.uv.y, o.t = hit.t;
    for (uint k = 0u; k < 3u; ++k) o.normal[k] = hit.normal[k], o.other[k] = other[k];
    ((Told*)g.told)[id.x] = o;
}
