// How engine.world2d lays the pictures of planes among the layers that face the camera (world_layout.h, WORLD_PLANE_WORDS;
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

uint4* planeOf(uint p) { return (uint4*)(g.table + g.planesAt) + WORLD_PLANE_WORDS / 4 * p; }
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
    p.shared = p.whole = true;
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
        GroupMemoryBarrierWithGroupSync();  // the one before may still be read
        if (lane == 0u) {
            Path way = pathOf(moves, float2(corner), grain);
            if (!onPixels(moves, float2(corner), grain, way)) onlyOver(P, grain, way);
            sPath[0] = way;
        }
        GroupMemoryBarrierWithGroupSync();
        const Path path = sPath[0];
        moves.whole = path.whole;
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
// In what of 1 / z the lens, the pixel and the shutter spread how far one is before another, as if they were one disc.
float reachOf(Nears a, Nears b) {
    const float2 slope = a.slope - b.slope;
    const float d = a.at - b.at, gains = a.gains - b.gains, steep = dot(slope, slope), past = a.most > 0.0f ? a.past(d, slope) : b.past(d, slope);
    return sqrt(steep * past * past + (1.0f / 3.0f) * (steep + gains * gains));
}
// How far off one thing is before another, over how far they may come to one another in the pixel's looks: from 1 on it is in
// front in all, and from -1 down behind. Or, PART, in how much of the pixel it is in front: 1 of all of it, -1 of none.
// `same`: what is said of two that lie in one place.
float ahead<let PART : bool>(Nears a, Nears b, float same) {
    const float d = a.at - b.at, apart = abs(d) > 1e-6f * max(a.at, b.at) ? sign(d) : same;
    if (PART) {
        const float reach = reachOf(a, b);
        return reach > 1e-6f * abs(d) ? 2.0f * discUpTo(d / reach) - 1.0f : apart;
    }
    const float2 slope = a.slope - b.slope;
    const float gains = a.gains - b.gains, past = length(slope) * abs(a.most > 0.0f ? a.past(d, slope) : b.past(d, slope));
    // The farthest of the pixel's corners, the lens's rim and the shutter's ends.
    const float reach = past + 0.5f * (abs(slope.x) + abs(slope.y) + abs(gains));
    return reach > 1e-6f * abs(d) ? clamp(d / reach, -1.0f, 1.0f) : apart;
}
// Of the two parts of a look's own small square that two things cover, what they cover both. As if they had nothing to do with one
// another, but where both are edges: those that look the same way lie on one another, and those that look away from one another
// stand side by side.
float overlap(float a, float b, float2 na, float2 nb) {
    const float each = a * b, same = dot(na, nb);
    return same >= 0.0f ? lerp(each, min(a, b), same) : lerp(each, max(a + b - 1.0f, 0.0f), -same);
}

// A lane keeps of its pixel no more than this, and one besides while it makes room for it: a card holds them for every lane that it
// runs, and past this many it runs half as many groups at once.
static const uint kItems = 12u, kNone = 0xFFFFFFFFu;
static Item sItems[kItems + 1u];

// ---- A pixel's looks ----------------------------------------------------------------------------------------------

