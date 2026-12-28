// What the slabs of many copies of flat pictures (cpp's crowd.h) do to the light that lies behind them, as a pixel's picture asks for it: for
// what lays them over a frame (regions/shutter_crowd.slang) and for what its glow begins from (loop/finish_light.slang). After who has a Parts.
//
// place_picture.slang asks beside the light for C, at each instant the scene's cover times its light, so that what stands somewhere for
// a part of the time is no thinner thing. A copy that is shown as it is dims both of what it stands before: of a still one C is
// left the square of what comes through. Of copies that part within the slice it counts with what opacity each one stood there:
// of light the second slab has it, the light times that opacity, and of shown ones the frame does (CrowdHead::ownShown). Of copies
// one behind another more is covered than each covers, but by no less than the slab covers altogether: so the opacity counts
// where it is more. Where nothing moves the slab's cover is the opacity.
#pragma once
#include "crowd_over.slang"

// The slabs of a frame: of all copies, or of those before what lets them through, and of those behind it.
struct CrowdSlabs {
    CrowdHead* head;
    uint flags, pad;  // kCrowdLow...
    DescriptorHandle<Texture2D<float4>> low, light, second, under, underSecond;
};
static const uint kCrowdLow = 1u, kCrowdParted = 2u;

// What a slab does to whatever is behind it, as the picture asks for it (Parts): each of what comes out goes straight with each
// of what goes in. Films add up as long as what is behind them stays.
struct Film {
    float4 ow;      // what of it shows without the view, and how much its light covers
    float4 s;       // its light, and its C, that times the opacity at which it was sent
    float through;  // what comes through,
    float beside;   // of the light behind it what its own cover makes of that for C, for as much as nothing covers there,
    float dim;      // and what C loses because what is shown takes from the light and from its cover
    float left() { return through - beside - dim; }  // of the C behind it
};
static const Film kNoFilm = { float4(0), float4(0), 1.0, 0.0, 0.0 }, kNothingYet = { float4(0), float4(0), 0.0, 0.0, 0.0 };
Parts lay(Film f, Parts p) {
    Parts q;
    const float light = lightLuminance(f.s.xyz);
    q.ow = f.through * p.ow + f.ow;
    q.s.xyz = f.through * p.s.xyz + f.s.xyz;
    q.s.w = f.s.w + f.left() * p.s.w + f.beside * lightLuminance(p.s.xyz) + p.ow.w * max((f.through + f.ow.w) * light - f.s.w, 0.0);
    return q;
}
// Two as one, `f` before `b`: on whatever lies behind it is the two in turn.
Film lay(Film f, Film b) {
    const Parts behind = { b.ow, b.s }, q = lay(f, behind);
    Film to = { q.ow, q.s, f.through * b.through, f.beside * b.through + f.left() * b.beside, 0.0 };
    to.dim = to.through - to.beside - f.left() * b.left();
    return to;
}
void gather(inout Film to, Film f, float share) {
    to.ow += share * f.ow;
    to.s += share * f.s;
    to.through += share * f.through;
    to.beside += share * f.beside;
    to.dim += share * f.dim;
}
// `own`: the copies' opacity where no slab has it.
Film filmOf(float4 slab, float4 second, uint holds, bool still, CrowdHead* head) {
    const float cover = 1.0 - slab.a, shown = still ? cover : max(head->ownShown, cover);
    Film f = { float4(slab.rgb, 0), float4(0), slab.a, 0.0, 0.0 };
    if ((holds & kHoldsLight) == 0u) {
        f.dim = cover * (1.0 - shown);
        return f;
    }
    const float light = lightLuminance(slab.rgb);
    float w = cover, sent = still ? cover : max(head->own, cover);
    f.ow.xyz = float3(0);
    if ((holds & kHoldsShown) != 0u) {
        f.ow.xyz = second.rgb;
        w *= light / max(light + lightLuminance(second.rgb), 1e-9);
        f.dim = (cover - w) * (1.0 - shown);
    } else if ((holds & kHoldsSecond) != 0u && !still) sent = max(lightLuminance(second.rgb) / max(light, 1e-9), cover);
    sent = min(sent, 1.0);
    f.ow.w = w;
    f.s = float4(slab.rgb, sent * light);
    f.beside = w * (1.0 - sent);
    return f;
}
