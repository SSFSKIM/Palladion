// The light from all round at a step (prepare.h's AroundLight): the sky's three colours, and the fill with its lean
// (ir::FillValue).
#pragma once
struct AroundLight { float4 overhead, horizon, ground, fill, lean; };

// All of it at a surface of normal n with nothing in its way, as ir::OpenLight has it for the renderers that darken nothing.
[ForceInline]  // tile_draw.slang inlines everything, or a call with a struct in it breaks Slang off for Metal
float3 openAround(AroundLight c, float3 n) {
    const float3 above = c.overhead.rgb * (2.0 / 3.0) + c.horizon.rgb * (1.0 / 3.0), below = c.ground.rgb;
    return max((above + below) * 0.5 + (above - below) * (0.5 * n.z) + c.fill.rgb * (1.0 + dot(c.lean.xyz, n)), 0.0);
}
