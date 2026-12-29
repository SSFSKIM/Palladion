// engine.finish.source3d (cpp/render/view3d/include/palladion/render/view3d/glow.h): the small picture that bloom and halation
// start from (palladion/glow_source.slang), of a frame with 3D. The composite's own picture ends at white, so this reads the view
// and the overlay that the composite reads, and gives the 3D light the look of a screen 100 times as bright (look_light.slang).
//
// AIRED: for a frame that moves and has something in its air, whose view holds the light as it leaves things, and in the fourth number of S how near they are
// (view3d/air_knots.slang).
#include "palladion/look_light.slang"
#include "palladion/glow_source.slang"
#include "palladion/tile_light.slang"
#include "../view3d/lined.slang"

#include "../view3d/moment_cards.slang"
#ifdef AIRED
#include "../view3d/air_knots.slang"
#endif

struct LightParams {
    uint3* records;
    uint* sums;       // of what moves: GLOW_SUMS numbers a cell, of which a 65536th is one
    uint4* samples;
    uint4* overlay;
    uint4* overlayTiles;
    uint4* glassSamples;
    uint extent;      // x in the low half, y in the high one
    uint margin;      // of the view about the picture, px
    uint stored;      // records in the view's store; a larger edge names none
    uint glassStored;
    uint flags;       // HAS_OVERLAY, GLASS; from bit 8 on the look
    float level;
    float exposure;
    uint drawn;       // how many draws `away` has
    float4 depth;     // the raster's at a distance d: x + y / d, or x + y d where z is 0
    float2 past;      // the shutter's ends, from the view's instant on, of the part that the motion is of
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float2>> glassNear;  // the depth as draw_code.slang keeps it, no more than 0 where the layer has nothing, and the draw's code: 0 where nothing transparent is
    DescriptorHandle<Texture2D<float4>> glassOw;
    DescriptorHandle<Texture2D<float4>> glassS;
    DescriptorHandle<Texture2D<uint>> glassEdge;
    DescriptorHandle<Texture2D<float2>> motion;       // px: of what is solid, and of the transparent layer, which is written where glassNear.x is above 0 and nowhere else
    DescriptorHandle<Texture2D<float2>> glassMotion;
    DescriptorHandle<Texture2D<uint2>> near;          // of the nearest solid surface: one over its distance, and its draw's number and one
    float4* away;     // of each draw, for a place of the view (px, its depth, 1): its distance after that part of the shutter, over that before
    DescriptorHandle<Texture2D<float4>> glassLight;    // the transparent layer alone: its radiance, and the coverage of what has it
    DescriptorHandle<Texture2D<float4>> glassDisplay;  // with GLASS_DISPLAY, its display-linear light, and what it takes of the light behind it
    float range;                                       // what makes glassNear's depth the raster's (view3d/draw_code.slang)
    uint pad;
    LinedRef* lines;                                   // the lines, which are in none of the views; or null
    Cards* cards;                                      // csGlowMovedCards': those that are read as pictures, which no view has
    uint* airWords;                                    // AIRED: what the air makes of the light (view3d/air_knots.slang)
    uint4* airKnots;
};
struct LightPush {
    uint64_t p;       // LightParams: Metal takes no pushed pointer to handles
    uint row0, rows;  // the chunk, in cells
};
[[vk::push_constant]] ConstantBuffer<LightPush> gPush;
#define gLight (*(LightParams*)gPush.p)
static const uint GLASS = 4u, GLASS_MOVES = 8u, ABOVE = 16u, GLASS_DISPLAY = 32u;  // above: overlayOver's

// What compose_step.slang asks of its kernel: its look is this one, of light that is exposed, which it gives back as light that isn't.
// Its background is not used here.
struct Unused { float* tables; uint flags; };
static const Unused g = { nullptr, 0u };
float3 viewLight(uint view, float3 x) { return x; }
#define OWN_LOOK
float3 toneMap(float3 x) { return lookLight(gLight.flags >> 8, x * gLight.exposure) / gLight.exposure; }
float exposureOfLook() { return gLight.exposure; }
#include "../regions/compose_step.slang"
#include "../view3d/draw_code.slang"
#include "../regions/overlay_lamp.slang"

