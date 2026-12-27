// How engine.world2d lays the pictures of planes among the layers that face the camera (world_layout.h, PLANE_WORDS;
// cpp/scene's planes.h, order_along and lay_down). A plane lies directly behind the first of those, from the back, that is
// nearer than it, which is another place at every pixel; and within a pixel, and behind it across the lens, a part of it lies in
// front of a layer and the rest behind. As the layers are gone through from the front, a plane that is all before what is still
// to come is laid at once, and one that is not is kept, and the layers after it with it, until it is. Then all that was kept
// is laid by the pixel's looks (Planes::resolve). What stands on a plane covers it wherever it shows.
//
// While the shutter is open a plane moves by a map with nine numbers, along a parabola between its three places as every layer
// does. Its light and its share are means over the shutter, each by itself.
#pragma once
#include "plane_levels.slang"
#include "world_read.slang"
#include "../common/palladion/pixel_looks.slang"

uint4* planeOf(uint p) { return (uint4*)(g.table + g.planesAt) + PLANE_WORDS / 4 * p; }
// By numbers and not by steps of a pointer, which the compiler makes negative where layers are gone through from the front.
uint layerWord(uint k, uint word) { return *(uint*)(uint64_t(g.table) + 4u * (WORLD_LAYER_WORDS * k + word)); }
float runningNear(uint k) { return asfloat(layerWord(k, WORLD_NEAR)); }
uint standsOn(uint k) { return layerWord(k, WORLD_STANDS); }
float runningNears(uint k) { return asfloat(layerWord(k, WORLD_NEARS)); }
float linear(float3 f, float2 q) { return f.x * q.x + f.y * q.y + f.z; }
// How many layers are behind what is `near`: from `low` on, at most `high`.
uint slotAt(float near, uint low, uint high) {
    while (low < high) {
        const uint mid = (low + high) / 2u;
        if (runningNear(mid) > near) high = mid;
        else low = mid + 1u;
    }
    return low;
}
uint flagsOfPlane(uint4* P) { return P[PLANE_FLAGS / 4].w; }
uint nameOf(uint4* P) { return P[PLANE_NAME / 4].y; }
uint* planeProduct(uint4* P) { return (uint*)g.products[P[PLANE_PRODUCT / 4][PLANE_PRODUCT % 4]]; }

static const uint kPlaneCounts = (1u << PLANE_COUNT) - 1u;
uint highOf(uint word) { return (word >> 4) & kPlaneCounts; }
uint lowOf(uint word) { return word >> (4 + PLANE_COUNT); }
// What 1 / z gains while the shutter is open.
float3 gainsOf(uint4* P) { return asfloat(uint3(P[PLANE_BACK / 4].w, P[PLANE_BACK / 4 + 1].w, P[PLANE_BACK / 4 + 2].w)); }
float2 planeGain(uint4* P, uint end, float2 q) {
    uint4* R = P + (end == 0u ? PLANE_BACK : PLANE_ON) / 4;
    const float w = linear(asfloat(R[2].xyz), q);
    if (!(w > 1e-3f)) return float2(0.0f);  // it isn't seen there then
    return float2(linear(asfloat(R[0].xyz), q), linear(asfloat(R[1].xyz), q)) * (1.0f / w) - q;
}
// What a plane's picture is under a tile of the frame, while the shutter is open.
struct LookedAt {
    uint is;
};
LookedAt lookPlane(uint p, uint2 tile) {
    uint4* P = planeOf(p);
    float2 from = float2(16u * tile), to = from + 15.0f;
    if ((flagsOfPlane(P) & PLANE_IS_SMEARED) != 0u) {
        const float2 a = from, b = to;
        for (uint i = 0u; i < 4u; ++i) {
            const float2 q = float2((i & 1u) != 0u ? b.x : a.x, (i & 2u) != 0u ? b.y : a.y);
            const float2 back = planeGain(P, 0u, q), on = planeGain(P, 1u, q), past = 0.125f * (abs(back) + abs(on));
            from = min(from, q + min(min(back, on), 0.0f) - past), to = max(to, q + max(max(back, on), 0.0f) + past);
        }
    }
    const int2 first = int2(floor(from * (1.0f / 16.0f))) - int2(P[0].xy) / 16, last = int2(floor(to * (1.0f / 16.0f))) - int2(P[0].xy) / 16;
    const int2 a = max(first, int2(0)), b = min(last, int2(P[0].zw) - 1), many = b - a + 1;
    if (any(many <= 0)) return {0u};
    uint is = 0u;
    if (many.x * many.y > 144) is = SEEN_SHOWS | SEEN_FINE;  // a long way across: read it
    else {
        uint all = 15u;
        for (int y = a.y; y <= b.y; ++y)
            for (int x = a.x; x <= b.x; ++x) {
                const uint one = planeProduct(P)[uint(y) * P[0].z + uint(x)];
                is |= one, all &= one;
            }
        is = (is & 7u) | (all & SEEN_HIDES);
        if (many.x * many.y > 1) is |= SEEN_FINE;
    }
    if (any(a != first) || any(b != last)) is &= ~SEEN_HIDES;
    return {(is & SEEN_SHOWS) != 0u ? is : 0u};
}
// A tile's word of a plane.
uint foundPlane(uint p, uint2 tile) {
    uint4* P = planeOf(p);
    if ((flagsOfPlane(P) & PLANE_IS_LAYER) != 0u) return 0u;  // among the layers' own
    const uint is = lookPlane(p, tile).is;
    if (is == 0u) return 0u;
    uint low = P[PLANE_SLOT / 4].x, high = low;
    if ((flagsOfPlane(P) & PLANE_IS_LEVEL) == 0u) {
        const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
        const float4 disc = asfloat(P[PLANE_DISC / 4]);
        const float2 mid = float2(16u * tile) + 7.5f;
        // Over the pixels, and as far again as those reach who see it there.
        const float wide = 7.5f * (abs(far.x) + abs(far.y)), radius = min(abs(linear(disc.xyz, mid)) + 7.5f * (abs(disc.x) + abs(disc.y)), disc.w);
        const float past = length(far.xy) * (radius + 1.0f) + 0.6f * (abs(linear(gainsOf(P), mid)) + asfloat(P[PLANE_PASSING / 4].w)), t = linear(far, mid);
        low = slotAt(t - wide - past, 0u, g.layers), high = slotAt(t + wide + past, low, g.layers);
    }
    return low << (4 + PLANE_COUNT) | high << 4 | is;
}
// The part of a disc around 0 up to `x` of its radius.
float discUpTo(float x) {
    const float u = clamp(x, -1.0f, 1.0f);
    return 0.5f + (u * sqrt(max(1.0f - u * u, 0.0f)) + asin(u)) * (1.0f / 3.14159265f);
}

