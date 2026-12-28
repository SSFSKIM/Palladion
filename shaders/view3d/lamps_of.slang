// The lamps of a view that engine.lit3d draws, for whatever shades a surface of it: an opaque one from its pixels'
// surfaces (lit.slang), a transparent one or a card where it is drawn (lit_through.slang), which gets all of their light.
#pragma once
#include "surfaces.slang"
#ifdef VIEW_LAYERS
#include "light/layers.slang"
#else
#include "light/lamps.slang"
#endif
#include "light/reach.slang"
#include "shadows/arrives.slang"
#include "through.slang"
#include "shadows/many_arrives.slang"
// VIEW_AROUND: a kernel of a frame with light from all round, which is apart so that another frame's pays nothing for it.
#if defined(VIEW_AROUND) || defined(VIEW_LIT_THROUGH) || defined(VIEW_PAINTED)
#define VIEW_ALL_ROUND
#include "sky/parts.slang"
#include "hides.slang"
#include "palladion/radiance_word.slang"
#endif
#include "around_light.slang"
#include "sent_light.slang"
static const float kFillDeep = .4;  // less open than this, a surface gets of what the places say the less (ir/light.h kSentDeep)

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
    uint room, arrivedRoom;
    uint2* arrived;  // by the pixels' first surfaces and then the others: all that comes other than from lamps (gather.slang's csSeen); 0: there is none
    DescriptorHandle<Texture2D<uint>> stands;  // hides.slang's word of each pixel's first surface
};