// compose_step.slang's closeRun of one step, exposed, with the other look: `all`, and `seen`, what of it is the view's, as much as
// the overlay lets through. `at`: the pixel of the view; `inFrame`: whether the frame has it, as `xy`.
struct Light {
    float3 all, seen;
    bool plain;  // the two are one
    float3 allBare, seenBare;  // before the look, in sRGB's primaries
    float ink, seenInk;        // which part of each is shown as it was drawn, without a look
    float swell;               // of the light that the air sends itself: AirKnot's, over the shutter
}
float most(float3 v) { return max(max(v.x, v.y), v.z); }
// Of a pixel's places the most that a channel of them can show (most of O), and can be lit (most of S), by their shares.
float2 mostOf(Places p, float4 q) {
    float2 sum = float2(most(p.at[0].ow.xyz), most(p.at[0].s.xyz));
    if (!p.apart) return sum;
    sum *= q[0];
    [ForceUnroll] for (uint j = 1; j < 4; ++j) sum += q[j] * float2(most(p.at[j].ow.xyz), most(p.at[j].s.xyz));
    return sum;
}
// A pixel's light as it is, before the look, with what shows without one.
float3 bareOf(Places p, float4 q) {
    float3 sum = p.at[0].ow.xyz + sceneInSrgb(p.at[0].s.xyz);
    if (!p.apart) return sum;
    sum *= q[0];
    [ForceUnroll] for (uint j = 1; j < 4; ++j) sum += q[j] * (p.at[j].ow.xyz + sceneInSrgb(p.at[j].s.xyz));
    return sum;
}
#ifdef AIRED
// What the air at a pixel of the frame makes of a place's light in the whole shutter. `own`: 1 with the light that it sends itself, or 0; and how many times its
// mean over the shutter that is. Gives that light's mean, and the root of the mean of its square.
float2 throughAir(inout Parts p, uint2 pixel, uint word, float near, float2 own) {
    p.s.w = p.ow.w * lightLuminance(p.s.xyz);
    if (word == 0u) return float2(0.0);
    Parts sum = { float4(0), float4(0) };
    const uint parts = airParts(word);
    float2 its = float2(0.0);
    [loop] for (uint k = 0; k < parts; ++k) {
        AirHere air = AirHere(gLight.airKnots, word, pixel, (float(k) + 0.5) / float(parts));
        air.look = 0u;  // light that glows does so behind what is shown as it is
        Parts there = p;
        AirKnot knot = air.at(near);
        const float y = lightLuminance(knot.sent * knot.hides);
        its += float2(y, y * y * knot.swell) / float(parts);
        knot.sent *= own.y, knot.open *= own.y;
        airOverSum(knot, air.wide, own.x, there.ow, there.s);
        gather(sum, there, 1.0 / float(parts));
    }
    p = sum;
    return float2(its.x, sqrt(its.y));
}
uint airWordAt(uint2 pixel) { return gLight.airWords[pixel.y / 16u * (((gLight.extent & 0xffffu) + 15u) / 16u) + pixel.x / 16u]; }
#endif
View solidView() { const View v = { gLight.samples, gLight.stored, 1u, gLight.ow, gLight.s, gLight.edge }; return v; }
// `least`: what is under it need not be known. `lines`: laid over it, if there are any. `air`: throughAir's `own`.
Light composed(uint2 at, uint2 xy, bool inFrame, float least, LinedHere lines, float2 air) {
    const uint width = gLight.extent & 0xffffu;
    const OverlayRec ov = unpackOverlay(inFrame && (gLight.flags & HAS_OVERLAY) != 0u ? overlayRecord(gLight.overlay, gLight.overlayTiles, xy, width) : uint4(0u));
    Light to = { float3(0.0), float3(0.0), true, float3(0.0), float3(0.0), 0.0, 0.0, 1.0 };
    if (ov.a == 1.0) {
        to.all = srgbDecode(ov.o) * gLight.exposure;
        to.allBare = to.all;
        to.ink = 1.0;
        to.plain = false;
        return to;
    }
    const float4 shares = sampleShares(ov);
    Places places;
    // Two calls: threads of one group that take one view and the other must not share a texture's handle.
    if ((gLight.flags & GLASS) != 0u && gLight.glassNear.Load(int3(at, 0)).y != 0.0) {
        const View whole = { gLight.glassSamples, gLight.glassStored, 1u, gLight.glassOw, gLight.glassS, gLight.glassEdge };
        places = contribution(whole, at, liesEven(ov));
    } else {
        places = contribution(solidView(), at, liesEven(ov));
#ifdef AIRED
        // The air is known in the frame alone: past its edge it is as there.
        const uint2 pixel = uint2(clamp(int2(at) - int(gLight.margin), int2(0), int2(int(width), int(gLight.extent >> 16)) - 1));
        const uint word = airWordAt(pixel);
        uint4* its = gLight.samples + 4u * (gLight.edge.Load(int3(at, 0)) - 1u);
        const float near = places.apart ? 0.0 : abs(gLight.s.Load(int3(at, 0)).w);
        float2 comes = float2(0.0);  // the places see one light come and go
        for (uint j = 0; j < (places.apart ? 4u : 1u); ++j) {
            Parts p = places.at[j];
            comes += (places.apart ? shares[j] : 1.0) * throughAir(p, pixel, word, places.apart ? unpackHalf2(its[j].w).y : near, air);
            places.at[j] = p;
        }
        if (comes.x > 1e-12) to.swell = max(comes.y * comes.y / (comes.x * comes.x), 1.0);
#endif
    }
    if (lines.any)
        for (uint j = 0; j < (places.apart ? 4u : 1u); ++j) {
            const Parts p = places.at[j];
            float3 O = p.ow.xyz, S = p.s.xyz;
            float W = p.ow.w, C = p.s.w;
            linesLaid(lines, O, W, S, C);
            places.at[j] = { float4(O, W), float4(S, C) };
        }
    const float2 bright = mostOf(places, shares);
    // What can't glow is most of a frame.
    if ((bright.x + LOOK_MOST * bright.y) * gLight.exposure <= least && all(ov.o == 0.0)) return to;
    const Held held = { places };
    const float3 B = pixelPicture(held, shares, 1.0, places.apart ? meanOf(held, shares, 1.0) : onlyOf(places.at[0])), bare = bareOf(places, shares);
    to.plain = ov.a == 0.0 && all(ov.o == 0.0);
    const bool above = (gLight.flags & ABOVE) != 0u;
    to.all = (to.plain ? B : overlayOver(ov.o, ov.a, B, above)) * gLight.exposure;
    to.seen = to.plain ? to.all : overlayOver(float3(0.0), ov.a, B, above) * gLight.exposure;
    to.allBare = (to.plain ? bare : overlayOver(ov.o, ov.a, bare, above)) * gLight.exposure;
    to.seenInk = bright.x / max(bright.x + bright.y, 1e-6);
    to.ink = lerp(to.seenInk, 1.0, ov.a);
    to.seenBare = to.plain ? to.allBare : overlayOver(float3(0.0), ov.a, bare, above) * gLight.exposure;
    return to;
}

