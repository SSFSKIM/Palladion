//! targets spirv
// What is seen in a view's clear solids (scene::Clear), by rays that go on at every face both ways, mirrored and bent, the strongest
// first, as many as a frame allows (cpp/render/clear/clear.h says what goes in and comes out; the study that found this form and
// measured it against exact pictures: docs/doperpowers/ledgers/2026-12-25-3d-picture-study-14-clear-solids.md).
//
// A way ends on a thing that isn't clear, on a lamp or on the sky. Of a thing that the view shows it takes the light that arrives there from the
// view, which has it; of any other that light is worked out where the way met it. What a frame's rays leave over takes the
// body's own fill: what comes to its surface from outside, a + b . d for each colour, found by a few hundred rays of its own and not from the picture.
// A way that brings little is followed by one of four neighbours for all of them. Where the pixels about one end elsewhere than it
// does, it asks at more of its places.
//
//   csBodies  a record of each clear solid
//   csSeen    the light that arrives at the view's first surfaces, and what they show
//   csSofter  that picture softer and softer, for dull faces and for what is seen small
//   csFill    each solid's fill
//   csFirst   the pixels that show something clear are listed, each by its first surface: one of four at first
//   csFollow  and followed
//   csBetween the others are listed too, but for those that lie between ways which went through the same faces and end on the same thing: such a
//             one's way ends between theirs, and has what the view shows there
//   csFollow  and followed
//   csAgain   those that ended elsewhere than their neighbours do are listed at more places, and the pixels' other surfaces
//   csFollow  and followed
//   csMissed  the ends that the view doesn't show
//   csJoin    what neighbours have found is shared, and each surface has its light
#define CLEAR_SCENE table()->scene
#define MET_ROWS table()->rows
#define MOVED_OF table()->moved
#include "clear_solids.slang"

