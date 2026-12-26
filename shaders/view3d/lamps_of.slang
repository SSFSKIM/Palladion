// The lamps of a view that engine.lit3d draws, for whatever shades a surface of it: an opaque one from its pixels'
// surfaces (lit.slang), a transparent one or a card where it is drawn (lit_through.slang), which gets all of their light.
#pragma once
#include "surfaces.slang"
#include "light/lamps.slang"
#include "light/reach.slang"
#include "shadows/arrives.slang"
#include "through.slang"
// VIEW_AROUND: a kernel of a frame with light from all round, which is apart so that another frame's pays nothing for it.
#if defined(VIEW_AROUND) || defined(VIEW_LIT_THROUGH) || defined(VIEW_PAINTED)
#define VIEW_ALL_ROUND
#include "sky/parts.slang"
#endif
#include "around_light.slang"

// Where a view's Rounds are (sky/parts.slang).
struct LitRound {
    uint4* rest;   // 0: all of the light arrives
    DescriptorHandle<Texture2D<float4>> part, a, b;
    uint room;       // records of `rest`
    uint size;       // of the picture, width | height << 16
    uint4* knots;    // Knots::at, or 0: every pixel's light is in the textures
};

// And where what rays along their lobes have found is (view3d/mirror.slang): the mean, over what a surface mirrors, of what the
// things in the way send, less what of the sky and of a fill they keep out; and how much that counts beside what is open about
// the place by LitRound: 0 where it wasn't asked.
struct LitMirror {
    uint2* rest;   // 0: there is none
    DescriptorHandle<Texture2D<float4>> first;
    uint room, pad0, pad1, pad2;
};

