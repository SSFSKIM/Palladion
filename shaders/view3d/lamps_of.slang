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

// Lies before the view's Shaded, and is written with it (addresses.slang; lit_step::head).
struct Lit {
    SurfaceCamera* camera;  // the lamps follow it, then the AroundLight if there is light from all round, then the lobes'
                            // table if that or a rectangle needs it; a light the same from all sides is the step's `env`
    uint lamps;
    uint kinds;             // 1 << a lamp's kind, of those there are; kLampSky's is the light from all round; and kFrontLit
    float2 depth;           // the raster's depth of a surface: x + y / its depth, or x + y * its depth where nothing is in perspective
    Surfaces surfaces;
    LampShares shares;
    uint2* aroundRest;      // how much of the light from all round arrives (sky/parts.slang); 0: all of it
    DescriptorHandle<Texture2D<float4>> aroundFirst;
    uint aroundRoom, materialRoom, pad0, pad1;  // records of `aroundRest`, and of the next
    uint4* materialRest;    // the records of the surfaces that wear a package's material, by Surface::index and by the pixel
    DescriptorHandle<Texture2D<uint4>> materialFirst;
};
#ifdef VIEW_ALL_ROUND
// Of a pixel's surface past the room for the others, whose frame is drawn again, nothing is known.
float4 aroundIn(uint2* rest, uint room, uint index) { return index < room ? aroundOf(rest[index]) : 0.0; }
#endif
Lit* litOf(Shaded* shaded) { return (Lit*)(uint64_t(shaded) - uint64_t(sizeof(Lit))); }
// The nearest transparent surfaces and what arrives at them, by a draw's class: 1 for one of glass (kFlagGlass). Lies before
// the Lit where that has either's bit.
struct FrontRound {
    uint2* rest;  // 0: all of the light from all round arrives
    DescriptorHandle<Texture2D<float4>> first;
    uint room, pad;  // records of `rest`
};
struct FrontLit {
    Surfaces surfaces[2];
    LampShares shares[2];
    FrontRound around[2];
};
static const uint kFrontLit = 1u << 8;  // of Lit::kinds: class 0's, and the next bit class 1's
FrontLit* frontOf(Lit* lit) { return (FrontLit*)(uint64_t(lit) - uint64_t(sizeof(FrontLit))); }
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun | 1u << kLampRectangle;

interface IArriving {
    float share(uint lamp);
#ifdef VIEW_ALL_ROUND
    float4 around(Lit* lit, float up);
#endif
}
struct AllArrives : IArriving {
    float share(uint lamp) { return 1.0; }
#ifdef VIEW_ALL_ROUND
    float4 around(Lit* lit, float up) { return float4(openSky(up), 1.0); }
#endif
}

#ifdef VIEW_ALL_ROUND
// The sky and the fill, of which `part` arrives. The mirrored part of the sky is darkened as the whole of the sky is.
float3 allRound(AroundLight* c, Scattering s, Lobe lobe, float4 part) {
    const float3 even = c->overhead.rgb * part.x + c->horizon.rgb * part.y + c->ground.rgb * part.z;
    const float3 mirrored = skyLight(s, lobe, c->overhead.rgb, c->horizon.rgb, c->ground.rgb).mirrored;
    const float3 fill = c->fill.rgb * max(1.0 + dot(c->lean.xyz, s.normal), 0.0);
    return lobe.matte * even + mirrored * saturate(part.x + part.y + part.z) + evenLight(s, lobe, fill).total() * part.w;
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
    if (round || lampsNeedShape(lit->kinds)) {
        const LobeTableAt table = { (uint4*)(around + (round ? 1 : 0)) };
        shapeLobe(lobe, s, table);
    }
    float3 light = s.emitted;
#ifdef VIEW_ALL_ROUND
    if (round) light += allRound(around, s, lobe, arriving.around(lit, s.normal.z) * open);
#endif
    if (!round) light += evenLight(s, lobe, env * open).total();
    for (uint k = 0; k < lit->lamps; ++k) {
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k]);
        if (one.cosine > 0.0) light += one.total() * arriving.share(k);
    }
    return light;
}