struct SeenAt {        // a pixel's first surface: how much arrives, over what a white matte one would send of it
    uint2 lamps;       // threeOf; its fourth number how much of the lamps' light arrives, for what a thing mirrors of them
    uint2 round;       // threeOf; its fourth how much of what it shows is mirrored, by its brightness
    float z;           // 0: there is none that is lit
    uint draw, normal; // the triangle's own, octahedral, 16 bits an axis
};
struct Missed { float3 from; float far; float3 way; uint to; uint2 through; };  // an end that the view doesn't show, and where its light goes; through: threeOf, and beside it its solid and from the 10th bit on the index of the one that it lies in, 0 for none
// Where in the picture a pixel's strongest way ends, how much it brings from there, and what light that is in all; and whose place it is, in 15 bits.
// 1: it ends on something even; 0: on what the view doesn't show, and then its light isn't here. kOffMetal: a metal had bent it, as it likes.
struct Main {
    float2 at; float3 through, light; uint draw;
    float gloss;               // how much of the light is mirrored there, by its brightness, before `through`
    __init(MainKept k) { at = k.at, through = threeOf(k.through), light = threeOf(k.light), draw = k.through.y >> 16, gloss = h2f(k.light.y >> 16); }
    __init() { at = 0.0, through = light = 0.0, draw = 0u, gloss = 0.0; }
    MainKept kept() { const MainKept k = { at, threeAnd(through, draw), threeAnd(light, f2h(gloss)) }; return k; }
};
struct MainKept { float2 at; uint2 through, light; };
// Three numbers of 16 bits, and 16 more beside them. (No device is asked for halves of its own.)
uint2 threeAnd(float3 v, uint beside) { return uint2(packHalf2(v.x, v.y), f2h(v.z) | beside << 16); }
float3 threeOf(uint2 w) { return float3(unpackHalf2(w.x), h2f(w.y & 0xffffu)); }
static const uint kOffMetal = 0x8000u;
struct ClearTable {
    uint4* frontRest;  // the solids' nearest surfaces, Surfaces
    uint4* seenRest;   // the opaque things'
    uint4* roundRest;
    uint2* mirrorRest;
    uint2* rest;       // the product's
    DescriptorHandle<Texture2D<uint2>> frontK, frontS, seenK, seenS;
    DescriptorHandle<Texture2D<uint>> frontMore, seenMore;
    DescriptorHandle<Texture2D<float4>> part, a, b, mirror, thrown;
    DescriptorHandle<WTexture2D<float4>> light;
    DescriptorHandle<WTexture2D<uint>> stands;
    Things scene;      // all that a view shows
    uint roundRoom, mirrorRoom, room;  // records of theirs
    uint has;          // 1: roundRest and what goes with it, 2: mirror, 4: thrown
    uint roundSize;    // LitRound's, and its knots
    LampShares shares;
    ManyShares many;   // the same of a frame of many lamps, 8 of `has`
    uint4* knots;
    uint64_t* rows;
    uint* moved;       // where the view's hits were moved to (moved_place.slang), or null
    SentGrid sent;     // what the scene's surfaces send on, where the AroundLight says that there is some
};
// The counts before the lists: how many the first one has, the second, and the ends that were missed; how many of `rest` there are; and then
// how many of each are held; and last how many rays each of the two lists has sent, for whoever asks what a frame costs, how many of the first
// list csFirst has put there, and how many pixels lie between.
static const uint kHead = 12u, kSent = 8u, kBegun = 10u, kBetweens = 11u, kMissedCount = 2u, kRestCount = 3u, kRooms = 4u;
struct Clear {
    ClearFrame* frame;
    Shaded* shaded;
    ClearTable* table;
    uint* lists;       // kHead words, the first list with `pixels`, the second with `listed`
    Body* bodies;
    SeenAt* seen;
    uint* soft;        // two words a cell: the picture as it is shown, then each level of half the size
    float4* fills;     // kFills a solid
    uint* sums;        // Slots, in kUnits of light
    Missed* missed;
    uint* ends;        // two words a pixel: what its first place ended on, 0: it shows nothing clear; and its place in the first list
    MainKept* mains;       // by the first list
    uint* groups;      // three words for each of the lists, and one between: its dispatch
    uint pass;         // csSofter's level, csFollow's and csGroups' list
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Clear> g;

ClearTable* table() { return g.table; }
LobeTableAt lobes() {
    LobeTableAt o = { (uint4*)(sky() + g.frame->sky) };
    return o;
}
Lobe shapedLobe(Scattering s) {
    Lobe o = lobeOf(s);
    if (g.frame->shaped != 0u) shapeLobe(o, s, lobes());
    return o;
}
Surfaces fronts() { Surfaces o = { table()->frontRest, table()->frontK, table()->frontS, table()->frontMore }; return o; }
Surfaces opaque() { Surfaces o = { table()->seenRest, table()->seenK, table()->seenS, table()->seenMore }; return o; }

// ---- sums ---------------------------------------------------------------------------------------------------------------
// Whole numbers, so that they are the same in whatever order they come in. By the pixels' places in the first list, three words each: the first
// surface's first place; its other places; what the ways that are shared brought at the first place, at the others. Then the pixels' other
// surfaces, by their records' places.
static const float kUnits = 16384.0;
static const uint kOwn = 0u, kOthers = 1u, kShared = 2u, kSharedOthers = 3u, kSums = 4u;
uint sumAt(uint of, uint slot) { return (of * g.frame->pixels + slot) * 3u; }
uint sumOfOther(uint index) { return (kSums * g.frame->pixels + index) * 3u; }
void addTo(uint at, float3 light) {
    const uint3 v = uint3(clamp(light, 0.0, 60000.0) * kUnits + 0.5);
    if (v.x != 0u) InterlockedAdd(g.sums[at], v.x);
    if (v.y != 0u) InterlockedAdd(g.sums[at + 1u], v.y);
    if (v.z != 0u) InterlockedAdd(g.sums[at + 2u], v.z);
}
float3 sumIn(uint at) { return float3(g.sums[at], g.sums[at + 1u], g.sums[at + 2u]) / kUnits; }

// ---- the light -----------------------------------------------------------------------------------------------------------

float3 skyFrom(GlintLight* c, float3 way) { return g.frame->sky == 0u ? SHADED->step[0].env.rgb : skyRadiance(way.z, c->overhead.rgb, c->horizon.rgb, c->ground.rgb); }
float3 skyOver(float3 way) { return skyFrom((GlintLight*)sky(), way); }  // what a matte thing gets of the sky
// And what a way finds that has been mirrored.
float3 skyAlong(float3 way) {
    if (g.frame->sky != 0u && mirrorsAnother() && glints()->picture.color.w > 0.0) {
        const Along one = { way, 1e5 };  // a sixth of a degree
        return pictureAlong(glints()->picture, one);
    }
    return skyFrom(glints(), way);
}
// What a way finds that no face has mirrored and that ends on nothing: what the eye sees there, the flat background or a sky's picture, as far
// as the view shows it; past the view's edge it is the sky that lights the scene.
float3 beyond(float3 way) {
    if (g.frame->picture == 0u) return g.frame->behind;
    const float3 at = inPicture(camera()->origin + way);
    if (camera()->perspective != 0.0 && at.z > 0.0 && inside(at.xy)) {
        const uint p = pixelOf(int2(at.xy));
        if (g.seen[p].draw == g.frame->picture - 1u && g.soft[2u * p + 1u] >> 16 != 0u) return unpackHalf4(uint2(g.soft[2u * p], g.soft[2u * p + 1u])).rgb;
    }
    return skyAlong(way);
}
// What things about a place send on to a matte surface there, as the build has measured it, and the stated fill, with nothing in the way.
float3 fillAbout(float3 at, float3 normal) {
    if (g.frame->sky == 0u) return 0.0;
    float3 facing = 0.0, from;
    if (sky()->overhead.w > 0.0) sentBack(sky(), table()->sent, at, normal, normal, normal, 1.0, 1.0, facing, from);
    return sky()->fill.rgb + facing;
}
// A lamp as a way can meet it: one without a size is as large as the real sun, or as a thumb far off.
Lamp metAs(uint k, float3 from) {
    Lamp l = lamps()[k];
    if (l.kind == kLampDirectional) l.kind = kLampSun, l.size = 0.00465;
    if (l.kind == kLampSphere) l.size = max(l.size, 0.002 * length(l.at - from));
    return l;
}
#ifdef VIEW_DULL
// A lobe of slopes (GGX) as two normal ones: how wide the core and the skirt are, in its width, and the skirt's part.
static const float kCore = 1.0, kSkirt = 3.5, kPart = 0.4;
float errorSum(float x) { const float a = abs(x), t = 1.0 / (1.0 + a * (0.278393 + a * (0.230389 + a * (0.000972 + a * 0.078108)))); return sign(x) * (1.0 - t * t * t * t); }
// How much of a normal lobe about a way falls on a lamp, and how far off that is.
float lobeOnLamp(Lamp l, float3 at, float3 way, float foot, float wide, out float reach) {
    reach = 1e30;
    if (l.kind == kLampSun) {
        const float c = dot(way, l.at), r = l.size;
        return c <= 0.0 ? 0.0 : r * r / (r * r + 2.0 * wide * wide) * exp(-(1.0 - c * c) / (r * r + 2.0 * wide * wide));
    }
    if (l.kind == kLampSphere) {
        const float3 to = l.at - at;
        reach = dot(to, way);
        if (reach <= 0.0) return 0.0;
        const float3 off = way * reach - to;
        const float s = foot + wide * reach, r2 = l.size * l.size, all = r2 + 2.0 * s * s;
        return r2 / all * exp(-dot(off, off) / all);
    }
    const float3 across = cross(l.x, l.y);
    const float along = dot(way, across);
    if (abs(along) < 1e-3 * length(across) || !shinesTo(l, way)) return 0.0;
    reach = dot(l.at - at, across) / along;
    if (reach <= 0.0) return 0.0;
    const float3 q = at + way * reach - l.at;
    const float s = max(foot + wide * reach, 1e-6 * reach) * sqrt(2.0), x = length(l.x), y = length(l.y), u = dot(q, l.x) / x, v = dot(q, l.y) / y;
    return 0.25 * (errorSum((x - u) / s) + errorSum((x + u) / s)) * (errorSum((y - v) / s) + errorSum((y + v) / s));
}
float3 lampShines(Lamp l, float3 from) { return l.kind == kLampSun ? sunRadiance(l) : l.kind == kLampSphere ? ballFrom(l, from).radiance : l.light; }
#endif
// How much of a lamp's light comes to a place straight through the solids on its way, unbent: by what their faces let by and their
// bodies leave.
float3 straightThrough(float3 from, float3 way, float reach, uint moment) {
    float3 left = 1.0;
    float t = 0.0, before = 0.0;
    Held in = { kNone };
    [loop] for (uint k = 0; k < 12u; ++k) {
        const Hit h = firstOn(from, way, t, reach, moment);
        if (h.far >= 1e9) break;
        const uint which = solidOf(h.draw);
        if (which == ~0u) return 0.0;
        const Body b = g.bodies[which];
        const Face s = faceOf(b, h.triangle, h.corner, h.placed, -way);
        Held then = in;
        if (s.within) in = in.with(which, b.rank), then = in.without(which); else then = in.with(which, b.rank);
        const uint here = in.rules(), there = then.rules();
        if (here != kNobody) left *= exp(-g.bodies[here].absorbs * (h.far - before));
        if (here != there) {
            const float eta = (here == kNobody ? 1.0 : g.bodies[here].ior) / (there == kNobody ? 1.0 : g.bodies[there].ior);
            left *= 1.0 - mirroredShare(abs(dot(s.flat, way)), min(eta, 1.0 / eta));
        }
        in = then, before = h.far, t = h.far * 1.000002 + 1e-6;
    }
    return left;
}
// What the bodies on a way leave of light, their faces apart, up to the first thing that isn't clear.
float3 leftStraight(float3 from, float3 way, uint moment) {
    float3 left = 1.0;
    float t = 0.0, before = 0.0;
    Held in = { kNone };
    [loop] for (uint k = 0; k < 12u; ++k) {
        const Hit h = firstOn(from, way, t, 1e6, moment);
        if (h.far >= 1e9) break;
        const uint which = solidOf(h.draw);
        if (which == ~0u) break;
        const Body b = g.bodies[which];
        const Face s = faceOf(b, h.triangle, h.corner, h.placed, -way);
        Held then = in;
        if (s.within) in = in.with(which, b.rank), then = in.without(which); else then = in.with(which, b.rank);
        if (in.rules() != kNobody) left *= exp(-g.bodies[in.rules()].absorbs * (h.far - before));
        in = then, before = h.far, t = h.far * 1.000002 + 1e-6;
    }
    return left;
}
// What a met thing sends on of the lamps' light, each asked by a ray where it brings a fiftieth of all.
float3 fromLamps(Met m, uint draw, uint moment) {
    const Lobe lobe = shapedLobe(m.s);
    const uint2 mine = lampsFor(draw);
    float whole = 0.0;
    for (uint k = 0; k < g.frame->lamps; ++k)
        if (hasLamp(mine, k)) { const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]); if (one.cosine > 0.0) whole += bright(one.total()); }
    float3 light = 0.0;
    for (uint k = 0; k < g.frame->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]);
        if (one.cosine <= 0.0) continue;
        const float3 all = one.total();
        if (bright(all) < 0.02 * whole) continue;
        if (!hasLamp(g.frame->casting, k)) { light += all; continue; }
        const LampWay to = lampWay(lamps()[k], m.from, 0.5);
        if (dot(to.way, m.s.normal) <= 0.0) continue;
        const float under = dot(to.way, m.flat);
        light += all * straightThrough(m.from, under < 0.0 ? normalize(to.way - m.flat * under) : to.way, to.far * 0.9999, moment);
    }
    return light;
}

// ---- the view -------------------------------------------------------------------------------------------------------------