// Lies before the view's Shaded, and is written with it (addresses.slang; lit_step::head).
struct Lit {
    SurfaceCamera* camera;  // the lamps follow it, then the AroundLight if there is light from all round, then the lobes'
                            // table if that or a rectangle needs it; a light the same from all sides is the step's `env`
    uint lamps;
    uint kinds;             // 1 << a lamp's kind, of those there are; kLampSky's is the light from all round; and kFrontLit
    Surfaces surfaces;
    LampShares shares;
    ManyShares many;        // in the place of `shares`, of a frame of many lamps (kManyLit)
    LitRound around;        // how much of the light from all round arrives
    uint materialRoom;      // records of the next
    uint reach;             // bytes from `camera` to the table of which lamps light what (light/reach.slang); 0: every one all
    uint4* materialRest;    // the records of the surfaces that wear a package's material, by Surface::index and by the pixel
    DescriptorHandle<Texture2D<uint4>> materialFirst;
    uint* moved;            // moved_place.slang's words of the surfaces; null where nothing that shows reads them
    LitMirror mirror;
    LitMirror thrown;       // the light that clear solids throw on the surfaces (clear.slang)
    uint* throughHeads;     // and those of the see-through fragments that wear one (through.slang): the pixels' heads, the lists'
    ThroughEntry* throughEntries;  // entries and
    uint4* throughLooks;    // a record for each
    SentGrid sent;          // what the scene's surfaces send on, where AroundLight says that there is some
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
// All that comes to a surface other than from its lamps, where the frame has asked rays for it: by its own normal and eye.
static const uint2 kNotCome = uint2(31u << 27, 31u << 27);  // no place says it of the surface: an exponent of nothing, which packRadiance never writes
struct Come {
    float3 matte, gloss;
    bool known;
};
Come comeIn(LitMirror at, int2 p, uint across, uint pixels, Surface s) {
    Come o = (Come)0;
    if (uint64_t(at.arrived) == 0u) return o;
    o.known = true;
    if (s.index != kFirstSurface && s.index >= at.arrivedRoom) return o;
    const uint2 w = at.arrived[s.index == kFirstSurface ? uint(p.y) * across + uint(p.x) : pixels + s.index];
    o.known = any(w != kNotCome);
    if (!o.known) return o;
    o.matte = radianceOf(w.x), o.gloss = radianceOf(w.y);
    return o;
}
float4 mirrorIn(LitMirror at, int2 p, Surface s) {
    if (uint64_t(at.rest) == 0u) return 0.0;
    return s.index == kFirstSurface ? at.first.Load(int3(p, 0)) : s.index < at.room ? aroundOf(at.rest[s.index]) : 0.0;
}
#endif
// The light that clear solids throw on a surface: what a white matte one would send of it.
float3 thrownIn(LitMirror at, int2 p, Surface s) {
    if (uint64_t(at.rest) == 0u) return 0.0;
    if (s.index == kFirstSurface) return at.first.Load(int3(p, 0)).rgb;
    if (s.index >= at.room) return 0.0;
    const uint2 r = at.rest[s.index];
    return float3(unpackHalf2(r.x), h2f(r.y & 0xffffu));
}
Lit* litOf(Shaded* shaded) { return (Lit*)(uint64_t(shaded) - uint64_t(sizeof(Lit))); }
// The nearest transparent surfaces and what arrives at them, by a draw's class (view.h's FrontClass): 1 for one of glass (kFlagGlass),
// 2 for a clear solid, of which what is seen in it is known. Lies before the Lit where that has a class's bit (kFrontLit, kClearLit).
struct FrontLit {
    Surfaces surfaces[3];
    LampShares shares[2];
    ManyShares many[2];
    LitRound around[2];
    LitMirror clear;
};
static const uint kFrontLit = 1u << 8, kClearLit = 1u << 14;  // of Lit::kinds: class 0's, and the next bit class 1's; and class 2's
static const uint kManyLit = 1u << 12;  // of Lit::kinds: the opaque surfaces', and the next bit the FrontLit's
FrontLit* frontOf(Lit* lit) { return (FrontLit*)(uint64_t(lit) - uint64_t(sizeof(FrontLit))); }
// Before that, for the kernel that says what arrives at see-through painted surfaces alone: a Lit for each class, whose surfaces
// and what arrives are the front's.
// Back by a constant and then forward by the class: Metal's compiler gets a step back by a value wrong (coverage2d_view.slang's viewAt).
Lit* litOfFront(Lit* lit, uint glass) { return (Lit*)(uint64_t(frontOf(lit)) - uint64_t(2u * sizeof(Lit))) + glass; }
uint sharesPlace(Lit* lit, uint lamp) { return lamp < 8u ? lampPlace(lit->shares.where[lamp >> 2], lamp) : 0u; }
LampShareAt sharesOf(Lit* lit, uint place) { return shareOf(lit->shares.part[(place - 1u) / 3u], lit->shares.room, place); }
// Of what a surface `at` of pixel `p` scatters (x) and mirrors (y) of a lamp's light how much arrives; 1 of one that does not cast.
bool castsShares(Lit* lit, uint lamp) { return (lit->kinds & kManyLit) != 0u || sharesPlace(lit, lamp) != 0u; }
float2 knownShare(ManyKnown known, Surface at, uint lamp) { return !at.lit ? 1.0 : hasLamp(known.lamps, lamp) ? known.share(lamp) : 0.0; }
float2 manyShareAt(Lit* lit, uint lamp, int2 p, Surface at) {
    return knownShare(manyAt(lit->many, *lit->camera, p, at, surfacePoint(lit->camera, p, at), lampBit(lamp)), at, lamp);
}
float2 shareAt(Lit* lit, uint lamp, int2 p, Surface at) {
    if ((lit->kinds & kManyLit) != 0u) return manyShareAt(lit, lamp, p, at);
    const uint place = sharesPlace(lit, lamp);
    return place == 0u || !at.lit ? 1.0 : sharesOf(lit, place).at(p, at);
}
// Which lamps are for a thing, a draw's number (light/reach.slang): asked by hasLamp.
uint2 lampsFor(Lit* lit, uint thing) {
    return lit->reach != 0u ? lampsThatLight((uint*)(uint64_t(lit->camera) + uint64_t(lit->reach)), thing) : uint2(~0u);
}
// VIEW_SUNS: a kernel of a frame without a rectangle or a ball, which then reads no table and keeps few enough registers for more pixels at once.
#ifdef VIEW_SUNS
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun;
#else
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun | 1u << kLampRectangle | 1u << kLampSphere;
#endif
static const uint kConeLit = 1u << 7;   // of Lit::kinds: some ball is held to a cone
static const uint kApart = 1u << 10;    // of Lit::kinds: what surfaces mirror of the light from all round is a GlintLight, after the table
static const uint kLobeTableBytes = 16384u;  // lamps.h
static const uint kDrawn = 1u << 11;    // of Lit::kinds: some surface's gloss is drawn out, and the table for that comes last of these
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

float3 toLampFrom(Lamp lamp, float3 at) { return lamp.kind == kLampRectangle || lamp.kind == kLampSphere ? normalize(lamp.at - at) : lamp.at; }
// How much of a lamp may count on a surface that an image or a shader leans from its own normal to `leant`, or whose coat is. Rays are asked by its own
// alone (shadows/trace.slang, answering): of a lamp behind that they say nothing, which reads as all of its light, and a relief that
// leans towards the lamp shone there through the thing itself. So such a lamp gives none, and one that stands low over the surface
// comes up evenly: in full from where its height over the surface's own normal is a quarter of that over the leant one. (The definition
// lights it there where nothing stands in the way along the face: rays for that are to come.)
float overOwn(Lamp lamp, float3 at, float3 normal, float3 leant) {
    const float3 way = toLampFrom(lamp, at);
    float half = 0.0;  // of the lamp, as far as that lifts it over the horizon
    if (lamp.kind == kLampSun) half = lamp.size;
    else if (lamp.kind == kLampSphere) half = lamp.size * rsqrt(max(dot(lamp.at - at, lamp.at - at), 1e-30));
    else if (lamp.kind == kLampRectangle) half = (abs(dot(lamp.x, normal)) + abs(dot(lamp.y, normal))) * rsqrt(max(dot(lamp.at - at, lamp.at - at), 1e-30));
    return saturate(4.0 * (dot(way, normal) + half) / max(dot(way, leant), 1e-3));
}

interface IArriving {
    uint2 lamps();  // those that give it any light, as far as is known
    float2 share(uint lamp);  // of its light that the surface scatters (x) and that it mirrors (y)
    float3 thrown(Lit* lit);
    bool own(out float3 normal);  // the normal by which that was asked, where the surface may be shaded by another
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up);
    float4 mirrored(Lit* lit);
    uint stands(Lit* lit);  // hides.slang's word
    float4 closed();  // allRound's
    Come comes(Lit* lit);
#endif
}
struct AllArrives : IArriving {
    uint2 lamps() { return ~0u; }
    float2 share(uint lamp) { return 1.0; }
    float3 thrown(Lit* lit) { return 0.0; }
    bool own(out float3 normal) { normal = 0.0; return false; }
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up) { return allArrives(up); }
    float4 mirrored(Lit* lit) { return 0.0; }
    uint stands(Lit* lit) { return 0u; }
    float4 closed() { return 0.0; }
    Come comes(Lit* lit) { return (Come)0; }
