// How engine.world2d lays the pictures of planes among the layers that face the camera (world_layout.h, PLANE_WORDS;
// cpp/scene's planes.h, order_along and lay_down). A plane lies directly behind the first of those, from the back, that is
// nearer than it, which is another place at every pixel; and within a pixel, and behind it across the lens, a share of it lies
// in front of a layer and the rest behind. So it is laid share by share as the layers are gone through from the front: of
// one with alpha g whose share S is laid, all that comes after goes through 1 - S g.
//
// What stands on a plane covers it wherever it shows. At a pixel where the plane comes before its figure, it is there as far as
// the figure isn't, and what is behind both is covered by both. With a the shares of its figures still to come, and m the
// product of 1 - a: the plane's light counts m times, all behind it but those figures' own light goes through 1 - S m g of it,
// and m grows to 1 as they pass.
//
// What a plane covers says neither how much light it has, for light is also added where nothing covers, nor what still passes
// it, for a figure's own light passes its ground. So a plane has three accounts, and is done with when all are closed: of its
// light, what has been given; of its cover, what has been shown; and whether a figure is owed its way.
//
// While the shutter is open a plane moves by a map with nine numbers, along a parabola between its three places as every layer
// does. Its light and its share are means over the shutter, each by itself.
#pragma once
#include "plane_levels.slang"
#include "world_read.slang"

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
struct PlaneCover : ICover {
    uint p;
    float3 at(float2 q) { return coverAt(p, q); }
};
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
// Of one of two planes that cross under a pixel, what it covers where it is in front, the part f of the looks; and which part of
// its light is from there. Where it covers nothing, and adds light all the same, that is as even as the looks are.
struct OwnSide { float3 covers, light; };
OwnSide ownSide(float3 mean, float3 deep, float f) {
    OwnSide s;
    s.covers = max(min(mean, f * deep), mean - (1.0f - f));
    s.light = select(mean > 1e-6f, s.covers / max(mean, 1e-6f), float3(f));
    return s;
}
// Two planes of mean cover `a` and `b` that cross under a pixel, whose looks find the first in front in the part f of them.
// Walls end where they meet: what of each covers is then on the side where it is in front, and laid over the other as if
// they had nothing to do with one another they would let the background through all along the corner. So the cover of each
// belongs to its own side first, up to `deep`, what it covers further into that; and what is left over to the other side,
// where it lies behind.
struct Meeting {
    float3 first, second;  // how much of its light comes past the other,
    float3 more;           // and what they let through together, beyond the product of what each does;
    float3 after;          // and of how much of what lies behind the second, beyond what that lets through as a whole, its light
                           // comes past the first
    float firstBehind, secondBehind;  // how much of each lies behind the other
    uint a, b;
};
static const uint kMet = 3u;  // pairs under one pixel that are told apart: a corner of a room has three
Meeting meet(float3 a, float3 b, OwnSide inA, OwnSide inB, float f) {
    const float h = 1.0f - f;
    const float3 a1 = inA.covers, b1 = inB.covers, a2 = a - a1, b2 = b - b1;
    const float3 pastA = saturate(1.0f - a1 / f), pastB = saturate(1.0f - b1 / h);
    Meeting m;
    m.after = pastB / max(1.0f - b, 1e-4f);
    m.first = lerp(pastB, float3(1.0f), inA.light), m.second = lerp(pastA, float3(1.0f), inB.light);
    m.firstBehind = dot(a2, float3(1.0f)) / max(dot(a, float3(1.0f)), 1e-6f), m.secondBehind = dot(b2, float3(1.0f)) / max(dot(b, float3(1.0f)), 1e-6f);
    m.more = f * pastA * saturate(1.0f - b2 / f) + h * pastB * saturate(1.0f - a2 / h) - (1.0f - a) * (1.0f - b);
    return m;
}

