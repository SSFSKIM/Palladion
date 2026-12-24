// What arrives at a point of a painted surface (palladion.shader's Arriving), for find_materials.slang, which writes it down for
// the kernels round the authors' code: no package's code knows how a frame keeps its lamps' shares or its light from all round.
//
// The five that say how much arrives, lampShare, openness, aroundLight, restLight and highlight, are the light's own side
// (docs/doperpowers/specs/2026-12-23-c5-3d-light-design.md, "Light that a material turns into a colour of its own"), and may be
// replaced there. The includer has lamps_of.slang, and SHADED.
#pragma once

static const uint kNoLamp = 255u;
static const uint kUsesTogether = 1u << 16, kUsesOpen = 1u << 17, kUsesAround = 1u << 18, kUsesRest = 1u << 19, kUsesHighlight = 1u << 20;

float luminanceOf(float3 v) { return dot(v, float3(0.2126, 0.7152, 0.0722)); }
Lamp* lampsOf(Lit* lit) { return (Lamp*)(lit->camera + 1); }
float3 toLampFrom(Lamp lamp, float3 at) { return lamp.kind == kLampRectangle || lamp.kind == kLampSphere ? normalize(lamp.at - at) : lamp.at; }

// What a white matte surface sends of a lamp, all of it arriving.
float3 matteLight(Lamp lamp, float3 at, float3 normal) {
    Scattering s = (Scattering)0;
    s.position = at, s.normal = s.toEye = normal, s.nv = 1.0, s.diffuse = 1.0, s.width = 1.0;
    Lobe lobe = (Lobe)0;
    lobe.matte = 1.0;
    return lampLight<kLitLamps>(s, lobe, lamp).diffusePart();
}

// The share of a lamp that arrives at the first surface of another pixel, where that is the same thing going on.
float shareBeside(Lit* lit, int2 q, Surface s, uint lamp, float here) {
    if (any(q < 0) || q.x >= int(lit->camera->width) || q.y >= int(lit->camera->height) || surfaceCount(lit->surfaces, q) == 0u) return here;
    const Surface t = surfaceAt(lit->surfaces, q, 0u);
    if (!t.lit || dot(t.flat, s.flat) < 0.8 || drawOf(SHADED, t.triangle) != drawOf(SHADED, s.triangle)) return here;
    return lampArrives(lit->shares, q, t, lamp);
}
// How much of a lamp arrives, the angle aside, and how it changes to the next pixels.
Amount lampShare(Lit* lit, int2 p, Surface s, uint lamp) {
    if ((lit->shares.where >> (4u * lamp) & 15u) == 0u) return Amount(1.0);
    const float here = lampArrives(lit->shares, p, s, lamp);
    const float2 before = float2(shareBeside(lit, p - int2(1, 0), s, lamp, here), shareBeside(lit, p - int2(0, 1), s, lamp, here));
    const float2 after = float2(shareBeside(lit, p + int2(1, 0), s, lamp, here), shareBeside(lit, p + int2(0, 1), s, lamp, here));
    return Amount(here, 0.5 * (after - before));
}

// The light from all round on a white matte surface: what arrives, and what would if nothing were in its way.
struct AllRound { float3 comes, all; };
AllRound roundOn(Lit* lit, int2 p, Surface s, float3 normal) {
    AllRound o;
    if ((lit->kinds & 1u << kLampSky) == 0u) {
        o.comes = o.all = SHADED->step[0].env.rgb;
        return o;
    }
    AroundLight* c = (AroundLight*)(lampsOf(lit) + lit->lamps);
    const float4 part = roundIn(lit->around, p, s, false, normal.z).part, whole = allArrives(normal.z).part;
    const float3 fill = c->fill.rgb * max(1.0 + dot(c->lean.xyz, normal), 0.0);
    o.comes = c->overhead.rgb * part.x + c->horizon.rgb * part.y + c->ground.rgb * part.z + fill * part.w;
    o.all = c->overhead.rgb * whole.x + c->horizon.rgb * whole.y + c->ground.rgb * whole.z + fill * whole.w;
    return o;
}
Amount openness(Lit* lit, int2 p, Surface s, float3 normal) {
    const AllRound a = roundOn(lit, p, s, normal);
    const float all = luminanceOf(a.all);
    return Amount(all > 0.0 ? saturate(luminanceOf(a.comes) / all) : 1.0);
}
float3 aroundLight(Lit* lit, int2 p, Surface s, float3 normal) { return roundOn(lit, p, s, normal).comes; }