// Where a place is in the picture, in pixels, and how far along the camera's axis.
float3 inPicture(float3 at) {
    const SurfaceCamera v = *camera();
    const float3 to = at - v.origin, n = cross(v.across, v.down);
    if (v.perspective == 0.0) {
        const float depth = dot(to, n) / dot(v.ahead, n);
        const float3 aside = to - v.ahead * depth;
        return float3(dot(aside, v.across) / dot(v.across, v.across), dot(aside, v.down) / dot(v.down, v.down), depth);
    }
    const float depth = dot(to, n) / dot(v.ahead, n);
    const float3 aside = to / depth - v.ahead;
    return float3(dot(aside, v.across) / dot(v.across, v.across), dot(aside, v.down) / dot(v.down, v.down), depth);
}
bool inside(float2 p) { return all(p >= 0.0) && all(p < float2(size())); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csSeen(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const uint at = pixelOf(p);
    SeenAt o = {};
    float4 shows = 0.0;
    const Surfaces all = opaque();
    if (surfaceCount(all, p) != 0u) {
        const Surface f = surfaceAt(all, p, 0u);
        o.draw = drawOf(SHADED, f.triangle), o.normal = octahedral(f.flat, 16);
        Look d;
        bool leans, alone;
        float open;
        const Scattering s = scatteringOf(camera(), nullptr, f, p, d, leans, open, alone);
        if (f.lit) {
            o.z = f.depth;
            Lobe lobe = shapedLobe(s);
            const float3 matte = lobe.matte;
            lobe.matte = 1.0;
            const uint2 mine = lampsFor(o.draw);
            float3 lit = 0.0, whole = 0.0, glint = 0.0;
            const bool many = (table()->has & 8u) != 0u;
            ManyKnown known = {};
            if (many) known = manyAt(table()->many, *camera(), p, f, s.position);
            for (uint k = 0; k < g.frame->lamps; ++k) {
                if (!hasLamp(mine, k)) continue;
                const LampLight one = lampLight<kLitLamps>(s, lobe, lamps()[k]);
                if (one.cosine <= 0.0) continue;
                float2 arrives = 1.0;
                if (many) arrives = hasLamp(known.lamps, k) ? known.share(k) : float2(0.0);
                else if (hasLamp(g.frame->casting, k) && (table()->has & 16u) != 0u) {
                    const uint place = lampPlace(g.frame->casts[k >> 2], k);
                    arrives = shareOf(table()->shares.part[(place - 1u) / 3u], table()->shares.room, place).at(p, f);
                }
                whole += one.diffusePart(), lit += one.diffusePart() * arrives.x, glint += one.mirroredPart() * arrives.y;
            }
            const float share = bright(whole) > 0.0 ? saturate(bright(lit) / bright(whole)) : 0.0;
            if ((table()->has & 4u) != 0u) lit += table()->thrown.Load(int3(p, 0)).rgb;
            float3 round, sheen;
            if (g.frame->sky != 0u) {
                AroundLight* c = sky();
                const LitRound from = { table()->roundRest, table()->part, table()->a, table()->b, (table()->has & 1u) != 0u ? table()->roundRoom : 0u, table()->roundSize, table()->knots };
                Round about = allArrives(s.normal.z);
                if ((table()->has & 1u) != 0u) about = roundIn(from, p, f, leans, s.normal.z);
                LitMirror mirror;  // who mirrors for solids says nothing of `stands`
                mirror.rest = table()->mirrorRest, mirror.first = table()->mirror, mirror.room = table()->mirrorRoom;
                float4 asked = 0.0;
                if ((table()->has & 2u) != 0u) asked = mirrorIn(mirror, p, f);
                round = c->overhead.rgb * about.part.x + c->horizon.rgb * about.part.y + c->ground.rgb * about.part.z + filled(c, table()->sent, about, s.position, s.normal, s.diffuse);
                sheen = allRound(c, table()->sent, mirrorsAnother(), glints(), s, lobe, about, asked) - round;
            } else {
                round = SHADED->step[0].env.rgb, sheen = evenLight(s, lobe, round).mirroredPart();
            }
            round *= open, sheen *= open;
            o.lamps = threeAnd(lit, f2h(share)), o.round = threeAnd(round, f2h(bright(glint + max(sheen, 0.0))));
            shows = float4(s.emitted + matte * (lit + round) + glint + max(sheen, 0.0), 1.0);
        } else {
            shows = float4(ownLight(chunkOf(SHADED, f.triangle).looks) ? d.base.rgb : toLight(d.base.rgb), 1.0);
        }
    }
    g.seen[at] = o;
    const uint2 kept = packHalf4(min(shows, 6e4));
    g.soft[2u * at] = kept.x, g.soft[2u * at + 1u] = kept.y;
}
uint2 packHalf4(float4 v) { return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }
float4 unpackHalf4(uint2 w) { return float4(unpackHalf2(w.x), unpackHalf2(w.y)); }

static const uint kLevels = 8u;
uint2 levelSize(uint l) { return l == 0u ? size() : (size() >> l) + 1u; }
uint levelAt(uint l) { uint at = 0u; [loop] for (uint k = 0; k < l; ++k) { const uint2 n = levelSize(k); at += n.x * n.y; } return at; }
float4 cellOf(uint l, uint from, int2 x) {
    const int2 n = int2(levelSize(l));
    x = clamp(x, int2(0), n - 1);
    const uint at = 2u * (from + uint(x.y * n.x + x.x));
    return unpackHalf4(uint2(g.soft[at], g.soft[at + 1u]));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csSofter(uint3 t : SV_DispatchThreadID) {
    const uint2 n = levelSize(g.pass);
    if (any(t.xy >= n)) return;
    const uint from = levelAt(g.pass - 1u);
    float4 sum = 0.0;
    [ForceUnroll] for (int y = 0; y < 2; ++y) [ForceUnroll] for (int x = 0; x < 2; ++x) {
        // What lies past the picture's edge shows nothing.
        const int2 q = int2(t.xy) * 2 + int2(x, y);
        if (all(q < int2(levelSize(g.pass - 1u)))) sum += 0.25 * cellOf(g.pass - 1u, from, q);
    }
    const uint at = 2u * (levelAt(g.pass) + t.y * n.x + t.x);
    const uint2 kept = packHalf4(sum);
    g.soft[at] = kept.x, g.soft[at + 1u] = kept.y;
}
// The view's light about a place, as a normal lobe of `r` pixels sees it; w: how much of that the view shows.
float4 softly(float2 q, float r) {
    const float l = clamp(log2(max(r, 0.5) / 0.5), 0.0, float(kLevels - 1u));
    const uint low = uint(l);
    float4 o = 0.0;
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) {
        const uint at = min(low + k, kLevels - 1u), from = levelAt(at);
        const float2 c = q / float(1u << at) - 0.5, f = frac(c);
        const int2 x = int2(floor(c));
        o += lerp(lerp(cellOf(at, from, x), cellOf(at, from, x + int2(1, 0)), f.x), lerp(cellOf(at, from, x + int2(0, 1)), cellOf(at, from, x + int2(1, 1)), f.x), f.y) * (k == 0u ? 1.0 - frac(l) : frac(l));
    }
    return o;
}

// ---- a solid's fill ------------------------------------------------------------------------------------------------------

static const uint kFillThreads = 64u, kFillEach = 4u;
groupshared float4 gWay[kFillThreads * kFillEach];   // the way, and whether it counts
groupshared float3 gCame[kFillThreads * kFillEach];
groupshared float4 gStood[kFillThreads * kFillEach];  // what the way ended on: its normal, and whether it is lit; and what light it gets from all round
groupshared float3 gRound[kFillThreads * kFillEach];
groupshared float3 gShone[kFillThreads][4];           // the lamps' light, over all ways and by the axes
groupshared float3 gLeft[kFillThreads];               // what the bodies leave of light that goes straight through all of them
// A solid's fill in three parts, each as a + b . d, four numbers a colour: what comes to it from all round but for the lamps, by the way; what
// the things about it get from all round, by their normals; and what comes from the lamps, spread out as far as that goes;
// beside the last, a channel each, what the bodies leave of what goes through them.
static const uint kFills = 12u, kGets = 4u, kShone = 8u;
// The least squares of a + b . d, held to a little where the ways that count leave a direction open.
void fitted(uint to_, bool stood) {
    float4 rows[4] = { float4(1e-3, 0, 0, 0), float4(0, 2.0, 0, 0), float4(0, 0, 2.0, 0), float4(0, 0, 0, 2.0) };
    float3 to[4] = { 0.0, 0.0, 0.0, 0.0 };
    [loop] for (uint n = 0; n < kFillThreads * kFillEach; ++n) {
        const float4 by = stood ? gStood[n] : gWay[n], w = float4(1.0, by.xyz);
        if (by.w == 0.0) continue;
        const float3 light = stood ? gRound[n] : gCame[n];
        [ForceUnroll] for (uint i = 0; i < 4u; ++i) rows[i] += w[i] * w, to[i] += w[i] * light;
    }
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) {
        const float by = 1.0 / rows[i][i];
        rows[i] *= by, to[i] *= by;
        [ForceUnroll] for (uint j = 0; j < 4u; ++j) if (j != i) { const float of = rows[j][i]; rows[j] -= of * rows[i], to[j] -= of * to[i]; }
    }
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) g.fills[to_ + i] = float4(to[i], 0.0);
}
[shader("compute")]
[numthreads(kFillThreads, 1, 1)]
void csFill(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    const uint which = group.x;
    if (which >= g.frame->count) return;
    const Solid s = ((Solid*)(words() + g.frame->solids))[which];
    const Body b = g.bodies[which];
    const Placed place = placeOf(chunkOf(SHADED, (words() + g.frame->things)[3u * s.draw]));
    const float3x4 placed = float3x4(place.x.x, place.y.x, place.z.x, place.at.x, place.x.y, place.y.y, place.z.y, place.at.y, place.x.z, place.y.z, place.z.z, place.at.z);
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) gShone[thread][i] = 0.0;
    gLeft[thread] = 1.0;
    [loop] for (uint k = 0; k < kFillEach; ++k) {
        const uint n = thread * kFillEach + k;
        gStood[n] = 0.0, gRound[n] = 0.0;
        uint seed = mixed(n + 1u);
        const uint triangle = min(uint(unit(seed) * float(s.triangles)), s.triangles - 1u);
        float2 u = float2(unit(seed = mixed(seed)), unit(seed = mixed(seed)));
        if (u.x + u.y > 1.0) u = 1.0 - u;
        Face f = faceOf(b, triangle, u, placed, 0.0);  // 0: as it is
        // The ways lie evenly in all, half of them outwards.
        const float z = (float(n) + 0.5) / float(kFillThreads * kFillEach), turn = 2.39996323 * float(n), side = sqrt(1.0 - z * z);
        const float3 way = normalize(mul(float3(side * cos(turn), side * sin(turn), z), axesAbout(f.flat)));
        const float3 from = f.at + f.flat * (2.0 * slack(f.at));
        const Hit h = firstOn(from, way, 0.0, 1e6, g.frame->moment);
        float3 light = skyAlong(way);
        if (k == 0u) {
            gLeft[thread] = leftStraight(f.at - f.flat * (2.0 * slack(f.at)), -way, g.frame->moment);
            const uint2 mine = lampsFor(b.draw);
            for (uint l = 0; l < g.frame->lamps; ++l) {
                if (!hasLamp(mine, l)) continue;
                const LampWay to = lampWay(metAs(l, from), from, float2(unit(seed = mixed(seed)), unit(seed = mixed(seed))));
                if (dot(to.way, f.flat) <= 0.0 || to.density <= 0.0) continue;
                const Hit in = firstOn(from, to.way, 0.0, to.far * 0.9999, g.frame->moment);
                if (in.far < 1e9 && solidOf(in.draw) == ~0u) continue;
                const float3 shines = min(to.radiance / to.density, 1e9);  // over all ways; half of the surface looks to a lamp
                gShone[thread][0] += shines, gShone[thread][1] += shines * to.way.x, gShone[thread][2] += shines * to.way.y, gShone[thread][3] += shines * to.way.z;
            }
        }
        if (h.far < 1e9) {
            if (solidOf(h.draw) != ~0u) light = -1.0;  // the next one's to say
            else {
                const Met m = metAt(h, from, way, 0.0);
                if (m.shown) light = toLight(m.colour);
                else {
                    // What it gets from all round, by one ray.
                    const Lobe lobe = lobeOf(m.s);
                    const float2 of = float2(unit(seed = mixed(seed)), unit(seed = mixed(seed)));
                    const float r = sqrt(of.x), a = 6.28318531 * of.y;
                    float3 to = normalize(mul(float3(r * cos(a), r * sin(a), sqrt(max(1.0 - of.x, 1e-6))), axesAbout(m.s.normal)));
                    to -= m.flat * min(dot(to, m.flat), 0.0);
                    const bool open = firstOn(m.from, normalize(to), 0.0, 1e6, g.frame->moment).far >= 1e9;
                    gStood[n] = float4(m.s.normal, 1.0), gRound[n] = (open ? skyOver(to) : float3(0.0)) + fillAbout(m.s.position, m.s.normal);
                    light = m.s.emitted + fromLamps(m, h.draw, g.frame->moment) + (lobe.matte + lobe.reflected * lobe.bounces) * (1.0 - m.shut) * gRound[n];
                }
            }
        }
        const bool counts = light.r >= 0.0 && all(light < 1e9);
        gWay[n] = float4(way, counts ? 1.0 : 0.0), gCame[n] = counts ? light : 0.0;
    }
    GroupMemoryBarrierWithGroupSync();
    if (thread != 0u) return;
    fitted(kFills * which, false), fitted(kFills * which + kGets, true);
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) {
        float3 all = 0.0;
        float left = 0.0;
        [loop] for (uint n = 0; n < kFillThreads; ++n) all += gShone[n][i], left += gLeft[n][min(i, 2u)];
        g.fills[kFills * which + kShone + i] = float4(all * ((i == 0u ? 1.0 : 3.0) * 2.0 / (4.0 * kLampPi * float(kFillThreads))), left / float(kFillThreads));
    }
}
float3 fitAlong(uint at, float3 way) {
    float4* f = g.fills + at;
    return max(f[0].rgb + f[1].rgb * way.x + f[2].rgb * way.y + f[3].rgb * way.z, 0.0);
}
float3 fillAlong(uint which, float3 way) { return fitAlong(kFills * which, way); }
// What a way brings that isn't followed any more; it could have met a lamp. One within a solid comes out who knows where. The lamps count by half:
// they would be in few places and bright, and as an even veil the whole of it is seen as too much (whisky by 7 codes, a gem by 3).
static const float kSeldom = 0.5;
float3 leftAlong(uint which, float3 way, bool within) {
    float4* f = g.fills + kFills * which + kShone;
    if (!within) return fitAlong(kFills * which, way) + kSeldom * fitAlong(kFills * which + kShone, way);
    return (fitAlong(kFills * which, way) + kSeldom * f[0].rgb) * float3(f[0].w, f[1].w, f[2].w);
}