Light lightAt(uint2 at, uint2 xy, bool inFrame, float least, LinedHere lines, float2 air) {
    Light to = composed(at, xy, inFrame, least, lines, air);
    // The overlay's own lamps, by how much of the pixel they cover.
    if (!inFrame || (gLight.flags & ABOVE) == 0u || to.plain || !(most(to.all) > (1.0 / 128.0) * gLight.exposure)) return to;
    const int2 extent = int2(int(gLight.extent & 0xffffu), int(gLight.extent >> 16));
    const OverlayRec ov = unpackOverlay(overlayRecord(gLight.overlay, gLight.overlayTiles, xy, uint(extent.x)));
    const float3 lamp = lampLight(gLight.overlay, gLight.overlayTiles, int2(xy), extent, ov.o, ov.a, float3(0.0)) * gLight.exposure;
    to.all = max(to.all, lamp), to.allBare = max(to.allBare, lamp);
    return to;
}
Light lightAt(uint2 at, uint2 xy, bool inFrame, float least) { return lightAt(at, xy, inFrame, least, (LinedHere)0, float2(0.0)); }

// Paper is no lamp: what is drawn, or shown without a look, glows from white on, and only lit things from a lower level. Else the
// light of a white page would lie as a haze over the black words on it.
float levelOf(float ink) { return gLight.level < 1.0 ? lerp(gLight.level, 1.0, ink) : gLight.level; }

// Under this nothing of a pixel shows in what is made here: of the glow, or of the veil, which has its own level.
float leastOf<let VEIL : bool>() { return VEIL ? min(gLight.level, 1.0) : gLight.level; }

// Whether nothing in a cell is above that, as its tile of the view says (palladion/tile_light.slang), which is all that is read of most
// of a frame then. `corner`: its first pixel in the frame, which the view goes beyond by a margin. Not where an overlay or a line is.
bool darkTile(uint2 p, uint width, float least) {
    float bright = lightUnder(((uint*)gLight.samples)[lightTile(p, width)], gLight.exposure);
    if ((gLight.flags & GLASS) != 0u) bright = max(bright, lightUnder(((uint*)gLight.glassSamples)[lightTile(p, width)], gLight.exposure));
    return bright <= least;
}
bool dark(int2 corner, float least) {
    if (gLight.lines != nullptr) return false;
#ifdef AIRED
    if (all(corner >= 0) && all(corner < int2(int(gLight.extent & 0xffffu), int(gLight.extent >> 16))) && airWordAt(uint2(corner)) != 0u) return false;  // the air has light of its own
#endif
    const int2 extent = int2(int(gLight.extent & 0xffffu), int(gLight.extent >> 16)), view = extent + 2 * int(gLight.margin);
    const uint2 from = uint2(max(corner + int(gLight.margin), 0)), to = uint2(min(corner + int(gLight.margin) + 3, view - 1));
    if (!darkTile(from, uint(view.x), least)) return false;
    if (any(from / LIGHT_TILE != to / LIGHT_TILE) && !(darkTile(to, uint(view.x), least) && darkTile(uint2(from.x, to.y), uint(view.x), least) && darkTile(uint2(to.x, from.y), uint(view.x), least))) return false;
    if ((gLight.flags & HAS_OVERLAY) == 0u || any(corner < 0) || any(corner >= extent)) return true;  // cells lie in the frame or out of it
    return gLight.overlayTiles != nullptr && all(overlayTile(gLight.overlayTiles, uint2(corner), uint(extent.x)) == 0u);
}