// Of the lamps that are not in `named`, four places of eight bits, what a white matte surface sends.
float3 restLight(Lit* lit, int2 p, Surface s, float3 at, float3 normal, uint named) {
    float3 sum = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        if (any((uint4(named, named >> 8, named >> 16, named >> 24) & 255u) == k)) continue;
        const float3 one = matteLight(lampsOf(lit)[k], at, normal);
        if (any(one > 0.0)) sum += one * lampArrives(lit->shares, p, s, k);
    }
    return sum;
}

// What a surface that is `s` mirrors of all lamps.
float3 highlight(Lit* lit, int2 p, Surface of, Scattering s) {
    Lobe lobe = lobeOf(s);
    if (lampsNeedShape(lit->kinds)) {
        const LobeTableAt table = { (uint4*)((AroundLight*)(lampsOf(lit) + lit->lamps) + ((lit->kinds & 1u << kLampSky) != 0u ? 1 : 0)) };
        shapeLobe(lobe, s, table);
    }
    float3 sum = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        const LampLight one = lampLight<kLitLamps>(s, lobe, lampsOf(lit)[k]);
        if (one.cosine > 0.0) sum += one.mirroredPart() * lampArrives(lit->shares, p, of, k);
    }
    return sum;
}

// All that arrives at surface `s` of pixel `p`, whose shader's point is `at`; `named`: the places of the lamps that its shader
// names among the frame's, kNoLamp for one that gives no light now. What `uses` has no bit of is left 0.
Arriving arrivingAt(Lit* lit, int2 p, Surface s, MaterialPoint at, uint uses, uint named) {
    Arriving o = nothingArrives();
    // Of all lamps: 1 is what the strongest alone gives a surface square to it.
    float strongest = 0.0;
    float3 sum = 0.0;  // of the light by its luminance, and its slope
    for (uint k = 0u; k < lit->lamps; ++k) {
        const Lamp lamp = lampsOf(lit)[k];
        const float3 to = toLampFrom(lamp, at.position), light = matteLight(lamp, at.position, to);
        const float strong = luminanceOf(light), facing = dot(at.normal, to), falls = luminanceOf(matteLight(lamp, at.position, at.normal));
        strongest = max(strongest, strong);
        const uint4 which = uint4(named, named >> 8, named >> 16, named >> 24) & 255u;
        const bool mine = any(which == k);
        if (!mine && (falls <= 0.0 || (uses & kUsesTogether) == 0u)) continue;
        const Amount share = lampShare(lit, p, s, k);
        if (falls > 0.0) {
            const float2 turns = float2(dot(at.normalX, to), dot(at.normalY, to)) * (facing > 0.0 ? strong : 0.0);
            sum += float3(falls * share.value, falls * share.slope + turns * share.value);
        }
        if (!mine) continue;
        [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
            if (which[j] == k) o.lamps[j].arrives = share, o.lamps[j].light = light, o.lamps[j].toLamp = to;
    }
    [ForceUnroll] for (uint j = 0u; j < kMostLamps; ++j)
        if ((named >> (8u * j) & 255u) == kNoLamp) o.lamps[j].toLamp = -at.normal;
    const float one = strongest > 0.0 ? 1.0 / strongest : 0.0;
    o.together = Amount(sum.x * one, sum.yz * one);
    if ((uses & kUsesOpen) != 0u) o.open = openness(lit, p, s, at.normal);
    if ((uses & kUsesAround) != 0u) o.around = aroundLight(lit, p, s, at.normal);
    if ((uses & kUsesRest) != 0u) o.rest = restLight(lit, p, s, at.position, at.normal, named);
    if ((uses & kUsesHighlight) == 0u) return o;
    const Look d = lookOf(chunkOf(SHADED, s.triangle));
    const float3 toEye = lit->camera->perspective != 0.0 ? normalize(lit->camera->origin - at.position) : -normalize(lit->camera->ahead);
    o.highlight = highlight(lit, p, s, metalRough(d.base.rgb, d.params.x, d.emission.w, 0.0, at.position, at.normal, toEye));
    return o;
}