// The picture of a plane at a place among the frame's pixels, or between them; `set`: PLANE_IS_COLOURED's second.
struct MovingPlane : IMoves {
    uint4* P;
    uint set;
    bool whole;  // its reads lie on its pixels
    float2 gains(uint end, float2 q) { return planeGain(P, end, q); }
    float4 at(float2 q) {
        const float2 p = q - float2(int2(P[0].xy)), low = floor(p), f = p - low;
        const int2 size = int2(16u * P[0].zw), c = int2(low);
        if (whole) {
            const int2 one = int2(floor(p + 0.5f));
            if (any(one < 0) || any(one >= size)) return float4(0.0f);
            return halves4(*(planeCells(planeProduct(P), P[0].zw) + (set * uint(size.y) + uint(one.y)) * uint(size.x) + uint(one.x)));
        }
        if (any(c < -1) || any(c >= size)) return float4(0.0f);
        uint2* cells = planeCells(planeProduct(P), P[0].zw) + set * uint(size.x) * uint(size.y);
        float4 v = float4(0.0f);
        [ForceUnroll] for (uint i = 0u; i < 4u; ++i) {
            const int2 d = int2(int(i & 1u), int(i >> 1)), one = c + d;
            const float w = (d.x != 0 ? f.x : 1.0f - f.x) * (d.y != 0 ? f.y : 1.0f - f.y);
            if (w > 0.0f && all(one >= 0) && all(one < size)) v += w * halves4(cells[uint(one.y) * uint(size.x) + uint(one.x)]);
        }
        return v;
    }
};

// The part of a line through `centre` along `ahead` that lies over a plane's picture. Past it there is nothing to read; and on a
// way of many frames, as of what turns past its edge, a column would be so long that one read of the picture filled it.
float2 overPicture(uint4* P, float2 centre, float2 ahead) {
    const float2 low = float2(int2(P[0].xy)) - 1.0f - centre, high = low + float2(16u * P[0].zw) + 2.0f, a = low * ahead, b = high * ahead;
    return float2(min(a.x, b.x) + min(a.y, b.y), max(a.x, b.x) + max(a.y, b.y));
}
// The lines of flags are sharp across the way they go, and a read between two pixels would blur them there: twice, for a line of
// reads along the way crosses the rows of pixels, and a pixel's own line lies between two of those. So the reads of what goes
// nearly along the rows of the picture, or its columns, lie on its pixels, and a pixel goes from row to row on its way.
static const float kStray = 6.0f;  // px that a half of the way may go across
bool onPixels(MovingPlane m, float2 corner, float grain, inout Path p) {
    if (grain >= 2.0f) return false;  // it has no sharp lines
    const float2 ahead = abs(p.ahead.x) >= abs(p.ahead.y) ? float2(1.0f, 0.0f) : float2(0.0f, 1.0f), side = float2(-ahead.y, ahead.x);
    float2 s = float2(1e9f, -1e9f), r = s;
    float stray = 0.0f;
    [ForceUnroll] for (uint i = 0u; i < 4u; ++i) {
        const float2 o = float2((i & 1u) != 0u ? 7.5f : -7.5f, (i & 2u) != 0u ? 7.5f : -7.5f), q = p.centre + o;
        const float2 a = m.gains(0u, q), b = m.gains(1u, q);
        const float3 u = dot(o, ahead) + float3(dot(a, ahead), 0.0f, dot(b, ahead)), v = dot(o, side) + float3(dot(a, side), 0.0f, dot(b, side));
        stray = max(stray, max(abs(dot(a, side)), abs(dot(b, side))));
        s = float2(min(s.x, min(u.x, min(u.y, u.z))), max(s.y, max(u.x, max(u.y, u.z))));
        r = float2(min(r.x, min(v.x, min(v.y, v.z))), max(r.y, max(v.x, max(v.y, v.z))));
    }
    if (stray > kStray) return false;
    p.ahead = ahead;
    const float2 over = overPicture(m.P, p.centre, ahead);
    if (max(s.x, over.x) < min(s.y, over.y)) s = float2(max(s.x, over.x), min(s.y, over.y));
    const float across = dot(p.centre, side), at = dot(p.centre, ahead);
    p.dr = 1.0f, p.r0 = floor(across + r.x + 0.01f) - 1.0f - across;
    p.rows = uint(ceil(r.y - p.r0 - 0.01f)) + 3u;
    const uint fits = min(kReads / p.rows, (kSums / p.rows - 1u) * kBlock);
    p.ds = max(ceil((s.y - s.x) / float(fits - 3u)), 1.0f);
    p.s0 = floor((at + s.x) / p.ds) * p.ds - 0.5f - at;  // a column is so many pixels
    p.cols = min(uint(ceil((s.y - p.s0) / p.ds + 0.499f)), fits);
    p.blocks = (p.cols + kBlock - 1u) / kBlock;
    p.each = min(uint(p.ds), max(2u * kMostReads / (p.rows * p.cols), 1u));
    p.shared = true;
    return true;
}
// A path whose reads lie nowhere but over the picture, as finely as so many allow.
void onlyOver(uint4* P, float grain, inout Path p) {
    const float2 over = overPicture(P, p.centre, p.ahead);
    const float from = max(p.s0, over.x), to = min(p.s0 + float(p.cols) * p.ds, over.y);
    if (!p.shared || !(from < to) || to - from > 0.75f * float(p.cols) * p.ds) return;
    const uint fits = min(kReads / p.rows, (kSums / p.rows - 1u) * kBlock);
    const float at = dot(p.centre, p.ahead);
    p.ds = clamp((to - from) / float(min(fits - 3u, 48u)), 0.5f * grain, p.ds);
    p.s0 = floor((at + from) / p.ds - 0.499f) * p.ds - at;
    p.cols = min(uint(ceil((to - p.s0) / p.ds + 0.499f)), fits);
    p.blocks = (p.cols + kBlock - 1u) / kBlock;
    p.each = min(max(uint(ceil(p.ds / grain - 0.01f)), 1u), max(kMostReads / (p.rows * p.cols), 1u));
}
// The mean over a half of the way of pixel q, from a to b.
float4 halfWay(Path p, bool whole, float2 o, float2 a, float2 b) {
    const float2 side = float2(-p.ahead.y, p.ahead.x);
    const uint many = whole ? uint(clamp(ceil(abs(dot(b - a, side)) - 0.05f), 1.0f, kStray)) : 1u;
    float4 v = float4(0.0f);
    for (uint i = 0u; i < many; ++i)
        v += meanOf(p, halfOf(p, o, lerp(a, b, float(i) / float(many)), lerp(a, b, float(i + 1u) / float(many))), 0.0f, 1.0f);
    return v * (1.0f / float(many));
}

