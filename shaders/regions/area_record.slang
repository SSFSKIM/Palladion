// A pixel whose edges are drawn by area (view3d/edges_pixel.slang). Its four samples stay what they see. Beside them stands which places of
// the pixel each one's surface covers, and as a fifth light what no sample sees, with the places that are left. That is all there is to know
// of such a pixel: whoever wants its light or its picture, whatever look he has and whatever lies over it, adds up five lights by their
// shares, and an ordinary pixel is one whose shares are a quarter each. Whoever looks at a place of it takes the light whose surface is there.
//
// Its record is as long as three others, and its `edge` has the top bit: a reader of ordinary records alone finds none there, and
// takes the pixel's mean, which is that of the areas.
#pragma once
static const uint kByArea = 1u << 31u;
static const uint kAreaWords = 48u;
// By four words: the four samples, the fifth light in their form, and two of places: 64 bits for each sample, by coverage2d's
// sample_layout.h, none for one whose surface an earlier sample sees too. Then:
static const uint kAreaFifth = 4u, kAreaPlaces = 5u;
// what the pixel shows beside the picture of its mean light under the frame's look, for whoever shows it as it stands
// (place_picture.slang). Whoever changes the lights takes the mark for it away. After its three numbers a word of bits: for each of the four
// samples the first of them that sees the same surface, two each; the sample nearest to what none sees; and that mark.
static const uint kAreaGap = 7u, kAreaNearest = 8u, kHasGap = 1u << 10u;
// And whose each light is, for whoever takes one to where its surface was at another moment: of the four samples the draw they see, and one,
// or 0 for what lies behind all; the raster's depth there; and both of the fifth light, in the middle of its places. That light may be of two
// surfaces that lie far apart, a wire and the lamp behind it: then `kAreaAlone` has the light of the darker one, in their form, and the third and
// the fourth of `kAreaFifthOf` its draw and depth; the word of bits says from kAreaAloneHas on how many of the 64 places it has. The rest is the other's.
static const uint kAreaDraws = 8u, kAreaDepths = 9u, kAreaFifthOf = 10u, kAreaAlone = 11u, kAreaAloneHas = 11u;
// While it is made: of each of what is lent or shaded anew which samples see it, four bits each, in the third word of kAreaGap; which of its samples' surfaces has most, which of what none sees goes with the second of the two, five bits; and which lights
// have been lent (view3d/edges_pixel.slang, `list`).
static const uint kAreaLargest = 11u, kAreaSecond = 13u, kAreaLent = 11u;
uint placesAlone(uint4* record) { return record[kAreaGap].w >> kAreaAloneHas & 127u; }

struct AreaShares {
    float4 own;    // of the four samples
    float fifth;   // of what none of them sees,
    uint nearest;  // and the sample that is nearest to that
    uint surface;  // for each of the four the first of them that sees the same surface, two bits each
};
AreaShares sharesOf(uint4 a, uint4 b, uint bits) {
    const uint4 places = uint4(countbits(a.x) + countbits(a.y), countbits(a.z) + countbits(a.w), countbits(b.x) + countbits(b.y), countbits(b.z) + countbits(b.w));
    // Of a surface that several samples see each has as much.
    const uint4 whose = bits >> uint4(0u, 2u, 4u, 6u) & 3u;
    uint4 users = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) users += select(whose == whose[s], uint4(1u), uint4(0u));
    AreaShares to;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) to.own[s] = float(places[whose[s]]) / float(64u * users[s]);
    to.fifth = float(64u - min(places.x + places.y + places.z + places.w, 64u)) / 64.0;
    to.nearest = bits >> kAreaNearest & 3u, to.surface = bits & 255u;
    return to;
}
AreaShares areaShares(uint4* record) { return sharesOf(record[kAreaPlaces], record[kAreaPlaces + 1u], record[kAreaGap].w); }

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
