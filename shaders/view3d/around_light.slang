// What a surface mirrors of the light from all round at a step, where that is another light than its matte part gets (prepare.h's
// GlintLight): the sky's three colours, the fill, and of what the surfaces send on (ir::OpenLight) the level and the slopes by axis.
#pragma once
#include "palladion/light_colour.slang"
#include "along.slang"

// A sky that is a picture of all directions, as what is polished mirrors it (pictures.h, sky): the picture and smaller sizes of
// it, each blurred to what its texels hold. It takes the place of the three colours, and of nothing else.
struct SkyPicture {
    DescriptorHandle<Texture2D<float4>> image;
    DescriptorHandle<SamplerState> sampler;
    float4 color;    // what the picture's numbers are times; w: how wide it is over kSkyWidths, or 0: there is no picture
    float4 turn[3];  // a direction of the scene in the picture's own space, row by row; w: `color` for what is matte, by red, green and blue
};
// How many texels round the sky a size of the picture has for what is blurred by a radian: its own blur, .6 of a texel, and the one
// between its texels' middles.
static const float kSkyWidths = 4.7;  // pictures.h
// What comes along a lobe of it with nothing in the way.
[ForceInline]  // as openAround
float3 pictureAlong(SkyPicture p, Along of) {
    const float3 d = float3(dot(p.turn[0].xyz, of.way), dot(p.turn[1].xyz, of.way), dot(p.turn[2].xyz, of.way));
    const float2 at = float2(.5 + atan2(d.x, d.y) / 6.28318531, acos(clamp(d.z, -1.0, 1.0)) / 3.14159265);
    return toLight(p.image.SampleLevel(p.sampler, at, max(log2(p.color.w) - .5 * log2(of.sharp), 0.0)).rgb * p.color.rgb);
}
// What comes to a matte surface from the one way `way`, for a ray of its that got out: the mean over about `width` radians round it,
// from the picture where the sky is one, else from the three colours that the scene has for it.
[ForceInline]  // as openAround
float3 skyBy(SkyPicture p, float3 overhead, float3 horizon, float3 ground, float3 way, float width) {
    if (!(p.color.w > 0.0)) return max(way.z < 0.0 ? ground : lerp(horizon, overhead, way.z), 0.0);
    const Along of = { way, 1.8 / (width * width) };  // a texel of that size is as wide
    p.color.rgb = float3(p.turn[0].w, p.turn[1].w, p.turn[2].w);
    return pictureAlong(p, of);
}
// fill.w: 1 where what matte surfaces get of the fill is in `sent`, and `fill` is what a way in the open shows of it.
struct GlintLight { float4 overhead, horizon, ground, fill, sent, along[3]; SkyPicture picture; };

// All of it at a surface of normal n with nothing in its way, as ir::OpenLight has it for the renderers that darken nothing.
[ForceInline]  // tile_draw.slang inlines everything, or a call with a struct in it breaks Slang off for Metal
float3 openAround(GlintLight c, float3 n) {
    const float3 above = c.overhead.rgb * (2.0 / 3.0) + c.horizon.rgb * (1.0 / 3.0), below = c.ground.rgb;
    return max((above + below) * 0.5 + (above - below) * (0.5 * n.z) + c.fill.rgb * (1.0 - c.fill.w) + c.sent.rgb + c.along[0].rgb * n.x + c.along[1].rgb * n.y + c.along[2].rgb * n.z, 0.0);
}