// Lies before the view's Shaded, and is written with it (addresses.slang; lit_step::head).
struct Lit {
    SurfaceCamera* camera;  // the lamps follow it, then the AroundLight if there is light from all round, then the lobes'
                            // table if that or a rectangle needs it; a light the same from all sides is the step's `env`
    uint lamps;
    uint kinds;             // 1 << a lamp's kind, of those there are; kLampSky's is the light from all round; and kFrontLit
    Surfaces surfaces;
    LampShares shares;
    LitRound around;        // how much of the light from all round arrives
    uint materialRoom;      // records of the next
    uint reach;             // bytes from `camera` to the table of which lamps light what (light/reach.slang); 0: every one all
    uint4* materialRest;    // the records of the surfaces that wear a package's material, by Surface::index and by the pixel
    DescriptorHandle<Texture2D<uint4>> materialFirst;
    uint* throughHeads;     // and those of the see-through fragments that wear one (through.slang): the pixels' heads, the lists'
    ThroughEntry* throughEntries;  // entries and
    uint4* throughLooks;    // a record for each
    LitMirror mirror;
    LitRound behind;        // `around` at the other side of the thin sheets that light goes through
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
        const Knots knots = { at.knots, uint2(at.size & 0xffffu, at.size >> 16) };
        if (uint64_t(at.knots) != 0u && !knots.apart(p)) {
            knots.between(p, o.part, o.opens);
        } else {
            const int3 t = int3(p, 0);
            o.part = at.part.Load(t), o.opens.a = at.a.Load(t), o.opens.b = at.b.Load(t);
        }
    } else if (s.index < at.room) {
        const uint4 r = at.rest[s.index];
        o.part = aroundOf(r.xy), o.opens = opensOf(r.zw);
    }
    if (leans) o.part = leantSky(o.part, s.normal.z, up);
    return o;
}
// The parts at a sheet's other side; `up`: its shaded normal's z there.
float4 behindIn(LitRound at, int2 p, Surface s, bool leans, float up) {
    s.normal = -s.normal, s.flat = -s.flat;
    return roundIn(at, p, s, leans, up).part;
}
float4 mirrorIn(LitMirror at, int2 p, Surface s) {
    if (uint64_t(at.rest) == 0u) return 0.0;
    return s.index == kFirstSurface ? at.first.Load(int3(p, 0)) : s.index < at.room ? aroundOf(at.rest[s.index]) : 0.0;
}
#endif
Lit* litOf(Shaded* shaded) { return (Lit*)(uint64_t(shaded) - uint64_t(sizeof(Lit))); }
// The nearest transparent surfaces and what arrives at them, by a draw's class: 1 for one of glass (kFlagGlass). Lies before
// the Lit where that has either's bit.
struct FrontLit {
    Surfaces surfaces[2];
    LampShares shares[2];
    LitRound around[2];
    LitRound behind;  // of the first class: no sheet is glass
};
static const uint kFrontLit = 1u << 8;  // of Lit::kinds: class 0's, and the next bit class 1's
FrontLit* frontOf(Lit* lit) { return (FrontLit*)(uint64_t(lit) - uint64_t(sizeof(FrontLit))); }
// Before that, for the kernel that says what arrives at see-through painted surfaces alone: a Lit for each class, whose surfaces
// and what arrives are the front's.
Lit* litOfFront(Lit* lit, uint glass) { return (Lit*)(uint64_t(frontOf(lit)) - uint64_t(2u - glass) * uint64_t(sizeof(Lit))); }
// How much of a lamp arrives at surface `at` of pixel `p`; 1 of one that does not cast.
bool castsShares(Lit* lit, uint lamp) { return lampPlace(lit->shares.where[lamp >> 2], lamp) != 0u; }
float shareAt(Lit* lit, uint lamp, int2 p, Surface at) {
    const uint place = lampPlace(lit->shares.where[lamp >> 2], lamp);
    if (place == 0u || !at.lit) return 1.0;
    return lampArrives(lit->shares.part[(place - 1u) / 3u], lit->shares.room, place, p, at);
}
// Which lamps are for a thing, a draw's number (light/reach.slang): asked by hasLamp.
uint2 lampsFor(Lit* lit, uint thing) {
    return lit->reach != 0u ? lampsThatLight((uint*)(uint64_t(lit->camera) + uint64_t(lit->reach)), thing) : uint2(~0u);
}
// VIEW_SUNS: a kernel of a frame of suns alone, which then reads no table and keeps few enough registers for more pixels at once.
#ifdef VIEW_SUNS
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun;
#else
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun | 1u << kLampRectangle | 1u << kLampSphere;
#endif
static const uint kConeLit = 1u << 7;   // of Lit::kinds: some ball is held to a cone
static const uint kApart = 1u << 10;    // of Lit::kinds: what surfaces mirror of the light from all round is another AroundLight, after the table
static const uint kLobeTableBytes = 16384u;  // lamps.h
// A pixel's two sides on a surface's plane, where a lamp asks for them; at grazing views 1 / .06 of the pixel at most.
PixelOn pixelOn(Lit* lit, float3 at, float3 flat) {
    if ((lit->kinds & kConeLit) == 0u) return pointOn();
    const SurfaceCamera c = *lit->camera;
    const float3 axis = cross(c.across, c.down);  // depth is counted along it
    const float scale = c.perspective != 0.0 ? dot(at - c.origin, axis) / dot(c.ahead, axis) : 1.0;
    const float3 way = c.perspective != 0.0 ? at - c.origin : c.ahead;
    const float over = dot(way, flat), into = 1.0 / (abs(over) > .06 * length(way) ? over : over < 0.0 ? -.06 * length(way) : .06 * length(way));
    PixelOn o;
    o.across = c.across * scale, o.down = c.down * scale;
    o.across -= way * (dot(o.across, flat) * into), o.down -= way * (dot(o.down, flat) * into);
    return o;
}

interface IArriving {
    float share(uint lamp);
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up);
    // The parts that arrive at its other side, of a sheet; `up`: its normal's z there.
    float4 behind(Lit* lit, float up);
    float4 mirrored(Lit* lit);
#endif
}
struct AllArrives : IArriving {
    float share(uint lamp) { return 1.0; }
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up) { return allArrives(up); }
    float4 behind(Lit* lit, float up) { return float4(openSky(up), 1.0); }
    float4 mirrored(Lit* lit) { return 0.0; }
#endif
}