// A record's rows of each of its things (world_lay.slang, "What asks for its looks"). `lay` writes the first two as the Item is,
// and world2d.ask then what the looks read:
//   0  which it is, the last figure it waits for << 16, and kLayer; a plane's word in the tile; the name of its plane or of that
//      on which the layer stands; of a plane, from the pixel to the corner of its cells
//   1  its shows; what it covers of them all, below 0 where of one colour more than of another
//   of a plane                                                          of a layer
//   2  its cells at the level that is read, and that << 24, how many,   the plane that goes through it here, or kNone; what it
//      from their light to what they cover of each colour, 0 of a grey  covers on its own side and on the other; whether row 3 is known
//   3  PLANE_DISC about the pixel, its ways over the shutter; halves    what it covers one pixel to the left, right, above and below
//   4  how near it is at the pixel, that by a pixel; its gain           how near it is; its gain
static const uint kItemRows = RECORD_ITEM / 4u, kLayer = 1u << 31, kNoWait = 0x7FFFu;
// What the looks add up of a thing: two sums a word where both are of a share.
static const uint kSummed = 11u;
static const float kPart = 65536.0f, kPartLight = 4096.0f, kMostLight = 4096.0f;  // a look's light is told in parts of the pixel's own
static const float kShare = 1023.0f;                                                 // so many times all looks are below 1 << 16
uint two(float a, float b) { return uint(round(kShare * a)) | (uint(round(kShare * b)) << 16u); }
float2 twoOf(uint v) { return float2(float(v & 0xFFFFu), float(v >> 16u)) * (1.0f / kShare); }
uint packedShare(float3 v) {
    const uint3 n = uint3(round(saturate(v) * float3(2047.0f, 2047.0f, 1023.0f)));
    return n.x | (n.y << 11u) | (n.z << 22u);
}
float3 shareOf(uint n) { return float3(float(n & 2047u), float((n >> 11u) & 2047u), float(n >> 22u)) * float3(1.0f / 2047.0f, 1.0f / 2047.0f, 1.0f / 1023.0f); }

// Where nothing but the pixel itself spreads them, a grid of 4 x 4 places is all that there is to ask.
static const uint kFewLooks = 16u;
// How far apart the looks lie on the lens, and so in the pictures; 1: as sixty-four do.
float looksApart() { return g.count > kFewLooks ? 1.0f : 2.0f; }

// ---- What a tile lists --------------------------------------------------------------------------------------------

// Of the frame's planes those that show in the tile, but for what lies behind one that hides all of it: by how far forward they may
// stand, foremost first, so that a pixel goes over them once and not over all planes at each layer. A plane, and the last figure
// that it waits for << 16. Of more than there is room for, each is looked for among all; and where the frame has so few that this takes less
// than to make a list.
#ifdef WORLD_LAYS_NOTHING
static const uint kListed = 1u;
#else
static const uint kListed = 192u;
#endif
static const uint kWalked = 8u;
groupshared uint sListed[kListed];
groupshared uint sList, sHidden;  // how many show; and behind how many of the layers all is hidden by a plane

// ---- What a pixel keeps -------------------------------------------------------------------------------------------

// Of the planes that are open, and of the layers among them, until nothing more can come between them.
struct Planes {
    uint* words;     // foundPlane's
    uint* found;     // the layers'
    uint2 pixel;
    uint counted;    // of the tile's list: how many it has, 0 without one;
    uint hidden;     // and behind how many of the layers a plane hides all that there is
    uint next;       // those before it are open, or were
    uint2 now;       // which that is, and what it waits for
    uint many;
    uint first, record;  // of a pixel that asks its looks: its first record and its last, and one; 0 of none
    bool anyWide;        // and whether one of them needs all looks
    float3 light, left;  // what lies before the last by their means