uint cellsAcross() { return ((gLight.extent & 0xffffu) + 3u) / 4u; }

// Where the veil's records begin.
uint veilRecords() { return cellsAcross() * (((gLight.extent >> 16) + 3u) / 4u); }

void light<let VEIL : bool>(uint3 t) {
    const uint2 extent = uint2(gLight.extent & 0xffffu, gLight.extent >> 16);
    const uint across = cellsAcross();
    if (t.x >= across || t.y >= gPush.rows) return;
    const uint2 cell = uint2(t.x, gPush.row0 + t.y);
    GlowCell sum = GlowCell(), veil = GlowCell();
    const bool lit = !dark(int2(cell) * 4, leastOf<VEIL>());
    for (uint k = 0; k < 16u && lit; ++k) {
        const uint2 at = uint2(k & 3u, k >> 2u), xy = cell * 4u + at;
        if (any(xy >= extent)) continue;
        const Light one = lightAt(xy + gLight.margin, xy, true, leastOf<VEIL>());
        sum.add(at, glowOf(one.all, levelOf(one.ink), 1.0 - one.ink));
        if (VEIL) veil.add(at, glareOf(one.all, one.allBare));
    }
    gLight.records[cell.y * across + cell.x] = sum.record();
    if (VEIL) gLight.records[veilRecords() + cell.y * across + cell.x] = veil.record();
}
#ifndef AIRED
[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowLight(uint3 t : SV_DispatchThreadID) { light<false>(t); }
[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowLightVeil(uint3 t : SV_DispatchThreadID) { light<true>(t); }
#endif

// ---- The same of a frame that moves: the light of each cell of the view goes to every cell that it passes in the shutter, in
// equal parts, or a fast lamp's glow would stand at one place of the streak that the lamp draws. The cells begin in the view's
// margin: what comes into the frame meanwhile is there.

//
// Three things may glow in one cell, and each goes its own way: the overlay, which stands still in the shutter; what is solid;
// and the transparent layer before it.

static const uint GLOW_SUMS = 10u;
// A cell weighs up to 16 * (100 + 99), and its second moments up to four times that and a step's more.
static const float SUM_UNIT = 65536.0, MOMENT_UNIT = 16384.0;
// Of the veil's sums, which lie after all of those: its light ends at 65504, and some sixty cells of that may meet in one.
static const float VEIL_UNIT = 64.0, VEIL_MOMENT_UNIT = 16.0;

#ifndef AIRED
[shader("compute")]
[numthreads(64, 1, 1)]
void csGlowClear(uint3 t : SV_DispatchThreadID) {  // `row0` words a row, `rows` in all
    const uint i = t.y * gPush.row0 + t.x;
    if (i < gPush.rows) gLight.sums[i] = 0u;
}
#endif

void give(uint* to, float v, float unit) { if (v != 0.0) InterlockedAdd(*to, uint(int(floor(clamp(v * unit, -0x1p30, 0x1p30) + 0.5)))); }

// How the distance of draw `draw` grows there in that part of the shutter, by the distance it has. `near`: one over that.
float grows(uint draw, float2 at, float near) {
    if (draw >= gLight.drawn || !(near > 0.0)) return 0.0;
    const float depth = gLight.depth.x + (gLight.depth.z != 0.0 ? gLight.depth.y * near : gLight.depth.y / near);
    return dot(gLight.away[draw], float4(floor(at) + 0.5, depth, 1.0));
}
// `near` after `f` of that part.
float after(float near, float grows, float f) { return near / max(1.0 + f * grows, 1e-3); }

// What stands at a place of the view, solid or of the transparent layer: one over its distance, 0 for nothing, and how that grows.
float2 solidAt(float2 at) {
    const uint2 n = gLight.near.Load(int3(int2(floor(at)), 0));
    const float near = n.y != 0u ? asfloat(n.x) : 0.0;
    return float2(near, grows(n.y - 1u, at, near));
}
float2 layerAt(float2 at) {
    const float2 n = gLight.glassNear.Load(int3(int2(floor(at)), 0));
    if (!(n.x > 0.0)) return float2(0.0);
    const float z = depthOf(n.x, gLight.range) - gLight.depth.x, near = gLight.depth.z != 0.0 ? z / gLight.depth.y : gLight.depth.y / z;
    return float2(near, grows(drawOf(n.y), at, near));
}
// What of the light behind it the layer lets through at a pixel; and its own light's part of all that the pixel gives.
float through(int3 on) { return 1.0 - ((gLight.flags & GLASS_DISPLAY) != 0u ? gLight.glassDisplay.Load(on).w : gLight.glassLight.Load(on).w); }
float layerPart(uint2 at) {
    const int3 on = int3(at, 0);
    float own = most(gLight.glassLight.Load(on).xyz);
    if ((gLight.flags & GLASS_DISPLAY) != 0u) own += most(gLight.glassDisplay.Load(on).xyz);
    const float2 bright = mostOf(contribution(solidView(), at), float4(0.25));
    const float behind = max(through(on), 0.0) * (bright.x + bright.y);
    return own > 0.0 ? own / (own + behind) : 0.0;
}

// Whether what is seen at `to` after `f` of that part hides what is `near` there: its place is asked twice, the second time where
// what is seen there now came from. So what moves along with a lamp, its shade or its stand, hides none of its way. Each with the
// distance that it has then, or a light that goes away would hide itself.
bool nearer(float2 seen, float f, float near) { return seen.x > 0.0 && after(seen.x, seen.y, f) > 1.02 * near; }
bool layerHides(float2 at, float f, float near) { return nearer(layerAt(at), f, near) && through(int3(int2(floor(at)), 0)) < 0.5; }
bool hidden(float2 to, float f, float near, bool behindLayer) {
    const float2 at = to + float(gLight.margin);
    if (nearer(solidAt(at), f, near) && nearer(solidAt(at - f * gLight.motion.Load(int3(int2(floor(at)), 0))), f, near)) return true;
    return behindLayer && layerHides(at, f, near) && layerHides(at - f * gLight.glassMotion.Load(int3(int2(floor(at)), 0)), f, near);
}

// The cards at a pixel of the frame at a moment of the shutter, 0 to 1, that lie before what is `near` (0: all): their light,
// and what they let through of what is behind them; of the light the part that is the scene's, by the look above; and `bare`, all of it before
// the look, as bareOf has it. Compare depths at the source in the first view, read coverage at the pixel to which the light has moved.
float4 cardsBefore(Cards* cards, uint2 pixel, float t, float2 source, float near, out float3 lit, out float3 bare) {
    lit = bare = 0.0;
    float4 sum = float4(0, 0, 0, 1);
    if (cards->words == 0u) return sum;
    uint until = cards->count, behind = 0u;
    if (near > 0.0) {
        const float z = gLight.depth.x + (gLight.depth.z != 0.0 ? gLight.depth.y * near : gLight.depth.y / near);
        until = cardRank(cards, 0u, z), behind = cardsBehind(cards, 0u, source + float(gLight.margin), z);
    }
    CardBits bits = CardBits(cards, pixel);
    while (sum.w > 1.0 / 1024.0 && bits.more()) {
        const uint k = bits.next(), leans = cards->of[k].leans;
        if (leans != 0u ? (behind >> (leans - 1u) & 1u) != 0u : k >= until) continue;
        CardReader card = CardReader(cards, k);
        const CardShown v = card.time(cards, pixel, t, false);
        float3 shown = v.ink.xyz, plain = v.ink.xyz;
#ifdef LIT_CARDS
        if (v.lit.w > 0.0) {
            const float3 seen = v.lit.w * toneMap(v.lit.xyz / v.lit.w);
            lit += sum.w * seen, shown += seen, plain += sceneInSrgb(v.lit.xyz);
        }
#endif
        bare += sum.w * plain;
        sum = float4(sum.xyz + sum.w * shown, sum.w * (1.0 - v.hides()));
    }
    return sum;
}
// The view's instant, as a moment of the shutter; a view's part of it is its first half.
float momentOf(float f) { return (f - gLight.past.x) / (gLight.past.y - gLight.past.x); }

// What glows of one thing in a cell, how far it goes in that part, and `seen`: how near it is, and how its distance grows. `bright`: its
// largest channel, from which it glows, and how softly that begins (glowOf's).
struct Glowing {
    GlowCell sum;
    float2 way, seen;
    float3 bright;
    __init() { sum = GlowCell(); way = float2(0.0); seen = float2(0.0); bright = float3(0.0); }
    [mutating] void add(uint2 at, float4 glow, float2 motion, float2 where, float3 of) {
        const float before = sum.weight;
        sum.add(at, glow);
        way += (sum.weight - before) * motion;
        seen += (sum.weight - before) * where;
        bright += (sum.weight - before) * of;
    }
}
// Of a glow, and of its halation, what is left when a share of the light gets through: less than that share, as light that is less glows less.
float2 dimmed(float3 bright, float share, bool veil) {
    const float m = bright.x, less = share * m, level = bright.y, high = max(level, 1.0);
    if (veil) return m > 1.0 ? max(share - 1.0 / m, 0.0) / (1.0 - 1.0 / m) : 0.0;
    if (!(less > level)) return 0.0;
    return float2(lerp(less - level, glowBegins(less - level), bright.z) / lerp(m - level, glowBegins(m - level), bright.z), m > high ? max(less - high, 0.0) / (m - high) : 0.0);
}

// Gives it to every cell on its way, whose middle is `corner` + 2 at first. `sums`: from the first cell's on.
// `cards`: those that hide it meanwhile are asked, for what stands still too.
void spread<let cards : bool>(Glowing it, int2 corner, bool behindLayer, bool veil, uint* sums, float unit, float momentUnit) {
    const GlowCell sum = it.sum;
    if (!(sum.weight > 0.0)) return;
    const float2 extent = float2(gLight.extent & 0xffffu, gLight.extent >> 16);
    const float2 motion = it.way / sum.weight, all = motion * (gLight.past.y - gLight.past.x), seen = it.seen / sum.weight;
    const float3 bright = it.bright / sum.weight;
    const uint n = uint(clamp(ceil(length(all) * 0.25), cards ? 8.0 : 1.0, 1024.0));
    const float2 centre = sum.first / sum.weight, step = all / float(n);
    // Its own spread about its centre, and that of the piece of the way that each part stands for.
    const float3 wide = sum.second / sum.weight - float3(centre * centre, centre.x * centre.y) + float3(step * step, step.x * step.y) * (1.0 / 12.0);
    const uint across = cellsAcross();
    for (uint i = 0; i < n; ++i) {
        const float f = lerp(gLight.past.x, gLight.past.y, (float(i) + 0.5) / float(n));
        const float2 to = float2(corner) + 2.0 + centre + f * motion;
        if (any(to < 0.0) || any(to >= extent)) continue;
        if (length(all) > 4.0 && seen.x > 0.0 && hidden(to, f, after(seen.x, seen.y, f), behindLayer)) continue;
        float2 share = 1.0 / float(n);
        if (cards) {
            float3 lit, bare;
            const float open = cardsBefore(gLight.cards, uint2(to), momentOf(f), float2(corner) + 1.5 + centre, seen.x, lit, bare).w;
            if (open < 1.0) share *= dimmed(bright, open, veil);
        }
        const float4 its = sum.sum * float4(share.xxx, share.y);
        const float weight = (sum.weight - sum.sum.w) * share.x + its.w;  // GlowCell.add's
        if (!(weight > 0.0)) continue;
        const uint2 cell = uint2(to) / 4u;
        const float2 p = to - (float2(cell) * 4.0 + 2.0);
        uint* s = sums + GLOW_SUMS * (cell.y * across + cell.x);
        for (uint c = 0; c < 4u; ++c) give(s + c, its[c], unit);
        give(s + 4, weight, unit);
        give(s + 5, weight * p.x, momentUnit);
        give(s + 6, weight * p.y, momentUnit);
        give(s + 7, weight * (wide.x + p.x * p.x), momentUnit);
        give(s + 8, weight * (wide.y + p.y * p.y), momentUnit);
        give(s + 9, weight * (wide.z + p.x * p.y), momentUnit);
    }
}

void moved<let cards : bool, let VEIL : bool>(uint3 t) {
    const int2 extent = int2(int(gLight.extent & 0xffffu), int(gLight.extent >> 16)), view = extent + 2 * int(gLight.margin);
    const int2 corner = int2(t.xy) * 4 - ((int(gLight.margin) + 3) & ~3);
    if (any(corner >= extent + int(gLight.margin))) return;
    bool shows = false;
    if (cards && all(corner >= 0) && all(corner < extent) && gLight.cards->words != 0u) {
        CardBits bits = CardBits(gLight.cards, uint2(corner));
        shows = bits.more();
    }
    if (!shows && dark(corner, leastOf<VEIL>())) return;
    const bool layered = (gLight.flags & GLASS_MOVES) != 0u;
    Glowing still, solid, layer, stillVeil, solidVeil, layerVeil;
    for (uint k = 0; k < 16u; ++k) {
        const uint2 at = uint2(k & 3u, k >> 2u);
        const int2 xy = corner + int2(at), on = xy + int(gLight.margin);
        if (any(on < 0) || any(on >= view)) continue;
        const Light light = lightAt(uint2(on), uint2(xy), all(xy >= 0) && all(xy < extent), leastOf<VEIL>());
        LinedHere lines = (LinedHere)0;
        if (gLight.lines != nullptr && all(xy >= 0) && all(xy < extent)) lines = linedAt(gLight.lines, xy, float2(0.0, 1.0));
        // Over 200 is brighter than any look is.
        if (cards && all(xy >= 0) && all(xy < extent)) {  // what glows of the cards themselves, under the overlay; the moments' turn goes round the cell
            // They are shown without a look, as paper is, but for those that stand in the scene's light, which glow as other lit things do. A
            // veil's light begins at white wherever the bloom's does.
            // Every cell has all sixteen moments, as does every row and column of four cells.
            // A bright edge that goes a pixel a moment cannot stay in step with the samples.
            const uint phase = uint(corner.x + corner.y) >> 2u;
            const uint moment = ((at.x + at.y) & 3u) | (((at.x + 2u * at.y + phase) & 3u) << 2u);
            const float t = (float(moment) + 0.5) / 16.0, solidNear = solidAt(float2(on) + 0.5).x;
            float3 lit, bare;
            float3 own = cardsBefore(gLight.cards, uint2(xy), t, float2(xy), solidNear, lit, bare).xyz;
#ifdef LIT_CARDS
            const float ink = 1.0 - saturate(most(lit) / max(most(own), 1e-6));
#else
            const float ink = 1.0;
#endif
            const float level = (VEIL ? min(levelOf(ink), 1.0) : levelOf(ink)) / gLight.exposure;
            const float pane = layered ? layerAt(float2(on) + 0.5).x : 0.0;
            if (pane > solidNear && most(own) > level) {  // the layer dims what lies behind it
                float3 bareBefore;
                const float3 before = cardsBefore(gLight.cards, uint2(xy), t, float2(xy), pane, lit, bareBefore).xyz;
                const float open = max(through(int3(on, 0)), 0.0);
                own = before + open * max(own - before, float3(0.0)), bare = bareBefore + open * max(bare - bareBefore, float3(0.0));
            }
            if (lines.lines && most(own) > level) {  // and the lines what lies behind them
                float3 bareBefore;
                const float3 before = min(cardsBefore(gLight.cards, uint2(xy), t, float2(xy), 1.0 / awayOf(lines), lit, bareBefore).xyz, own);
                float open = 1.0;
                [ForceUnroll] for (uint which = 0; which < kLined; ++which) if (lines.of[which].area > 0.0) open *= 1.0 - lines.of[which].cover;
                bareBefore = min(bareBefore, bare), own = before + open * (own - before), bare = bareBefore + open * (bare - bareBefore);
            }
            if (most(own) > level) {
                float left = gLight.exposure;
                if ((gLight.flags & HAS_OVERLAY) != 0u) left *= 1.0 - unpackOverlay(overlayRecord(gLight.overlay, gLight.overlayTiles, uint2(xy), uint(extent.x))).a;
                still.add(at, min(glowOf(left * own, levelOf(ink), 1.0 - ink), 200.0), float2(0.0), float2(0.0), float3(0.0));
                if (VEIL) stillVeil.add(at, glareOf(left * own, left * bare), float2(0.0), float2(0.0), float3(0.0));
            }
        }
        float4 glow = min(glowOf(light.all, levelOf(light.ink), 1.0 - light.ink), 200.0);
        float4 veil = VEIL ? glareOf(light.all, light.allBare) : float4(0.0);
        // The lines' pictures are of the whole shutter, as far as they go in it: what they add stays where they are, and what they hide of the rest
        // goes on without it. So with what the air makes of the light.
        const bool inFrame = all(xy >= 0) && all(xy < extent);
        bool over = lines.any;
#ifdef AIRED
        over = over || (inFrame && airWordAt(uint2(xy)) != 0u);
#endif
        if (over) {
            if (lines.any && layered) {  // what lies behind the transparent layer hides nothing of its light
                const float behind = behindOf(lines);
                const float4 lit = gLight.glassLight.Load(int3(on, 0));
                float3 shown = float3(0.0);
                if ((gLight.flags & GLASS_DISPLAY) != 0u) shown = gLight.glassDisplay.Load(int3(on, 0)).xyz;
                lines.front = { behind * float4(shown, lit.w), behind * lit.xyz, 1.0 - behind * (1.0 - through(int3(on, 0))) };
            }
            if (lines.lines && cards) {
                float3 ofLight, ofAll;
                const float sent = cardsBefore(gLight.cards, uint2(xy), 0.5, float2(xy), 1.0 / awayOf(lines), ofLight, ofAll).w;
                [ForceUnroll] for (uint which = 0; which < kLined; ++which) lines.of[which].sent = sent;
            }
            // What glows is the light of each instant, of which the look keeps the less, the stronger it is: by the mean of the shutter a lamp would glow more as it goes
            // by than while it stands. So the air's light is taken as two, each for a part of the time, that have its mean and its swell.
            float4 whole = float4(0.0), wholeVeil = float4(0.0);
            float swell = 1.0;
            [loop] for (uint turn = 0u; turn < 3u; ++turn) {  // first by the mean, which will do where nothing comes and goes
                const float apart = sqrt(swell - 1.0), strong = 1.0 / max(swell, 2.0);
                const float times = turn == 0u ? 1.0 : turn == 1u ? max(1.0 + apart, swell) : max(1.0 - apart, 0.0), share = turn == 0u ? 1.0 : turn == 1u ? strong : 1.0 - strong;
                const Light lined = lightAt(uint2(on), uint2(xy), true, leastOf<VEIL>(), lines, float2(1.0, times));
                if (turn == 0u && lined.swell > 1.005) {
                    swell = lined.swell;
                    continue;
                }
                whole += share * min(glowOf(lined.all, levelOf(lined.ink), 1.0 - lined.ink), 200.0);
                if (VEIL) wholeVeil += share * glareOf(lined.all, lined.allBare);
                if (turn == 0u) break;
            }
            still.add(at, max(whole - glow, 0.0), float2(0.0), float2(0.0), float3(0.0));
            glow = min(glow, whole);
            if (VEIL) {
                stillVeil.add(at, max(wholeVeil - veil, 0.0), float2(0.0), float2(0.0), float3(0.0));
                veil = min(veil, wholeVeil);
            }
        }
        if (all(glow == 0.0) && (!VEIL || all(veil == 0.0))) continue;
        const float4 seen = light.plain ? glow : min(glowOf(light.seen, levelOf(light.seenInk), 1.0 - light.seenInk), glow);
        const float4 seenVeil = !VEIL ? float4(0.0) : light.plain ? veil : min(glareOf(light.seen, light.seenBare), veil);
        if (!light.plain) {
            still.add(at, glow - seen, float2(0.0), float2(0.0), float3(0.0));
            if (VEIL) stillVeil.add(at, veil - seenVeil, float2(0.0), float2(0.0), float3(0.0));
        }
        if (all(seen == 0.0) && (!VEIL || all(seenVeil == 0.0))) continue;
        const float2 place = float2(on) + 0.5;
        const float3 bright = float3(most(light.seen), levelOf(light.seenInk), 1.0 - light.seenInk);
        const float own = layered && gLight.glassNear.Load(int3(on, 0)).x > 0.0 ? layerPart(uint2(on)) : 0.0;
        if (own > 0.0) {
            const float2 motion = gLight.glassMotion.Load(int3(on, 0)), there = layerAt(place);
            layer.add(at, own * seen, motion, there, bright);
            if (VEIL) layerVeil.add(at, own * seenVeil, motion, there, bright);
        }
        if (own < 1.0) {
            const float2 motion = gLight.motion.Load(int3(on, 0)), there = solidAt(place);
            solid.add(at, (1.0 - own) * seen, motion, there, bright);
            if (VEIL) solidVeil.add(at, (1.0 - own) * seenVeil, motion, there, bright);
        }
    }
    spread<false>(still, corner, false, false, gLight.sums, SUM_UNIT, MOMENT_UNIT);
    spread<cards>(solid, corner, layered, false, gLight.sums, SUM_UNIT, MOMENT_UNIT);
    spread<cards>(layer, corner, false, false, gLight.sums, SUM_UNIT, MOMENT_UNIT);
    if (VEIL) {
        uint* sums = gLight.sums + GLOW_SUMS * veilRecords();
        spread<false>(stillVeil, corner, false, true, sums, VEIL_UNIT, VEIL_MOMENT_UNIT);
        spread<cards>(solidVeil, corner, layered, true, sums, VEIL_UNIT, VEIL_MOMENT_UNIT);
        spread<cards>(layerVeil, corner, false, true, sums, VEIL_UNIT, VEIL_MOMENT_UNIT);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csGlowMoved(uint3 t : SV_DispatchThreadID) { moved<false, false>(t); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csGlowMovedVeil(uint3 t : SV_DispatchThreadID) { moved<false, true>(t); }
#ifndef AIRED  // cards are read as pictures where nothing is in the air
[shader("compute")]
[numthreads(8, 8, 1)]
void csGlowMovedCards(uint3 t : SV_DispatchThreadID) { moved<true, false>(t); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csGlowMovedCardsVeil(uint3 t : SV_DispatchThreadID) { moved<true, true>(t); }

[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowCollect(uint3 t : SV_DispatchThreadID) {
    const uint across = cellsAcross();
    // With a veil's cells there are twice the rows.
    if (t.x >= across || t.y >= gPush.rows) return;
    const uint i = t.y * across + t.x;
    const bool veil = i >= veilRecords();
    const float unit = veil ? 1.0 / VEIL_UNIT : 1.0 / SUM_UNIT, momentUnit = veil ? 1.0 / VEIL_MOMENT_UNIT : 1.0 / MOMENT_UNIT;
    uint* s = gLight.sums + GLOW_SUMS * i;
    GlowCell sum = GlowCell();
    sum.sum = float4(float(s[0]), float(s[1]), float(s[2]), float(s[3])) * unit;
    sum.weight = float(s[4]) * unit;
    sum.first = float2(float(int(s[5])), float(int(s[6]))) * momentUnit;
    sum.second = float3(float(int(s[7])), float(int(s[8])), float(int(s[9]))) * momentUnit;
    gLight.records[i] = sum.record();
}
#endif