// ---- the lists --------------------------------------------------------------------------------------------------------------
// An entry: the pixel, from the 24th bit on which of its surfaces, from the 26th on 0 for that surface's own place or one more than the sample's.

uint listed(uint entry, bool want) {  // its place there; past the list's end it is counted alone
    const uint n = WaveActiveCountBits(want), before = WavePrefixCountBits(want);
    uint from = 0u;
    if (n == 0u) return ~0u;
    if (WaveIsFirstLane()) InterlockedAdd(g.lists[g.pass == 1u ? 1u : 0u], n, from);
    from = WaveReadLaneFirst(from) + before;
    const bool fits = want && from < (g.pass != 1u ? g.frame->pixels : g.frame->listed);
    if (fits) g.lists[kHead + (g.pass != 1u ? 0u : g.frame->pixels) + from] = entry;
    return fits ? from : ~0u;
}
// Which pixels are followed at first, and how far one is from the next of those, on each side.
uint2 asideOf(int2 p) { return g.frame->between == 0u ? uint2(0u) : uint2(p + int2(int(g.frame->between >> 1 & 1u), int(g.frame->between >> 2 & 1u))) & 1u; }
void begun(uint slot) { [ForceUnroll] for (uint k = 0; k < kSums; ++k) { const uint s = sumAt(k, slot); g.sums[s] = g.sums[s + 1u] = g.sums[s + 2u] = 0u; } }
[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 t : SV_DispatchThreadID) {
    const bool in = all(t.xy < size());
    const uint at = in ? pixelOf(int2(t.xy)) : 0u;
    const uint slot = listed(at, in && all(asideOf(int2(t.xy)) == 0u) && surfaceCount(fronts(), int2(t.xy)) != 0u);
    if (!in) return;
    g.ends[2u * at] = 0u, g.ends[2u * at + 1u] = slot;
    if (slot != ~0u) begun(slot);
}
// Of `ends`: the pixel asks at more places; it shows something clear; its way lies between its neighbours'. The others say what it went through and ended on.
static const uint kAgain = 1u, kShows = 2u, kBetween = 4u, kFlags = 7u;