    __init(uint* words_, uint* found_, uint2 pixel_) {
        words = words_, found = found_, pixel = pixel_, counted = 0u, hidden = 0u, next = 0u, now = uint2(kNone), many = 0u, first = 0u, record = 0u, anyWide = false, light = float3(0.0f), left = float3(1.0f);
    }
    bool shows(uint k) { return ((found[k / 8u] >> (4u * (k % 8u))) & SEEN_SHOWS) != 0u; }
    // Whether plane p may stand further forward than plane o; or as far, and is told first.
    bool sooner(uint p, uint o) { return highOf(words[p]) > highOf(words[o]) || (highOf(words[p]) == highOf(words[o]) && p < o); }
    bool listed(uint p) { return (words[p] & SEEN_SHOWS) != 0u && highOf(words[p]) >= hidden; }
    // Makes the tile's list, all of its lanes together, and finds the first of it.
    [mutating] void list(uint lane) {
        if (g.planes <= kWalked) {
            for (uint p = 0u; p < g.planes; ++p)
                if ((words[p] & SEEN_HIDES) != 0u && waits(p) == kNone) hidden = max(hidden, lowOf(words[p]));
            now = following();
            return;
        }
        if (lane == 0u) sList = 0u, sHidden = 0u;
        GroupMemoryBarrierWithGroupSync();
        for (uint p = lane; p < g.planes; p += 256u)
            if ((words[p] & SEEN_HIDES) != 0u && waits(p) == kNone) InterlockedMax(sHidden, lowOf(words[p]));
        GroupMemoryBarrierWithGroupSync();
        hidden = sHidden;
        for (uint p = lane; p < g.planes; p += 256u) {
            if (!listed(p)) continue;
            uint before = 0u;
            for (uint o = 0u; o < g.planes; ++o)
                if (listed(o) && sooner(o, p)) ++before;
            if (before < kListed) sListed[before] = p | (min(waits(p), kNoWait) << 16u);
            InterlockedAdd(sList, 1u);
        }
        GroupMemoryBarrierWithGroupSync();
        counted = sList <= kListed ? sList : 0u;
        now = following();
    }
    // The one at `next`, and what it waits for: kNone past the last. `now` is the one before it still.
    uint2 following() {
        if (counted != 0u) return next < counted ? uint2(sListed[next] & 0xFFFFu, sListed[next] >> 16u) : uint2(kNone);
        uint is = kNone;
        for (uint p = 0u; p < g.planes; ++p)
            if (listed(p) && (now.x == kNone || sooner(now.x, p)) && (is == kNone || sooner(p, is))) is = p;
        return uint2(is, is == kNone ? kNone : min(waits(is), kNoWait));
    }
    // The hindmost figure of the plane's that may be behind some of it in the tile.
    uint waits(uint p) {
        if ((flagsOfPlane(planeOf(p)) & PLANE_IS_GROUND) == 0u) return kNone;
        for (uint k = 0u; k < highOf(words[p]); ++k)
            if (standsOn(k) == nameOf(planeOf(p)) && shows(k)) return k;
        return kNone;
    }
    void put(Item o) { sItems[many] = o; }
    // Makes room again: what is hidden is let go; and if nothing is, the one that covers least becomes a part of that which is
    // nearest to it.
    [mutating] void press() {
        if (many <= kItems) return;
        uint least = 0u;
        float most = 2.0f;
        for (uint i = 0u; i < many; ++i) {
            float v = sItems[i].covered();
            for (uint j = 0u; j < many; ++j)
                if (i != j && all(sItems[j].covers >= 0.9995f) && !(sItems[i].mask != 0u && sItems[j].mask == 0u && sItems[i].name() == sItems[j].name()) && order<false>(j, i) >= 1.0f) v = -1.0f;
            if (v < most) most = v, least = i;
        }
        const Item o = sItems[least];
        --many;
        for (uint i = least; i < many; ++i) sItems[i] = sItems[i + 1u];
        if (most < 0.0f) return;
        const float near = nearsOf(o, float2(pixel)).at;
        uint host = 0u;
        float apart = 1e30f;
        for (uint i = 0u; i < many; ++i) {
            const float d = abs(nearsOf(sItems[i], float2(pixel)).at - near);
            if (d < apart) apart = d, host = i;
        }
        sItems[host].set(sItems[host].light + o.light, min(sItems[host].covers + o.covers, 1.0f));
    }
    // Opens what may lie in front of layer k. All of the tile's lanes at once.
    [mutating] void ready<let SMEARS : bool>(int k, uint2 corner, uint lane, bool inside) {
        while (now.x != kNone && int(highOf(words[now.x])) > k) {
            const uint2 of = now;
            const uint p = of.x;
            ++next, now = following();
            uint4* P = planeOf(p);
            float4 cells[2];
            meanOfPlane<SMEARS>(p, pixel, corner, lane, cells);
            if (!inside || (all(cells[0] == 0.0f) && all(cells[1] == 0.0f))) continue;
            Item o;
            o.which = p, o.mask = 0u, o.waits = of.y == kNoWait ? kNone : of.y;
            o.set(cells[0].xyz, (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u ? cells[1].xyz : float3(cells[0].w));
            put(o), ++many, press();
        }
    }
    // How far plane i is before layer k; or what part of the pixel it is.
    float aheadOf<let PART : bool>(uint i, uint k) {
        const uint word = words[sItems[i].which];
        if (int(lowOf(word)) > int(k)) return 1.0f;
        if (highOf(word) <= k) return -1.0f;
        const Nears layer = {runningNear(k), float2(0.0f), runningNears(k), 0.0f, float2(0.0f), 0.0f};
        return ahead<PART>(nearsOf(sItems[i], float2(pixel)), layer, -1.0f);
    }
    // Whether all that is open lies before layer k, and nothing of it waits for a figure: 1; all behind it: 2; else 0.
    uint beside(uint k) {
        bool front = true, behind = true;
        for (uint i = 0u; i < many; ++i) {
            if (sItems[i].mask != 0u) {
                behind = false;
                continue;
            }
            const float is = aheadOf<false>(i, k);
            front = front && is >= 1.0f && (sItems[i].waits == kNone || sItems[i].waits > k);
            behind = behind && is <= -1.0f;
        }
        return front ? 1u : behind ? 2u : 0u;
    }
    [mutating] void add(uint k, uint mask, float3 light, float3 covers) {
        Item o;
        o.which = k, o.mask = mask, o.waits = kNone;
        o.set(light, covers);
        put(o), ++many, press();
    }
    // How far i is before j here, by what lies there, or in what part of the pixel; two on one plane lie on one another as they
    // were drawn.
    float order<let PART : bool>(uint i, uint j) {
        const bool la = sItems[i].mask != 0u, lb = sItems[j].mask != 0u;
        if (la && lb) return sItems[i].which > sItems[j].which ? 1.0f : -1.0f;
        if (!la && lb) return aheadOf<PART>(i, sItems[j].which);
        if (la) return -aheadOf<PART>(j, sItems[i].which);
        if (sItems[i].name() == sItems[j].name()) return sItems[i].which > sItems[j].which ? 1.0f : -1.0f;
        return ahead<PART>(nearsOf(sItems[i], float2(pixel)), nearsOf(sItems[j], float2(pixel)), sItems[i].name() > sItems[j].name() ? 1.0f : -1.0f);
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
                if (abs(order<false>(i, j)) < 1.0f) return true;
            }
        return false;
    }
    // What all of them show by their means, each before another in a part of the pixel; and what they let through.
    void means(out float3 shines, out float3 lets) {
        shines = float3(0.0f), lets = float3(1.0f);
        float3 seen = float3(0.0f);
        for (uint i = 0u; i < many; ++i) {
            const Item a = sItems[i];
            float3 v = float3(1.0f);
            for (uint j = 0u; j < many; ++j) {
                if (i == j) continue;
                const Item o = sItems[j];
                const bool figure = o.mask != 0u && a.mask == 0u && a.waits != kNone && a.name() == o.name();  // before his ground, whatever lies there
                if (a.mask != 0u && o.mask == 0u && o.waits != kNone && a.name() == o.name()) continue;
                float3 hides = o.covers;
                if (o.mask == 0u && o.waits != kNone)  // where a figure behind his ground covers, that lies behind him, and hides nothing that is before him
                    for (uint k = 0u; k < many; ++k)
                        if (k != i && sItems[k].mask != 0u && sItems[k].name() == o.name()) hides *= 1.0f - sItems[k].covers * ((0.5f + 0.5f * order<true>(j, k)) * (0.5f + 0.5f * order<true>(i, k)));
                v *= 1.0f - hides * (figure ? 1.0f : 0.5f - 0.5f * order<true>(i, j));
            }
            shines += a.light * v, seen += a.covers * v, lets *= saturate(1.0f - a.covers);
        }
        // Three that each lie before the others in a part of it are seen for more, or less, than they cover together.
        shines *= select(seen > 0.0f, (1.0f - lets) / max(seen, 1e-9f), float3(1.0f));
    }
    // Whether more spreads them than the pixel itself: a lens, or the shutter.
    bool wide() {
        bool is = false;
        for (uint i = 0u; i < many; ++i) {
            is = is || nearsOf(sItems[i], float2(pixel)).gains != 0.0f;
            if (sItems[i].mask != 0u) continue;
            uint4* P = planeOf(sItems[i].which);
            const float4 disc = asfloat(P[PLANE_DISC / 4]);
            is = is || min(abs(linear(disc.xyz, float2(pixel))), disc.w) > 0.5f || (flagsOfPlane(P) & PLANE_IS_SMEARED) != 0u;
        }
        return is;
    }
    // Lays what is open where nothing more can come between: before layer k, or all of it at last. By their means; and where those
    // don't do, it is written down with what lies before it, for the pixel's looks to lay it in a kernel of their own: here all
    // pixels would pay for its registers. What lies behind begins anew then.
    [mutating] void lay(inout Laid s, uint k, bool last) {
        if (many == 0u || !(last || beside(k) == 1u)) return;
        const bool ask = many > 1u && asks();
        float3 shines, lets;
        means(shines, lets);
        if (!ask) {
            s.light += s.mean * s.left * shines, s.left *= lets, many = 0u;
            return;
        }
        // Once there is no room nothing more is counted, for so large a number would begin anew.
        uint at = g.asking[ASKING_USED];
        if (at <= g.room) InterlockedAdd(g.asking[ASKING_USED], RECORD_ITEMS + RECORD_ITEM * many, at);
        const float3 through = s.mean * s.left;
        if (at + RECORD_ITEMS + RECORD_ITEM * many <= g.room) {
            uint* R = askedRecords() + at;
            const bool all = wide();
            anyWide = anyWide || all;
            R[RECORD_PIXEL] = pixel.x | (pixel.y << 16u), R[RECORD_MANY] = many | (all ? RECORD_WIDE : 0u), R[RECORD_BEHIND] = 0u;
            for (uint i = 0u; i < 3u; ++i) R[RECORD_LIGHT + i] = asuint(s.light[i]), R[RECORD_LEFT + i] = asuint(through[i]);
            for (uint i = 0u; i < many; ++i) {
                uint* I = R + RECORD_ITEMS + RECORD_ITEM * i;
                const Item o = sItems[i];
                I[0] = o.which | (min(o.waits, kNoWait) << 16u), I[1] = o.mask, I[4] = o.shows.x, I[5] = o.shows.y, I[6] = o.shows.z;
            }
            if (first == 0u) first = at + 1u;
            else askedRecords()[(record - 1u) + RECORD_BEHIND] = at + 1u;
            record = at + 1u;
        }
        light += left * s.light, left *= through, light += left * shines, left *= lets;
        s.light = float3(0.0f), s.left = float3(1.0f), s.mean = 1.0f, s.even = true, many = 0u;
    }
    // What the pixel shows by means, `behind` being what lies behind all of its records; and if it has any it asks its looks.
    float3 shown(float3 behind) {
        const float3 is = light + left * behind;
        if (first != 0u) {
            uint* R = askedRecords() + (record - 1u);
            for (uint i = 0u; i < 3u; ++i) R[RECORD_REST + i] = asuint(behind[i]), askedRecords()[(first - 1u) + RECORD_MEANS + i] = asuint(is[i]);
            ask(first - 1u, anyWide);
        }
        return is;
    }

