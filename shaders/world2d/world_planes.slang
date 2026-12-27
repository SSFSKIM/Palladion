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
// A lane keeps them outside the struct, as its looks keep theirs (below).
static Item sItems[kItems];

// A pixel's looks are answered by as many lanes together. What is told of each of its things, four words a row:
//   0  which, mask, the last figure it waits for, the name of its plane or of that on which the layer stands
//   1  its shows; what it covers of them all, below 0 where of one colour more than of another
//   of a plane                                                          of a layer
//   2  its cells at the level that is read, how many, from their light  the plane that goes through it here, or kNone; what it
//      to what they cover of each colour, 0 of a grey                   covers on its own side and on the other; whether row 3 is known
//   3  PLANE_DISC                                                       what it covers one pixel to the left, right, above and below
//   4  its ways over the shutter
//   5  PLANE_FAR; how much nearer it comes over the shutter             how near it is; that
//   6  its corner; cells by a pixel; the level it would read alone
static const uint kTold = 7u, kSummed = 15u;  // and so many words come back
interface IShare {
    static uint4 told(uint row);
    static void tell(uint row, uint4 v);
    static uint sum(uint at);
    static void clear(uint at);
    static void add(uint at, uint v);
}
// For a pixel by itself (world2d.looks),
groupshared uint4 sTold[kItems * kTold];
groupshared uint sAdds[kItems * kSummed];
struct OwnShare : IShare {
    static uint4 told(uint row) { return sTold[row]; }
    static void tell(uint row, uint4 v) { sTold[row] = v; }
    static uint sum(uint at) { return sAdds[at]; }
    static void clear(uint at) { sAdds[at] = 0u; }
    static void add(uint at, uint v) { InterlockedAdd(sAdds[at], v); }
};
// and for a few of a tile at a time, where the reads of a layer that moves lie else (world_shutter.slang): those are done with then.
static const uint kSlots = 8u;
groupshared uint sHard[16];  // the tile's pixels that ask, a bit each: those that need all looks, then those that a few answer
groupshared uint sAnyOpen;
struct TileShare : IShare {
    static uint4 told(uint row) { return uint4(sRead[2u * row], sRead[2u * row + 1u]); }
    static void tell(uint row, uint4 v) { sRead[2u * row] = v.xy, sRead[2u * row + 1u] = v.zw; }
    static uint at(uint k) { return 4u * kSlots * kItems * kTold + k; }
    static uint sum(uint k) { return (at(k) & 1u) != 0u ? sRead[at(k) >> 1].y : sRead[at(k) >> 1].x; }
    static void clear(uint k) {
        if ((at(k) & 1u) != 0u) sRead[at(k) >> 1].y = 0u;
        else sRead[at(k) >> 1].x = 0u;
    }
    static void add(uint k, uint v) {
        if ((at(k) & 1u) != 0u) InterlockedAdd(sRead[at(k) >> 1].y, v);
        else InterlockedAdd(sRead[at(k) >> 1].x, v);
    }
};
uint toldAt(uint slot, uint i, uint row) { return kTold * (slot * kItems + i) + row; }
uint sumAt(uint slot, uint i, uint word) { return kSummed * (slot * kItems + i) + word; }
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

// What a look sees of a pixel's things, of which it is told.
struct AtLook<S : IShare> {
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

    uint4 told(uint i, uint row) { return S.told(toldAt(slot, i, row)); }
    float whole(uint i) { return abs(asfloat(told(i, 1u).w)); }  // what it covers of them all
    static float3 lightOf(uint4 row) { return float3(unpackHalf2(row.x), unpackHalf2(row.y).x); }
    float3 hue(uint i) {
        const uint4 row = told(i, 1u);
        const float is = asfloat(row.w);
        return is < 0.0f ? float3(unpackHalf2(row.y).y, unpackHalf2(row.z)) / -is : float3(1.0f);
    }
    // Adds up what all the looks of a pixel say. A card lets one lane after another add to one place, so those that run as one do
    // it among themselves first; as whole numbers, for the sum to be the same in any order.
    void sums(uint at, uint v) {
        if (!alike) S.add(at, v);
        else {
            const uint all = WaveActiveSum(v);
            if (WaveIsFirstLane()) S.add(at, all);
        }
    }
    void shines(uint i, float3 light) { tLit[i] = uint2(packHalf2(light.x, light.y), packHalf2(light.z, 0.0f)); }