static const uint kOpen = 6u;  // told apart at a pixel; beyond them two are laid on one another (Planes::squeeze)
struct OpenPlane {
    uint which;
    uint name;      // PLANE_NAME
    uint word;
    float3 light;
    float3 covers;  // g
    float laid;     // S
    float3 given;   // of its light, the part that has been laid: S but where a layer meets the plane,
    float3 shown;   // and of g, S g but there
    bool owed;      // a figure is still to come that stands on it, and adds light or may
    float after;    // of the light that is still to come, what comes past the layers that met it, over what they let through
    float3 lets;    // and the same of all that is behind them and the plane
    float rest;     // m
    float near;     // 1 / z here,
    float2 slope;   // what it gains by a pixel,
    float2 past;    // by the radius of the lens,
    float gains;    // and while the shutter is open
};
// The planes of a tile, laid from the front as the layers are.
struct Planes {
    uint* words;     // foundPlane's
    uint* found;     // the layers'
    uint2 pixel;
    uint before;     // all that may lie in front of so many layers is open, or was
    uint many;
    OpenPlane open[kOpen + 1u];

    __init(uint* words_, uint* found_, uint2 pixel_) {
        words = words_, found = found_, pixel = pixel_, before = 0xFFFFFFFFu, many = 0u;
    }
    bool shows(uint k) { return ((found[k / 8u] >> (4u * (k % 8u))) & SEEN_SHOWS) != 0u; }
    // Whether a figure of the plane's may be behind some of it in the tile.
    bool waits(uint p) {
        if ((flagsOfPlane(planeOf(p)) & PLANE_IS_GROUND) == 0u) return false;
        for (uint k = 0u; k < highOf(words[p]); ++k)
            if (standsOn(k) == nameOf(planeOf(p)) && shows(k)) return true;
        return false;
    }
    // Under all of the tile everything that is behind this many layers is hidden by a plane.
    uint hides() {
        uint most = 0u;
        for (uint p = 0u; p < g.planes; ++p)
            if ((words[p] & SEEN_HIDES) != 0u && lowOf(words[p]) > most && !waits(p)) most = lowOf(words[p]);
        return most;
    }
    // m: of its figures among the first `count` layers; and whether one is owed its way.
    float restOf<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(uint p, uint count, out bool owed) {
        float m = 1.0f;
        owed = false;
        if ((flagsOfPlane(planeOf(p)) & PLANE_IS_GROUND) == 0u) return m;
        const float2 q = float2(pixel);
        for (uint k = 0u; k < min(count, highOf(words[p])); ++k) {
            if (standsOn(k) != nameOf(planeOf(p)) || !shows(k)) continue;
            uint4* L = layerOf(k);
            const uint4 head = L[WORLD_FLAGS / 4];
            owed = owed || (head.x & (WORLD_IS_PLUS | WORLD_IS_ADDING | WORLD_IS_LEANING)) != 0u;
            if ((head.x & WORLD_IS_PLUS) != 0u) continue;
            float a = 0.0f;
            if ((head.x & WORLD_IS_LEANING) != 0u) a = coverOfPlane<SMEARS>(head.y, q);
            else if (SMEARS && (head.x & WORLD_IS_SMEARED) != 0u) {
                const float2 back = gain(L, 0u, q), on = gain(L, 1u, q);
                for (uint i = 0u; i < 16u; ++i) a += (1.0f / 16.0f) * throughLens<TURNS, BLURS, true>(L, head.x, along(q, back, on, (float(i) + 0.5f) / 16.0f)).w;
            } else a = throughLens<TURNS, BLURS, false>(L, head.x, q).w;
            m *= 1.0f - asfloat(head.z) * a;
        }
        return m;
    }
    // All of the tile's lanes at once.
    [mutating] void begin<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s, uint p, uint count, uint2 corner, uint lane) {
        uint4* P = planeOf(p);
        const uint flags = flagsOfPlane(P);
        const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
        const float4 disc = asfloat(P[PLANE_DISC / 4]);
        const float2 q = float2(pixel);
        float4 cells[2];
        meanOfPlane<SMEARS>(p, pixel, corner, lane, cells);
        if (all(cells[0] == 0.0f) && all(cells[1] == 0.0f)) return;
        OpenPlane o;
        o.which = p, o.name = nameOf(P), o.word = words[p], o.light = cells[0].xyz;
        o.covers = (flags & PLANE_IS_COLOURED) != 0u ? cells[1].xyz : float3(cells[0].w);
        o.laid = 0.0f, o.given = o.shown = float3(0.0f), o.after = 1.0f, o.lets = float3(1.0f), o.rest = restOf<TURNS, BLURS, SMEARS>(p, count, o.owed);
        o.near = linear(far, q), o.slope = far.xy, o.past = far.xy * clamp(linear(disc.xyz, q), -disc.w, disc.w), o.gains = linear(gainsOf(P), q);
        open[many++] = o;
        if (many > kOpen) squeeze(s);
    }
    // Makes one of two open planes, of which nothing has been laid yet: the farther laid behind the nearer. That is what the
    // picture has where the nearer hides it, or where nothing lies between them; such are taken first, of those the farthest.
    // If there are none, what is laid farthest is laid whole. No light is lost.
    [mutating] void squeeze(inout Laid s) {
        uint near = many, far = many, best = 3u;
        for (uint j = 0u; j < many; ++j) {
            const OpenPlane b = open[j];
            if (!untouched(b)) continue;
            uint i = many, is = 3u;
            for (uint n = 0u; n < many; ++n) {
                const OpenPlane a = open[n];
                if (n == j || a.near < b.near || (a.near == b.near && a.which < b.which)) continue;  // it is behind this one
                if (untouched(a) && all(a.covers >= 1.0f)) i = n, is = 0u;
                else if (is != 0u && (i == many || a.near < open[i].near)) i = n, is = 1u;
            }
            if (i == many || !untouched(open[i])) continue;
            if (is != 0u && slotAt(b.near, 0u, g.layers) != slotAt(open[i].near, 0u, g.layers)) is = 2u;
            if (is < best || (is == best && b.near < open[far].near)) best = is, near = i, far = j;
        }
        if (best < 3u) {
            const float3 through = 1.0f - open[near].covers;
            open[near].light += through * open[far].light, open[near].covers = 1.0f - through * (1.0f - open[far].covers);
        } else {
            far = 0u;
            float3 veil = float3(1.0f);
            for (uint i = 1u; i < many; ++i)
                if (open[i].laid > open[far].laid) far = i;
            for (uint i = 0u; i < many; ++i)
                if (i != far) veil *= 1.0f - open[i].rest * open[i].shown;
            const OpenPlane o = open[far];
            s.light += (s.mean * o.rest * o.after) * s.left * veil * (1.0f - o.given) * o.light;
            s.left *= (1.0f - o.covers) * o.lets;
        }
        --many;
        for (uint i = far; i < many; ++i) open[i] = open[i + 1u];
    }
    static bool untouched(OpenPlane o) { return o.laid == 0.0f && o.rest >= 1.0f && !o.owed; }
    // How much of what is nearer by `d` here is in front, where that grows by `slope` a pixel, by `past` across the lens and by
    // `gains` while the shutter is open.
    static float front(float d, float2 slope, float2 past, float gains) {
        // All spread as a disc does: a pixel, and the shutter, as one of 1 / sqrt(3).
        const float reach = sqrt(dot(past, past) + (1.0f / 3.0f) * (dot(slope, slope) + gains * gains));
        return reach > 1e-6f * abs(d) ? discUpTo(d / reach) : d > 0.0f ? 1.0f : 0.0f;
    }
    // Opens what may lie in front of layer k. All of the tile's lanes at once.
    [mutating] void ready<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s, int k, uint2 corner, uint lane) {
        for (uint p = 0u; p < g.planes; ++p) {
            const uint word = words[p];
            if ((word & SEEN_SHOWS) != 0u && int(highOf(word)) > k && highOf(word) <= before) begin<TURNS, BLURS, SMEARS>(s, p, uint(k + 1), corner, lane);
        }
        before = uint(max(k, 0));
    }
    // What goes through two that meet, of which so much is in front, over what goes through the one and then the other.
    float3 throughBoth(Meeting m, float a, float b) {
        return 1.0f + (a * b) * m.more / max((1.0f - a * open[m.a].covers) * (1.0f - b * open[m.b].covers), 1e-4f);
    }
    // Lays what lies in front of layer k, if that shows here, covering `b`; and gives what the planes leave of the layer's
    // light: of one that stands on a plane, all but that one.
    [mutating] float3 upTo<let TURNS : bool, let BLURS : bool, let LAYER : bool>(inout Laid s, int k, uint mask, float b) {
        float3 veil = float3(1.0f);
        if (many == 0u) return veil;
        const uint own = k >= 0 ? standsOn(uint(k)) : 0u;
        float now[kOpen];
        bool any_ = false;
        for (uint i = 0u; i < many; ++i) {
            const OpenPlane o = open[i];
            now[i] = int(lowOf(o.word)) > k ? 1.0f : int(highOf(o.word)) <= k ? 0.0f : max(front(o.near - runningNear(uint(k)), o.slope, o.past, o.gains - runningNears(uint(k))), o.laid);
            any_ = any_ || now[i] > o.laid;
        }
        if (!any_) {
            for (uint i = 0u; i < many; ++i)
                if (open[i].name != own) veil *= 1.0f - open[i].rest * open[i].shown;
            return veil;
        }
        // A floor that ends at a wall which faces the camera closes the corner with it as with one on a plane.
        float3 shown[kOpen], gives[kOpen];
        float past[kOpen];
        uint faces = 0u;
        for (uint i = 0u; i < many; ++i) {
            const OpenPlane o = open[i];
            shown[i] = max(o.shown, now[i] * o.covers), gives[i] = max(o.given, now[i]), past[i] = o.after;
            const float f = now[i], steep = dot(o.slope, o.slope);
            if (!(LAYER && b > 0.0f && f > 1e-3f && f < 1.0f - 1e-3f && o.rest >= 1.0f && steep > 0.0f) || o.name == own) continue;
            if (LAYER) {
                const float gains = o.gains - runningNears(uint(k)), deep = sqrt((dot(o.past, o.past) + (1.0f / 3.0f) * (steep + gains * gains)) / steep) + 1.0f;
                if (!(deep < 1024.0f)) continue;
                const float2 line = float2(pixel) - ((o.near - runningNear(uint(k))) / steep) * o.slope, ahead = (deep / sqrt(steep)) * o.slope;
                PlaneCover first;
                first.p = o.which;
                LayerCover<TURNS, BLURS> second;
                second.top = uint(k), second.mask = mask;
                const OwnSide its = ownSide(o.covers, coverBeside(first, line, ahead, o.covers, f), f);
                const Meeting m = meet(o.covers, float3(b), its, ownSide(float3(b), coverBeside(second, line, -ahead, float3(b), 1.0f - f), 1.0f - f), f);
                shown[i] = max(o.shown, its.covers), gives[i] = max(o.given, its.light);
                faces |= 1u << i;
                veil *= m.second;
                // Of what comes behind the layer.
                open[i].lets *= 1.0f + m.more / max((1.0f - o.covers) * (1.0f - b), 1e-4f);
                open[i].after = o.after * m.after.x;  // of the light that it lays after this step
            }
        }
        Meeting met[kMet];
        uint meets = 0u;
        for (uint i = 1u; i < many; ++i)
            for (uint j = 0u; j < i && meets < kMet; ++j) {
                const OpenPlane a = open[i], b = open[j];
                if (a.name == b.name || min(now[i], now[j]) <= 0.0f || max(a.laid, b.laid) > 0.0f || min(a.rest, b.rest) < 1.0f) continue;
                const float d = a.near - b.near, gains = a.gains - b.gains;
                const float2 slope = a.slope - b.slope, lens = a.past - b.past;
                const float f = front(d, slope, lens, gains), steep = dot(slope, slope);
                if (!(f > 1e-3f && f < 1.0f - 1e-3f && steep > 0.0f)) continue;
                // From the line where they cross as far as anything of it reaches, to both sides.
                const float2 line = float2(pixel) - (d / steep) * slope;
                const float deep = sqrt((dot(lens, lens) + (1.0f / 3.0f) * (steep + gains * gains)) / steep) + 1.0f;
                if (!(deep < 1024.0f)) continue;
                const float2 ahead = (deep / sqrt(steep)) * slope;
                PlaneCover first, second;
                first.p = a.which, second.p = b.which;
                met[meets] = meet(a.covers, b.covers, ownSide(a.covers, coverBeside(first, line, ahead, a.covers, f), f),
                                  ownSide(b.covers, coverBeside(second, line, -ahead, b.covers, 1.0f - f), 1.0f - f), f);
                met[meets].a = i, met[meets++].b = j;
            }
        for (uint i = 0u; i < many; ++i) {
            const OpenPlane o = open[i];
            if (now[i] <= o.laid) continue;
            float3 v = (o.rest * past[i]) * (gives[i] - o.given);
            uint done = 1u << i;
            float before_[kOpen];  // how much of each plane lies before this one's light
            for (uint n = 0u; n < meets; ++n) {
                const Meeting m = met[n];
                if (m.a == i) v *= m.first, before_[m.b] = m.firstBehind, done |= 1u << m.b;
                if (m.b == i) v *= m.second, before_[m.a] = m.secondBehind, done |= 1u << m.a;
            }
            for (uint j = 0u; j < many; ++j) {
                if ((done >> j & 1u) != 0u) continue;
                const OpenPlane c = open[j];
                float is = c.laid;
                if (now[j] > c.laid) {
                    const float d = c.near - o.near;
                    is += (now[j] - c.laid) * (c.name == o.name ? (c.which > o.which ? 1.0f : 0.0f) : front(d, c.slope - o.slope, c.past - o.past, c.gains - o.gains));
                }
                before_[j] = is * c.rest;
                v *= 1.0f - before_[j] * c.covers;
            }
            for (uint n = 0u; n < meets; ++n) {  // two that meet before it
                const Meeting m = met[n];
                if (m.a != i && m.b != i) v *= throughBoth(m, before_[m.a], before_[m.b]);
            }
            s.light += s.mean * s.left * v * o.light;
        }
        for (uint n = 0u; n < meets; ++n) {  // what lies behind both; of which one may still wait for a layer
            const uint a = met[n].a, b = met[n].b;
            const float3 through = lerp(float3(1.0f), throughBoth(met[n], 1.0f, 1.0f), min(now[a], now[b]));
            if (now[a] < 1.0f) open[a].lets *= through;
            else if (now[b] < 1.0f) open[b].lets *= through;
            else s.left *= through;
        }
        uint kept = 0u;
        for (uint i = 0u; i < many; ++i) {
            OpenPlane o = open[i];
            o.laid = now[i], o.given = gives[i], o.shown = shown[i];
            if (o.laid >= 1.0f && o.rest >= 1.0f && !(o.owed && k >= 0)) {
                s.left *= (1.0f - o.covers) * o.lets;
                continue;
            }
            if (o.name != own && (faces >> i & 1u) == 0u) veil *= 1.0f - o.rest * o.shown;
            open[kept++] = o;
        }
        many = kept;
        return veil;
    }
    // Layer k has been laid.
    [mutating] void passed<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s, uint k) {
        const uint own = standsOn(k);
        if (own == 0u) return;
        uint kept = 0u;
        for (uint i = 0u; i < many; ++i) {
            OpenPlane o = open[i];
            if (o.name == own && (o.rest < 1.0f || o.owed)) o.rest = restOf<TURNS, BLURS, SMEARS>(o.which, k, o.owed);
            if (o.rest >= 1.0f && o.laid >= 1.0f && !o.owed) s.left *= (1.0f - o.covers) * o.lets;
            else open[kept++] = o;
        }
        many = kept;
    }
};