// What a plane's picture shows a pixel: its light and alpha, and of a coloured one what it covers of each colour. All of the
// tile's lanes at once.
void meanOfPlane<let SMEARS : bool>(uint p, uint2 pixel, uint2 corner, uint lane, out float4 cells[2]) {
    uint4* P = planeOf(p);
    const uint flags = flagsOfPlane(P);
    const float4 disc = asfloat(P[PLANE_DISC / 4]);
    const float2 q = float2(pixel);
    cells[0] = cells[1] = float4(0.0f);
    if (SMEARS && (flags & PLANE_IS_SMEARED) != 0u) {
        const float least = max(abs(linear(disc.xyz, float2(corner) + 7.5f)) - 7.5f * (abs(disc.x) + abs(disc.y)), 0.0f);
        MovingPlane moves;
        moves.P = P, moves.set = 0u, moves.whole = false;
        const float grain = max(0.5f * min(least, disc.w), 1.0f);
        Path path = pathOf(moves, float2(corner), grain);
        moves.whole = onPixels(moves, float2(corner), grain, path);
        if (!moves.whole) onlyOver(P, grain, path);
        const float2 back = planeGain(P, 0u, q), on = planeGain(P, 1u, q);
        [loop] for (uint set = 0u; set < ((flags & PLANE_IS_COLOURED) != 0u ? 2u : 1u); ++set) {
            moves.set = set;
            if (path.shared) {
                readShared(moves, path, lane);
                const float2 o = q - path.centre;
                cells[set] = 0.5f * (halfWay(path, moves.whole, o, back, float2(0.0f)) + halfWay(path, moves.whole, o, float2(0.0f), on));
            } else {
                for (uint i = 0u; i < path.steps; ++i) cells[set] += (1.0f / float(path.steps)) * moves.at(along(q, back, on, (float(i) + 0.5f) / float(path.steps)));
            }
        }
    } else {
        const int2 own = int2(pixel) - int2(P[0].xy), size = int2(16u * P[0].zw);
        if (any(own < 0) || any(own >= size)) return;  // of a layer; under a plane's own tile it lies in it
        uint2* cell = planeCells(planeProduct(P), P[0].zw) + uint(own.y) * uint(size.x) + uint(own.x);
        cells[0] = halves4(*cell);
        if ((flags & PLANE_IS_COLOURED) != 0u) cells[1] = halves4(*(cell + uint(size.x) * uint(size.y)));
    }
}
// How much a layer that leans covers there, by reads of this lane alone.
float coverOfPlane<let SMEARS : bool>(uint p, float2 q) {
    uint4* P = planeOf(p);
    MovingPlane moves;
    moves.P = P, moves.set = 0u, moves.whole = false;
    if (!SMEARS || (flagsOfPlane(P) & PLANE_IS_SMEARED) == 0u) return moves.at(q).w;
    const float2 back = planeGain(P, 0u, q), on = planeGain(P, 1u, q);
    float a = 0.0f;
    for (uint i = 0u; i < 16u; ++i) a += (1.0f / 16.0f) * moves.at(along(q, back, on, (float(i) + 0.5f) / 16.0f)).w;
    return a;
}

bool inFrame(float2 q) { return all(q > -0.5f) && all(q < float2(float(g.width), float(g.height)) - 0.5f); }
// How much a plane's picture covers at a place of it, of each colour.
float3 coverAt(uint p, float2 q) {
    MovingPlane moves;
    moves.P = planeOf(p), moves.set = (flagsOfPlane(moves.P) & PLANE_IS_COLOURED) != 0u ? 1u : 0u, moves.whole = true;
    const float4 v = moves.at(q);
    return moves.set != 0u ? v.xyz : v.www;
}
// The same deep on one side of a line, which has the part f of a pixel's looks, `mean` being what it covers of them all. Past
// the frame it isn't known: then by what it covers on the other side.
interface ICover { float3 at(float2 q); }
struct LayerCover<let TURNS : bool, let BLURS : bool> : ICover {  // of `together`
    uint top, mask;
    float3 at(float2 q) {
        uint4* L = layerOf(top);
        const uint4 head = L[WORLD_FLAGS / 4];
        if ((head.x & WORLD_IS_LEANING) != 0u) return asfloat(head.z) * coverAt(head.y, q);
        return float3(together<TURNS, BLURS, false>(top, mask, q).w);
    }
};
float3 coverBeside<C : ICover>(C of, float2 line, float2 deep, float3 mean, float f) {
    const bool own = inFrame(line + deep), other = inFrame(line - deep);
    if (!own && !other) return float3(1.0f);
    const float3 v = of.at(own ? line + deep : line - deep);
    return own ? v : saturate((mean - (1.0f - f) * v) / f);
}
// What lies under a pixel, laid on one another by its looks (pixel_looks.slang; the design page, "A pixel's looks"): the order and
// the overlap of planes, and of the layers among them, settled for each look by itself, as every ray would have them. Light and
// cover are the smooth means over all looks; the looks say only how much of each is seen past the others, and what is left for all
// that lies behind is one less the sum of what is seen. So covers that share an edge close, and a cover alone keeps its own.
struct Item {
    uint which;      // a plane's record; or a layer, the first of `mask`
    uint mask;       // 0 of a plane
    uint waits;      // of a plane: the last of its figures in the tile, from the back
    uint3 shows;     // halves: its light, and what it covers of each colour
    property float3 light { get { return float3(unpackHalf2(shows.x), unpackHalf2(shows.y).x); } }
    property float3 covers { get { return float3(unpackHalf2(shows.y).y, unpackHalf2(shows.z)); } }
    [mutating] void set(float3 light, float3 covers) { shows = uint3(packHalf2(light.x, light.y), packHalf2(light.z, covers.x), packHalf2(covers.y, covers.z)); }
    float covered() { return (1.0f / 3.0f) * dot(covers, float3(1.0f)); }
    uint name() { return mask != 0u ? standsOn(which) : nameOf(planeOf(which)); }  // of the plane, or of that on which the layer stands
};
// How near it is, 1 / z, and how that changes about the pixel.
struct Nears {
    float at;
    float2 slope;    // by a pixel,
    float gains;     // and while the shutter is open;
    float disc;      // a plane's radius of the lens in pixels, 0 of a layer,
    float2 widens;   // how that changes by a pixel,
    float most;      // and the most of it
    // Its radius where it meets what lies `d` behind it, from which it differs by so steep a slope.
    float past(float d, float2 steeper) {
        const float steep = dot(steeper, steeper);
        const float2 to = steep > 0.0f ? (-d / steep) * steeper : float2(0.0f);
        const float far = length(to), wide = most + 1.0f;
        return clamp(disc + dot(widens, to) * (far > wide ? wide / far : 1.0f), -most, most);
    }
};
Nears nearsOf(Item a, float2 q) {
    if (a.mask != 0u) return {runningNear(a.which), float2(0.0f), runningNears(a.which), 0.0f, float2(0.0f), 0.0f};
    uint4* P = planeOf(a.which);
    const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
    const float4 disc = asfloat(P[PLANE_DISC / 4]);
    return {linear(far, q), far.xy, linear(gainsOf(P), q), linear(disc.xyz, q), disc.xy, disc.w};
}
// How far off one thing is before another, over how far they may come to one another in the pixel's looks: from 1 on it is in
// front in all, and from -1 down behind.
float ahead(Nears a, Nears b) {
    const float2 slope = a.slope - b.slope;
    const float d = a.at - b.at, gains = a.gains - b.gains;
    const float past = length(slope) * abs(a.most > 0.0f ? a.past(d, slope) : b.past(d, slope));
    // The farthest of the pixel's corners, the lens's rim and the shutter's ends.
    const float reach = past + 0.5f * (abs(slope.x) + abs(slope.y) + abs(gains));
    return reach > 1e-6f * abs(d) ? clamp(d / reach, -1.0f, 1.0f) : d > 0.0f ? 1.0f : -1.0f;
}
// Of the two parts of a look's own small square that two things cover, what they cover both. As if they had nothing to do with one
// another, but where both are edges: those that look the same way lie on one another, and those that look away from one another
// stand side by side.
float overlap(float a, float b, float2 na, float2 nb) {
    const float each = a * b, same = dot(na, nb);
    return same >= 0.0f ? lerp(each, min(a, b), same) : lerp(each, max(a + b - 1.0f, 0.0f), -same);
}