#endif
}

#ifdef VIEW_ALL_ROUND
// What of a fill gets to a matte surface of `color` that is `open` to so much of it: what stands in the way is lit by the fill
// too and sends it on, taken to be of the surface's own colour, over and over. That is why the hollows of a red thing are
// red and not grey. Fitted to crowds of balls of four colours lit with seven bounces: 3.4 codes RMS of them, 2.8 to 4.4 by
// the crowd, where the openness alone is 4 to 34 off, too dark.
float3 openByBounces(float open, float3 color) { return open / (1.0 - .9 * saturate(color) * (1.0 - open)); }

static const float kLobeMost = 3.0;
// The places' light at a point, by how near each is: on a surface of that normal to which even light comes from `toward`, the normal
// where all is open, `open` of it, and `keeps` with what stands near sends on; and in a lobe about the way `r`. The rules
// and their numbers hold the least error at thousands of points of six scenes against many rays a point.
void sentBack(AroundLight* c, SentGrid grid, float3 at, float3 normal, float3 toward, float3 r, float open, float3 keeps, out float3 facing, out float3 from) {
    const SentSums sums = sentIn(grid, c, at);
    const float4 red = sums.red, green = sums.green, blue = sums.blue;
    const float3 lacks = sums.lacks;
    const float3 a = float3(red.x, green.x, blue.x), along = float3(dot(red.yzw, toward), dot(green.yzw, toward), dot(blue.yzw, toward));
    const float4 b = float4(1.0, r);
    // What stands near only takes from what would arrive with nothing there, however `toward` leans: a table under a ball doesn't
    // light itself. A lobe seen aslant may find a bright wall where little arrives on the whole, but the places tell four numbers a
    // colour, which don't hold for more than kLobeMost times that. It is cut by one number for the three colours: each by its own,
    // a shadow's floor lost its blue and green. In the bottom of a joint nothing arrives: the places are much larger than what lies
    // about a contact, and would light it as the open table is.
    const float3 whole = max(a + float3(dot(red.yzw, normal), dot(green.yzw, normal), dot(blue.yzw, normal)), 0.0), lifted = keeps / max(open, 1e-4);
    const float reaches = min(open / kFillDeep, 1.0);
    facing = max(min(a + along * lifted - lacks * (1.0 - keeps), whole * lifted), 0.0) * reaches;
    const float3 found = max(float3(dot(red, b), dot(green, b), dot(blue, b)), .1 * a);
    from = found * min(1.0, kLobeMost * lightLuminance(whole) / max(lightLuminance(found), 1e-12)) * reaches;
}

