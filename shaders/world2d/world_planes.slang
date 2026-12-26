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
    uint name;       // of the plane, PLANE_NAME; or of that on which the layer stands
    uint word;       // foundPlane's; `waits`: the last of its figures in the tile, from the back
    uint waits;
    float3 light, covers;
    float near;      // 1 / z here,
    float2 slope;    // what it gains by a pixel,
    float2 past;     // by the radius of the lens,
    float gains;     // and while the shutter is open
};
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
    Item items[kItems];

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
    // Opens what may lie in front of layer k. All of the tile's lanes at once.
    [mutating] void ready<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s, int k, uint2 corner, uint lane) {
        for (uint p = 0u; p < g.planes; ++p) {
            const uint word = words[p];
            if ((word & SEEN_SHOWS) == 0u || int(highOf(word)) <= k || highOf(word) > before) continue;
            uint4* P = planeOf(p);
            float4 cells[2];
            meanOfPlane<SMEARS>(p, pixel, corner, lane, cells);
            if (all(cells[0] == 0.0f) && all(cells[1] == 0.0f)) continue;
            if (many == kItems) resolve<TURNS, BLURS, SMEARS>(s);  // more than are told apart: those so far are laid first
            const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
            const float4 disc = asfloat(P[PLANE_DISC / 4]);
            const float2 q = float2(pixel);
            Item o;
            o.which = p, o.mask = 0u, o.name = nameOf(P), o.word = word, o.waits = waits(p), o.light = cells[0].xyz;
            o.covers = (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u ? cells[1].xyz : float3(cells[0].w);
            o.near = linear(far, q), o.slope = far.xy, o.past = far.xy * clamp(linear(disc.xyz, q), -disc.w, disc.w), o.gains = linear(gainsOf(P), q);
            items[many++] = o;
        }
        before = uint(max(k, 0));
    }
    // How far off one thing is before another, over how far they may come to one another in the pixel's looks: from 1 on it is in
    // front in all, and from -1 down behind.
    static float ahead(Item a, Item b) {
        const float2 slope = a.slope - b.slope, past = a.past - b.past;
        const float d = a.near - b.near, gains = a.gains - b.gains;
        // The farthest of the pixel's corners, the lens's rim and the shutter's ends.
        const float reach = length(past) + 0.5f * (abs(slope.x) + abs(slope.y) + abs(gains));
        return reach > 1e-6f * abs(d) ? clamp(d / reach, -1.0f, 1.0f) : d > 0.0f ? 1.0f : -1.0f;
    }
    // The same of a plane before layer k.
    float aheadOf(Item o, uint k) {
        if (int(lowOf(o.word)) > int(k)) return 1.0f;
        if (highOf(o.word) <= k) return -1.0f;
        Item layer = {};
        layer.near = runningNear(k), layer.gains = runningNears(k);
        return ahead(o, layer);
    }
    // Whether all that is open lies before layer k, and nothing of it waits for a figure: 1; all behind it: 2; else 0.
    uint beside(uint k) {
        bool front = true, behind = true;
        for (uint i = 0u; i < many; ++i) {
            const Item o = items[i];
            if (o.mask != 0u) {
                behind = false;
                continue;
            }
            const float is = aheadOf(o, k);
            front = front && is >= 1.0f && (o.waits == kNone || o.waits > k);
            behind = behind && is <= -1.0f;
        }
        return front ? 1u : behind ? 2u : 0u;
    }
    [mutating] void add(uint k, uint mask, float3 light, float3 covers) {
        Item o = {};
        o.which = k, o.mask = mask, o.name = standsOn(k), o.light = light, o.covers = covers;
        o.near = runningNear(k), o.gains = runningNears(k);
        items[many++] = o;
    }
    // Whether a lies before b in a look, where they are so near.
    static bool nearer(Item a, Item b, float na, float nb) {
        if (a.mask != 0u && b.mask != 0u) return a.which > b.which;
        if (a.mask == 0u && b.mask == 0u) {
            if (a.name == b.name) return a.which > b.which;
            return na != nb ? na > nb : a.name > b.name;
        }
        if (a.mask == 0u) return lowOf(a.word) > b.which || (highOf(a.word) > b.which && na > nb);
        return !(lowOf(b.word) > a.which || (highOf(b.word) > a.which && nb > na));
    }
    // Lays all that is open.
    [mutating] void resolve<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s) {
        // What of each is seen, as one look over the means would have it; which is right unless two are open to one another.
        bool looks = false;
        uint crosses[kItems];  // of a layer: a plane that goes through it here, and what it covers on its own side and on the other
        float2 sides[kItems];
        for (uint i = 0u; i < many; ++i) {
            crosses[i] = kNone, sides[i] = float2(1.0f);
            const Item a = items[i];
            const bool part = any(a.covers > 1e-3f && a.covers < 1.0f - 1e-3f);
            for (uint j = 0u; j < many; ++j) {
                const Item b = items[j];
                if (i == j || (a.mask != 0u && b.mask != 0u) || (all(a.covers <= 0.0f) && all(b.covers <= 0.0f))) continue;
                if (a.mask == 0u && b.mask == 0u && a.name == b.name && !part) continue;
                const float is = a.mask != 0u ? -aheadOf(b, a.which) : b.mask != 0u ? aheadOf(a, b.which) : a.name == b.name ? 1.0f : ahead(a, b);
                const bool own = a.name == b.name && (a.mask != 0u || b.mask != 0u);
                const bool open = abs(is) < 1.0f && !own;
                looks = looks || open || (part && any(b.covers > 1e-3f && b.covers < 1.0f - 1e-3f));
                if (open && a.mask != 0u && crosses[i] == kNone && part) crosses[i] = j;
            }
        }
        float3 seen[kItems];
        float2 back[kItems], on[kItems];
        uint2* first[kItems];
        uint2 size[kItems];
        float cell[kItems], sum[kItems];
        for (uint i = 0u; i < many; ++i) seen[i] = float3(1.0f), sum[i] = 0.0f;
        const float2 q = float2(pixel);
        if (looks)
            for (uint i = 0u; i < many; ++i) {
                const Item a = items[i];
                back[i] = on[i] = float2(0.0f), first[i] = nullptr, size[i] = uint2(0u), cell[i] = 1.0f;
                if (a.mask != 0u) {
                    if (crosses[i] == kNone) continue;
                    // A wall that ends at the floor has all of its cover on its own side of the line where they meet.
                    const Item b = items[crosses[i]];
                    const float gains = b.gains - a.gains, d = b.near - a.near, steep = dot(b.slope, b.slope);
                    const float reach = sqrt(dot(b.past, b.past) + (1.0f / 3.0f) * (steep + gains * gains));
                    const float f = clamp(reach > 0.0f ? discUpTo(d / reach) : 0.5f, 1e-3f, 1.0f - 1e-3f), deep = reach / sqrt(max(steep, 1e-30f)) + 1.0f;
                    if (!(steep > 0.0f) || !(deep < 1024.0f)) continue;
                    LayerCover<TURNS, BLURS> of;
                    of.top = a.which, of.mask = a.mask;
                    const float mean = (1.0f / 3.0f) * (a.covers.x + a.covers.y + a.covers.z), h = 1.0f - f;
                    const float own = coverBeside(of, q - (d / steep) * b.slope, (-deep / sqrt(steep)) * b.slope, float3(mean), h).x;
                    const float covers = max(min(mean, h * own), mean - f);
                    sides[i] = float2(covers / h, (mean - covers) / f);
                    continue;
                }
                uint4* P = planeOf(a.which);
                const uint4 sharp = P[PLANE_SHARP / 4], where = P[PLANE_SHARP_CORNER / 4];
                if (SMEARS && (flagsOfPlane(P) & PLANE_IS_SMEARED) != 0u) back[i] = planeGain(P, 0u, q), on[i] = planeGain(P, 1u, q);
                const float4 disc = asfloat(P[PLANE_DISC / 4]);
                // Cells about as wide as the looks lie apart.
                const float wide = max(0.35f * min(abs(linear(disc.xyz, q)), disc.w), (1.0f / 48.0f) * length(on[i] - back[i]));
                const uint level = min(uint(log2(max(wide, 1.0f))), sharp.y);
                const uint of = (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u ? levelFirst(where.zw, sharp.y + 1u) : 0u;
                first[i] = planeCells((uint*)g.products[sharp.x], where.zw) + of + levelFirst(where.zw, level);
                size[i] = levelSize(where.zw, level), cell[i] = float(1u << level);
            }
        if (looks) {
            float3 past[kItems];
            for (uint i = 0u; i < many; ++i) past[i] = float3(0.0f);
            for (uint l = 0u; l < kLooks; ++l) look<SMEARS>(pixelLook(l), back, on, first, size, cell, crosses, sides, past, sum);
            for (uint i = 0u; i < many; ++i)
                if (sum[i] > 0.0f) seen[i] = past[i] * (1.0f / sum[i]);
        }
        // What no look met, and all where none was asked: by the means alone.
        bool rest = !looks;
        for (uint i = 0u; i < many; ++i) rest = rest || !(sum[i] > 0.0f);
        if (rest) {
            float e[kItems], near[kItems];
            float2 n[kItems];
            float3 past[kItems];
            float none[kItems];
            for (uint i = 0u; i < many; ++i) {
                const Item a = items[i];
                past[i] = float3(0.0f), none[i] = 0.0f, n[i] = float2(0.0f), near[i] = a.near;
                e[i] = (1.0f / 3.0f) * (a.covers.x + a.covers.y + a.covers.z);
            }
            lay(e, near, n, past, none);
            for (uint i = 0u; i < many; ++i)
                if (!(sum[i] > 0.0f)) seen[i] = none[i] > 0.0f ? past[i] * (1.0f / none[i]) : float3(1.0f);
        }
        float3 light = float3(0.0f), shown = float3(0.0f);
        for (uint i = 0u; i < many; ++i) light += items[i].light * seen[i], shown += items[i].covers * seen[i];
        s.light += s.mean * s.left * light;
        s.left *= saturate(1.0f - shown);
        many = 0u;
    }
    void look<let SMEARS : bool>(PixelLook l, float2 back[kItems], float2 on[kItems], uint2* first[kItems], uint2 size[kItems], float cell[kItems],
                                 uint crosses[kItems], float2 sides[kItems], inout float3 past[kItems], inout float sum[kItems]) {
        const float2 q = float2(pixel) + l.pixel - 0.5f;
        float e[kItems], near[kItems];
        float2 n[kItems];
        [loop] for (uint i = 0u; i < many; ++i) {
            const Item a = items[i];
            near[i] = a.near + a.gains * (l.moment - 0.5f), n[i] = float2(0.0f);
            if (a.mask != 0u) {
                e[i] = (1.0f / 3.0f) * (a.covers.x + a.covers.y + a.covers.z);
                continue;
            }
            uint4* P = planeOf(a.which);
            const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
            const float4 disc = asfloat(P[PLANE_DISC / 4]);
            float2 p = SMEARS ? along(q, back[i], on[i], l.moment) : q;
            const float r = linear(disc.xyz, p) / (1.0f + dot(l.lens, disc.xy));
            const float2 off = l.lens * clamp(r, -disc.w, disc.w);
            p -= off, near[i] += linear(far, q - off) - a.near;
            // How much is covered in its cell, and where that grows: evenly over the cell, and no steeper than that it stays between
            // nothing and all, so that the looks in a cell have its cover together.
            const float2 at = (p - float2(int2(P[PLANE_SHARP_CORNER / 4].xy)) + 0.5f) / cell[i], low = floor(at), f = at - low - 0.5f;
            const int2 c = int2(low);
            const bool coloured = (flagsOfPlane(P) & PLANE_IS_COLOURED) != 0u;
            float v[5];  // itself, left, right, above, below
            [ForceUnroll] for (uint k = 0u; k < 5u; ++k) {
                const int2 one = c + int2(k == 1u ? -1 : k == 2u ? 1 : 0, k == 3u ? -1 : k == 4u ? 1 : 0);
                v[k] = 0.0f;
                if (any(one < 0) || any(one >= int2(size[i]))) continue;
                const uint2 word = first[i][uint(one.y) * size[i].x + uint(one.x)];
                const float2 last = unpackHalf2(word.y);
                if (coloured) {
                    const float2 two = unpackHalf2(word.x);
                    v[k] = (1.0f / 3.0f) * (two.x + two.y + last.x);
                } else v[k] = last.y;
            }
            const float2 grows = 0.5f * float2(v[2] - v[1], v[4] - v[3]);
            const float steep = length(grows), room = min(v[0], 1.0f - v[0]);
            e[i] = v[0] + dot(grows, f) * min(1.0f, 2.0f * max(room, 0.0f) / max(abs(grows.x) + abs(grows.y), 1e-6f));
            // An edge covers all or nothing within a cell or two; what is half clear changes slowly.
            if (steep > 1e-4f) n[i] = grows * (saturate(steep / max(room, 1e-3f)) / steep);
        }
        for (uint i = 0u; i < many; ++i)
            if (crosses[i] != kNone) e[i] = near[crosses[i]] > near[i] ? sides[i].y : sides[i].x;
        lay(e, near, n, past, sum);
    }
    // One look: how much of what each covers there is seen.
    void lay(float e[kItems], float near[kItems], float2 n[kItems], inout float3 past[kItems], inout float sum[kItems]) {
        uint order[kItems];  // from the front
        uint count = 0u;
        for (uint i = 0u; i < many; ++i) {
            if (!(e[i] > 0.0f) && any(items[i].covers > 0.0f)) continue;
            uint at = count++;
            while (at > 0u && nearer(items[i], items[order[at - 1u]], near[i], near[order[at - 1u]])) order[at] = order[at - 1u], --at;
            order[at] = i;
        }
        // A figure is not hidden by the ground on which he stands: where he covers, that lies behind him.
        for (uint a = 0u; a < count; ++a) {
            const Item ground = items[order[a]];
            if (ground.mask != 0u || ground.waits == kNone) continue;
            float free = 1.0f;
            for (uint b = a + 1u; b < count; ++b) {
                const uint i = order[b];
                if (items[i].mask != 0u && items[i].name == ground.name && any(items[i].covers > 0.0f)) free *= 1.0f - e[i];
            }
            sum[order[a]] += e[order[a]] * (1.0f - free);  // and is not seen
            e[order[a]] *= free;
        }
        float3 taken = float3(0.0f);
        float3 of[kItems];
        for (uint b = 0u; b < count; ++b) {
            const uint i = order[b];
            const Item a = items[i];
            const bool bare = all(a.covers <= 0.0f);
            const float own = bare ? 1.0f : e[i];
            of[b] = float3(0.0f);
            if (!(own > 0.0f)) continue;
            float3 v = float3(1.0f), each = float3(1.0f), free = 1.0f - taken;
            for (uint c = 0u; c < b; ++c) {
                const uint j = order[c];
                const Item o = items[j];
                if (all(o.covers <= 0.0f)) continue;
                if (a.mask != 0u && o.mask == 0u && a.name == o.name) {
                    free += of[c];
                    continue;
                }
                const float3 hue = o.covers * (3.0f / max(o.covers.x + o.covers.y + o.covers.z, 1e-9f));
                const float both = bare ? e[j] : overlap(e[j], own, n[j], n[i]);
                v *= saturate(1.0f - hue * (both / own)), each *= saturate(1.0f - hue * e[j]);
            }
            // Those before it close among themselves, or leave less free than the product of what each does.
            v = saturate(select(each > 1e-4f, v * saturate(free) / max(each, 1e-4f), v));
            const float3 hue = bare ? float3(0.0f) : a.covers * (3.0f / max(a.covers.x + a.covers.y + a.covers.z, 1e-9f));
            of[b] = hue * own * v;
            taken += of[b];
            past[i] += own * v, sum[i] += own;
        }
    }
};
