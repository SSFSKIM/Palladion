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
#endif
#include "around_light.slang"
static const uint kFillPlaces = 64u, kFillSlabs = 64u;  // places at most; slabs of an axis
static const float kFillDeep = .4;  // less open than this, a surface gets of what the places say the less; their numbers are fitted with ir/light.h's kSentDeep
// What the scene's surfaces send back of its lights, as the build measured it (ir's): places in the world, each with what
// arrives there on a surface that faces `way`: for a colour x + dot(yzw, way).
struct FillPlace { float4 red, green, blue, less; };
struct AroundLight {
    float4 overhead, horizon, ground, fill;  // overhead.w: how many places there are; fill.w: how far off things take from the fill
    // Slabs across x, y and z, finer about the middle of the places: slab (asinh((x - middle) finer) - first) slabs.
    float4 middle, finer, first, slabs;
    uint2 near[3u * kFillSlabs];  // by axis, then slab: a bit for each place that reaches there
    float4 at[kFillPlaces];       // w: 1 over the square of how far a place counts
    FillPlace place[kFillPlaces];
};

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
    ManyShares many;        // in the place of `shares`, of a frame of many lamps (kManyLit)
    LitRound around;        // how much of the light from all round arrives
    uint materialRoom;      // records of the next
    uint reach;             // bytes from `camera` to the table of which lamps light what (light/reach.slang); 0: every one all
    uint4* materialRest;    // the records of the surfaces that wear a package's material, by Surface::index and by the pixel
    DescriptorHandle<Texture2D<uint4>> materialFirst;
    uint* moved;            // moved_place.slang's words of the surfaces; null where nothing that shows reads them
    LitMirror mirror;
    uint* throughHeads;     // and those of the see-through fragments that wear one (through.slang): the pixels' heads, the lists'
    ThroughEntry* throughEntries;  // entries and
    uint4* throughLooks;    // a record for each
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
    ManyShares many[2];
    LitRound around[2];
};
static const uint kFrontLit = 1u << 8;  // of Lit::kinds: class 0's, and the next bit class 1's
static const uint kManyLit = 1u << 12;  // of Lit::kinds: the opaque surfaces', and the next bit the FrontLit's
FrontLit* frontOf(Lit* lit) { return (FrontLit*)(uint64_t(lit) - uint64_t(sizeof(FrontLit))); }
// Before that, for the kernel that says what arrives at see-through painted surfaces alone: a Lit for each class, whose surfaces
// and what arrives are the front's.
Lit* litOfFront(Lit* lit, uint glass) { return (Lit*)(uint64_t(frontOf(lit)) - uint64_t(2u - glass) * uint64_t(sizeof(Lit))); }
uint sharesPlace(Lit* lit, uint lamp) { return lamp < 8u ? lampPlace(lit->shares.where[lamp >> 2], lamp) : 0u; }
LampShareAt sharesOf(Lit* lit, uint place) { return shareOf(lit->shares.part[(place - 1u) / 3u], lit->shares.room, place); }
// Of what a surface `at` of pixel `p` scatters (x) and mirrors (y) of a lamp's light how much arrives; 1 of one that does not cast.
bool castsShares(Lit* lit, uint lamp) { return (lit->kinds & kManyLit) != 0u || sharesPlace(lit, lamp) != 0u; }
float2 shareAt(Lit* lit, uint lamp, int2 p, Surface at) {
    if ((lit->kinds & kManyLit) != 0u) {
        const ManyKnown known = manyAt(lit->many, *lit->camera, p, at, surfacePoint(lit->camera, p, at));
        return !at.lit ? 1.0 : hasLamp(known.lamps, lamp) ? known.share(lamp) : 0.0;
    }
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

interface IArriving {
    uint2 lamps();  // those that give it any light, as far as is known
    float2 share(uint lamp);  // of its light that the surface scatters (x) and that it mirrors (y)
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up);
    float4 mirrored(Lit* lit);
#endif
}
struct AllArrives : IArriving {
    uint2 lamps() { return ~0u; }
    float2 share(uint lamp) { return 1.0; }
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up) { return allArrives(up); }
    float4 mirrored(Lit* lit) { return 0.0; }
#endif
}

#ifdef VIEW_ALL_ROUND
// What of a fill gets to a matte surface of `color` that is `open` to so much of it: what stands in the way is lit by the fill
// too and sends it on, taken to be of the surface's own colour, over and over. That is why the hollows of a red thing are
// red and not grey. Fitted to crowds of balls of four colours lit with seven bounces: 3.4 codes RMS of them, 2.8 to 4.4 by
// the crowd, where the openness alone is 4 to 34 off, too dark.
float3 openByBounces(float open, float3 color) { return open / (1.0 - .9 * saturate(color) * (1.0 - open)); }