// How much of what stands about a surface is near enough to keep off a fill's light, and by which way that light comes to it.
// Opens is told of all that stands in a sky's way, and without a sky of what does in the fill's, which is near. The near part of
// the first lies about where all of it does.
struct NearBy {
    float share;
    float3 toward;
};
NearBy nearBy(Round round, float3 normal) {
    NearBy o = { 0.0, normal };
    if (round.opens.a.x < .997 * kAllOpen || round.part.w < .997) {
        o.share = saturate((1.0 - round.part.w) / max(1.0 - evenlyOpen(round.opens), 1e-3));
        o.toward += (openToward(round.opens, round.about) - round.about) * o.share;
    }
    return o;
}
float3 skyMirrored(GlintLight c, Scattering s, Lobe lobe, bool fibres = false) {
    const Along widely = { s.normal, 1.0 };
    if (c.picture.color.w > 0.0) return withBounces(lobe.reflected, lobe.bounces) * pictureAlong(c.picture, fibres ? widely : alongLobe(s.normal, s.toEye, s.width));
    return skyLight(s, lobe, c.overhead.rgb, c.horizon.rgb, c.ground.rgb).mirrored;
}
// What a matte surface of `color` gets of the fill and of what surfaces send on.
float3 filled(AroundLight* c, SentGrid sent, Round round, float3 at, float3 normal, float3 color) {
    const float3 keeps = openByBounces(round.part.w, color);
    float3 facing = 0.0, from;
    if (c->overhead.w > 0.0) sentBack(c, sent, at, normal, nearBy(round, normal).toward, normal, round.part.w, keeps, facing, from);
    return c->fill.rgb * keeps + facing;
}

// What a surface mirrors of the whole sky.
float3 skyMirrored(AroundLight* c, bool apart, GlintLight* glints, Scattering s, Lobe lobe, bool fibres = false) {
    if (!apart) return skyLight(s, lobe, c->overhead.rgb, c->horizon.rgb, c->ground.rgb).mirrored;
    return skyMirrored(*glints, s, lobe, fibres);
}

