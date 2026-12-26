// A pixel whose edges are drawn by area (view3d/edges_store.slang). Its four samples stay what they see. Beside them stands how
// much of the pixel each one's surface has, shared among the samples that see it, and as a fifth light what no sample sees, with
// its own share. That is all there is to know of such a pixel: whoever wants its light or its picture, whatever look he has and
// whatever lies over it, adds up five lights by their shares, and an ordinary pixel is one whose shares are a quarter each.
//
// Its record is as long as two others, and its `edge` has the top bit: a reader of ordinary records alone finds none there, and
// takes the pixel's mean, which is that of the areas.
#pragma once
static const uint kByArea = 1u << 31u;
static const uint kAreaWords = 32u;
// By four words: the four samples, the fifth light in their form, the shares, and:
static const uint kAreaFifth = 4u, kAreaShares = 5u;
// what the pixel shows beside the picture of its mean light under the frame's look, for whoever shows it as it stands
// (place_picture.slang). Whoever changes the lights takes the mark for it away.
static const uint kAreaGap = 6u, kHasGap = 1u << 18u;

struct AreaShares {
    float4 own;    // of the four samples
    float fifth;   // of what none of them sees,
    uint nearest;  // and the sample that is nearest to that
    uint surface;  // for each of the four the first of them that sees the same surface, two bits each
};
AreaShares areaShares(uint4* record) {
    const uint4 w = record[kAreaShares];
    const AreaShares s = { float4(unpackHalf2(w.x), unpackHalf2(w.y)), unpackHalf2(w.z).x, w.z >> 16u & 3u, w.z >> 19u & 255u };
    return s;
}
uint4 packShares(AreaShares s, bool gap) { return uint4(packHalf2(s.own.x, s.own.y), packHalf2(s.own.z, s.own.w), packHalf2(s.fifth, 0.0) | s.nearest << 16u | (gap ? kHasGap : 0u) | s.surface << 19u, 0u); }

// What of each is let through by an overlay that covers `b` at the samples and `a` of the pixel. It lies over the surfaces of the
// samples that it covers, over what no sample sees as it does over the sample nearest to that, and over no more of them than `a`.
// Where they have more, a surface with samples beside the overlay gives way first, since that much of it is seen to lie elsewhere,
// then what no sample sees, and last those whose samples it covers all: a drawing that ends where a bright solid does hides the
// solid, and a bright rim beyond a drawing's edge stays. What it covers beyond them all is of what no sample sees.
AreaShares areasUnder(AreaShares s, float4 b, float a) {
    AreaShares u = s;
    const float top = 0.999 * max(max(b.x, b.y), max(b.z, b.w));
    float4 beside = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) [ForceUnroll] for (uint j = 0; j < 4; ++j)
        if ((s.surface >> (2u * k) & 3u) == (s.surface >> (2u * j) & 3u) && b[j] < top) beside[k] = 1.0;
    const float4 under = s.own * b;
    const float loose = dot(under, beside), firm = dot(under, 1.0 - beside), unseen = s.fifth * b[s.nearest];
    const float more = loose + firm + unseen - a, first = clamp(more, 0.0, loose), then = clamp(more - first, 0.0, unseen), last = clamp(more - first - then, 0.0, firm);
    u.own = max(s.own - under * (beside * (loose > 0.0 ? 1.0 - first / loose : 0.0) + (1.0 - beside) * (firm > 0.0 ? 1.0 - last / firm : 0.0)), 0.0);
    u.fifth = clamp(s.fifth - (unseen - then) - max(-more, 0.0), 0.0, s.fifth);
    float left = u.own.x + u.own.y + u.own.z + u.own.w + u.fifth;
    if (!(left > 1e-4)) u = s, left = s.own.x + s.own.y + s.own.z + s.own.w + s.fifth;
    u.own /= left, u.fifth /= left;
    return u;
}