// A lane keeps of its pixel no more than this, since a card holds it for every lane that it runs.
static const uint kItems = 12u, kNone = 0xFFFFFFFFu;

// The pixels of a tile that ask their looks are answered by all of its lanes together, a look each, a few pixels at a time. What
// they tell one another lies where the reads of a layer that moves lie else (world_shutter.slang), which are done with by then.
static const uint kTold = 14u, kSummed = 15u;  // words, of each of a pixel's things: what is told of it, and what comes back
static const uint kPixels = 16u;               // at once, at the most
groupshared uint sHard[8];                     // the tile's pixels that ask, a bit each
groupshared uint sAnyOpen, sWide;
uint tell(uint slot, uint i, uint word) { return kTold * (slot * kItems + i) + word; }
uint sumAt(uint slot, uint i, uint word) { return kPixels * kItems * kTold + kSummed * (slot * kItems + i) + word; }
uint shared(uint at) { return (at & 1u) != 0u ? sRead[at >> 1].y : sRead[at >> 1].x; }
void share(uint at, uint v) {
    if ((at & 1u) != 0u) sRead[at >> 1].y = v;
    else sRead[at >> 1].x = v;
}
void addTo(uint at, uint v) {
    if ((at & 1u) != 0u) InterlockedAdd(sRead[at >> 1].y, v);
    else InterlockedAdd(sRead[at >> 1].x, v);
}
uint wholeOf(float v) { return uint(int(round(v))); }  // around the clock, if it is below nothing
static const float kPart = 65536.0f, kPartLight = 4096.0f, kMostLight = 4096.0f;  // a look's light is told in parts of the pixel's own

// What a lane keeps of each of a pixel's things as one of its looks: how much it covers there, how near it is, and at last what
// it has of its own; where the cover grows, halves; its light, halves; and what of it those before it leave. Not in a struct,
// which a compiler copies into each method and back: a lane's memory past its registers is slow.
static float tCovers[kItems], tNear[kItems];
static uint tEdge[kItems], tLeft[kItems];
static uint2 tLit[kItems];
uint packedShare(float3 v) {
    const uint3 n = uint3(round(saturate(v) * float3(2047.0f, 2047.0f, 1023.0f)));
    return n.x | (n.y << 11u) | (n.z << 22u);
}
float3 shareOf(uint n) { return float3(float(n & 2047u), float((n >> 11u) & 2047u), float(n >> 22u)) * float3(1.0f / 2047.0f, 1.0f / 2047.0f, 1.0f / 1023.0f); }

// What a look sees of a pixel's things, of which it is told by the pixel's own lane.
struct AtLook {
    uint* words;    // foundPlane's
    uint slot, many;
    float2 pixel;
    PixelLook look;
    uint2 orders;  // four bits each: its things from the front
    bool alike;    // the lanes that run as one all look at one pixel
    uint order(uint at) { return (orders[at >> 3u] >> (4u * (at & 7u))) & 15u; }
    [mutating] void place(uint at, uint i) {
        const uint by = 4u * (at & 7u);
        orders[at >> 3u] = (orders[at >> 3u] & ~(15u << by)) | (i << by);
    }

    Item item(uint i) {
        Item o;
        o.which = shared(tell(slot, i, 0u)), o.mask = shared(tell(slot, i, 1u)), o.waits = shared(tell(slot, i, 2u));
        o.shows = uint3(shared(tell(slot, i, 3u)), shared(tell(slot, i, 4u)), shared(tell(slot, i, 5u)));
        return o;
    }
    uint kind(uint i) { return shared(tell(slot, i, 6u)); }    // of a layer, the plane that goes through it here; of a plane the level that is read
    uint first(uint i) { return shared(tell(slot, i, 7u)); }   // halves, what the layer covers on its own side and on the other; that level's first cell
    uint name(uint i) { return shared(tell(slot, i, 12u)); }   // of the plane, or of that on which the layer stands
    float whole(uint i) { return abs(asfloat(shared(tell(slot, i, 13u)))); }  // what it covers of them all,
    bool coloured(uint i) { return asfloat(shared(tell(slot, i, 13u))) < 0.0f; }  // and whether of one colour more than of another
    // Adds up what all the looks of a pixel say. A card lets one lane after another add to one place, so those that run as one do
    // it among themselves first; as whole numbers, for the sum to be the same in any order.
    void sums(uint at, uint v) {
        if (!alike) addTo(at, v);
        else {
            const uint all = WaveActiveSum(v);
            if (WaveIsFirstLane()) addTo(at, all);
        }
    }
    [mutating] void shines(uint i, float3 light) { tLit[i] = uint2(packHalf2(light.x, light.y), packHalf2(light.z, 0.0f)); }