// The sky and the fill, of which what `round` says arrives: of the mirrored part of the sky as much as its lobe finds open. Where
// the shaded normal is not the one that this is told about, the eye is put where that one would mirror it alike.
// `apart`: what of them is mirrored is another light, `glints`. `asked`: mirrorIn's, what rays along the lobe have found, which goes
// before what the openness tells of the mirrored part. `closed`, with a w of 1: the sky that those left out of it what is shut of, where
// `s` is but one place of the pixel that they went out from: by its own, of another colour, a tube would mirror less than nothing of one.
float3 allRound(AroundLight* c, SentGrid sent, bool apart, GlintLight* glints, Scattering s, Lobe lobe, Round round, float4 asked, float4 closed = 0.0, Come come = (Come)0) {
    const float4 part = round.part;
    const float3 even = max(c->overhead.rgb * part.x + c->horizon.rgb * part.y + c->ground.rgb * part.z, 0.0);  // overhead can be below 0 (as_sky)
    const float3 mirrored = skyMirrored(c, apart, glints, s, lobe);
    const NearBy close = nearBy(round, s.normal);
    float3 open = 1.0, glossily = part.w;
    if (round.opens.a.x < .997 * kAllOpen || part.w < .997) {
        const float3 goes = s.normal * (2.0 * dot(s.normal, s.toEye)) - s.toEye, eye = round.about * (2.0 * dot(round.about, goes)) - goes;
        open = mirroredOpen(s.f0, s.width, mul(openFrame(round.about), eye), round.opens.a, round.opens.b, s.f90);
        glossily = 1.0 - .75 * (1.0 - open) * close.share;  // a mirror that has a near thing in the way sees that, which is lit less
    }
    const float3 keeps = openByBounces(part.w, s.diffuse);
    const float3 stated = apart ? glints->fill.rgb : c->fill.rgb;
    float3 fill = c->fill.rgb * keeps, glossy = apart ? stated * glossily * (1.0 - glints->fill.w) : stated * glossily;
    if (c->overhead.w > 0.0) {
        float3 facing, from;
        sentBack(c, sent, s.position, s.normal, close.toward, s.normal * (2.0 * dot(s.normal, s.toEye)) - s.toEye, part.w, keeps, facing, from);
        fill += facing, glossy += from * glossily;
    }
    const LampLight near = evenLight(s, lobe, 1.0);
    float3 shines = come.known ? near.mirrored * come.gloss : mirrored * open + near.mirrored * glossy;
    if (asked.w > 0.0) shines = lerp(shines, max(closed.w > 0.0 ? near.mirrored * (closed.rgb + stated + asked.rgb) : mirrored + near.mirrored * (stated + asked.rgb), 0.0), asked.w);
    return (come.known ? near.diffuse * come.matte : lobe.matte * even + near.diffuse * fill) + shines;
}
#endif

#if defined(VIEW_LAYERS) && defined(VIEW_ALL_ROUND)
// And what lies over the surface sends of the same. The fibres find as much of the sky open as a matte surface does.
float3 allRoundLayers(AroundLight* c, SentGrid sent, bool apart, GlintLight* glints, Over over, Scattering s, Round round, float4 asked, float4 closed = 0.0) {
    float3 light = 0.0;
    if (over.coated > 0.0) light = allRound(c, sent, apart, glints, over.coat, over.coatLobe, round, asked, closed) * (over.coated * over.between);
    if (any(over.fibres.reflected > 0.0)) {
        const float3 whole = openSky(s.normal.z), part = round.part.xyz;
        const float open = saturate((part.x + part.y + part.z) / max(whole.x + whole.y + whole.z, 1e-4));
        light += skyMirrored(c, apart, glints, s, over.fibres, true) * open;
        float3 fill = filled(c, sent, round, s.position, s.normal, s.diffuse);  // as the matte surface under them gets it
        if (apart) fill += (glints->fill.rgb * (1.0 - glints->fill.w) - c->fill.rgb) * round.part.w;
        light += over.fibres.reflected * fill;
    }
    return light;
}
#endif

