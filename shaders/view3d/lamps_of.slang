// The lamps of a view that engine.lit3d draws, for whatever shades a surface of it: an opaque one from its pixels'
// surfaces (lit.slang), a transparent one or a card where it is drawn (lit_through.slang), which gets all of their light.
#pragma once
#include "surfaces.slang"
#include "light/lamps.slang"
#include "shadows/arrives.slang"
// VIEW_AROUND: a kernel of a frame with light from all round, which is apart so that another frame's pays nothing for it.
#if defined(VIEW_AROUND) || defined(VIEW_LIT_THROUGH)
#define VIEW_ALL_ROUND
#include "sky/parts.slang"
#endif
struct AroundLight { float4 overhead, horizon, ground, fill, lean; };  // the last: ir::FillValue's

// Where a view's Rounds are (sky/parts.slang).
struct LitRound {
    uint4* rest;   // 0: all of the light arrives
    DescriptorHandle<Texture2D<float4>> part, a, b;
    uint room, pad;  // records of `rest`
};

// And where what rays along their lobes have found is (view3d/mirror.slang): of what a surface mirrors of the sky as much, by
// colour, and of a fill; and what the things in the way send, as a light that is equal on all sides. A share less than 0:
// it was not asked, and what is open about it says.
static const float4 kNotAsked = -1.0;
struct LitMirror {
    uint2* rest;   // 0: there is none
    uint2* restSent;
    DescriptorHandle<Texture2D<float4>> first, sent;
    uint room, pad;
};
struct Mirrored {
    float4 share;
    float3 sent;
};

// Lies before the view's Shaded, and is written with it (addresses.slang; lit_step::head).
struct Lit {
    SurfaceCamera* camera;  // the lamps follow it, then the AroundLight if there is light from all round, then the lobes'
                            // table if that or a rectangle needs it; a light the same from all sides is the step's `env`
    uint lamps;
    uint kinds;             // 1 << a lamp's kind, of those there are; kLampSky's is the light from all round; and kFrontLit
    float2 depth;           // the raster's depth of a surface: x + y / its depth, or x + y * its depth where nothing is in perspective
    Surfaces surfaces;
    LampShares shares;
    LitRound around;        // how much of the light from all round arrives
    uint materialRoom, pad0;  // records of the next
    uint4* materialRest;    // the records of the surfaces that wear a package's material, by Surface::index and by the pixel
    DescriptorHandle<Texture2D<uint4>> materialFirst;
    LitMirror mirror;
    uint pads[2];
};
#ifdef VIEW_ALL_ROUND
Round allArrives(float up) {
    Round o = { float4(openSky(up), 1.0), { float4(kAllOpen, 0, 0, 0), 0.0 }, float3(0, 0, 1) };
    return o;
}
// Of a surface of pixel `p`; where an image leans it, its normal's z is `up`. Of one past the room for the others, whose frame
// is drawn again, nothing is known.
Round roundIn(LitRound at, int2 p, Surface s, bool leans, float up) {
    if (uint64_t(at.rest) == 0u) return allArrives(up);
    Round o = (Round)0;
    o.about = facing(s.normal, s.flat);
    if (s.index == kFirstSurface) {
        const int3 t = int3(p, 0);
        o.part = at.part.Load(t), o.opens.a = at.a.Load(t), o.opens.b = at.b.Load(t);
    } else if (s.index < at.room) {
        const uint4 r = at.rest[s.index];
        o.part = aroundOf(r.xy), o.opens = opensOf(r.zw);
    }
    if (leans) o.part = leantSky(o.part, s.normal.z, up);
    return o;
}
Mirrored notMirrored() {
    Mirrored o = { kNotAsked, float3(0) };
    return o;
}
Mirrored mirrorIn(LitMirror at, int2 p, Surface s) {
    Mirrored o = notMirrored();
    if (uint64_t(at.rest) == 0u) return o;
    if (s.index == kFirstSurface) {
        o.share = at.first.Load(int3(p, 0));
        if (o.share.w >= 0.0) o.sent = at.sent.Load(int3(p, 0)).rgb;
    } else if (s.index < at.room) {
        o.share = aroundOf(at.rest[s.index]), o.sent = aroundOf(at.restSent[s.index]).rgb;
    }
    return o;
}
#endif
Lit* litOf(Shaded* shaded) { return (Lit*)(uint64_t(shaded) - uint64_t(sizeof(Lit))); }
// The nearest transparent surfaces and what arrives at them, by a draw's class: 1 for one of glass (kFlagGlass). Lies before
// the Lit where that has either's bit.
struct FrontLit {
    Surfaces surfaces[2];
    LampShares shares[2];
    LitRound around[2];
};
static const uint kFrontLit = 1u << 8;  // of Lit::kinds: class 0's, and the next bit class 1's
FrontLit* frontOf(Lit* lit) { return (FrontLit*)(uint64_t(lit) - uint64_t(sizeof(FrontLit))); }
// VIEW_SUNS: a kernel of a frame without a rectangle, which then reads no table and keeps few enough registers for more pixels at once.
#ifdef VIEW_SUNS
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun;
#else
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun | 1u << kLampRectangle;
#endif