    // Between four cells of a plane's picture: how much it covers, where that grows, and its light.
    float between(uint4* P, uint kind, uint begins, float2 p, out float2 grows, out float3 light) {
        const uint4 sharp = P[PLANE_SHARP / 4], where = P[PLANE_SHARP_CORNER / 4];
        const uint2 size = levelSize(where.zw, kind);
        const float2 at = (p - float2(int2(where.xy)) + 0.5f) / float(1u << kind) - 0.5f, low = floor(at), f = at - low;
        const bool coloured = (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u;
        uint2* cells = planeCells((uint*)g.products[sharp.x], where.zw) + begins;
        const uint covers = coloured ? levelFirst(where.zw, sharp.y + 1u) : 0u;  // from a cell's light to what it covers of each colour
        float4 v = float4(0.0f);
        light = float3(0.0f);
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            const uint2 to = uint2(k & 1u, k >> 1);
            const int2 one = int2(low) + int2(to);
            if (any(one < 0) || any(one >= int2(size))) continue;
            const uint cell = uint(one.y) * size.x + uint(one.x);
            const uint2 word = cells[cell];
            const float4 shows = halves4(word);
            v[k] = shows.w;
            if (coloured) v[k] = (1.0f / 3.0f) * dot(halves4(cells[covers + cell]).xyz, float3(1.0f));
            light += (to.x != 0u ? f.x : 1.0f - f.x) * (to.y != 0u ? f.y : 1.0f - f.y) * shows.xyz;
        }
        const float2 down = lerp(v.xz, v.yw, f.x), across = v.yw - v.xz;
        grows = float2(lerp(across.x, across.y, f.y), down.y - down.x);
        return lerp(down.x, down.y, f.y);
    }
    // Tells what one covers here, and where that grows.
    [mutating] void tells(uint i, float v, float2 grows) {
        // An edge covers all or nothing within a cell or two; what is half clear changes slowly.
        const float steep = length(grows), room = max(min(v, 1.0f - v), 1e-3f);
        const float2 n = steep > 1e-4f ? grows * (saturate(steep / room) / steep) : float2(0.0f);
        tEdge[i] = packHalf2(n.x, n.y);
        const float says[5] = {v, v * (1.0f - v), n.x, n.y, length(n)};
        for (uint k = 0u; k < 5u; ++k) sums(sumAt(slot, i, k), wholeOf(kPart * says[k]));
    }
    // Reads all of them, and tells what each covers here.
    [mutating] void read() {
        for (uint i = 0u; i < many; ++i) {
            const Item a = item(i);
            tEdge[i] = 0u;
            if (a.mask != 0u) {
                tNear[i] = runningNear(a.which) + runningNears(a.which) * (look.moment - 0.5f);
                if (kind(i) != kNone || shared(tell(slot, i, 10u)) == 0u) continue;
                // From the pixel's middle towards its neighbours', as between a plane's cells.
                const float4 beside = float4(unpackHalf2(shared(tell(slot, i, 8u))), unpackHalf2(shared(tell(slot, i, 9u))));  // left, right, above, below
                const float2 f = look.pixel - 0.5f, to = float2(f.x < 0.0f ? beside.x : beside.y, f.y < 0.0f ? beside.z : beside.w);
                const float whole = a.covered();
                tCovers[i] = saturate(whole + abs(f.x) * (to.x - whole) + abs(f.y) * (to.y - whole));
                tells(i, tCovers[i], 0.5f * float2(beside.y - beside.x, beside.w - beside.z));
                continue;
            }
            uint4* P = planeOf(a.which);
            const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
            const float4 disc = asfloat(P[PLANE_DISC / 4]);
            const float4 ways = asfloat(uint4(shared(tell(slot, i, 8u)), shared(tell(slot, i, 9u)), shared(tell(slot, i, 10u)), shared(tell(slot, i, 11u))));
            const float2 q = pixel + look.pixel - 0.5f, p = along(q, ways.xy, ways.zw, look.moment);
            const float r = linear(disc.xyz, p) / (1.0f + dot(look.lens, disc.xy));
            const float2 off = look.lens * clamp(r, -disc.w, disc.w);
            tNear[i] = linear(far, q - off) + linear(gainsOf(P), pixel) * (look.moment - 0.5f);
            float2 grows;
            float3 light;
            const float v = between(P, kind(i), first(i), p - off, grows, light);
            tCovers[i] = v, shines(i, light);
            tells(i, v, grows);
        }
    }
    // So many looks are a few hundredths off of what all rays would find covered, which would stand as bars in a wide soft edge over
    // another. So the odds of each cover grow by one factor, for all looks of a plane to have its smooth cover together. Edges
    // that lie over one another then hide just as much as they should. Those that close are told by the covers as they were read.
    [mutating] void fit(float looks) {
        // What is narrower than the looks reach has edges that face away from one another, whose errors no one factor mends. It
        // and what it shares them with stay as they were read, and so closed.
        float one = 1.0f;
        for (uint i = 0u; i < many; ++i) {
            const float2 faces = float2(int2(int(shared(sumAt(slot, i, 2u))), int(shared(sumAt(slot, i, 3u))))) / kPart;
            const float all = float(shared(sumAt(slot, i, 4u))) / kPart;
            if (all > 1.0f) one = min(one, smoothstep(0.7f, 0.95f, length(faces) / all));
        }
        for (uint i = 0u; i < many; ++i) {
            const Item a = item(i);
            const float whole = a.covered();
            const bool told = a.mask == 0u || (kind(i) == kNone && shared(tell(slot, i, 10u)) != 0u);
            if (!told) {
                if (kind(i) == kNone) tCovers[i] = whole;
                else {
                    const float2 side = unpackHalf2(first(i));
                    tCovers[i] = tNear[kind(i)] > tNear[i] ? side.y : side.x;
                }
                shines(i, a.light * (whole > 0.0f ? tCovers[i] / whole : 1.0f));
                continue;
            }
            const float v = tCovers[i];
            if (whole >= 0.9995f) tCovers[i] = 1.0f, tEdge[i] = 0u;
            else if (whole > 1e-3f) {
                const float all = float(shared(sumAt(slot, i, 0u))) / kPart, gives = float(shared(sumAt(slot, i, 1u))) / kPart;
                const float odds = exp(one * clamp((looks * whole - all) / max(gives, 1e-3f), -2.0f, 2.0f));
                tCovers[i] = v * odds / (1.0f + v * (odds - 1.0f));
            }
            if (a.mask != 0u) shines(i, a.light * (whole > 0.0f ? tCovers[i] / whole : 1.0f));
            else if (v > 0.0f) shines(i, halves4(tLit[i]).xyz * (tCovers[i] / v));
        }
    }
    // Whether i lies before j.
    bool nearer(uint i, uint j) {
        const uint2 a = {shared(tell(slot, i, 0u)), shared(tell(slot, i, 1u))}, b = {shared(tell(slot, j, 0u)), shared(tell(slot, j, 1u))};  // which, mask
        const bool la = a.y != 0u, lb = b.y != 0u;
        if (la && lb) return a.x > b.x;
        if (la != lb) {
            const uint word = words[la ? b.x : a.x], k = la ? a.x : b.x;
            const bool before = lowOf(word) > k || (highOf(word) > k && tNear[la ? j : i] > tNear[la ? i : j]);
            return before != la;
        }
        const uint na = name(i), nb = name(j);
        if (na == nb) return a.x > b.x;
        return tNear[i] != tNear[j] ? tNear[i] > tNear[j] : na > nb;
    }
    uint mask(uint i) { return shared(tell(slot, i, 1u)); }
    float3 hue(uint i) {
        if (!coloured(i)) return float3(1.0f);
        const Item a = item(i);
        return a.covers / a.covered();
    }
    // How much of what each covers there is seen.
    [mutating] void meet() {
        uint count = 0u;
        for (uint i = 0u; i < many; ++i) {
            if (!(tCovers[i] > 0.0f) && whole(i) > 0.0f) {
                tCovers[i] = tNear[i] = 0.0f, tLeft[i] = 0u, tLit[i] = uint2(0u);
                continue;
            }
            uint at = count++;
            while (at > 0u && nearer(i, order(at - 1u))) place(at, order(at - 1u)), --at;
            place(at, i);
        }
        float3 taken = float3(0.0f);
        for (uint b = 0u; b < count; ++b) {
            const uint i = order(b);
            const bool bare = !(whole(i) > 0.0f), layer = mask(i) != 0u;
            const uint of = name(i);
            float own = bare ? 1.0f : tCovers[i], stays = 1.0f;
            // A figure is not hidden by the ground on which he stands: where he covers, that lies behind him.
            if (!layer && shared(tell(slot, i, 2u)) != kNone)
                for (uint c = b + 1u; c < count; ++c) {
                    const uint j = order(c);
                    if (mask(j) != 0u && name(j) == of && whole(j) > 0.0f) stays *= 1.0f - tCovers[j];
                }
            float3 v = float3(1.0f), each = float3(1.0f), free = 1.0f - taken;
            const float2 faces = unpackHalf2(tEdge[i]);
            for (uint c = 0u; c < b; ++c) {
                const uint j = order(c);
                if (!(whole(j) > 0.0f)) continue;
                if (layer && mask(j) == 0u && name(j) == of) {
                    free += hue(j) * (tNear[j] * (1.0f / 3.0f) * dot(shareOf(tLeft[j]), float3(1.0f)));
                    continue;
                }
                const float both = bare ? tCovers[j] : overlap(tCovers[j], own, unpackHalf2(tEdge[j]), faces);
                v *= saturate(1.0f - hue(j) * (both / max(own, 1e-9f))), each *= saturate(1.0f - hue(j) * tCovers[j]);
            }
            // Those before it close among themselves, or leave less free than the product of what each does.
            v = stays * saturate(select(each > 1e-4f, v * saturate(free) / max(each, 1e-4f), v));
            if (!bare) taken += hue(i) * own * v;
            tNear[i] = own, tLeft[i] = packedShare(v);  // how near it is, all that lie behind it have asked
            tCovers[i] = own * stays;  // of a ground, for all that lie behind it
        }
        for (uint i = 0u; i < many; ++i) {
            const float own = tNear[i];
            const float3 part = min(halves4(tLit[i]).xyz * (kPartLight / max(item(i).light, 1e-9f)), kPartLight * kMostLight);
            const float3 left = shareOf(tLeft[i]), is = kPart * own * left, shone = part * left;
            const float says[10] = {kPart * own, is.x, is.y, is.z, shone.x, shone.y, shone.z, part.x, part.y, part.z};
            for (uint k = 0u; k < 10u; ++k) sums(sumAt(slot, i, 5u + k), wholeOf(says[k]));
        }
    }
};

