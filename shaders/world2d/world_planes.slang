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
    uint word;       // foundPlane's; `waits`: the last of its figures in the tile, from the back
    uint waits;
    uint3 shows;     // halves: its light, and what it covers of each colour
    float near;      // 1 / z here
    property float3 light { get { return float3(unpackHalf2(shows.x), unpackHalf2(shows.y).x); } }
    property float3 covers { get { return float3(unpackHalf2(shows.y).y, unpackHalf2(shows.z)); } }
    [mutating] void set(float3 light, float3 covers) { shows = uint3(packHalf2(light.x, light.y), packHalf2(light.z, covers.x), packHalf2(covers.y, covers.z)); }
    uint name() { return mask != 0u ? standsOn(which) : nameOf(planeOf(which)); }  // of the plane, or of that on which the layer stands
};
// How its nearness changes about the pixel.
struct Nears {
    float at;
    float2 slope;    // by a pixel,
    float2 past;     // by the radius of the lens,
    float gains;     // and while the shutter is open
};
Nears nearsOf(Item a, float2 q) {
    if (a.mask != 0u) return {a.near, float2(0.0f), float2(0.0f), runningNears(a.which)};
    uint4* P = planeOf(a.which);
    const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
    const float4 disc = asfloat(P[PLANE_DISC / 4]);
    return {a.near, far.xy, far.xy * clamp(linear(disc.xyz, q), -disc.w, disc.w), linear(gainsOf(P), q)};
}
static const uint kItems = 16u, kNone = 0xFFFFFFFFu;

// Of the two parts of a look's own small square that two things cover, what they cover both. As if they had nothing to do with one
// another, but where both are edges: those that look the same way lie on one another, and those that look away from one another
// stand side by side.
float overlap(float a, float b, float2 na, float2 nb) {
    const float each = a * b, same = dot(na, nb);
    return same >= 0.0f ? lerp(each, min(a, b), same) : lerp(each, max(a + b - 1.0f, 0.0f), -same);
}

struct Planes {
    uint* words;     // foundPlane's
    uint* found;     // the layers'
    uint2 pixel;
    uint before;     // all that may lie in front of so many layers is open, or was
    uint many;
    // One place for all, and no more of it than this: a card has to hold it for every lane that it runs.
    Item items[kItems];
    uint kinds[kItems];   // of a layer, the plane that goes through it here, and of a plane's picture the level that the looks read
    uint first[kItems];   // and that one's first cell; or halves, what the layer covers on its own side of the plane and on the other
    float4 ways[kItems];  // of a plane that moves
    float3 past[kItems];  // what the looks saw of each,
    float sum[kItems];    // and what it covers in them;
    float3 shone[kItems], shine[kItems];  // and the same of its light
    float e[kItems];      // in one look: how much it covers,
    float near[kItems];
    uint edge[kItems];    // halves, where that grows,
    uint2 lit[kItems];    // halves, its light,
    float seen[kItems];   // and how much of it is seen
    float odds[kItems];   // by which its covers in the looks are to grow, so that together they are the pixel's
    uint order[kItems];   // from the front

