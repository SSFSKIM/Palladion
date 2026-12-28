// What a surface mirrors of the light from all round at a step, where that is another light than its matte part gets (prepare.h's
// GlintLight): the sky's three colours, the fill, and of what the surfaces send on (ir::OpenLight) the level and the slopes by axis.
#pragma once
struct GlintLight { float4 overhead, horizon, ground, fill, sent, along[3]; };

// All of it at a surface of normal n with nothing in its way, as ir::OpenLight has it for the renderers that darken nothing.
[ForceInline]  // tile_draw.slang inlines everything, or a call with a struct in it breaks Slang off for Metal
float3 openAround(GlintLight c, float3 n) {
    const float3 above = c.overhead.rgb * (2.0 / 3.0) + c.horizon.rgb * (1.0 / 3.0), below = c.ground.rgb;
    return max((above + below) * 0.5 + (above - below) * (0.5 * n.z) + c.fill.rgb + c.sent.rgb + c.along[0].rgb * n.x + c.along[1].rgb * n.y + c.along[2].rgb * n.z, 0.0);
}