// What the view shows at a place of the picture that is one draw's, and how much of that is mirrored; w: whether it does.
struct Shown { float4 light; float gloss; };
Shown shownAt(float2 q, uint draw) {
    const float2 c = q - 0.5, f = frac(c);
    const int2 low = int2(floor(c));
    float4 sum = 0.0;
    float gloss = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const int2 x = clamp(low + int2(int(k & 1u), int(k >> 1)), int2(0), int2(size()) - 1);
        const uint at = pixelOf(x);
        if (shortOf(g.seen[at].draw) != draw || g.seen[at].z == 0.0) continue;
        const float by = ((k & 1u) != 0u ? f.x : 1.0 - f.x) * ((k >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
        sum += float4(unpackHalf4(uint2(g.soft[2u * at], g.soft[2u * at + 1u])).rgb, 1.0) * by, gloss += h2f(g.seen[at].round.y >> 16) * by;
    }
    Shown o = { 0.0, 0.0 };
    if (sum.w > 0.2) o.light = float4(sum.rgb / sum.w, 1.0), o.gloss = gloss / sum.w;
    return o;
}
uint shortOf(uint draw) { return 2u + draw % 32766u; }
bool followedAt(int2 q, uint own, out Main m) {
    m = Main();
    if (any(q < 0) || any(q >= int2(size()))) return false;
    const uint at = pixelOf(q), ends = g.ends[2u * at], slot = g.ends[2u * at + 1u];
    if ((ends & kShows) == 0u || (own != 0u && (ends & ~kFlags) != own) || slot == ~0u) return false;
    m = Main(g.mains[slot]);
    return true;
}
// What a pixel sees of the view about the place where its way ends: as wide as the ways of its neighbours land apart, which went through the
// same faces. x, y: how far apart, to the right and downwards. `small`: 0 where that is no more than a pixel of the view, 1 where it is several.
struct Apart { float2 x, y; };
float2 nearer(int2 q, int2 d, float by, uint own, Main m) {
    Main o;
    float2 best = 0.0;
    float least = 1e30;
    [ForceUnroll] for (int side = -1; side <= 1; side += 2)
        if (followedAt(q + d * side, own, o) && o.draw == m.draw) {
            const float2 way = (o.at - m.at) * (float(side) * by);
            const float l = dot(way, way);
            if (l < least) least = l, best = way;
        }
    return best;
}
Apart apartAt(int2 p, uint own, Main m) {
    Apart o;
    if (g.frame->between != 0u) {
        const int2 a = int2(asideOf(p));
        [loop] for (int k = 0; k < 2; ++k) {  // by those that were followed first, which stand two apart
            const int2 q = k == 0 ? p - a : p + a;
            Main b;
            if (!followedAt(q, own, b) || b.draw != m.draw) continue;
            o.x = nearer(q, int2(2, 0), 0.5, own, b), o.y = nearer(q, int2(0, 2), 0.5, own, b);
            return o;
        }
    }
    o.x = nearer(p, int2(1, 0), 1.0, own, m), o.y = nearer(p, int2(0, 1), 1.0, own, m);
    return o;
}
float3 filtered(Main m, Apart a, out float small) {
    const float x = length(a.x), y = length(a.y), far = max(x, y), across = abs(a.x.x * a.y.y - a.x.y * a.y.x) / max(far, 1e-6);
    small = saturate((far - 1.0) * 0.75);
    if (small == 0.0) return 0.0;
    static const uint kMost = 8u;
    const uint n = uint(clamp(ceil(far / max(across, 1.0)), 1.0, float(kMost)));
    const float2 way = x > y ? a.x : a.y;
    const float wide = max(max(across, far / float(n)), 1.0);
    float4 sum = 0.0;
    [loop] for (uint k = 0; k < n; ++k) sum += softly(m.at + way * ((float(k) + 0.5) / float(n) - 0.5), 0.5 * wide);
    if (sum.w < 0.3 * float(n)) { small = 0.0; return 0.0; }
    return sum.rgb / sum.w;
}
// The way of a pixel that isn't followed, from those on both sides of it: one pair of them, or two crosswise. False: it has to be followed.
// more: what those bring from their places beyond what the view shows there, since a glossy thing mirrors other things to there.
struct Lies { Main to; uint ends; float3 more; };
int2 pairOf(uint2 aside, uint k) { return aside.x != 0u && aside.y != 0u ? int2(1, k == 0u ? 1 : -1) : int2(aside); }
// How far off a place may be, squared: more where a pixel sees more of the view than one of its pixels.
float near2(float2 way, int2 d) { return g.frame->straight * g.frame->straight * (g.frame->filters != 0u ? max(dot(way, way) / float(4 * (d.x * d.x + d.y * d.y)), 1.0) : 1.0); }
bool liesBetween(int2 p, out Lies o) {
    o = (Lies)0;
    const uint2 aside = asideOf(p);
    const uint pairs = aside.x & aside.y;
    float2 at[2] = { 0.0, 0.0 };
    float3 through = 0.0;
    float near = 1e30;
    [loop] for (uint k = 0; k <= pairs; ++k) {
        const int2 d = pairOf(aside, k);
        Main a, b, a2, b2;
        if (!followedAt(p - d, o.ends, a)) return false;
        o.ends = g.ends[2u * pixelOf(p - d)] & ~kFlags;
        if (!followedAt(p + d, o.ends, b) || a.draw != b.draw || a.draw == 0u || (a.draw & kOffMetal) != 0u || (k != 0u && a.draw != o.to.draw)) return false;
        o.to.draw = a.draw;
        through += 0.5 * (a.through + b.through);
        if (a.draw == 1u) continue;
        const float2 way = b.at - a.at;
        at[k] = 0.5 * (a.at + b.at), near = min(near, near2(way, d));
        if (followedAt(p - 3 * d, o.ends, a2) && followedAt(p + 3 * d, o.ends, b2) && a2.draw == a.draw && b2.draw == a.draw) {
            const float2 bend = (a.at + b.at - a2.at - b2.at) / 16.0;
            if (dot(bend, bend) > near2(way, d)) return false;
            at[k] += bend;
        } else if (dot(way, way) > 64.0 * near2(way, d)) return false;
        const Shown sa = shownAt(a.at, a.draw), sb = shownAt(b.at, a.draw);
        if (sa.light.w == 0.0 || sb.light.w == 0.0) return false;
        if (dot(way, way) * g.frame->large * g.frame->large < float(4 * (d.x * d.x + d.y * d.y)) && bright(abs(sa.light.rgb - sb.light.rgb)) > g.frame->even * bright(sa.light.rgb + sb.light.rgb)) return false;
        o.more += 0.5 * (a.through * (a.gloss - sa.gloss) + b.through * (b.gloss - sb.gloss));
    }
    const float by = pairs != 0u ? 0.5 : 1.0;
    o.to.through = through * by, o.more *= by;
    if (o.to.draw == 1u) return true;
    if (pairs != 0u && dot(at[0] - at[1], at[0] - at[1]) > 4.0 * near) return false;
    o.to.at = pairs != 0u ? 0.5 * (at[0] + at[1]) : at[0];
    return shownAt(o.to.at, o.to.draw).light.w != 0.0;
}
// What a pixel's strongest way brings: of one that lies between, and of one that was followed.
float3 mainBetween(int2 p, Lies l) {
    if (l.to.draw == 1u) return 0.0;
    float small = 0.0;
    float3 soft = 0.0;
    if (g.frame->filters != 0u) soft = filtered(l.to, apartAt(p, l.ends, l.to), small);
    return l.more + l.to.through * lerp(shownAt(l.to.at, l.to.draw).light.rgb, soft, small);
}
float3 mainFollowed(int2 p, uint ends, Main m) {
    const float3 own = m.light;
    if (g.frame->filters == 0u || (m.draw & 0x7fffu) < 2u) return own;
    float small;
    const float3 soft = filtered(m, apartAt(p, ends & ~kFlags, m), small);
    if (small == 0.0) return own;
    // What it mirrors beyond what the view shows, by its neighbours too: one alone meets this or that of what is finer than a pixel.
    float3 more = m.through * (m.gloss - shownAt(m.at, m.draw & 0x7fffu).gloss);
    float n = 1.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        Main o;
        if (!followedAt(p + int2(k == 0u ? -1 : k == 1u ? 1 : 0, k == 2u ? -1 : k == 3u ? 1 : 0) * (g.frame->between != 0u && all(asideOf(p) == 0u) ? 2 : 1), ends & ~kFlags, o) || o.draw != m.draw) continue;
        const Shown w = shownAt(o.at, o.draw & 0x7fffu);
        if (w.light.w != 0.0) more += o.through * (o.gloss - w.gloss), n += 1.0;
    }
    return lerp(own, m.through * soft + more / n, small);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csBetween(uint3 t : SV_DispatchThreadID) {
    const int2 p = int2(t.xy);
    const bool in = all(t.xy < size()) && any(asideOf(p) != 0u) && surfaceCount(fronts(), p) != 0u;
    const uint at = in ? pixelOf(p) : 0u;
    Lies l;
    const bool between = in && surfaceAt(fronts(), p, 0u).samples == 15u && liesBetween(p, l);
    if (between) InterlockedAdd(g.lists[kBetweens], 1u);
    const uint slot = listed(at, in && !between);
    if (between) g.ends[2u * at] = l.ends | kShows | kBetween;
    if (slot != ~0u) g.ends[2u * at + 1u] = slot, begun(slot);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAgain(uint3 t : SV_DispatchThreadID) {
    const int2 p = int2(t.xy);
    uint own = 0u, at = 0u, count = 0u, samples = 0u;
    bool again = false;
    if (all(t.xy < size())) {
        at = pixelOf(p), own = g.ends[2u * at];
        if (own != 0u) {
            count = surfaceCount(fronts(), p), samples = surfaceAt(fronts(), p, 0u).samples;
            again = g.frame->all != 0u;
            const bool between = (own & kBetween) != 0u;
            own &= ~kFlags;
            [loop] for (uint k = 0; k < 8u && !again; ++k) {
                const int2 q = p + int2[8](int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, -1), int2(1, -1), int2(-1, 1))[k];
                if (all(q >= 0) && all(q < int2(size()))) again = (g.ends[2u * pixelOf(q)] & ~kFlags) != own;
            }
            again = again && countbits(samples) > 1u && !between;
            if (again) InterlockedOr(g.ends[2u * at], kAgain);
        }
    }
    [loop] for (uint s = 0; s < 4u; ++s) {  // the first and the last of the samples that it covers, or all
        const bool asked = again && (samples >> s & 1u) != 0u && (g.frame->more == 4u || s == uint(firstbitlow(samples)) || s == uint(firstbithigh(samples)));
        listed(at | (s + 1u) << 26, asked);
    }
    [loop] for (uint k = 1u; k < 4u; ++k) {
        bool some = k < count;
        if (some) {
            const uint index = table()->frontMore.Load(int3(p, 0)) + k - 1u, to = sumOfOther(index);
            InterlockedMax(g.lists[kRestCount], index + 1u);
            some = index < g.frame->room;
            if (some) g.sums[to] = g.sums[to + 1u] = g.sums[to + 2u] = 0u;
        }
        listed(at | k << 24, some);
    }
}
// The dispatches for what was counted.
static const uint kThreads = 32u, kRow = 32768u;
[shader("compute")]
[numthreads(1, 1, 1)]
void csGroups() {
    const uint most = g.pass == 1u ? g.frame->listed : g.pass == 2u ? g.frame->missed : g.frame->pixels, all = min(g.lists[g.pass == 3u ? 0u : g.pass], most);
    if (g.pass == 0u) g.lists[kBegun] = all;
    const uint n = (all - (g.pass == 3u ? g.lists[kBegun] : 0u) + kThreads - 1u) / kThreads;
    g.groups[4u * g.pass] = min(n, kRow), g.groups[4u * g.pass + 1u] = (n + kRow - 1u) / kRow, g.groups[4u * g.pass + 2u] = 1u;
    if (g.pass == 2u) g.lists[kRooms] = g.frame->pixels, g.lists[kRooms + 1u] = g.frame->listed, g.lists[kRooms + 2u] = g.frame->missed, g.lists[kRooms + 3u] = g.frame->room;
}

// ---- the ways ---------------------------------------------------------------------------------------------------------------

struct Going {
    float3 from; uint in_;
    float3 way; uint seen;     // a number for all that it has gone through
    float3 through; uint tree; // the turns taken since the first face, a bit each; kFor: one that is followed for the neighbours too
#ifdef VIEW_DULL
    float foot, wide;          // how far about the way its light is gathered here, and how fast that grows
#endif
};
// kBent: a metal has bent it; kMirrored: that or a face has mirrored it; kMain: it took the brighter way at every face. That one each pixel follows
// itself, however little a body's colour leaves of it: a ruby shows what stands behind it by nothing else.
static const uint kFor = 1u << 31, kBent = 1u << 30, kMirrored = 1u << 29, kMain = 1u << 28, kTurns = kMain - 1u;
static const uint kAsked = 1u << 30;  // kAsked, in in_: the lamps on this way have been asked for
static const uint kStack = 5u;
// Which of the four kinds of weak ways a pixel follows: each two neighbours of a row or a column, and each two that are followed at first, differ.
uint kindOf(int2 p) { const int2 k = p ^ p >> 1; return uint(k.x & 1) | uint(k.y & 1) << 1; }
struct Walk {
    Going q[kStack];
    uint n, to, toShared, done, budget, body;
    uint passed, last, seen, tree, phase, phases;  // passed, last: the lamps that it met, and what its strongest way ended on
    float least, shared, main;
    Main ended;                // of the strongest way
#ifdef VIEW_DULL
    float foot, wide;
#endif
    float3 light, side;        // side: what the ways that are shared brought
    [mutating] void add(float3 l) { if ((tree & kFor) != 0u) side += l; else light += l; }
    // A way ends: where, on what, and what it brings. The strongest one's light on a place of the view is kept for itself.
    [mutating] void ends(float strength, uint what, Main at, float3 brings) {
        if (strength > main) {
            light += ended.light;
            main = strength, last = mixed(seen + what), ended = at;
            if (at.draw > 1u) { ended.light = brings; return; }
        }
        add(brings);
    }
    static Main nowhere() { return Main(); }
    static Main even() { Main o = Main(); o.draw = 1u; return o; }
    float3 fill(float3 way, uint in_) { return leftAlong(body, way, (in_ & 1023u) != kNobody); }
    [mutating] void push(float3 at, float3 flat, float3 way, float3 through, uint in_, uint tree_) {
        if (shared > 0.0 && (tree_ & (kFor | kMain)) == 0u && (tree_ & kTurns) >= 4u && bright(through) < shared) {
            if ((mixed(tree_) >> 7 & phases) != phase) return;
            tree_ |= kFor;
        }
        uint k = n;
        if (n >= kStack) {  // full: the weakest of all gives way
            float weakest = bright(through);
            [loop] for (uint m = 0; m < kStack; ++m) { const float l = bright(q[m].through); if (l < weakest) weakest = l, k = m; }
            const float3 l = k == n ? through * fill(way, in_) : q[k].through * fill(q[k].way, q[k].in_);
            if (((k == n ? tree_ : q[k].tree) & kFor) != 0u) side += l; else light += l;
            if (k == n) return;
        } else ++n;
        q[k].from = at + flat * ((dot(way, flat) >= 0.0 ? 1.0 : -1.0) * slack(at)), q[k].way = way, q[k].through = through, q[k].in_ = in_, q[k].seen = seen, q[k].tree = tree_;
#ifdef VIEW_DULL
        q[k].foot = foot, q[k].wide = wide;
#endif
    }
    [mutating] void met(Face s, uint which, float3 v, uint in_, float3 through, bool first) {
        const Body r = g.bodies[which];
        const Held held = { in_ & kNone };
        Held here = held, then = held;
        if (s.within) here = held.with(which, r.rank), then = here.without(which); else then = held.with(which, r.rank);
        const uint a_ = here.rules(), b_ = then.rules();
        if (a_ == b_) { push(s.at, s.flat, -v, through, then.w, tree); return; }
        const float eta = (a_ == kNobody ? 1.0 : a_ == which ? r.ior : g.bodies[a_].ior) / (b_ == kNobody ? 1.0 : b_ == which ? r.ior : g.bodies[b_].ior);
        float3 h = s.n;
#ifdef VIEW_DULL
        // Four ways over a dull first face's lobe, on a ring of slopes; each of four neighbours follows one, for all of them.
        static const float kRing = 0.9, kRest = 0.6;
        const bool ring = first && r.width > 0.0 && shared > 0.0;
        if (ring) {
            const float3x3 o = axesAbout(s.n);
            const uint of = phases == 3u ? phase : phase * 3u;
            const float2 q = float2((of & 1u) != 0u ? 1.0 : -1.0, (of >> 1) != 0u ? 1.0 : -1.0) * (0.7071 * kRing * r.width);
            h = normalize(s.n + o[0] * q.x + o[1] * q.y);
            if (dot(h, v) < 0.02) h = s.n;
            through *= 1.0 / float(phases + 1u), tree |= kFor, passed += mixed(which + 3u), ended = even();
        }
        const float width = ring ? kRest * r.width : r.width;
#endif
        const Turns w = turnsAt(s.flat, v, eta, h);
        const float3 a = through * w.share, b = through * (1.0 - w.share);
        const float la = bright(a), lb = bright(b);
        const uint on = (tree & ~kTurns) | (tree << 1 & kTurns), aside = on & ~kMain;
        const uint before = mixed(seen + mixed(which * 2u + uint(s.within) + s.facet));
#ifdef VIEW_DULL
        const float before_ = wide;
        wide = sqrt(before_ * before_ + 4.0 * width * width);
#endif
        seen = mixed(before + 1u);
        if (first || la > least) push(s.at, s.flat, w.back, a, in_, (la > lb ? on : aside) | kMirrored); else add(a * fill(w.back, in_));
#ifdef VIEW_DULL
        // A slope of the face turns what goes through by 1 - eta of itself, and what came in spread out leaves spread by eta.
        const float turn = abs(1.0 - eta) * width;
        wide = sqrt(before_ * before_ * eta * eta + turn * turn);
#endif
        seen = mixed(before);
        if (first || lb > least) push(s.at, s.flat, w.on, b, then.w, (la > lb ? aside : on) | 1u); else if (lb > 0.0) add(b * fill(w.on, then.w));
    }
    [mutating] void begins(uint entry, uint slot) {
        const uint pixel = entry & 0xffffffu, k = entry >> 24 & 3u, place = entry >> 26;
        const int2 p = int2(pixel % size().x, pixel / size().x);
        const Surface f = surfaceAt(fronts(), p, k);
        const Chunk chunk = chunkOf(SHADED, f.triangle);
        body = solidOf(chunk.draw);
        n = 0u, done = 0u, light = side = 0.0, passed = last = seen = 0u, main = 0.0, tree = kMain | 1u, ended = Main();
#ifdef VIEW_DULL
        foot = wide = 0.0;
#endif
        const bool own = g.pass != 1u;
        budget = own ? g.frame->faces : g.frame->places, least = own ? g.frame->least : g.frame->leastThere, shared = k == 0u ? g.frame->shared : 0.0;
        to = k != 0u ? sumOfOther(f.index) : sumAt(own ? kOwn : kOthers, slot), toShared = sumAt(own ? kShared : kSharedOthers, slot);
        phases = own || g.frame->more == 4u ? 3u : 1u;
        phase = own ? kindOf(p) : g.frame->more == 4u ? place - 1u : uint(place - 1u != uint(firstbitlow(f.samples)));
        // Where the pixel's line of sight meets the triangle's plane.
        const Placed stands = placeOf(chunk);
        const Corners c = cornersOf(f.triangle, chunk, stands);
        const float3 w = c.shares(float2(p) + (place == 0u ? f.place : kSurfaceSamples[place - 1u]), pictureSize()), held = max(w, 0.0) / max(dot(max(w, 0.0), 1.0), 1e-6);
        const uint3 na = uint3(words3Bits(c.vertices + 6u * c.at.x + 3u)), nb = uint3(words3Bits(c.vertices + 6u * c.at.y + 3u)), nc = uint3(words3Bits(c.vertices + 6u * c.at.z + 3u));
        Face s;
        s.at = stands.point(drawnIn(body, c.point(w))), s.flat = normalize(cross(stands.way(c.pb - c.pa), stands.way(c.pc - c.pa)) * stands.side), s.n = normalize(stands.normal(c.normal(held)));
        s.facet = all(na == nb) && all(nb == nc) ? mixed(octahedral(s.flat, 16) & 0xfff8fff8u) : 0u;
        if (any(w < -1e-4) && !asSeen(s, body, g.frame->moment)) s.at = stands.point(drawnIn(body, c.point(held)));
        const SurfaceCamera eye = *camera();
        const float3 v = eye.perspective != 0.0 ? normalize(eye.origin - s.at) : -normalize(eye.ahead);
        if (dot(s.flat, v) < 0.0) s.flat = -s.flat, s.n = -s.n;
        s.within = false;
        met(s, body, v, kNone, 1.0, true);
    }
    // One ray. false: nothing is left.
    [mutating] bool step() {
        if (n == 0u) return false;
        uint best = 0u;
        float most = bright(q[0].through);
        if (done > 0u) [loop] for (uint m = 1u; m < n; ++m) { const float l = bright(q[m].through); if (l > most) most = l, best = m; }
        Going b = q[best];
        q[best] = q[--n];
        if (done++ >= budget) {
            tree = b.tree, add(b.through * fill(b.way, b.in_));
            [loop] for (uint m = 0; m < n; ++m) tree = q[m].tree, add(q[m].through * fill(q[m].way, q[m].in_));
            n = 0u;
            return false;
        }
        seen = b.seen, tree = b.tree;
        const bool mine = (tree & kFor) == 0u;
        const float strength = mine ? most : 0.0;
        const uint inner = b.in_ & 1023u;
        const bool asked = (b.in_ & kAsked) != 0u;
        b.in_ &= ~kAsked;
        const Hit x = firstOn(b.from, b.way, 0.0, 1e6, g.frame->moment);
        const bool some = x.far < 1e9;
        const float far = some ? x.far : 1e6;
        if (some && inner != kNobody) b.through *= exp(-g.bodies[inner].absorbs * x.far);
#ifdef VIEW_DULL
        foot = b.foot, wide = b.wide;
        const bool dull = wide > 0.0;
#else
        const bool dull = false;
#endif
        if (inner == kNobody && !asked) {
            const uint2 lit = lampsFor(g.bodies[body].draw);
            for (uint k = 0; k < g.frame->lamps; ++k) {
                if (!hasLamp(lit, k)) continue;
                const Lamp l = metAs(k, b.from);
#ifdef VIEW_DULL
                if (dull) {
                    float reach;
                    const float on = lerp(lobeOnLamp(l, b.from, b.way, foot * kCore, wide * kCore, reach), lobeOnLamp(l, b.from, b.way, foot * kSkirt, wide * kSkirt, reach), kPart);
                    if (on > 0.0 && reach <= far) add(b.through * on * lampShines(l, b.from));
                    continue;
                }
#endif
                LampWay to;
                if (!lampAlong(l, b.from, b.way, to) || to.far > far) continue;
                const float3 got = b.through * to.radiance;
                add(got);
                if (mine && bright(got) > 0.02) passed += mixed(seen + 77u + k);
            }
        }
#ifdef VIEW_DULL
        foot += wide * min(far, 1e4);
#endif
        if (!some) {
            ends(strength, 5u, even(), b.through * ((tree & kMirrored) != 0u ? skyAlong(b.way) : beyond(b.way)));  // straight through it the eye sees what it sees beside it
            return n > 0u;
        }
        const uint which = solidOf(x.draw);
        if (which != ~0u) {
            met(faceOf(g.bodies[which], x.triangle, x.corner, x.placed, -b.way), which, -b.way, b.in_, b.through, false);
            return n > 0u;
        }
        const Met m = metAt(x, b.from, b.way, dull ? 0.0 : 0.001 * x.far);
        if (m.shown) {
            ends(strength, mixed(x.draw + 9u), nowhere(), b.through * toLight(m.colour));
            return n > 0u;
        }
        const float3 place = inPicture(m.s.position);
#ifdef VIEW_DULL
        if (dull) {
            const SurfaceCamera eye = *camera();
            const float pixel = eye.perspective != 0.0 ? eye.pixel * place.z : eye.pixel, r = foot / max(pixel, 1e-9);
            if (r > 0.7) {
                float4 v = 0.0;
                if (place.z > g.frame->near && all(place.xy > -r) && all(place.xy < float2(size()) + r)) v = lerp(softly(place.xy, r * kCore), softly(place.xy, r * kSkirt), kPart);
                ends(strength, 9u, even(), b.through * (v.w > 0.3 ? v.rgb / v.w : m.s.emitted + fillAlong(body, b.way)));  // what lies behind is soft: its edges are none of the pixel's
                return n > 0u;
            }
        }
#endif
        Lobe lobe = lobeOf(m.s);
        const float glint = dot(lobe.reflected * lobe.bounces, float3(1)), mattes = dot(lobe.matte, float3(1));
        // A thing that mostly mirrors: the way goes on from it. Its lamps are asked below by the closed form.
        const bool metal = glint > mattes;
        const uint what = mixed(x.draw + 9u);
        float3 brings = b.through * m.s.emitted;
        if (metal) {
            seen = mixed(seen + 31u);
#ifdef VIEW_DULL
            if (m.s.width > kPolished) wide = sqrt(wide * wide + 4.0 * m.s.width * m.s.width);
#endif
            push(m.s.position, m.flat, reflectFrom(b.way, m.s.normal, m.flat), b.through * lobe.reflected * lobe.bounces, b.in_ | kAsked, tree | kBent | kMirrored);
        }
        if (place.z > g.frame->near && inside(place.xy)) {
            const float2 c = place.xy - 0.5, f = frac(c);
            const int2 low = int2(floor(c));
            float3 arrives = 0.0, round = 0.0;
            float share = 0.0, sum = 0.0;
            [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
                const int2 o = clamp(low + int2(int(k & 1u), int(k >> 1)), int2(0), int2(size()) - 1);
                const SeenAt w = g.seen[pixelOf(o)];
                if (w.z == 0.0 || w.draw != x.draw || abs(w.z - place.z) > 0.01 * place.z || dot(fromOctahedral(w.normal, 16), m.flat) < 0.6) continue;
                const float by = ((k & 1u) != 0u ? f.x : 1.0 - f.x) * ((k >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
                arrives += threeOf(w.lamps) * by, round += threeOf(w.round) * by, share += h2f(w.lamps.y >> 16) * by, sum += by;
            }
            if (sum > 0.2) {
                const Lying lies = lyingIn(inner == kNobody ? 1.0 : g.bodies[inner].ior);
                const float3 plain = (arrives + round) * lobe.matte, matte = (arrives + round * lies.thin) * lobe.matte * lies.more(lobe.matte);
                float3 gloss = metal ? float3(0.0) : round * lobe.reflected * lobe.bounces / sum;
                brings += b.through * matte / sum;
                if (m.s.width < 0.5 && share > 0.0) {
                    lobe = shapedLobe(m.s);
                    const uint2 lit = lampsFor(x.draw);
                    for (uint k = 0; k < g.frame->lamps; ++k) {
                        if (!hasLamp(lit, k)) continue;
                        const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]);
                        if (one.cosine > 0.0) gloss += one.mirroredPart() * (share / sum);
                    }
                }
                brings += b.through * gloss;
                if (metal) { add(brings); return n > 0u; }
                Main at;
                at.at = place.xy, at.through = b.through * min(matte / max(plain, 1e-6), 2.0), at.draw = shortOf(x.draw) | ((tree & kBent) != 0u ? kOffMetal : 0u), at.light = 0.0, at.gloss = bright(gloss);
                ends(strength, what, at, brings);
                return n > 0u;
            }
        }
        if (metal) add(brings); else ends(strength, what, nowhere(), brings);
        uint at;
        InterlockedAdd(g.lists[kMissedCount], 1u, at);
        if (at < g.frame->missed) {
            Missed o;
            o.to = mine ? to : toShared, o.through = threeAnd(b.through, body | (inner == kNobody ? 0u : 1u + uint(62.0 * saturate((g.bodies[inner].ior - 1.0) / 3.0) + 0.5)) << 10), o.from = b.from, o.far = x.far, o.way = b.way;
            g.missed[at] = o;
        }
        return n > 0u;
    }
};
// A matte thing that lies in a clear body: light from all round is thinner there by the index squared once it is seen from outside, and what the
// thing sends back at the faces about it lights it again (light's page, the floor under water). thin: the first; F: how much the faces send back.
struct Lying { float thin, F; float3 more(float3 matte) { return 1.0 / (1.0 - min(matte, 0.99) * F); } };
Lying lyingIn(float ior) {
    const float once = (ior - 1.0) * (ior - 1.0) / ((ior + 1.0) * (ior + 1.0));
    const Lying o = { 1.0 / (ior * ior), 1.0 - (1.0 - once) * 0.95 / (ior * ior) };
    if (ior <= 1.0) { const Lying air = { 1.0, 0.0 }; return air; }
    return o;
}
uint3 words3Bits(uint* at) { return uint3(at[0], at[1], at[2]); }
float3 reflectFrom(float3 way, float3 normal, float3 flat) {
    const float3 to = way - 2.0 * dot(way, normal) * normal;
    const float under = dot(to, flat);
    return under <= 0.0 ? normalize(to - flat * (under - 1e-3)) : to;
}
[shader("compute")]
[numthreads(kThreads, 1, 1)]
void csFollow(uint3 t : SV_DispatchThreadID) {
    const bool own = g.pass != 1u;
    const uint at = t.y * kRow * kThreads + t.x + (g.pass == 3u ? g.lists[kBegun] : 0u), most = own ? g.frame->pixels : g.frame->listed;
    if (at >= min(g.lists[own ? 0u : 1u], most)) return;
    const uint entry = g.lists[kHead + (own ? 0u : g.frame->pixels) + at], pixel = entry & 0xffffffu;
    Walk w;
    w.begins(entry, own ? at : g.ends[2u * pixel + 1u]);
    [loop] for (uint turn = 0; turn < 80u && w.step(); ++turn) {}  // a fixed end, whatever the budget says
    const uint sent = WaveActiveSum(min(w.done, w.budget));
    if (WaveIsFirstLane()) InterlockedAdd(g.lists[kSent + (own ? 0u : 1u)], sent);
    addTo(w.to, own ? w.light : w.light + w.ended.light), addTo(w.toShared, w.side);
    if (own) g.ends[2u * pixel] = ((w.passed + w.last) & ~kFlags) | kShows, g.mains[at] = w.ended.kept();
}
// Of an end that the view doesn't show the lamps are asked by rays, and what comes from all round is what things about the solid get by their normals.
[shader("compute")]
[numthreads(kThreads, 1, 1)]
void csMissed(uint3 t : SV_DispatchThreadID) {
    const uint at = t.y * kRow * kThreads + t.x;
    if (at >= min(g.lists[kMissedCount], g.frame->missed)) return;
    const Missed o = g.missed[at];
    const Hit h = firstOn(o.from, o.way, o.far * 0.999, 1e6, g.frame->moment);  // again: what it is of takes more room than another short ray takes time
    if (h.far >= 1e9) return;
    const Met m = metAt(h, o.from, o.way, 0.0);
    const Lobe lobe = lobeOf(m.s);
    const bool metal = dot(lobe.reflected * lobe.bounces, float3(1)) > dot(lobe.matte, float3(1));
    const float3 n = m.s.normal, mirror = reflectFrom(o.way, n, m.flat);
    const uint body = o.through.y >> 16 & 1023u, dense = o.through.y >> 26;
    const Lying lies = lyingIn(dense == 0u ? 1.0 : 1.0 + 3.0 * float(dense - 1u) / 62.0);
    float3 light = fitAlong(kFills * body + kGets, n) * lies.thin * lobe.matte * lies.more(lobe.matte);
    if (!metal) light += fillAlong(body, mirror) * lobe.reflected * lobe.bounces;  // a metal's way goes on by itself
    addTo(o.to, (light * (1.0 - m.shut) + fromLamps(m, h.draw, g.frame->moment) * lies.thin) * threeOf(o.through));
}

// ---- the whole ----------------------------------------------------------------------------------------------------------------
// What the neighbours followed for a pixel: each of the four kinds of ways from the nearest pixels that follow it. One that found a
// lamp alone counts for less among several. For a pixel that lies between, from those followed at first, which stand twice as far apart.
float3 neighbours(int2 p, bool between) {
    float3 sum[4] = { 0.0, 0.0, 0.0, 0.0 };
    float n[4] = { 0.0, 0.0, 0.0, 0.0 };
    const uint2 aside = asideOf(p);
    const uint turns = between ? 16u : 25u;
    [loop] for (uint turn = 0; turn < turns; ++turn) {
        const int2 d = between ? int2(turn & 3u, turn >> 2) * 2 - 2 - int2(aside) : int2(turn % 5u, turn / 5u) - 2, far = abs(d);
        const int2 q = p + d;
        if (any(q < 0) || any(q >= int2(size()))) continue;
        const uint at = pixelOf(q);
        if ((g.ends[2u * at] & (kShows | kBetween)) != kShows) continue;
        const uint k = kindOf(q);
        const float3 v = sumIn(sumAt(kShared, g.ends[2u * at + 1u]));
        const float w = float(between ? (4 - far.x) * (4 - far.y) : (3 - far.x) * (3 - far.y)) / (1.0 + 4.0 * bright(v));
        sum[k] += v * w, n[k] += w;
    }
    float3 all = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) all += sum[k] / max(n[k], 1e-6);
    return all;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoin(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const uint at = pixelOf(p), ends = g.ends[2u * at], slot = g.ends[2u * at + 1u];
    float3 light = 0.0;
    if (ends != 0u) {
        if ((ends & kBetween) != 0u) {
            Lies l;
            const uint2 aside = asideOf(p);
            const uint pairs = aside.x & aside.y;
            if (liesBetween(p, l)) light = mainBetween(p, l);
            [loop] for (uint k = 0; k <= pairs; ++k) {
                const int2 d = pairOf(aside, k);
                light += (sumIn(sumAt(kOwn, g.ends[2u * pixelOf(p - d) + 1u])) + sumIn(sumAt(kOwn, g.ends[2u * pixelOf(p + d) + 1u]))) * (pairs != 0u ? 0.25 : 0.5);
            }
            light = max(light, 0.0);
        } else light = max(sumIn(sumAt(kOwn, slot)) + mainFollowed(p, ends, Main(g.mains[slot])), 0.0);
        light += neighbours(p, (ends & kBetween) != 0u);
        const uint samples = surfaceAt(fronts(), p, 0u).samples;
        if ((ends & kAgain) != 0u) {
            const float3 others = sumIn(sumAt(kOthers, slot)), shared = sumIn(sumAt(kSharedOthers, slot));
            if (g.frame->more == 4u) light = (others + 4.0 * shared) / float(countbits(samples));
            else light = 0.5 * light + 0.25 * others + 0.5 * shared;
        }
        const uint count = surfaceCount(fronts(), p);
        [loop] for (uint k = 1u; k < count; ++k) {
            const uint index = table()->frontMore.Load(int3(p, 0)) + k - 1u;
            if (index < g.frame->room) table()->rest[index] = packHalf4(float4(min(sumIn(sumOfOther(index)), 6e4), 1.0));
        }
    }
    table()->light.Store(t.xy, float4(min(light, 6e4), ends != 0u ? 1.0 : 0.0));
    table()->stands.Store(t.xy, 0u);
}