    // Between four cells of a plane's picture: how much it covers, where that grows, and its light.
    float between(uint4 row, float2 at, out float2 grows, out float3 light) {
        const uint2 size = uint2(row.z & 0xFFFFu, row.z >> 16u);
        const float2 low = floor(at), f = at - low;
        uint2* cells = (uint2*)((uint64_t(row.y) << 32u) | uint64_t(row.x));
        float4 v = float4(0.0f);
        light = float3(0.0f);
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            const uint2 to = uint2(k & 1u, k >> 1);
            const int2 one = int2(low) + int2(to);
            if (any(one < 0) || any(one >= int2(size))) continue;
            const uint cell = uint(one.y) * size.x + uint(one.x);
            const float4 shows = halves4(cells[cell]);
            v[k] = shows.w;
            if (row.w != 0u) v[k] = (1.0f / 3.0f) * dot(halves4(cells[row.w + cell]).xyz, float3(1.0f));
            light += (to.x != 0u ? f.x : 1.0f - f.x) * (to.y != 0u ? f.y : 1.0f - f.y) * shows.xyz;
        }
        const float2 down = lerp(v.xz, v.yw, f.x), across = v.yw - v.xz;
        grows = float2(lerp(across.x, across.y, f.y), down.y - down.x);
        return lerp(down.x, down.y, f.y);
    }
    // Tells what one covers here, and where that grows.
    void tells(uint i, float v, float2 grows) {
        // An edge covers all or nothing within a cell or two; what is half clear changes slowly.
        const float steep = length(grows), room = max(min(v, 1.0f - v), 1e-3f);
        const float2 n = steep > 1e-4f ? grows * (saturate(steep / room) / steep) : float2(0.0f);
        tEdge[i] = packHalf2(n.x, n.y);
        const float says[5] = {v, v * (1.0f - v), n.x, n.y, length(n)};
        for (uint k = 0u; k < 5u; ++k) sums(sumAt(slot, i, k), wholeOf(kPart * says[k]));
    }
    // Reads all of them, and tells what each covers here.
    void read() {
        for (uint i = 0u; i < many; ++i) {
            const uint4 is = told(i, 2u);
            const float4 far = asfloat(told(i, 5u));
            tEdge[i] = 0u;
            if (told(i, 0u).y != 0u) {
                tNear[i] = far.x + far.y * (look.moment - 0.5f);
                if (is.x != kNone || is.z == 0u) continue;
                // From the pixel's middle towards its neighbours', as between a plane's cells.
                const float4 beside = asfloat(told(i, 3u));
                const float2 f = look.pixel - 0.5f, to = float2(f.x < 0.0f ? beside.x : beside.y, f.y < 0.0f ? beside.z : beside.w);
                const float all = whole(i);
                tCovers[i] = saturate(all + abs(f.x) * (to.x - all) + abs(f.y) * (to.y - all));
                tells(i, tCovers[i], 0.5f * float2(beside.y - beside.x, beside.w - beside.z));
                continue;
            }
            const float4 disc = asfloat(told(i, 3u)), ways = asfloat(told(i, 4u)), from = asfloat(told(i, 6u));
            const float2 q = pixel + look.pixel - 0.5f, p = along(q, ways.xy, ways.zw, look.moment);
            const float r = linear(disc.xyz, p) / (1.0f + dot(look.lens, disc.xy));
            const float2 off = look.lens * clamp(r, -disc.w, disc.w);
            tNear[i] = linear(far.xyz, q - off) + far.w * (look.moment - 0.5f);
            float2 grows;
            float3 light;
            const float v = between(is, (p - off - from.xy + 0.5f) * from.z - 0.5f, grows, light);
            tCovers[i] = v, shines(i, light);
            tells(i, v, grows);
        }
    }
    // So many looks are a few hundredths off of what all rays would find covered, which would stand as bars in a wide soft edge over
    // another. So the odds of each cover grow by one factor, for all looks of a plane to have its smooth cover together. Edges
    // that lie over one another then hide just as much as they should. Those that close are told by the covers as they were read.
    void fit(float looks) {
        // What is narrower than the looks reach has edges that face away from one another, whose errors no one factor mends. It
        // and what it shares them with stay as they were read, and so closed.
        float one = 1.0f;
        for (uint i = 0u; i < many; ++i) {
            const float2 faces = float2(int2(int(S.sum(sumAt(slot, i, 2u))), int(S.sum(sumAt(slot, i, 3u))))) / kPart;
            const float all = float(S.sum(sumAt(slot, i, 4u))) / kPart;
            if (all > 1.0f) one = min(one, smoothstep(0.7f, 0.95f, length(faces) / all));
        }
        for (uint i = 0u; i < many; ++i) {
            const bool layer = told(i, 0u).y != 0u;
            const uint4 is = told(i, 2u), row = told(i, 1u);
            const float whole = abs(asfloat(row.w));
            const float3 light = lightOf(row);
            if (layer && (is.x != kNone || is.z == 0u)) {
                if (is.x == kNone) tCovers[i] = whole;
                else {
                    const float2 side = unpackHalf2(is.y);
                    tCovers[i] = tNear[is.x] > tNear[i] ? side.y : side.x;
                }
                shines(i, light * (whole > 0.0f ? tCovers[i] / whole : 1.0f));
                continue;
            }
            const float v = tCovers[i];
            if (whole >= 0.9995f) tCovers[i] = 1.0f, tEdge[i] = 0u;
            else if (whole > 1e-3f) {
                const float all = float(S.sum(sumAt(slot, i, 0u))) / kPart, gives = float(S.sum(sumAt(slot, i, 1u))) / kPart;
                const float odds = exp(one * clamp((looks * whole - all) / max(gives, 1e-3f), -2.0f, 2.0f));
                tCovers[i] = v * odds / (1.0f + v * (odds - 1.0f));
            }
            if (layer) shines(i, light * (whole > 0.0f ? tCovers[i] / whole : 1.0f));
            else if (v > 0.0f) shines(i, halves4(tLit[i]).xyz * (tCovers[i] / v));
        }
    }
    // Whether i lies before j.
    bool nearer(uint i, uint j) {
        const uint4 a = told(i, 0u), b = told(j, 0u);
        const bool la = a.y != 0u, lb = b.y != 0u;
        if (la && lb) return a.x > b.x;
        if (la != lb) {
            const uint word = words[la ? b.x : a.x], k = la ? a.x : b.x;
            const bool before = lowOf(word) > k || (highOf(word) > k && tNear[la ? j : i] > tNear[la ? i : j]);
            return before != la;
        }
        if (a.w == b.w) return a.x > b.x;
        return tNear[i] != tNear[j] ? tNear[i] > tNear[j] : a.w > b.w;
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
            const uint4 is = told(i, 0u);
            const bool bare = !(whole(i) > 0.0f), layer = is.y != 0u;
            float own = bare ? 1.0f : tCovers[i], stays = 1.0f;
            // A figure is not hidden by the ground on which he stands: where he covers, that lies behind him.
            if (!layer && is.z != kNone)
                for (uint c = b + 1u; c < count; ++c) {
                    const uint j = order(c);
                    const uint4 other = told(j, 0u);
                    if (other.y != 0u && other.w == is.w && whole(j) > 0.0f) stays *= 1.0f - tCovers[j];
                }
            float3 v = float3(1.0f), each = float3(1.0f), free = 1.0f - taken;
            const float2 faces = unpackHalf2(tEdge[i]);
            for (uint c = 0u; c < b; ++c) {
                const uint j = order(c);
                if (!(whole(j) > 0.0f)) continue;
                const float3 of = hue(j);
                if (layer) {
                    const uint4 other = told(j, 0u);
                    if (other.y == 0u && other.w == is.w) {
                        free += of * (tNear[j] * (1.0f / 3.0f) * dot(shareOf(tLeft[j]), float3(1.0f)));
                        continue;
                    }
                }
                const float both = bare ? tCovers[j] : overlap(tCovers[j], own, unpackHalf2(tEdge[j]), faces);
                v *= saturate(1.0f - of * (both / max(own, 1e-9f))), each *= saturate(1.0f - of * tCovers[j]);
            }
            // Those before it close among themselves, or leave less free than the product of what each does.
            v = stays * saturate(select(each > 1e-4f, v * saturate(free) / max(each, 1e-4f), v));
            if (!bare) taken += hue(i) * own * v;
            tNear[i] = own, tLeft[i] = packedShare(v);  // how near it is, all that lie behind it have asked
            tCovers[i] = own * stays;  // of a ground, for all that lie behind it
        }
        for (uint i = 0u; i < many; ++i) {
            const float own = tNear[i];
            const float3 part = min(halves4(tLit[i]).xyz * (kPartLight / max(lightOf(told(i, 1u)), 1e-9f)), kPartLight * kMostLight);
            const float3 left = shareOf(tLeft[i]), is = kPart * own * left, shone = part * left;
            const float says[10] = {kPart * own, is.x, is.y, is.z, shone.x, shone.y, shone.z, part.x, part.y, part.z};
            for (uint k = 0u; k < 10u; ++k) sums(sumAt(slot, i, 5u + k), wholeOf(says[k]));
        }
    }
};
AtLook<S> lookOf<S : IShare>(uint* words, uint slot, uint many, float2 pixel, uint l, bool wide) {
    AtLook<S> of;
    of.words = words, of.slot = slot, of.many = many, of.pixel = pixel, of.orders = uint2(0u);
    of.look = PixelLook((float*)planeOf(g.planes), l);  // behind the planes' records
    if (!wide) of.look.lens = float2(0.0f), of.look.moment = 0.5f;
    of.alike = WaveActiveMin(slot) == WaveActiveMax(slot);
    return of;
}
// Where nothing but the pixel itself spreads them, a grid of 4 x 4 places is all that there is to ask.
static const uint kFewLooks = 16u;