#ifdef VIEW_ALL_ROUND
// How much of the sky a surface's lobe finds open, by what `round` says. Where the shaded normal is not the one that this is
// told about, the eye is put where that one would mirror it alike.
float3 lobeOpen(Scattering s, Round round) {
    if (round.opens.a.x >= .997 * kAllOpen) return 1.0;
    const float3 goes = s.normal * (2.0 * dot(s.normal, s.toEye)) - s.toEye, eye = round.about * (2.0 * dot(round.about, goes)) - goes;
    return mirroredOpen(s.f0, s.width, mul(openFrame(round.about), eye), round.opens.a, round.opens.b, s.f90);
}
// The sky and the fill, of which what `round` says arrives; and of what the surface mirrors of them, with what `asked` adds.
// `apart`: what of them is mirrored is another light, `glints`.
float3 allRound(AroundLight* c, bool apart, AroundLight* glints, Scattering s, Lobe lobe, Round round, float4 asked) {
    AroundLight seen = *c;
    if (apart) seen = *glints;
    const float4 part = round.part;
    const float3 even = c->overhead.rgb * part.x + c->horizon.rgb * part.y + c->ground.rgb * part.z;
    const float3 mirrored = skyLight(s, lobe, seen.overhead.rgb, seen.horizon.rgb, seen.ground.rgb).mirrored;
    const float leans = max(1.0 + dot(c->lean.xyz, s.normal), 0.0);
    const float3 fill = c->fill.rgb * leans;
    if (asked.w > 0.0) {
        const float3 gives = withBounces(lobe.reflected, lobe.bounces), filled = gives * (seen.fill.rgb * leans);
        float3 plain = 0.0;
        if (asked.w < 1.0) plain = mirrored * lobeOpen(s, round) + filled * part.w;
        return lobe.matte * (even + fill * part.w) + lerp(plain, max(mirrored + filled + gives * asked.rgb, 0.0), asked.w);
    }
    const float3 both = apart ? bothParts(lobe.matte * fill, withBounces(lobe.reflected, lobe.bounces) * (seen.fill.rgb * leans)) : evenLight(s, lobe, fill).total();
    return lobe.matte * even + mirrored * lobeOpen(s, round) + both * part.w;
}
#endif

// Whether some surface may be a thin sheet that light goes through: a run with one is drawn by the modules for images.
#ifdef VIEW_IMAGES
static const bool kSheets = true;
#else
static const bool kSheets = false;
#endif
// What a surface sends: its own light, that of all sides, of which its images let `open` in, and each lamp's as it arrives.
// `flat`: the plane that the pixel lies on. `thing`: whose surface it is, a draw's number.
float3 litLight<A : IArriving>(Lit* lit, Scattering s, float3 flat, float3 env, float open, uint thing, A arriving) {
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
    uint4* shapes = (uint4*)(around + (round ? 1 : 0));
    if (round || lampsNeedShape(lit->kinds & kLitLamps)) {
        const LobeTableAt table = { shapes };
        shapeLobe(lobe, s, table);
    }
    float3 light = s.emitted;
    float3 through = 0.0;
    if (kSheets) through = matteShare(s.through, lobe.reflected);
    const bool sheet = kSheets && any(through > 0.0);
#ifdef VIEW_ALL_ROUND
    AroundLight* glints = (AroundLight*)(uint64_t(shapes) + uint64_t(kLobeTableBytes));
    if (round) light += allRound(around, (lit->kinds & kApart) != 0u, glints, s, lobe, arriving.around(lit, s.normal.z), arriving.mirrored(lit)) * open;
    if (round && sheet) {
        const float4 part = arriving.behind(lit, -s.normal.z);
        light += through * (around->overhead.rgb * part.x + around->horizon.rgb * part.y + around->ground.rgb * part.z + around->fill.rgb * (max(1.0 - dot(around->lean.xyz, s.normal), 0.0) * part.w)) * open;
    }
#endif
    if (!round) light += evenLight(s, lobe, env * open).total();
    if (!round && sheet) light += through * env * open;
    const PixelOn pixel = pixelOn(lit, s.position, flat);
    const uint2 mine = lampsFor(lit, thing);
    for (uint k = 0; k < lit->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k], pixel);
        // It stands on one side of a sheet, whose share is asked from there; of one that both sides see it is held to be the same.
        if (!sheet) {
            if (one.cosine > 0.0) light += one.total() * arriving.share(k);
            continue;
        }
        const float3 behind = lampBehind<kLitLamps>(s, through, lamps[k], pixel);
        if (one.cosine > 0.0) light += (one.total() + behind) * arriving.share(k);
        else if (any(behind > 0.0)) light += behind * arriving.share(k);
    }
    return light;
}