    // ---- world2d.ask
    [mutating] void load(uint* R) {
        many = R[RECORD_MANY] & 255u;
        for (uint i = 0u; i < many; ++i) {
            uint* I = R + RECORD_ITEMS + RECORD_ITEM * i;
            const uint waits = I[0] >> 16u;
            sItems[i].which = I[0] & 0xFFFFu, sItems[i].waits = waits == kNoWait ? kNone : waits, sItems[i].mask = I[1], sItems[i].shows = uint3(I[4], I[5], I[6]);
        }
    }
    // Writes the rows that the looks read of all things of a record.
    void tell(uint* R) {
        const float2 q = float2(pixel);
        float4 ways[kItems];
        uint levels[kItems];
        for (uint i = 0u; i < many; ++i) {
            ways[i] = float4(0.0f), levels[i] = kNone;
            if (sItems[i].mask != 0u) continue;
            uint4* P = planeOf(sItems[i].which);
            if ((flagsOfPlane(P) & PLANE_IS_SMEARED) != 0u) ways[i] = float4(planeGain(P, 0u, q), planeGain(P, 1u, q));
            const float4 disc = asfloat(P[PLANE_DISC / 4]);
            // Cells about as wide as the looks lie apart.
            const float wide = looksApart() * max(0.35f * min(abs(linear(disc.xyz, q)), disc.w), (1.0f / 48.0f) * length(ways[i].zw - ways[i].xy));
            levels[i] = min(uint(log2(max(wide, 1.0f))), P[PLANE_SHARP / 4].y);
        }
        for (uint i = 0u; i < many; ++i) {
            uint4* rows = (uint4*)(R + RECORD_ITEMS) + kItemRows * i;
            const Item a = sItems[i];
            const float whole = a.covered();
            rows[1] = uint4(a.shows, asuint(all(a.covers == a.covers.x) ? whole : -whole));
            const uint head = a.which | (min(a.waits, kNoWait) << 16u);
            if (a.mask != 0u) {
                const uint2 sides = layerSides(i);
                float4 beside = float4(0.0f);
                const bool edge = parts(a) && sharpLayer(a);
                if (edge)  // where its edge lies
                    for (uint k = 0u; k < 4u; ++k) {
                        const float2 to = q + (k < 2u ? float2(k == 0u ? -1.0f : 1.0f, 0.0f) : float2(0.0f, k == 2u ? -1.0f : 1.0f));
                        LayerCover<true, true> of;
                        of.top = a.which, of.mask = a.mask;
                        beside[k] = inFrame(to) ? dot(of.at(to), float3(1.0f / 3.0f)) : whole;
                    }
                rows[0] = uint4(head | kLayer, 0u, a.name(), 0u);
                rows[2] = uint4(sides, edge ? 1u : 0u, 0u), rows[3] = asuint(beside), rows[4] = asuint(float4(runningNear(a.which), 0.0f, 0.0f, runningNears(a.which)));
                continue;
            }
            // Edges that share a line close where both are read by cells as large.
            uint level = levels[i];
            for (uint j = 0u; j < many; ++j)
                if (sItems[j].mask == 0u && levels[j] + 1u == levels[i]) level = levels[j];
            uint4* P = planeOf(a.which);
            const uint4 sharp = P[PLANE_SHARP / 4], where = P[PLANE_SHARP_CORNER / 4];
            const uint2 size = levelSize(where.zw, level);
            const uint64_t cells = uint64_t(planeCells((uint*)g.products[sharp.x], where.zw) + levelFirst(where.zw, level));
            const float4 disc = asfloat(P[PLANE_DISC / 4]);
            const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
            rows[0] = uint4(head, words[a.which], a.name(), ((where.x - pixel.x) & 0xFFFFu) | ((where.y - pixel.y) << 16u));
            rows[2] = uint4(uint(cells), uint(cells >> 32u) | (level << 24u), size.x | (size.y << 16u), (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u ? levelFirst(where.zw, sharp.y + 1u) : 0u);
            rows[3] = uint4(packHalf2(linear(disc.xyz, q), disc.x), packHalf2(disc.y, disc.w), packHalf2(ways[i].x, ways[i].y), packHalf2(ways[i].z, ways[i].w));
            rows[4] = asuint(float4(linear(far, q), far.xy, linear(gainsOf(P), q)));
        }
    }
    // Whether its picture is its own cover, neither blurred nor a mean over the shutter.
    bool sharpLayer(Item a) {
        const uint4 head = layerOf(a.which)[WORLD_FLAGS / 4];
        if ((head.x & WORLD_IS_LEANING) == 0u) return (head.x & (3u * WORLD_IS_COPY | WORLD_IS_SMEARED)) == 0u;
        uint4* P = planeOf(head.y);
        const float4 disc = asfloat(P[PLANE_DISC / 4]);
        return (flagsOfPlane(P) & PLANE_IS_SMEARED) == 0u && min(abs(linear(disc.xyz, float2(pixel))), disc.w) < 0.5f;
    }
    // Of a soft or a moving layer: the plane that goes through it here, or kNone; and what it covers on its own side of the line
    // where they meet and on the other, halves. A wall that ends at the floor has all of its cover on its own side.
    uint2 layerSides(uint i) {
        const Item a = sItems[i];
        const float2 q = float2(pixel);
        const float mean = a.covered();
        if (!parts(a) || sharpLayer(a)) return uint2(kNone, 0u);
        for (uint j = 0u; j < many; ++j) {
            if (sItems[j].mask != 0u || sItems[j].name() == a.name() || !(abs(aheadOf<false>(j, a.which)) < 1.0f)) continue;
            const Nears b = nearsOf(sItems[j], q), layer = {runningNear(a.which), float2(0.0f), runningNears(a.which), 0.0f, float2(0.0f), 0.0f};
            const float d = b.at - layer.at, steep = dot(b.slope, b.slope), reach = reachOf(b, layer);
            const float f = clamp(reach > 0.0f ? discUpTo(d / reach) : 0.5f, 1e-3f, 1.0f - 1e-3f), deep = reach / sqrt(max(steep, 1e-30f)) + 1.0f;
            if (!(steep > 0.0f && deep < 1024.0f)) return uint2(j, packHalf2(mean, mean));
            LayerCover<true, true> of;
            of.top = a.which, of.mask = a.mask;
            const float h = 1.0f - f, own = coverBeside(of, q - (d / steep) * b.slope, (-deep / sqrt(steep)) * b.slope, float3(mean), h).x;
            const float covers = max(min(mean, h * own), mean - f);
            return uint2(j, packHalf2(covers / h, (mean - covers) / f));
        }
        return uint2(kNone, 0u);
    }
};

// How much of a frame's looks count: with so many pixels asking that they would take longer than all the rest its means stand,
// which are blurred where things meet but nowhere wrong. That is one number for all of a frame, and towards it one form passes
// over into the other, for nothing to jump between two frames.
float looksCount() { return saturate(4.0f - 4.0f * float(g.asking[ASKING_USED]) / float(g.room)); }

static const uint kFewItems = 6u;  // a card runs the more pixels at once, the fewer things a lane has room for
// Of a pixel that has asked: tells its looks what they read.
void askTheirLooks(uint at) {
    if (at >= g.asking[ASKING_MANY] || !(looksCount() > 0.0f)) return;
    const uint one = g.asking[ASKING_LISTS + at], record = one & ~kLayer;
    uint most = 0u;
    for (uint next = record + 1u; next != 0u;) {
        uint* R = askedRecords() + (next - 1u);
        const uint2 pixel = uint2(R[RECORD_PIXEL] & 0xFFFFu, R[RECORD_PIXEL] >> 16u);
        const uint tile = (pixel.y / kTile) * across() + pixel.x / kTile;
        Planes planes = Planes(planeWords(tile), g.seen + tile * wordsEach(), pixel);
        planes.load(R), planes.tell(R);
        most = max(most, planes.many);
        next = R[RECORD_BEHIND];
    }
    askLooks(record, (one & kLayer) == 0u || g.count <= kFewLooks ? LOOKS_FEW : most > kFewItems ? LOOKS_MANY : LOOKS_ALL);
}
