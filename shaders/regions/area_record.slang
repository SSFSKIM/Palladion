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
};
AreaShares areaShares(uint4* record) {
    const uint4 w = record[kAreaShares];
    const AreaShares s = { float4(unpackHalf2(w.x), unpackHalf2(w.y)), unpackHalf2(w.z).x, w.z >> 16u & 3u };
    return s;
}
uint4 packShares(AreaShares s, bool gap) { return uint4(packHalf2(s.own.x, s.own.y), packHalf2(s.own.z, s.own.w), packHalf2(s.fifth, 0.0) | s.nearest << 16u | (gap ? kHasGap : 0u), 0u); }

// What of each is let through by an overlay that covers `b` at the samples and `a` of the pixel. It lies over the surfaces of the
// samples that it covers, and over no more of them than `a`: a bright rim beyond a drawing's edge stays. What it covers beyond them no
// sample knows of, so that lies over what no sample sees: a drawing that ends where a bright solid does hides all of it, however its
// edge runs between the samples.
AreaShares areasUnder(AreaShares s, float4 b, float a) {
    AreaShares u = s;
    const float known = dot(s.own, b);
    u.own = s.own * (1.0 - b * (known > a ? a / known : 1.0));
    u.fifth = clamp(s.fifth - (a - known), 0.0, s.fifth);
    float left = u.own.x + u.own.y + u.own.z + u.own.w + u.fifth;
    if (!(left > 0.0)) u = s, left = s.own.x + s.own.y + s.own.z + s.own.w + s.fifth;
    u.own /= left, u.fifth /= left;
    return u;
}