// What a pixel keeps of the planes that are open, and of the layers among them, until nothing more can come between them.
// A lane keeps them outside the struct, as its looks keep theirs.
static Item sItems[kItems];
struct Planes {
    uint* words;     // foundPlane's
    uint* found;     // the layers'
    uint2 pixel;
    uint before;     // all that may lie in front of so many layers is open, or was
    uint opened;     // how many the tile has open, or had when it last asked: the same in all of its lanes
    uint many;

    __init(uint* words_, uint* found_, uint2 pixel_) {
        words = words_, found = found_, pixel = pixel_, before = 0xFFFFFFFFu, opened = 0u, many = 0u;
    }
    bool shows(uint k) { return ((found[k / 8u] >> (4u * (k % 8u))) & SEEN_SHOWS) != 0u; }
    // The hindmost figure of the plane's that may be behind some of it in the tile.
    uint waits(uint p) {
        if ((flagsOfPlane(planeOf(p)) & PLANE_IS_GROUND) == 0u) return kNone;
        for (uint k = 0u; k < highOf(words[p]); ++k)
            if (standsOn(k) == nameOf(planeOf(p)) && shows(k)) return k;
        return kNone;
    }
    // Under all of the tile everything that is behind this many layers is hidden by a plane.
    uint hides() {
        uint most = 0u;
        for (uint p = 0u; p < g.planes; ++p)
            if ((words[p] & SEEN_HIDES) != 0u && lowOf(words[p]) > most && waits(p) == kNone) most = lowOf(words[p]);
        return most;
    }
    // Of more than are told apart the one that covers least is laid as a part of that which is nearest to it.
    [mutating] void put(Item o) {
        if (many < kItems) {
            sItems[many++] = o;
            return;
        }
        uint least = kItems;
        float most = o.covered();
        for (uint i = 0u; i < kItems; ++i) {
            const float v = sItems[i].covered();
            if (v < most) most = v, least = i;
        }
        if (least < kItems) {
            const Item small = sItems[least];
            sItems[least] = o, o = small;
        }
        const float near = nearsOf(o, float2(pixel)).at;
        uint host = 0u;
        float apart = 1e30f;
        for (uint i = 0u; i < kItems; ++i) {
            const float d = abs(nearsOf(sItems[i], float2(pixel)).at - near);
            if (d < apart) apart = d, host = i;
        }
        sItems[host].set(sItems[host].light + o.light, min(sItems[host].covers + o.covers, 1.0f));
    }
    // Opens what may lie in front of layer k. All of the tile's lanes at once.
    [mutating] void ready<let SMEARS : bool>(int k, uint2 corner, uint lane, bool inside) {
        for (uint p = 0u; p < g.planes; ++p) {
            const uint word = words[p];
            if ((word & SEEN_SHOWS) == 0u || int(highOf(word)) <= k || highOf(word) > before) continue;
            uint4* P = planeOf(p);
            float4 cells[2];
            meanOfPlane<SMEARS>(p, pixel, corner, lane, cells);
            ++opened;
            if (!inside || (all(cells[0] == 0.0f) && all(cells[1] == 0.0f))) continue;
            Item o;
            o.which = p, o.mask = 0u, o.waits = waits(p);
            o.set(cells[0].xyz, (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u ? cells[1].xyz : float3(cells[0].w));
            put(o);
        }
        before = uint(max(k, 0));
    }
    // How far plane i is before layer k.
    float aheadOf(uint i, uint k) {
        const uint word = words[sItems[i].which];
        if (int(lowOf(word)) > int(k)) return 1.0f;
        if (highOf(word) <= k) return -1.0f;
        const Nears layer = {runningNear(k), float2(0.0f), runningNears(k), 0.0f, float2(0.0f), 0.0f};
        return ahead(nearsOf(sItems[i], float2(pixel)), layer);
    }
    // Whether all that is open lies before layer k, and nothing of it waits for a figure: 1; all behind it: 2; else 0.
    uint beside(uint k) {
        bool front = true, behind = true;
        for (uint i = 0u; i < many; ++i) {
            if (sItems[i].mask != 0u) {
                behind = false;
                continue;
            }
            const float is = aheadOf(i, k);
            front = front && is >= 1.0f && (sItems[i].waits == kNone || sItems[i].waits > k);
            behind = behind && is <= -1.0f;
        }
        return front ? 1u : behind ? 2u : 0u;
    }
    [mutating] void add(uint k, uint mask, float3 light, float3 covers) {
        Item o;
        o.which = k, o.mask = mask, o.waits = kNone;
        o.set(light, covers);
        put(o);
    }
    // How far i is before j here, by what lies there; two on one plane lie on one another as they were drawn.
    float order(uint i, uint j) {
        const bool la = sItems[i].mask != 0u, lb = sItems[j].mask != 0u;
        if (la && lb) return sItems[i].which > sItems[j].which ? 1.0f : -1.0f;
        if (!la && lb) return aheadOf(i, sItems[j].which);
        if (la) return -aheadOf(j, sItems[i].which);
        if (sItems[i].name() == sItems[j].name()) return sItems[i].which > sItems[j].which ? 1.0f : -1.0f;
        return ahead(nearsOf(sItems[i], float2(pixel)), nearsOf(sItems[j], float2(pixel)));
    }
    static bool parts(Item a) { return any(a.covers > 1e-3f && a.covers < 1.0f - 1e-3f); }
    // Whether the means don't tell what is seen of each: two are open to one another in their order, or edges of two may close.
    bool asks() {
        for (uint i = 1u; i < many; ++i)
            for (uint j = 0u; j < i; ++j) {
                const bool la = sItems[i].mask != 0u, lb = sItems[j].mask != 0u;
                if (la && lb) continue;
                if (parts(sItems[i]) && parts(sItems[j])) return true;
                if (!(sItems[i].covered() > 0.0f) && !(sItems[j].covered() > 0.0f)) continue;
                if ((la != lb && sItems[i].name() == sItems[j].name())) continue;  // a figure and his ground
                if (abs(order(i, j)) < 1.0f) return true;
            }
        return false;
    }
    // Lays all by their means, one on another.
    [mutating] void layAll(inout Laid s) {
        float3 light = float3(0.0f), left = float3(1.0f);
        for (uint i = 0u; i < many; ++i) {
            const Item a = sItems[i];
            float3 v = float3(1.0f);
            for (uint j = 0u; j < many; ++j) {
                if (i == j) continue;
                const Item o = sItems[j];
                const bool figure = o.mask != 0u && a.mask == 0u && a.waits != kNone && a.name() == o.name();  // before his ground, whatever lies there
                if (a.mask != 0u && o.mask == 0u && o.waits != kNone && a.name() == o.name()) continue;
                const float is = figure ? -1.0f : order(i, j);
                if (is < 0.0f || (is == 0.0f && i < j)) v *= 1.0f - o.covers;
            }
            light += a.light * v, left *= 1.0f - a.covers;
        }
        s.light += s.mean * s.left * light;
        s.left *= saturate(left);
        many = 0u;
    }
    // Lays what is open where nothing more can come between, as `settle`, but by means alone; a tile where that isn't enough is
    // marked, for the looks to lay it anew. They are in kernels of their own: here all tiles would pay for their registers.
    [mutating] void lay(inout Laid s, uint k, bool last, uint tile) {
        if (many == 0u || !(last || beside(k) == 1u)) return;
        if (many > 1u && asks()) markTile(tile), s.left = float3(0.0f), many = 0u;
        else layAll(s);
    }
    // Tells the tile's lanes of all of it.
    void publish<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(uint slot) {
        const float2 q = float2(pixel);
        uint kinds[kItems];
        for (uint i = 0u; i < many; ++i) {
            const Item a = sItems[i];
            float4 ways = float4(0.0f);
            uint first = 0u;
            kinds[i] = kNone;
            if (a.mask != 0u) {
                // A wall that ends at the floor has all of its cover on its own side of the line where they meet.
                const float mean = a.covered();
                const bool sharp = (flagsOf(a.which) & (3u * WORLD_IS_COPY | WORLD_IS_SMEARED)) == 0u;
                if (parts(a) && !sharp)
                    for (uint j = 0u; j < many && kinds[i] == kNone; ++j)
                        if (sItems[j].mask == 0u && sItems[j].name() != a.name() && abs(aheadOf(j, a.which)) < 1.0f) kinds[i] = j;
                if (parts(a) && sharp) {  // where its edge lies
                    float4 beside;
                    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
                        const float2 to = q + (k < 2u ? float2(k == 0u ? -1.0f : 1.0f, 0.0f) : float2(0.0f, k == 2u ? -1.0f : 1.0f));
                        beside[k] = inFrame(to) ? together<TURNS, BLURS, false>(a.which, a.mask, to).w : mean;
                    }
                    ways = asfloat(uint4(packHalf2(beside.x, beside.y), packHalf2(beside.z, beside.w), 1u, 0u));
                }
                if (kinds[i] != kNone) {
                    first = packHalf2(mean, mean);
                    const Nears b = nearsOf(sItems[kinds[i]], q);
                    const float gains = b.gains - runningNears(a.which), d = b.at - runningNear(a.which), steep = dot(b.slope, b.slope);
                    const float past = b.past(d, b.slope), reach = sqrt(steep * past * past + (1.0f / 3.0f) * (steep + gains * gains));
                    const float f = clamp(reach > 0.0f ? discUpTo(d / reach) : 0.5f, 1e-3f, 1.0f - 1e-3f), deep = reach / sqrt(max(steep, 1e-30f)) + 1.0f;
                    if (steep > 0.0f && deep < 1024.0f) {
                        LayerCover<TURNS, BLURS> of;
                        of.top = a.which, of.mask = a.mask;
                        const float h = 1.0f - f, own = coverBeside(of, q - (d / steep) * b.slope, (-deep / sqrt(steep)) * b.slope, float3(mean), h).x;
                        const float covers = max(min(mean, h * own), mean - f);
                        first = packHalf2(covers / h, (mean - covers) / f);
                    }
                }
            } else {
                uint4* P = planeOf(a.which);
                if (SMEARS && (flagsOfPlane(P) & PLANE_IS_SMEARED) != 0u) ways = float4(planeGain(P, 0u, q), planeGain(P, 1u, q));
                const float4 disc = asfloat(P[PLANE_DISC / 4]);
                // Cells about as wide as the looks lie apart.
                const float wide = max(0.35f * min(abs(linear(disc.xyz, q)), disc.w), (1.0f / 48.0f) * length(ways.zw - ways.xy));
                kinds[i] = min(uint(log2(max(wide, 1.0f))), P[PLANE_SHARP / 4].y);
            }
            share(tell(slot, i, 0u), a.which), share(tell(slot, i, 1u), a.mask), share(tell(slot, i, 2u), a.waits);
            share(tell(slot, i, 3u), a.shows.x), share(tell(slot, i, 4u), a.shows.y), share(tell(slot, i, 5u), a.shows.z);
            if (a.mask != 0u) share(tell(slot, i, 6u), kinds[i]), share(tell(slot, i, 7u), first);
            const uint4 w = asuint(ways);
            [ForceUnroll] for (uint k = 0u; k < 4u; ++k) share(tell(slot, i, 8u + k), w[k]);
            share(tell(slot, i, 12u), a.name()), share(tell(slot, i, 13u), asuint(all(a.covers == a.covers.x) ? a.covered() : -a.covered()));
            for (uint k = 0u; k < kSummed; ++k) share(sumAt(slot, i, k), 0u);
        }
        // Edges that share a line close where both are read by cells as large.
        for (uint i = 0u; i < many; ++i) {
            if (sItems[i].mask != 0u) continue;
            bool finer = false;
            for (uint j = 0u; j < many; ++j) finer = finer || (sItems[j].mask == 0u && kinds[j] + 1u == kinds[i]);
            const uint level = kinds[i] - (finer ? 1u : 0u);
            share(tell(slot, i, 6u), level), share(tell(slot, i, 7u), levelFirst(planeOf(sItems[i].which)[PLANE_SHARP_CORNER / 4].zw, level));
        }
    }
    // Lays them as the looks saw them.
    [mutating] void collect(uint slot, inout Laid s) {
        float3 light = float3(0.0f), shown = float3(0.0f);
        for (uint i = 0u; i < many; ++i) {
            const float sum = float(shared(sumAt(slot, i, 5u)));
            float3 is, shone, all;
            [ForceUnroll] for (uint k = 0u; k < 3u; ++k)
                is[k] = float(shared(sumAt(slot, i, 6u + k))), shone[k] = float(shared(sumAt(slot, i, 9u + k))), all[k] = float(shared(sumAt(slot, i, 12u + k)));
            if (sum > 0.0f) is /= sum;
            else {  // no look has met it, so little is there: by its mean
                is = float3(1.0f);
                for (uint j = 0u; j < many; ++j)
                    if (j != i && order(i, j) < 0.0f) is *= 1.0f - sItems[j].covers;
            }
            // Its light where it is seen, which may be of another colour than where it isn't.
            light += sItems[i].light * select(all > 0.0f, shone / max(all, 1.0f), is), shown += sItems[i].covers * is;
        }
        s.light += s.mean * s.left * light;
        s.left *= saturate(1.0f - shown);
        many = 0u;
    }
    // Lays what is open where nothing more can come between: before layer k, or all of it at last. All of the tile's lanes at once.
    [mutating] void settle<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s, uint k, bool last, uint lane) {
        if (opened == 0u) return;
        const bool ends = many > 0u && (last || beside(k) == 1u), hard = ends && many > 1u && asks();
        if (ends && !hard) layAll(s);
        GroupMemoryBarrierWithGroupSync();
        if (lane < 8u) sHard[lane] = 0u;
        if (lane == 0u) sAnyOpen = 0u, sWide = 0u;
        GroupMemoryBarrierWithGroupSync();
        if (hard) {
            InterlockedOr(sHard[lane >> 5], 1u << (lane & 31u));
            bool wide = false;
            for (uint i = 0u; i < many; ++i) {
                wide = wide || nearsOf(sItems[i], float2(pixel)).gains != 0.0f;
                if (sItems[i].mask != 0u) continue;
                uint4* P = planeOf(sItems[i].which);
                const float4 disc = asfloat(P[PLANE_DISC / 4]);
                wide = wide || min(abs(linear(disc.xyz, float2(pixel))), disc.w) > 0.5f || (SMEARS && (flagsOfPlane(P) & PLANE_IS_SMEARED) != 0u);
            }
            if (wide) InterlockedOr(sWide, 1u);
        } else if (many > 0u) InterlockedOr(sAnyOpen, 1u);
        GroupMemoryBarrierWithGroupSync();
        uint count = 0u, rank = 0u;
        [ForceUnroll] for (uint w = 0u; w < 8u; ++w) {
            if (w == lane >> 5) rank = count + countbits(sHard[w] & ((1u << (lane & 31u)) - 1u));
            count += countbits(sHard[w]);
        }
        if (sAnyOpen == 0u) opened = 0u;
        if (count == 0u) return;
        // Where nothing but the pixel itself spreads them, a grid of 4 x 4 places is all that there is to ask.
        const uint looks = sWide != 0u ? kLooks : 16u, at = 256u / looks;
        for (uint begin = 0u; begin < count; begin += at) {
            const bool mine = hard && rank >= begin && rank < begin + at;
            const uint slot = lane / looks;
            GroupMemoryBarrierWithGroupSync();
            if (mine) {
                publish<TURNS, BLURS, SMEARS>(rank - begin);
                sSum[rank - begin] = float4(float2(pixel), float(many), 0.0f);
            }
            GroupMemoryBarrierWithGroupSync();
            AtLook of;
            const bool looked = begin + slot < count;
            if (looked) {
                of.words = words, of.slot = slot, of.pixel = sSum[slot].xy, of.many = uint(sSum[slot].z), of.look = PixelLook((float*)planeOf(g.planes), lane % looks);  // behind the planes' records
                of.alike = WaveActiveMin(slot) == WaveActiveMax(slot);
                if (looks == 16u) of.look.lens = float2(0.0f), of.look.moment = 0.5f;
                of.read();
            }
            GroupMemoryBarrierWithGroupSync();
            if (looked) of.fit(float(looks)), of.meet();
            GroupMemoryBarrierWithGroupSync();
            if (mine) collect(rank - begin, s);
        }
    }
};
