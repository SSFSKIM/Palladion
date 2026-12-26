// engine.finish.source3d (cpp/render/view3d/include/palladion/render/view3d/glow.h): the small picture that bloom and halation
// start from (palladion/glow_source.slang), of a frame with 3D. The composite's own picture ends at white, so this reads the view
// and the overlay that the composite reads, and gives the 3D light the look of a screen 100 times as bright (look_light.slang).
#include "palladion/look_light.slang"
#include "palladion/glow_source.slang"

#include "../view3d/moment_cards.slang"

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
    Cards* cards;      // csGlowMovedCards': those that are read as pictures, which no view has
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
float3 ocioViewTransform(uint view, float3 x) { return x; }
#define OWN_LOOK
float3 toneMap(float3 x) { return lookLight(gLight.flags >> 8, x * gLight.exposure) / gLight.exposure; }
float exposureOfLook() { return gLight.exposure; }
#include "../regions/compose_step.slang"
#include "../view3d/draw_code.slang"

// compose_step.slang's closeRun of one step, exposed, with the other look: `all`, and `seen`, what of it is the view's, as much as
// the overlay lets through. `at`: the pixel of the view; `inFrame`: whether the frame has it, as `xy`.
struct Light {
    float3 all, seen;
    bool plain;  // the two are one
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
View solidView() { const View v = { gLight.samples, gLight.stored, 1u, gLight.ow, gLight.s, gLight.edge }; return v; }
Light lightAt(uint2 at, uint2 xy, bool inFrame) {
    const uint width = gLight.extent & 0xffffu;
    const OverlayRec ov = unpackOverlay(inFrame && (gLight.flags & HAS_OVERLAY) != 0u ? overlayRecord(gLight.overlay, gLight.overlayTiles, xy, width) : uint4(0u));
    Light to = { float3(0.0), float3(0.0), true };
    if (ov.a == 1.0) {
        to.all = srgbDecode(ov.o) * gLight.exposure;
        to.plain = false;
        return to;
    }
    const float4 shares = sampleShares(ov);
    Places places;
    // Two calls: threads of one group that take one view and the other must not share a texture's handle.
    if ((gLight.flags & GLASS) != 0u && gLight.glassNear.Load(int3(at, 0)).y != 0.0) {
        const View whole = { gLight.glassSamples, gLight.glassStored, 1u, gLight.glassOw, gLight.glassS, gLight.glassEdge };
        places = contribution(whole, at, shares);
    } else places = contribution(solidView(), at, shares);
    const float2 bright = mostOf(places, shares);
    // What can't glow is most of a frame.
    if ((bright.x + LOOK_MOST * bright.y) * gLight.exposure <= gLight.level && all(ov.o == 0.0)) return to;
    const Held held = { places };
    const float3 B = pixelPicture(held, shares, 1.0, places.apart ? meanOf(held, shares, 1.0) : onlyOf(places.at[0]));
    to.plain = ov.a == 0.0 && all(ov.o == 0.0);
    const bool above = (gLight.flags & ABOVE) != 0u;
    to.all = (to.plain ? B : overlayOver(ov.o, ov.a, B, above)) * gLight.exposure;
    to.seen = to.plain ? to.all : overlayOver(float3(0.0), ov.a, B, above) * gLight.exposure;
    return to;
}

uint cellsAcross() { return ((gLight.extent & 0xffffu) + 3u) / 4u; }

[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowLight(uint3 t : SV_DispatchThreadID) {
    const uint2 extent = uint2(gLight.extent & 0xffffu, gLight.extent >> 16);
    const uint across = cellsAcross();
    if (t.x >= across || t.y >= gPush.rows) return;
    const uint2 cell = uint2(t.x, gPush.row0 + t.y);
    GlowCell sum = GlowCell();
    for (uint k = 0; k < 16u; ++k) {
        const uint2 at = uint2(k & 3u, k >> 2u), xy = cell * 4u + at;
        if (all(xy < extent)) sum.add(at, glowOf(lightAt(xy + gLight.margin, xy, true).all, gLight.level));
    }
    gLight.records[cell.y * across + cell.x] = sum.record();
}

// ---- The same of a frame that moves: the light of each cell of the view goes to every cell that it passes in the shutter, in
// equal parts, or a fast lamp's glow would stand at one place of the streak that the lamp draws. The cells begin in the view's
// margin: what comes into the frame meanwhile is there.

//
// Three things may glow in one cell, and each goes its own way: the overlay, which stands still in the shutter; what is solid;
// and the transparent layer before it.

static const uint GLOW_SUMS = 10u;
// A cell weighs up to 16 * (100 + 99), and its second moments up to four times that and a step's more.
static const float SUM_UNIT = 65536.0, MOMENT_UNIT = 16384.0;

[shader("compute")]
[numthreads(64, 1, 1)]
void csGlowClear(uint3 t : SV_DispatchThreadID) {  // `row0` words a row, `rows` in all
    const uint i = t.y * gPush.row0 + t.x;
    if (i < gPush.rows) gLight.sums[i] = 0u;
}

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
// and what they let through of what is behind them. Their order and that thing's depth are the view's.
float4 cardsBefore(Cards* cards, uint2 pixel, float t, float near) {
    float4 sum = float4(0, 0, 0, 1);
    if (cards->words == 0u) return sum;
    uint until = cards->count, behind = 0u;
    if (near > 0.0) {
        const float z = gLight.depth.x + (gLight.depth.z != 0.0 ? gLight.depth.y * near : gLight.depth.y / near);
        until = cardRank(cards, 0u, z), behind = cardsBehind(cards, 0u, float2(pixel + gLight.margin), z);
    }
    CardBits bits = CardBits(cards, pixel);
    while (sum.w > 1.0 / 1024.0 && bits.more()) {
        const uint k = bits.next(), leans = cards->of[k].leans;
        if (leans != 0u ? (behind >> (leans - 1u) & 1u) != 0u : k >= until) continue;
        CardReader card = CardReader(cards, k);
        const float4 v = card.time(cards, pixel, t, false);
        sum = float4(sum.xyz + sum.w * v.xyz, sum.w * (1.0 - v.w));
    }
    return sum;
}
// The view's instant, as a moment of the shutter; a view's part of it is its first half.
float momentOf(float f) { return (f - gLight.past.x) / (gLight.past.y - gLight.past.x); }

// What glows of one thing in a cell, how far it goes in that part, and `seen`: how near it is, and how its distance grows.
struct Glowing {
    GlowCell sum;
    float2 way, seen;
    __init() { sum = GlowCell(); way = float2(0.0); seen = float2(0.0); }
    [mutating] void add(uint2 at, float4 glow, float2 motion, float2 where) {
        const float before = sum.weight;
        sum.add(at, glow);
        way += (sum.weight - before) * motion;
        seen += (sum.weight - before) * where;
    }
}

// Gives it to every cell on its way, whose middle is `corner` + 2 at first.
// `cards`: those that hide it meanwhile are asked, for what stands still too.
void spread<let cards : bool>(Glowing it, int2 corner, bool behindLayer) {
    const GlowCell sum = it.sum;
    if (!(sum.weight > 0.0)) return;
    const float2 extent = float2(gLight.extent & 0xffffu, gLight.extent >> 16);
    const float2 motion = it.way / sum.weight, all = motion * (gLight.past.y - gLight.past.x), seen = it.seen / sum.weight;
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
        float share = 1.0 / float(n);
        if (cards) share *= cardsBefore(gLight.cards, uint2(to), momentOf(f), after(seen.x, seen.y, f)).w;
        if (!(share > 0.0)) continue;
        const float weight = sum.weight * share;
        const uint2 cell = uint2(to) / 4u;
        const float2 p = to - (float2(cell) * 4.0 + 2.0);
        uint* s = gLight.sums + GLOW_SUMS * (cell.y * across + cell.x);
        for (uint c = 0; c < 4u; ++c) give(s + c, sum.sum[c] * share, SUM_UNIT);
        give(s + 4, weight, SUM_UNIT);
        give(s + 5, weight * p.x, MOMENT_UNIT);
        give(s + 6, weight * p.y, MOMENT_UNIT);
        give(s + 7, weight * (wide.x + p.x * p.x), MOMENT_UNIT);
        give(s + 8, weight * (wide.y + p.y * p.y), MOMENT_UNIT);
        give(s + 9, weight * (wide.z + p.x * p.y), MOMENT_UNIT);
    }
}

void glowMoved<let cards : bool>(uint3 t) {
    const int2 extent = int2(int(gLight.extent & 0xffffu), int(gLight.extent >> 16)), view = extent + 2 * int(gLight.margin);
    const int2 corner = int2(t.xy) * 4 - ((int(gLight.margin) + 3) & ~3);
    if (any(corner >= extent + int(gLight.margin))) return;
    const bool layered = (gLight.flags & GLASS_MOVES) != 0u;
    Glowing still, solid, layer;
    for (uint k = 0; k < 16u; ++k) {
        const uint2 at = uint2(k & 3u, k >> 2u);
        const int2 xy = corner + int2(at), on = xy + int(gLight.margin);
        if (any(on < 0) || any(on >= view)) continue;
        const Light light = lightAt(uint2(on), uint2(xy), all(xy >= 0) && all(xy < extent));
        // Over 200 is brighter than any look is.
        const float4 glow = min(glowOf(light.all, gLight.level), 200.0);
        if (cards && all(xy >= 0) && all(xy < extent)) {  // what glows of the cards themselves, under the overlay; the moments' turn goes round the cell
            const float t = (float((5u * k) % 16u) + 0.5) / 16.0, solidNear = solidAt(float2(on) + 0.5).x;
            float3 own = cardsBefore(gLight.cards, uint2(xy), t, solidNear).xyz;
            const float pane = layered ? layerAt(float2(on) + 0.5).x : 0.0;
            if (pane > solidNear && most(own) * gLight.exposure > gLight.level) {  // the layer dims what lies behind it
                const float3 before = cardsBefore(gLight.cards, uint2(xy), t, pane).xyz;
                own = before + max(through(int3(on, 0)), 0.0) * max(own - before, float3(0.0));
            }
            if (most(own) * gLight.exposure > gLight.level) {
                float left = 1.0;
                if ((gLight.flags & HAS_OVERLAY) != 0u) left -= unpackOverlay(overlayRecord(gLight.overlay, gLight.overlayTiles, uint2(xy), uint(extent.x))).a;
                still.add(at, min(glowOf(left * own * gLight.exposure, gLight.level), 200.0), float2(0.0), float2(0.0));
            }
        }
        if (all(glow == 0.0)) continue;
        const float4 seen = light.plain ? glow : min(glowOf(light.seen, gLight.level), glow);
        if (!light.plain) still.add(at, glow - seen, float2(0.0), float2(0.0));
        if (all(seen == 0.0)) continue;
        const float2 place = float2(on) + 0.5;
        const float own = layered && gLight.glassNear.Load(int3(on, 0)).x > 0.0 ? layerPart(uint2(on)) : 0.0;
        if (own > 0.0) layer.add(at, own * seen, gLight.glassMotion.Load(int3(on, 0)), layerAt(place));
        if (own < 1.0) solid.add(at, (1.0 - own) * seen, gLight.motion.Load(int3(on, 0)), solidAt(place));
    }
    spread<false>(still, corner, false);
    spread<cards>(solid, corner, layered);
    spread<cards>(layer, corner, false);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csGlowMoved(uint3 t : SV_DispatchThreadID) { glowMoved<false>(t); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csGlowMovedCards(uint3 t : SV_DispatchThreadID) { glowMoved<true>(t); }

[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowCollect(uint3 t : SV_DispatchThreadID) {
    const uint across = cellsAcross();
    if (t.x >= across || t.y >= gPush.rows) return;
    const uint i = t.y * across + t.x;
    uint* s = gLight.sums + GLOW_SUMS * i;
    GlowCell sum = GlowCell();
    sum.sum = float4(float(s[0]), float(s[1]), float(s[2]), float(s[3])) / SUM_UNIT;
    sum.weight = float(s[4]) / SUM_UNIT;
    sum.first = float2(float(int(s[5])), float(int(s[6]))) / MOMENT_UNIT;
    sum.second = float3(float(int(s[7])), float(int(s[8])), float(int(s[9]))) / MOMENT_UNIT;
    gLight.records[i] = sum.record();
}