// What a surface sends: its own light, that of all sides, of which its images let `open` in, and each lamp's as it arrives.
// `flat`: the plane that the pixel lies on. `thing`: whose surface it is, a draw's number.
#ifdef VIEW_LAYERS  // with what lies over it and how its gloss is drawn out
float3 litLight<A : IArriving>(Lit* lit, Scattering bare, Layers layers, float3 flat, float3 env, float open, uint thing, A arriving) {
    const Scattering s = drawnOut(bare, layers);
#else
float3 litLight<A : IArriving>(Lit* lit, Scattering s, float3 flat, float3 env, float open, uint thing, A arriving) {
#endif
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
#ifdef VIEW_ALL_ROUND
    GlintLight* glints = (GlintLight*)(uint64_t(shapes) + uint64_t(kLobeTableBytes));
#endif
#if defined(VIEW_LAYERS) && !defined(VIEW_ALL_ROUND)
    const bool lies = false;  // no view is shaded so: the ways of traced.slang have layers of their own
    Over over = (Over)0;
    over.under = 1.0;
#elif defined(VIEW_LAYERS)  // of a frame whose light from all round is always here
    if (s.widthAlong > 0.0) lobe = drawnLobe(s, (DrawnCell*)(glints + ((lit->kinds & kApart) != 0u ? 1 : 0)));
    const bool lies = layers.any();
    Over over = (Over)0;
    over.under = 1.0;
    const Round from = arriving.around(lit, s.normal.z);
    // What rays have found is a coat's where there is one (mirror.slang), and its own under that as far as it is as smooth.
    const float4 asked = arriving.mirrored(lit);
    float own = 1.0;
    if (lies) {
        over = layersOver(s, layers);
        if (over.coated > 0.0) own = s.widthAlong > 0.0 ? 0.0 : saturate(2.0 - .5 * max(s.width / over.coat.width, over.coat.width / s.width)) * saturate(20.0 * dot(over.coat.normal, s.normal) - 19.0);
    }
    light += allRound(around, lit->sent, (lit->kinds & kApart) != 0u, glints, s, lobe, from, float4(asked.rgb, asked.w * own), arriving.closed(), arriving.comes(lit)) * open;
    if (lies) {
        if (over.coated > 0.0) {
            const LobeTableAt table = { shapes };
            shapeLobe(over.coatLobe, over.coat, table);
        }
        light = light * over.under + allRoundLayers(around, lit->sent, (lit->kinds & kApart) != 0u, glints, over, s, from, asked, arriving.closed()) * open;
    }
#elif defined(VIEW_ALL_ROUND)
    if (round) light += allRound(around, lit->sent, (lit->kinds & kApart) != 0u, glints, s, lobe, arriving.around(lit, s.normal.z), arriving.mirrored(lit), arriving.closed(), arriving.comes(lit)) * open;
#endif
    if (!round) light += evenLight(s, lobe, env * open).total();
#ifdef VIEW_LAYERS
    const bool coats = over.coated > 0.0;
#endif
#ifdef VIEW_ALL_ROUND
    // Of a lamp that a polished surface mirrors its own rays know better what stands before it than the lamp's share does, which is
    // that of the whole lamp: a thing hides it where the mirror shows that thing. A normal that is leant is what they went by too.
    const uint stands = arriving.stands(lit);
#ifdef VIEW_LAYERS
    const Scattering shines = coats ? over.coat : s;
#else
    const Scattering shines = s;
#endif
    const float3 goes = shines.normal * (2.0 * dot(shines.normal, shines.toEye)) - shines.toEye;
#endif
    const PixelOn pixel = pixelOn(lit, s.position, flat);
    uint2 mine = arriving.lamps() & lampsFor(lit, thing);
    mine &= uint2(lit->lamps >= 32u ? ~0u : (1u << lit->lamps) - 1u, lit->lamps >= 64u ? ~0u : lit->lamps > 32u ? (1u << (lit->lamps - 32u)) - 1u : 0u);
    float3 askedBy;  // the normal that the rays went by
    const bool leans = arriving.own(askedBy);
    while (any(mine != 0u)) {
        const uint k = nextLamp(mine);
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k], pixel);
        float2 share = arriving.share(k);
#ifdef VIEW_LAYERS
        float sheer = share.y;  // what lies over it has a normal of its own
        if (leans && lies) sheer *= overOwn(lamps[k], s.position, askedBy, coats ? over.coat.normal : s.normal);
#endif
        if (leans) share *= overOwn(lamps[k], s.position, askedBy, s.normal);
#ifdef VIEW_ALL_ROUND
        const bool asks = stands != 0u && castsShares(lit, k) && lamps[k].flags >> kLampWithinFrom == 0u;
        const float seen = asks ? past(stands, farOff(lamps[k], s.position, goes)) : 1.0;
#endif
#ifdef VIEW_LAYERS
        float3 coat = 0.0;
        const float3 fibres = lies ? layersLight<kLitLamps>(over, s, lamps[k], pixel, coat) : 0.0;
#ifdef VIEW_ALL_ROUND
        coat *= asks ? seen : sheer;
        if (asks && !coats) share.y = seen;
#else
        coat *= sheer;
#endif
        if (one.cosine > 0.0 || any(coat + fibres > 0.0)) light += (one.diffusePart() * share.x + one.mirroredPart() * share.y) * over.under + coat + fibres * sheer;
#else
#ifdef VIEW_ALL_ROUND
        if (asks) share.y = seen;
#endif
        if (one.cosine > 0.0) light += share.x == share.y ? one.total() * share.x : one.diffusePart() * share.x + one.mirroredPart() * share.y;
#endif
    }
    if (uint64_t(lit->thrown.rest) != 0u) light += lobe.matte * arriving.thrown(lit);
    return light;
}
