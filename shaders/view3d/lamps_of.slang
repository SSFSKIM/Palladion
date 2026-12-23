// The lamps of a view that engine.lit3d draws, for whatever shades a surface of it: an opaque one from its pixels'
// surfaces (lit.slang), a transparent one or a card where it is drawn (lit_through.slang), which gets all of their light.
#pragma once
#include "surfaces.slang"
#include "light/lamps.slang"
#include "shadows/arrives.slang"

// Lies before the view's Shaded, and is written with it (addresses.slang; lit_step::head).
struct Lit {
    SurfaceCamera* camera;  // the lamps follow it, and where one is a rectangle the lobes' table; what light comes from
                            // all sides is in the step's `env`
    uint lamps;
    uint kinds;             // 1 << a lamp's kind, of those there are
    float2 depth;           // the raster's depth of a surface: x + y / its depth, or x + y * its depth where nothing is in perspective
    Surfaces surfaces;
    LampShares shares;
};
Lit* litOf(Shaded* shaded) { return (Lit*)(uint64_t(shaded) - uint64_t(sizeof(Lit))); }
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun | 1u << kLampRectangle;

interface IArriving { float share(uint lamp); }
struct AllArrives : IArriving { float share(uint lamp) { return 1.0; } }

// What a surface sends: its own light, that of all sides, and each lamp's as it arrives.
float3 litLight<A : IArriving>(Lit* lit, Scattering s, float3 env, A arriving) {
    float3 light = s.emitted + evenLight(s, env).total();
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    Lobe lobe = {};
    if (lampsNeedLobe(lit->kinds)) {
        const LobeTableAt table = { (uint4*)(lamps + lit->lamps) };
        lobe = lobeOf(s, table);
    }
    for (uint k = 0; k < lit->lamps; ++k) {
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k]);
        if (one.cosine > 0.0) light += one.total() * arriving.share(k);
    }
    return light;
}