// What a pixel keeps of the planes that are open, and of the layers among them, until nothing more can come between them.
struct Planes {
    uint* words;     // foundPlane's
    uint* found;     // the layers'
    uint2 pixel;
    uint before;     // all that may lie in front of so many layers is open, or was
    uint opened;     // how many the tile has open, or had when it last asked: the same in all of its lanes
    uint many;
    uint first, record;  // of a pixel that asks its looks: its first record and its last (below), 0 of none;
    bool anyWide;        // and whether one of them needs all looks

    __init(uint* words_, uint* found_, uint2 pixel_) {
        words = words_, found = found_, pixel = pixel_, before = 0xFFFFFFFFu, opened = 0u, many = 0u, first = 0u, record = 0u, anyWide = false;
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
    // Lays what is open where nothing more can come between: before layer k, or all of it at last. Where means don't do, the
    // pixel's looks lay it, in a kernel of their own (layByLooks): here all pixels would pay for its registers. So it is written
    // down with what lies before it, and what lies behind begins anew. A tile for which there is no more room is marked.
    [mutating] void lay(inout Laid s, uint k, bool last, uint tile) {
        if (many == 0u || !(last || beside(k) == 1u)) return;
        if (many == 1u || !asks()) {
            layAll(s);
            return;
        }
        const uint all = RECORD_ITEMS + RECORD_ITEM * many;
        uint* m = asked();
        uint at;
        InterlockedAdd(m[ASKED_USED], all, at);
        if (at + all > askedRoom()) {
            markTile(tile);
            s.left = float3(0.0f), many = 0u, first = kNone;
            return;
        }
        uint* R = askedRecords() + at;
        const float3 left = s.mean * s.left;
        const bool all_ = wide();
        anyWide = anyWide || all_;
        R[RECORD_PIXEL] = pixel.x | (pixel.y << 16u), R[RECORD_MANY] = many | (all_ ? 256u : 0u), R[RECORD_BEHIND] = 0u;
        for (uint i = 0u; i < 3u; ++i) R[RECORD_LIGHT + i] = asuint(s.light[i]), R[RECORD_LEFT + i] = asuint(left[i]);
        for (uint i = 0u; i < many; ++i) {
            uint* I = R + RECORD_ITEMS + RECORD_ITEM * i;
            const Item o = sItems[i];
            I[0] = o.which | (min(o.waits, 0xFFFFu) << 16u), I[1] = o.mask, I[2] = o.shows.x, I[3] = o.shows.y, I[4] = o.shows.z;
        }
        if (first == 0u) first = at + 1u;
        else if (first != kNone) askedRecords()[(record - 1u) + RECORD_BEHIND] = at + 1u;
        record = at + 1u;
        s.light = float3(0.0f), s.left = float3(1.0f), s.mean = 1.0f, s.even = true, many = 0u;
    }
    // Of a pixel that has asked: hands it to its looks, with what lies behind all of its records. Else false.
    bool asks(float3 behind) {
        if (first == 0u) return false;
        if (first == kNone) return true;
        uint* R = askedRecords() + (record - 1u);
        for (uint i = 0u; i < 3u; ++i) R[RECORD_REST + i] = asuint(behind[i]);
        askLooks(first - 1u, anyWide);
        return true;
    }
    [mutating] void load(uint* R) {
        many = R[RECORD_MANY] & 255u;
        for (uint i = 0u; i < many; ++i) {
            uint* I = R + RECORD_ITEMS + RECORD_ITEM * i;
            const uint waits = I[0] >> 16u;
            sItems[i].which = I[0] & 0xFFFFu, sItems[i].waits = waits == 0xFFFFu ? kNone : waits, sItems[i].mask = I[1], sItems[i].shows = uint3(I[2], I[3], I[4]);
        }
    }
    // Tells the looks of one of its things: first the level of a plane's cells, and then, with those of the others, the rest.
    void tellLevel<S : IShare>(uint slot, uint i) {
        const Item a = sItems[i];
        float4 ways = float4(0.0f);
        uint level = kNone;
        if (a.mask == 0u) {
            uint4* P = planeOf(a.which);
            const float2 q = float2(pixel);
            if ((flagsOfPlane(P) & PLANE_IS_SMEARED) != 0u) ways = float4(planeGain(P, 0u, q), planeGain(P, 1u, q));
            const float4 disc = asfloat(P[PLANE_DISC / 4]);
            // Cells about as wide as the looks lie apart.
            const float wide = max(0.35f * min(abs(linear(disc.xyz, q)), disc.w), (1.0f / 48.0f) * length(ways.zw - ways.xy));
            level = min(uint(log2(max(wide, 1.0f))), P[PLANE_SHARP / 4].y);
        }
        S.tell(toldAt(slot, i, 4u), asuint(ways)), S.tell(toldAt(slot, i, 6u), uint4(0u, 0u, 0u, level));
        for (uint k = 0u; k < kSummed; ++k) S.clear(sumAt(slot, i, k));
    }
    void tellRest<S : IShare, let TURNS : bool, let BLURS : bool>(uint slot, uint i) {
        const float2 q = float2(pixel);
        const Item a = sItems[i];
        const float whole = a.covered();
        S.tell(toldAt(slot, i, 0u), uint4(a.which, a.mask, a.waits, a.name()));
        S.tell(toldAt(slot, i, 1u), uint4(a.shows, asuint(all(a.covers == a.covers.x) ? whole : -whole)));
        if (a.mask != 0u) {
            const uint2 sides = layerSides<TURNS, BLURS>(i);
            float4 beside = float4(0.0f);
            const bool edge = parts(a) && sharpLayer(a);
            if (edge)  // where its edge lies
                [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
                    const float2 to = q + (k < 2u ? float2(k == 0u ? -1.0f : 1.0f, 0.0f) : float2(0.0f, k == 2u ? -1.0f : 1.0f));
                    beside[k] = inFrame(to) ? together<TURNS, BLURS, false>(a.which, a.mask, to).w : whole;
                }
            S.tell(toldAt(slot, i, 2u), uint4(sides, edge ? 1u : 0u, 0u)), S.tell(toldAt(slot, i, 3u), asuint(beside));
            S.tell(toldAt(slot, i, 5u), asuint(float4(runningNear(a.which), runningNears(a.which), 0.0f, 0.0f)));
            return;
        }
        // Edges that share a line close where both are read by cells as large.
        uint level = S.told(toldAt(slot, i, 6u)).w;
        for (uint j = 0u; j < many; ++j)
            if (sItems[j].mask == 0u && S.told(toldAt(slot, j, 6u)).w + 1u == S.told(toldAt(slot, i, 6u)).w) level = S.told(toldAt(slot, i, 6u)).w - 1u;
        uint4* P = planeOf(a.which);
        const uint4 sharp = P[PLANE_SHARP / 4], where = P[PLANE_SHARP_CORNER / 4];
        const uint2 size = levelSize(where.zw, level);
        const uint64_t cells = uint64_t(planeCells((uint*)g.products[sharp.x], where.zw) + levelFirst(where.zw, level));
        S.tell(toldAt(slot, i, 2u), uint4(uint(cells), uint(cells >> 32u), size.x | (size.y << 16u), (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u ? levelFirst(where.zw, sharp.y + 1u) : 0u));
        S.tell(toldAt(slot, i, 3u), P[PLANE_DISC / 4]);
        S.tell(toldAt(slot, i, 5u), uint4(P[PLANE_FAR / 4].xyz, asuint(linear(gainsOf(P), q))));
        const float4 from = float4(float2(int2(where.xy)), 1.0f / float(1u << level), 0.0f);
        S.tell(toldAt(slot, i, 6u), uint4(asuint(from.xyz), S.told(toldAt(slot, i, 6u)).w));
    }
    static bool sharpLayer(Item a) { return (flagsOf(a.which) & (3u * WORLD_IS_COPY | WORLD_IS_SMEARED)) == 0u; }
    // Of a soft or a moving layer: the plane that goes through it here, or kNone; and what it covers on its own side of the line
    // where they meet and on the other, halves. A wall that ends at the floor has all of its cover on its own side.
    uint2 layerSides<let TURNS : bool, let BLURS : bool>(uint i) {
        const Item a = sItems[i];
        const float2 q = float2(pixel);
        const float mean = a.covered();
        if (!parts(a) || sharpLayer(a)) return uint2(kNone, 0u);
        for (uint j = 0u; j < many; ++j) {
            if (sItems[j].mask != 0u || sItems[j].name() == a.name() || !(abs(aheadOf(j, a.which)) < 1.0f)) continue;
            const Nears b = nearsOf(sItems[j], q);
            const float gains = b.gains - runningNears(a.which), d = b.at - runningNear(a.which), steep = dot(b.slope, b.slope);
            const float past = b.past(d, b.slope), reach = sqrt(steep * past * past + (1.0f / 3.0f) * (steep + gains * gains));
            const float f = clamp(reach > 0.0f ? discUpTo(d / reach) : 0.5f, 1e-3f, 1.0f - 1e-3f), deep = reach / sqrt(max(steep, 1e-30f)) + 1.0f;
            if (!(steep > 0.0f && deep < 1024.0f)) return uint2(j, packHalf2(mean, mean));
            LayerCover<TURNS, BLURS> of;
            of.top = a.which, of.mask = a.mask;
            const float h = 1.0f - f, own = coverBeside(of, q - (d / steep) * b.slope, (-deep / sqrt(steep)) * b.slope, float3(mean), h).x;
            const float covers = max(min(mean, h * own), mean - f);
            return uint2(j, packHalf2(covers / h, (mean - covers) / f));
        }
        return uint2(kNone, 0u);
    }
    // What is seen of them all as the looks saw them: their light, and how much of what lies behind they hide.
    void collect<S : IShare>(uint slot, out float3 light, out float3 shown) {
        light = shown = float3(0.0f);
        for (uint i = 0u; i < many; ++i) {
            const float sum = float(S.sum(sumAt(slot, i, 5u)));
            float3 is, shone, all;
            [ForceUnroll] for (uint k = 0u; k < 3u; ++k)
                is[k] = float(S.sum(sumAt(slot, i, 6u + k))), shone[k] = float(S.sum(sumAt(slot, i, 9u + k))), all[k] = float(S.sum(sumAt(slot, i, 12u + k)));
            if (sum > 0.0f) is /= sum;
            else {  // no look has met it, so little is there: by its mean
                is = float3(1.0f);
                for (uint j = 0u; j < many; ++j)
                    if (j != i && order(i, j) < 0.0f) is *= 1.0f - sItems[j].covers;
            }
            // Its light where it is seen, which may be of another colour than where it isn't.
            light += sItems[i].light * select(all > 0.0f, shone / max(all, 1.0f), is), shown += sItems[i].covers * is;
        }
    }
    // The same as `lay` and layByLooks do, for a tile whose records had no room: its own lanes look for its pixels, a few of them
    // at a time. All of the tile's lanes at once. Slower by far, as so few lanes wait for so much.
    [mutating] void settle<let TURNS : bool, let BLURS : bool>(inout Laid s, uint k, bool last, uint lane) {
        if (opened == 0u) return;
        const bool ends = many > 0u && (last || beside(k) == 1u), hard = ends && many > 1u && asks(), all = hard && wide();
        if (ends && !hard) layAll(s);
        GroupMemoryBarrierWithGroupSync();
        if (lane < 16u) sHard[lane] = 0u;
        if (lane == 0u) sAnyOpen = 0u;
        GroupMemoryBarrierWithGroupSync();
        if (hard) InterlockedOr(sHard[(all ? 0u : 8u) + (lane >> 5)], 1u << (lane & 31u));
        else if (many > 0u) InterlockedOr(sAnyOpen, 1u);
        GroupMemoryBarrierWithGroupSync();
        if (sAnyOpen == 0u) opened = 0u;
        for (uint few = 0u; few < 2u; ++few) {
            uint count = 0u, rank = 0u;
            [ForceUnroll] for (uint w = 0u; w < 8u; ++w) {
                if (w == lane >> 5) rank = count + countbits(sHard[8u * few + w] & ((1u << (lane & 31u)) - 1u));
                count += countbits(sHard[8u * few + w]);
            }
            const uint looks = few != 0u ? kFewLooks : kLooks, at = min(256u / looks, kSlots);
            for (uint begin = 0u; begin < count; begin += at) {
                const bool mine = hard && all == (few == 0u) && rank >= begin && rank < begin + at;
                const uint slot = lane / looks;
                GroupMemoryBarrierWithGroupSync();
                if (mine) {
                    for (uint i = 0u; i < many; ++i) tellLevel<TileShare>(rank - begin, i);
                    for (uint i = 0u; i < many; ++i) tellRest<TileShare, TURNS, BLURS>(rank - begin, i);
                    sSum[rank - begin] = float4(float2(pixel), float(many), 0.0f);
                }
                GroupMemoryBarrierWithGroupSync();
                const bool looked = slot < at && begin + slot < count;
                AtLook<TileShare> of;
                if (looked) of = lookOf<TileShare>(words, slot, uint(sSum[slot].z), sSum[slot].xy, lane % looks, few == 0u), of.read();
                GroupMemoryBarrierWithGroupSync();
                if (looked) of.fit(float(looks)), of.meet();
                GroupMemoryBarrierWithGroupSync();
                if (!mine) continue;
                float3 light, shown;
                collect<TileShare>(rank - begin, light, shown);
                s.light += s.mean * s.left * light, s.left *= saturate(1.0f - shown), many = 0u;
            }
        }
    }
};

// A pixel that has asked, by as many lanes as it has looks: each of its records, from the front, with what lies between them.
void layByLooks<let ALL : bool>(uint3 group, uint lane) {
    const uint at = group.y * kMeetColumns + group.x;
    if (at >= asked()[ALL ? ASKED_WIDE + 3u : ASKED_FEW + 3u]) return;
    uint next = askedLooks(ALL)[at] + 1u;
    float3 light = float3(0.0f), left = float3(1.0f);  // the first lane's alone
    while (next != 0u) {
        uint* R = askedRecords() + (next - 1u);
        const uint2 pixel = uint2(R[RECORD_PIXEL] & 0xFFFFu, R[RECORD_PIXEL] >> 16u);
        const uint tile = (pixel.y / kTile) * across() + pixel.x / kTile;
        Planes planes = Planes(planeWords(tile), g.seen + tile * wordsEach(), pixel);
        const bool wide = ALL && (R[RECORD_MANY] & 256u) != 0u, looks = lane < (wide ? kLooks : kFewLooks);
        planes.load(R);
        GroupMemoryBarrierWithGroupSync();
        if (lane < planes.many) planes.tellLevel<OwnShare>(0u, lane);
        GroupMemoryBarrierWithGroupSync();
        if (lane < planes.many) planes.tellRest<OwnShare, true, true>(0u, lane);
        GroupMemoryBarrierWithGroupSync();
        AtLook<OwnShare> of;
        if (looks) of = lookOf<OwnShare>(planes.words, 0u, planes.many, float2(pixel), lane, wide), of.read();
        GroupMemoryBarrierWithGroupSync();
        if (looks) of.fit(float(wide ? kLooks : kFewLooks)), of.meet();
        GroupMemoryBarrierWithGroupSync();
        next = R[RECORD_BEHIND];
        if (lane == 0u) {
            planes.load(R);  // again, for the looks not to keep it meanwhile
            float3 before, through, rest, seen, shown;
            for (uint i = 0u; i < 3u; ++i) before[i] = asfloat(R[RECORD_LIGHT + i]), through[i] = asfloat(R[RECORD_LEFT + i]), rest[i] = asfloat(R[RECORD_REST + i]);
            planes.collect<OwnShare>(0u, seen, shown);
            light += left * before, left *= through;
            light += left * seen, left *= saturate(1.0f - shown);
            if (next == 0u) g.picture[pixel] = roundHalf4(float4(light + left * rest, 1.0f));
        }
    }
}