    __init(uint* words_, uint* found_, uint2 pixel_) {
        words = words_, found = found_, pixel = pixel_, before = 0xFFFFFFFFu, many = 0u;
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
            items[many++] = o;
            return;
        }
        uint least = kItems;
        float most = dot(o.covers, float3(1.0f));
        for (uint i = 0u; i < kItems; ++i) {
            const float v = dot(items[i].covers, float3(1.0f));
            if (v < most) most = v, least = i;
        }
        if (least < kItems) {
            const Item small = items[least];
            items[least] = o, o = small;
        }
        uint host = 0u;
        float apart = 1e30f;
        for (uint i = 0u; i < kItems; ++i)
            if (abs(items[i].near - o.near) < apart) apart = abs(items[i].near - o.near), host = i;
        items[host].set(items[host].light + o.light, min(items[host].covers + o.covers, 1.0f));
    }
    // Opens what may lie in front of layer k. All of the tile's lanes at once.
    [mutating] void ready<let SMEARS : bool>(int k, uint2 corner, uint lane) {
        for (uint p = 0u; p < g.planes; ++p) {
            const uint word = words[p];
            if ((word & SEEN_SHOWS) == 0u || int(highOf(word)) <= k || highOf(word) > before) continue;
            uint4* P = planeOf(p);
            float4 cells[2];
            meanOfPlane<SMEARS>(p, pixel, corner, lane, cells);
            if (all(cells[0] == 0.0f) && all(cells[1] == 0.0f)) continue;
            Item o;
            o.which = p, o.mask = 0u, o.word = word, o.waits = waits(p), o.near = linear(asfloat(P[PLANE_FAR / 4]).xyz, float2(pixel));
            o.set(cells[0].xyz, (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u ? cells[1].xyz : float3(cells[0].w));
            put(o);
        }
        before = uint(max(k, 0));
    }
    // How far off one thing is before another, over how far they may come to one another in the pixel's looks: from 1 on it is in
    // front in all, and from -1 down behind.
    static float ahead(Nears a, Nears b) {
        const float2 slope = a.slope - b.slope, past = a.past - b.past;
        const float d = a.at - b.at, gains = a.gains - b.gains;
        // The farthest of the pixel's corners, the lens's rim and the shutter's ends.
        const float reach = length(past) + 0.5f * (abs(slope.x) + abs(slope.y) + abs(gains));
        return reach > 1e-6f * abs(d) ? clamp(d / reach, -1.0f, 1.0f) : d > 0.0f ? 1.0f : -1.0f;
    }
    // The same of a plane before layer k.
    float aheadOf(uint i, uint k) {
        if (int(lowOf(items[i].word)) > int(k)) return 1.0f;
        if (highOf(items[i].word) <= k) return -1.0f;
        const Nears layer = {runningNear(k), float2(0.0f), float2(0.0f), runningNears(k)};
        return ahead(nearsOf(items[i], float2(pixel)), layer);
    }
    // Whether all that is open lies before layer k, and nothing of it waits for a figure: 1; all behind it: 2; else 0.
    uint beside(uint k) {
        bool front = true, behind = true;
        for (uint i = 0u; i < many; ++i) {
            if (items[i].mask != 0u) {
                behind = false;
                continue;
            }
            const float is = aheadOf(i, k);
            front = front && is >= 1.0f && (items[i].waits == kNone || items[i].waits > k);
            behind = behind && is <= -1.0f;
        }
        return front ? 1u : behind ? 2u : 0u;
    }
    [mutating] void add(uint k, uint mask, float3 light, float3 covers) {
        Item o;
        o.which = k, o.mask = mask, o.word = 0u, o.waits = kNone, o.near = runningNear(k);
        o.set(light, covers);
        put(o);
    }
    // Whether i lies before j in a look.
    bool nearer(uint i, uint j) {
        const bool la = items[i].mask != 0u, lb = items[j].mask != 0u;
        const uint a = items[i].which, b = items[j].which;
        if (la && lb) return a > b;
        if (la != lb) {
            const uint plane = la ? j : i, k = la ? a : b;
            const bool before = lowOf(items[plane].word) > k || (highOf(items[plane].word) > k && near[plane] > near[la ? i : j]);
            return before != la;
        }
        const uint na = items[i].name(), nb = items[j].name();
        if (na == nb) return a > b;
        return near[i] != near[j] ? near[i] > near[j] : na > nb;
    }
    float covered(uint i) { return (1.0f / 3.0f) * dot(items[i].covers, float3(1.0f)); }
    // What is to be known of each before the looks: whether they are asked at all. As one look over the means would have it, it is
    // right unless two are open to one another, or edges of two may close.
    [mutating] bool opens() {
        bool looks = false;
        for (uint i = 0u; i < many; ++i) {
            kinds[i] = kNone, first[i] = 0u, past[i] = float3(0.0f), sum[i] = 0.0f, shone[i] = shine[i] = float3(0.0f), ways[i] = float4(0.0f);
            const bool layer = items[i].mask != 0u, part = any(items[i].covers > 1e-3f && items[i].covers < 1.0f - 1e-3f);
            for (uint j = 0u; j < many; ++j) {
                const bool other = items[j].mask != 0u;
                if (i == j || (layer && other) || (all(items[i].covers <= 0.0f) && all(items[j].covers <= 0.0f))) continue;
                const bool own = items[i].name() == items[j].name();
                if (own && !layer && !other && !part) continue;
                const bool open = !own && abs(layer ? aheadOf(j, items[i].which) : other ? aheadOf(i, items[j].which)
                                                                                        : ahead(nearsOf(items[i], float2(pixel)), nearsOf(items[j], float2(pixel)))) < 1.0f;
                looks = looks || open || (part && any(items[j].covers > 1e-3f && items[j].covers < 1.0f - 1e-3f));
                if (open && layer && part && kinds[i] == kNone) kinds[i] = j;
            }
        }
        return looks;
    }
    // Where the looks read each plane, and what a layer that one goes through covers on either side of it.
    [mutating] void prepare<let TURNS : bool, let BLURS : bool, let SMEARS : bool>() {
        const float2 q = float2(pixel);
        for (uint i = 0u; i < many; ++i) {
            const Item a = items[i];
            if (a.mask != 0u) {
                if (kinds[i] == kNone) continue;
                // A wall that ends at the floor has all of its cover on its own side of the line where they meet.
                const float mean = covered(i);
                first[i] = packHalf2(mean, mean);
                const Nears b = nearsOf(items[kinds[i]], q);
                const float gains = b.gains - runningNears(a.which), d = b.at - a.near, steep = dot(b.slope, b.slope);
                const float reach = sqrt(dot(b.past, b.past) + (1.0f / 3.0f) * (steep + gains * gains));
                const float f = clamp(reach > 0.0f ? discUpTo(d / reach) : 0.5f, 1e-3f, 1.0f - 1e-3f), deep = reach / sqrt(max(steep, 1e-30f)) + 1.0f;
                if (!(steep > 0.0f) || !(deep < 1024.0f)) continue;
                LayerCover<TURNS, BLURS> of;
                of.top = a.which, of.mask = a.mask;
                const float h = 1.0f - f, own = coverBeside(of, q - (d / steep) * b.slope, (-deep / sqrt(steep)) * b.slope, float3(mean), h).x;
                const float covers = max(min(mean, h * own), mean - f);
                first[i] = packHalf2(covers / h, (mean - covers) / f);
                continue;
            }
            uint4* P = planeOf(a.which);
            const uint4 sharp = P[PLANE_SHARP / 4], where = P[PLANE_SHARP_CORNER / 4];
            if (SMEARS && (flagsOfPlane(P) & PLANE_IS_SMEARED) != 0u) ways[i] = float4(planeGain(P, 0u, q), planeGain(P, 1u, q));
            const float4 disc = asfloat(P[PLANE_DISC / 4]);
            // Cells about as wide as the looks lie apart.
            const float wide = max(0.35f * min(abs(linear(disc.xyz, q)), disc.w), (1.0f / 48.0f) * length(ways[i].zw - ways[i].xy));
            kinds[i] = min(uint(log2(max(wide, 1.0f))), sharp.y);
        }
        // Edges that share a line close where both are read by cells as large.
        for (uint i = 0u; i < many; ++i) {
            if (items[i].mask != 0u) continue;
            bool finer = false;
            for (uint j = 0u; j < many; ++j) finer = finer || (items[j].mask == 0u && kinds[j] + 1u == kinds[i]);
            first[i] = kinds[i] - (finer ? 1u : 0u);
        }
        for (uint i = 0u; i < many; ++i) {
            if (items[i].mask != 0u) continue;
            kinds[i] = first[i];
            uint4* P = planeOf(items[i].which);
            first[i] = levelFirst(P[PLANE_SHARP_CORNER / 4].zw, kinds[i]);
        }
    }
    // Where a look meets a plane: the place in its picture; and how near it is there.
    float2 meets<let SMEARS : bool>(uint i, PixelLook l, out float nearness) {
        uint4* P = planeOf(items[i].which);
        const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
        const float4 disc = asfloat(P[PLANE_DISC / 4]);
        const float2 q = float2(pixel) + l.pixel - 0.5f, p = SMEARS ? along(q, ways[i].xy, ways[i].zw, l.moment) : q;
        const float r = linear(disc.xyz, p) / (1.0f + dot(l.lens, disc.xy));
        const float2 off = l.lens * clamp(r, -disc.w, disc.w);
        nearness = linear(far, q - off) + linear(gainsOf(P), float2(pixel)) * (l.moment - 0.5f);
        return p - off;
    }
    // Between four cells there: how much it covers, where that grows, and its light.
    float between<let LIT : bool>(uint i, float2 p, out float2 grows, out float3 light) {
        uint4* P = planeOf(items[i].which);
        const uint4 sharp = P[PLANE_SHARP / 4], where = P[PLANE_SHARP_CORNER / 4];
        const uint2 size = levelSize(where.zw, kinds[i]);
        const float2 at = (p - float2(int2(where.xy)) + 0.5f) / float(1u << kinds[i]) - 0.5f, low = floor(at), f = at - low;
        const bool coloured = (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u;
        uint2* cells = planeCells((uint*)g.products[sharp.x], where.zw) + first[i];
        const uint covers = coloured ? levelFirst(where.zw, sharp.y + 1u) : 0u;  // from a cell's light to what it covers of each colour
        float4 v = float4(0.0f);
        light = float3(0.0f);
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            const uint2 to = uint2(k & 1u, k >> 1);
            const int2 one = int2(low) + int2(to);
            if (any(one < 0) || any(one >= int2(size))) continue;
            const uint cell = uint(one.y) * size.x + uint(one.x);
            const uint2 word = cells[covers + cell];
            const float2 last = unpackHalf2(word.y);
            if (coloured) {
                const float2 two = unpackHalf2(word.x);
                v[k] = (1.0f / 3.0f) * (two.x + two.y + last.x);
            } else v[k] = last.y;
            if (LIT) light += (to.x != 0u ? f.x : 1.0f - f.x) * (to.y != 0u ? f.y : 1.0f - f.y) * halves4(coloured ? cells[cell] : word).xyz;
        }
        const float2 down = lerp(v.xz, v.yw, f.x), across = v.yw - v.xz;
        grows = float2(lerp(across.x, across.y, f.y), down.y - down.x);
        return lerp(down.x, down.y, f.y);
    }
    // Sixty-four looks are a few hundredths off of what all rays would find covered, which would stand as bars in a wide soft edge
    // over another. So the odds of each cover grow by one factor, for all looks of a plane to have its smooth cover together. Edges
    // that lie over one another then hide just as much as they should, and those that close stay closed.
    [mutating] void fit<let SMEARS : bool>() {
        for (uint i = 0u; i < many; ++i) {
            const float whole = covered(i);
            odds[i] = 1.0f;
            if (items[i].mask != 0u || !(whole > 1e-3f) || whole >= 0.9995f) continue;
            float all = 0.0f, gives = 0.0f;
            for (uint l = 0u; l < kLooks; ++l) {
                float nearness;
                float2 grows;
                float3 light;
                const float v = between<false>(i, meets<SMEARS>(i, pixelLook(l), nearness), grows, light);
                all += v, gives += v * (1.0f - v);
            }
            odds[i] = exp(clamp((float(kLooks) * whole - all) / max(gives, 1e-3f), -2.0f, 2.0f));
        }
    }
    [mutating] void at<let SMEARS : bool>(uint i, PixelLook l) {
        float2 grows;
        float3 light;
        const float v = between<true>(i, meets<SMEARS>(i, l, near[i]), grows, light);
        e[i] = covered(i) >= 0.9995f ? 1.0f : v * odds[i] / (1.0f + v * (odds[i] - 1.0f));
        // An edge covers all or nothing within a cell or two; what is half clear changes slowly.
        const float steep = length(grows), room = max(min(v, 1.0f - v), 1e-3f);
        const float2 n = steep > 1e-4f && e[i] < 1.0f ? grows * (saturate(steep / room) / steep) : float2(0.0f);
        edge[i] = packHalf2(n.x, n.y);
        shines(i, light * (v > 0.0f ? e[i] / v : 1.0f));
    }
    [mutating] void shines(uint i, float3 light) { lit[i] = uint2(packHalf2(light.x, light.y), packHalf2(light.z, 0.0f)); }
    // One look: how much of what each covers there is seen. `only`: of those, a bit each, that no look has met.
    [mutating] void meet(uint only) {
        uint count = 0u;
        for (uint i = 0u; i < many; ++i) {
            if (!(e[i] > 0.0f) && any(items[i].covers > 0.0f)) continue;
            uint at = count++;
            while (at > 0u && nearer(i, order[at - 1u])) order[at] = order[at - 1u], --at;
            order[at] = i;
        }
        // A figure is not hidden by the ground on which he stands: where he covers, that lies behind him.
        for (uint a = 0u; a < count; ++a) {
            const uint i = order[a];
            if (items[i].mask != 0u || items[i].waits == kNone) continue;
            float free = 1.0f;
            for (uint b = a + 1u; b < count; ++b) {
                const uint j = order[b];
                if (items[j].mask != 0u && items[j].name() == items[i].name() && any(items[j].covers > 0.0f)) free *= 1.0f - e[j];
            }
            const float3 light = halves4(lit[i]).xyz;
            if ((only & (1u << i)) != 0u) sum[i] += e[i] * (1.0f - free), shine[i] += (1.0f - free) * light;  // and is not seen
            e[i] *= free, shines(i, free * light);
        }
        float3 taken = float3(0.0f);
        for (uint b = 0u; b < count; ++b) {
            const uint i = order[b];
            const float3 covers = items[i].covers;
            const bool bare = all(covers <= 0.0f), layer = items[i].mask != 0u;
            const float own = bare ? 1.0f : e[i];
            seen[i] = 0.0f;
            if (!(own > 0.0f)) continue;
            const uint name = items[i].name();
            float3 v = float3(1.0f), each = float3(1.0f), free = 1.0f - taken;
            for (uint c = 0u; c < b; ++c) {
                const uint j = order[c];
                const float3 others = items[j].covers;
                if (all(others <= 0.0f)) continue;
                const float3 hue = others * (3.0f / max(others.x + others.y + others.z, 1e-9f));
                if (layer && items[j].mask == 0u && name == items[j].name()) {
                    free += hue * seen[j];
                    continue;
                }
                const float both = bare ? e[j] : overlap(e[j], own, unpackHalf2(edge[j]), unpackHalf2(edge[i]));
                v *= saturate(1.0f - hue * (both / own)), each *= saturate(1.0f - hue * e[j]);
            }
            // Those before it close among themselves, or leave less free than the product of what each does.
            v = saturate(select(each > 1e-4f, v * saturate(free) / max(each, 1e-4f), v));
            seen[i] = own * (1.0f / 3.0f) * (v.x + v.y + v.z);
            if (!bare) taken += covers * (3.0f / max(covers.x + covers.y + covers.z, 1e-9f)) * own * v;
            if ((only & (1u << i)) != 0u) {
                const float3 light = halves4(lit[i]).xyz;
                past[i] += own * v, sum[i] += own, shone[i] += light * v, shine[i] += light;
            }
        }
    }
    // Lays all that is open.
    [mutating] void resolve<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s) {
        const bool looks = opens();
        if (looks) {
            prepare<TURNS, BLURS, SMEARS>();
            fit<SMEARS>();
        }
        // At last what no look met, and all where none was asked: by the means alone.
        for (uint l = looks ? 0u : kLooks; l <= kLooks; ++l) {
            uint only = 0xFFFFFFFFu;
            if (l == kLooks) {
                only = 0u;
                for (uint i = 0u; i < many; ++i) only |= sum[i] > 0.0f ? 0u : 1u << i;
                if (only == 0u) break;
                for (uint i = 0u; i < many; ++i) e[i] = covered(i), near[i] = items[i].near, edge[i] = 0u, shines(i, items[i].light);
            } else {
                const PixelLook look = pixelLook(l);
                for (uint i = 0u; i < many; ++i)
                    if (items[i].mask == 0u) at<SMEARS>(i, look);
                    else near[i] = items[i].near + runningNears(items[i].which) * (look.moment - 0.5f), edge[i] = 0u;
                for (uint i = 0u; i < many; ++i) {
                    if (items[i].mask == 0u) continue;
                    if (kinds[i] == kNone) e[i] = covered(i);
                    else {
                        const float2 side = unpackHalf2(first[i]);
                        e[i] = near[kinds[i]] > near[i] ? side.y : side.x;
                    }
                    shines(i, items[i].light * (covered(i) > 0.0f ? e[i] / covered(i) : 1.0f));
                }
            }
            meet(only);
        }
        float3 light = float3(0.0f), shown = float3(0.0f);
        for (uint i = 0u; i < many; ++i) {
            const float3 is = sum[i] > 0.0f ? past[i] * (1.0f / sum[i]) : float3(1.0f);
            // Its light where it is seen, which may be of another colour than where it isn't.
            light += items[i].light * select(shine[i] > 1e-9f, shone[i] / max(shine[i], 1e-9f), is), shown += items[i].covers * is;
        }
        s.light += s.mean * s.left * light;
        s.left *= saturate(1.0f - shown);
        many = 0u;
    }
};