interface IArriving {
    float share(uint lamp);
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up);
    Mirrored mirrored(Lit* lit);
#endif
}
struct AllArrives : IArriving {
    float share(uint lamp) { return 1.0; }
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up) { return allArrives(up); }
    Mirrored mirrored(Lit* lit) { return notMirrored(); }
#endif
}

#ifdef VIEW_ALL_ROUND
// How much of the sky a surface's lobe finds open, by what `round` says. Where the shaded normal is not the one that this is
// told about, the eye is put where that one would mirror it alike.
bool allOpen(Round round) { return round.opens.a.x >= .997 * kAllOpen; }
float3 lobeOpen(Scattering s, Round round) {
    if (allOpen(round)) return 1.0;
    const float3 goes = s.normal * (2.0 * dot(s.normal, s.toEye)) - s.toEye, eye = round.about * (2.0 * dot(round.about, goes)) - goes;
    return mirroredOpen(s.f0, s.width, mul(openFrame(round.about), eye), round.opens.a, round.opens.b);
}
// The sky and the fill, of which what `round` says arrives, and of what the surface mirrors of them `asked`'s shares, where rays
// have, with what things send in their place.
float3 allRound(AroundLight* c, Scattering s, Lobe lobe, Round round, Mirrored asked) {
    const float4 part = round.part;
    const float3 even = c->overhead.rgb * part.x + c->horizon.rgb * part.y + c->ground.rgb * part.z;
    const float3 mirrored = skyLight(s, lobe, c->overhead.rgb, c->horizon.rgb, c->ground.rgb).mirrored;
    const float3 fill = c->fill.rgb * max(1.0 + dot(c->lean.xyz, s.normal), 0.0);
    const LampLight filled = evenLight(s, lobe, fill);
    if (asked.share.w >= 0.0)
        return lobe.matte * even + mirrored * asked.share.rgb + filled.diffusePart() * part.w + filled.mirroredPart() * asked.share.w + filled.mirrored * asked.sent;
    return lobe.matte * even + mirrored * lobeOpen(s, round) + filled.total() * part.w;
}
#endif

// What a surface sends: its own light, that of all sides, of which its images let `open` in, and each lamp's as it arrives.
float3 litLight<A : IArriving>(Lit* lit, Scattering s, float3 env, float open, A arriving) {
    Lamp* lamps = (Lamp*)(lit->camera + 1);
#ifdef VIEW_AROUND
    const bool round = true;
#elif defined(VIEW_ALL_ROUND)
    const bool round = (lit->kinds & 1u << kLampSky) != 0u;
#else
    const bool round = false;
#endif
    AroundLight* around = (AroundLight*)(lamps + lit->lamps);
    Lobe lobe = lobeOf(s);
    if (round || lampsNeedShape(lit->kinds & kLitLamps)) {
        const LobeTableAt table = { (uint4*)(around + (round ? 1 : 0)) };
        shapeLobe(lobe, s, table);
    }
    float3 light = s.emitted;
#ifdef VIEW_ALL_ROUND
    if (round) light += allRound(around, s, lobe, arriving.around(lit, s.normal.z), arriving.mirrored(lit)) * open;
#endif
    if (!round) light += evenLight(s, lobe, env * open).total();
    for (uint k = 0; k < lit->lamps; ++k) {
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k]);
        if (one.cosine > 0.0) light += one.total() * arriving.share(k);
    }
    return light;
}