// Of light that is what is left of larger numbers, and with them of `like`: how much there is, they say, and hardly which colour it is.
// A floor in a green box's shade would be red. So the less of `like` it is, from a half on, the more it has that one's colour.
static float3 sA, sAlong, sLacks, sWhole, sKeeps, sDiffuse, sFacing;
static float sOpen, sRampAt;
static float3 sFrom, sGloss, sRaw, sLobe = 1.0, sShare = 0.0;
float3 hueHeld(float3 left, float3 like) {
    const float much = dot(left, float3(1)), all = max(dot(like, float3(1)), 1e-12);
    return lerp(like * (much / all), left, saturate(2.0 * much / all));
}
// The places' light at a point, by how near each is: on a surface of that normal to which even light comes from `toward`, the normal
// where all is open, `open` of it, and `keeps` with what stands near sends on; and in a lobe that wide about the way `r`. The rules
// and their numbers hold the least error at thousands of points of six scenes against many rays a point.
void sentBack(AroundLight* c, float3 at, float3 normal, float3 toward, float3 r, float width, float open, float3 keeps, out float3 facing, out float3 from) {
    float all = 0.0;
    float4 red = 0.0, green = 0.0, blue = 0.0;
    float3 lacks = 0.0;
    // Of each axis the slab that the point lies in says which places reach there: a handful are in all three.
    const float3 x = (at - c->middle.xyz) * c->finer.xyz, y = sign(x) * log(abs(x) + sqrt(x * x + 1.0));
    const uint3 slab = uint3(clamp((y - c->first.xyz) * c->slabs.xyz, 0.0, float(kFillSlabs - 1u)));
    uint2 left = c->near[slab.x] & c->near[kFillSlabs + slab.y] & c->near[2u * kFillSlabs + slab.z];
    [loop] for (uint half = 0; half < 2u; ++half)
        [loop] for (uint bits = left[half]; bits != 0u; bits &= bits - 1u) {
            const uint k = 32u * half + firstbitlow(bits);
            const float3 d = c->at[k].xyz - at;
            const float t = 1.0 - dot(d, d) * c->at[k].w;
            if (t <= 0.0) continue;
            const FillPlace f = c->place[k];
            const float w = c->at[k].w * t * t * t;
            all += w, red += w * f.red, green += w * f.green, blue += w * f.blue, lacks += w * f.less.rgb;
        }
    if (all == 0.0) {  // beyond them all, where no camera looked when they were made
        [loop] for (uint k = 0; k < uint(c->overhead.w); ++k) {
            const float3 d = c->at[k].xyz - at;
            const float t = 1.0 / (1.0 + dot(d, d) * c->at[k].w), w = c->at[k].w * t * t * t * t;
            const FillPlace f = c->place[k];
            all += w, red += w * f.red, green += w * f.green, blue += w * f.blue, lacks += w * f.less.rgb;
        }
    }
    const float3 a = float3(red.x, green.x, blue.x), along = float3(dot(red.yzw, toward), dot(green.yzw, toward), dot(blue.yzw, toward));
    const float4 b = float4(1.0, r);
    // What stands near only takes from what would arrive with nothing there, however `toward` leans: a table under a ball doesn't
    // light itself. And a lobe finds no more than arrives there on the whole, a narrow one up to twice that. In the bottom of a joint
    // nothing arrives: the places are much larger than what lies about a contact, and would light it as the open table is.
    const float3 whole = max(a + float3(dot(red.yzw, normal), dot(green.yzw, normal), dot(blue.yzw, normal)), 0.0), lifted = keeps / max(open, 1e-4);
    const float reaches = min(open / kFillDeep, 1.0) / all;
    const float form = c->middle.w, one = c->finer.w, two = c->first.w, three = c->slabs.w;
    const float3 mend = max(min(a + along * lifted - lacks * (1.0 - keeps), whole * lifted), 0.0);
    const float3 old = max(a + along * lifted - lacks * (1.0 - keeps), .1 * a * keeps);
    sA = a / all, sAlong = along / all, sLacks = lacks / all, sWhole = whole / all, sOpen = open, sKeeps = keeps;
    from = clamp(float3(dot(red, b), dot(green, b), dot(blue, b)), 0.0, (2.0 - width) * whole);
    facing = mend;
    if (form == 1.0) facing = hueHeld(mend, a * lifted), from = hueHeld(from, a);
    if (form == 2.0) facing = old, from = max(float3(dot(red, b), dot(green, b), dot(blue, b)), .3 * a) / max(min(open / kFillDeep, 1.0), 1e-3);
    if (form == 3.0) {  // the cap opens up from `one` to `two`; one factor for what is taken
        const float cap = 1.0 + 8.0 * smoothstep(one, two, open);
        const float3 sent = max(a + along, .1 * a) * lifted;
        const float some = dot(min(a + along * lifted, whole * lifted * cap) - lacks * (1.0 - keeps) * three, float3(1)), total = dot(sent, float3(1));
        facing = sent * max(some / max(total, 1e-12), 0.0);
    }
    if (form >= 4.0 && form < 8.0) {  // all by one number for the three: `one`: the least of the mirrored part, `two`: how the cap opens, `three`: where a lobe is a matte's
        const float3 weigh = float3(.2627, .678, .0593);
        const float3 sent = max(a + along * lifted, .1 * a * lifted);
        const float has = dot(sent, weigh), most = dot(whole * lifted, weigh), less = dot(lacks * (1.0 - keeps), weigh);
        const float3 even = sent * (max(min(has - less, most), 0.0) / max(has, 1e-12));
        if (form == 4.0) facing = even;
        if (form == 5.0) facing = whole * lifted * (max(min(has - less, most), 0.0) / max(most, 1e-12));  // of the colour of what it gets with nothing near
        const float3 found = max(float3(dot(red, b), dot(green, b), dot(blue, b)), one * a);
        const float some = dot(found, weigh), top = two > 0.0 ? two * dot(whole, weigh) : lerp((2.0 - width) * dot(whole, weigh), some, smoothstep(.4, .9, open));
        from = lerp(found * min(1.0, top / max(some, 1e-12)), facing, smoothstep(.6, 1.0, width));
    }
    sFrom = from / all, sRaw = float3(dot(red, b), dot(green, b), dot(blue, b)) / all;
    facing *= reaches, from *= reaches;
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
// What a matte surface of `color` gets of the fill and of what surfaces send on.
float3 filled(AroundLight* c, Round round, float3 at, float3 normal, float3 color) {
    const float3 keeps = openByBounces(round.part.w, color);
    float3 facing = 0.0, from;
    if (c->overhead.w > 0.0) sentBack(c, at, normal, nearBy(round, normal).toward, normal, 1.0, round.part.w, keeps, facing, from);
    return c->fill.rgb * keeps + facing;
}

// The sky and the fill, of which what `round` says arrives: of the mirrored part of the sky as much as its lobe finds open. Where
// the shaded normal is not the one that this is told about, the eye is put where that one would mirror it alike.
// `apart`: what of them is mirrored is another light, `glints`. `asked`: mirrorIn's, what rays along the lobe have found, which goes
// before what the openness tells of the mirrored part.
float3 allRound(AroundLight* c, bool apart, GlintLight* glints, Scattering s, Lobe lobe, Round round, float4 asked) {
    const float4 part = round.part;
    const float3 even = c->overhead.rgb * part.x + c->horizon.rgb * part.y + c->ground.rgb * part.z;
    const float3 mirrored = skyLight(s, lobe, apart ? glints->overhead.rgb : c->overhead.rgb, apart ? glints->horizon.rgb : c->horizon.rgb, apart ? glints->ground.rgb : c->ground.rgb).mirrored;
    const NearBy close = nearBy(round, s.normal);
    float3 open = 1.0, glossily = part.w;
    if (round.opens.a.x < .997 * kAllOpen || part.w < .997) {
        const float3 goes = s.normal * (2.0 * dot(s.normal, s.toEye)) - s.toEye, eye = round.about * (2.0 * dot(round.about, goes)) - goes;
        open = mirroredOpen(s.f0, s.width, mul(openFrame(round.about), eye), round.opens.a, round.opens.b, s.f90);
        glossily = saturate(1.0 - (c->middle.w >= 4.0 && c->middle.w < 8.0 ? c->slabs.w : .75) * (1.0 - open) * close.share), sLobe = open, sShare = close.share;  // a mirror that has a near thing in the way sees that, which is lit less
    }
    const float3 keeps = openByBounces(part.w, s.diffuse);
    const float3 stated = apart ? glints->fill.rgb : c->fill.rgb;
    float3 fill = c->fill.rgb * keeps, glossy = stated * glossily;
    if (c->overhead.w > 0.0) {
        float3 facing, from;
        sentBack(c, s.position, s.normal, close.toward, s.normal * (2.0 * dot(s.normal, s.toEye)) - s.toEye, s.width, part.w, keeps, facing, from);
        fill += facing, glossy += from * glossily, sFacing = facing;
    }
    const LampLight near = evenLight(s, lobe, 1.0);
    sDiffuse = near.diffuse;
    float3 shines = mirrored * open + near.mirrored * glossy;
    if (asked.w > 0.0) shines = lerp(shines, max(mirrored + near.mirrored * (stated + asked.rgb), 0.0), asked.w);
    sGloss = shines;
    return lobe.matte * even + near.diffuse * fill + shines;
}
#endif

#ifdef VIEW_LAYERS
// And what lies over the surface sends of the same. The fibres find as much of the sky open as a matte surface does.
float3 allRoundLayers(AroundLight* c, bool apart, GlintLight* glints, Over over, Scattering s, Round round, float4 asked) {
    float3 light = 0.0;
    if (over.coated > 0.0) light = allRound(c, apart, glints, over.coat, over.coatLobe, round, asked) * (over.coated * over.between);
    if (any(over.fibres.reflected > 0.0)) {
        const float3 whole = openSky(s.normal.z), part = round.part.xyz;
        const float open = saturate((part.x + part.y + part.z) / max(whole.x + whole.y + whole.z, 1e-4));
        light += skyLight(s, over.fibres, apart ? glints->overhead.rgb : c->overhead.rgb, apart ? glints->horizon.rgb : c->horizon.rgb, apart ? glints->ground.rgb : c->ground.rgb).mirrored * open;
        float3 fill = filled(c, round, s.position, s.normal, s.diffuse);  // as the matte surface under them gets it
        if (apart) fill += (glints->fill.rgb - c->fill.rgb) * round.part.w;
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
#ifdef VIEW_LAYERS  // of a frame whose light from all round is always here
    if (s.widthAlong > 0.0) lobe = drawnLobe(s, (DrawnCell*)(glints + ((lit->kinds & kApart) != 0u ? 1 : 0)));
    const bool lies = layers.any();
    Over over = (Over)0;
    over.under = 1.0;
    const Round from = arriving.around(lit, s.normal.z);
    // What rays have found is a coat's where there is one (mirror.slang), and its own under that as far as it is as smooth.
    const float4 asked = arriving.mirrored(lit);
    float own = s.widthAlong > 0.0 ? 0.0 : 1.0;
    if (lies) {
        over = layersOver(s, layers);
        if (over.coated > 0.0) own *= saturate(2.0 - .5 * max(s.width / over.coat.width, over.coat.width / s.width)) * saturate(20.0 * dot(over.coat.normal, s.normal) - 19.0);
    }
    light += allRound(around, (lit->kinds & kApart) != 0u, glints, s, lobe, from, float4(asked.rgb, asked.w * own)) * open;
    if (lies) {
        if (over.coated > 0.0) {
            const LobeTableAt table = { shapes };
            shapeLobe(over.coatLobe, over.coat, table);
        }
        light = light * over.under + allRoundLayers(around, (lit->kinds & kApart) != 0u, glints, over, s, from, asked) * open;
    }
#elif defined(VIEW_ALL_ROUND)
    if (round) light += allRound(around, (lit->kinds & kApart) != 0u, glints, s, lobe, arriving.around(lit, s.normal.z), arriving.mirrored(lit)) * open;
#endif
    if (!round) light += evenLight(s, lobe, env * open).total();
    const PixelOn pixel = pixelOn(lit, s.position, flat);
    uint2 mine = arriving.lamps() & lampsFor(lit, thing);
    mine &= uint2(lit->lamps >= 32u ? ~0u : (1u << lit->lamps) - 1u, lit->lamps >= 64u ? ~0u : lit->lamps > 32u ? (1u << (lit->lamps - 32u)) - 1u : 0u);
    while (any(mine != 0u)) {
        const uint k = nextLamp(mine);
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k], pixel);
        const float2 share = arriving.share(k);
#ifdef VIEW_LAYERS
        const float3 above = lies ? layersLight<kLitLamps>(over, s, lamps[k], pixel) : 0.0;
        if (one.cosine > 0.0 || any(above > 0.0)) light += (one.diffusePart() * share.x + one.mirroredPart() * share.y) * over.under + above * share.y;
#else
        if (one.cosine > 0.0) light += share.x == share.y ? one.total() * share.x : one.diffusePart() * share.x + one.mirroredPart() * share.y;
#endif
    }
#ifdef VIEW_ALL_ROUND
    // Form 100 + 3 t + colour: one number, twenty stops of it from 2^-14 on, as a grey of ten from 2^-8 on; 99: a ramp of those across 480 pixels.
    if (around->middle.w >= 99.0) {
        const int what = int(around->middle.w) - 100;
        const float3 all[9] = { sA, sAlong, -sAlong, sLacks, sWhole, sKeeps, sDiffuse, sFacing, light };
        const float value = what < 0 ? 0.0 : what > 30 ? (what > 42 ? sShare : what > 39 ? sLobe : what > 36 ? sRaw : what > 33 ? sGloss : sFrom)[(what - 31) % 3] : what == 30 ? sOpen : what >= 27 ? max(-sLacks[what - 27], 0.0) : all[what / 3][what % 3];
        return exp2(10.0 * (what < 0 ? frac(sRampAt / 480.0) : saturate((log2(max(value, 1e-9)) + 14.0) / 20.0)) - 8.0);
    }
#endif
    return light;
}
