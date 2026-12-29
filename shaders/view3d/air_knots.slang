// What engine.air.tiles and engine.air.over give whoever shows a frame whose shutter is open (cpp's view3d/air_over.h): what the air makes of the light that
// comes from up to four distances, in one part of the shutter or in each of four, for the pixels of the tiles that have something in their air.
#pragma once
#include "../tier1/half16.slang"
#include "../common/palladion/light_colour.slang"
#include "air_meets.slang"
// Of a tile of 16 px: 0, nothing is in its air while the shutter is open. Else AIR_THERE and these.
static const uint AIR_THERE = 1u;
static const uint AIR_EACH = 2u;       // what is read of the views there is laid one by one, before it is summed; else the sum of all that a pixel shows
static const uint AIR_PARTS_AT = 2u;   // from this bit on two: into how many parts of the shutter its knots are told apart, 1, 4 or 8, as a power of two
static const uint AIR_FARS_AT = 4u;    // two more: and how many distances each has, 1 or 4
static const uint AIR_WIDE = 64u;      // a knot has two records: something in the air is shown as it is
static const uint AIR_SMOOTH = 128u;   // all in its air changes slowly enough over the picture to be asked for at some of its pixels, if that shows to be so there
static const uint AIR_PLACE_AT = 8u;   // and from here on where its records begin, by 256 of them
uint airParts(uint word) { return 1u << (word >> AIR_PARTS_AT & 3u); }
uint airFars(uint word) { return 1u << (word >> AIR_FARS_AT & 3u); }
uint airRecords(uint word) { return (word & AIR_WIDE) != 0u ? 2u : 1u; }  // of a knot
// A pixel's records lie one after another: part by part, and in each the nearest distance first.
uint airPlace(uint word, uint2 pixel, uint part) {
    const uint fars = airFars(word) * airRecords(word);
    return (word >> AIR_PLACE_AT) * 256u + (pixel.y % 16u * 16u + pixel.x % 16u) * (airParts(word) * fars) + part * fars;
}

// The mean over a part of the shutter of what the air makes of light from one distance: the scene light that it sends, how much of the pixel that has, and the
// cover at which it was sent, times its luminance; what is left of what lies behind; how near that is, one over the distance along the view, 0 for the background.
// And the light that the air shows as it is, and one less that of what lies over all as light over a picture; and in how much of that part light of both kinds lies
// before scene light, or shown light that takes more of one colour than of another (airMixes), and by which look scene light is developed then (developed.slang).
// `swell`: the mean of its scene light's square over the square of its mean: 1 for light that stays, and for a lamp that goes by one over its part of the time. What
// isn't linear in light asks for it, as what glows is; it lies in the last bits of how near that is, of which 1/65536 is left.
static const uint AIR_SWELL = 0x7fu;
float airSwell(uint bits) { return exp2(float(bits & AIR_SWELL) / 16.0); }
struct AirKnot {
    float3 sent; float left;
    float weight, open, near;
    float3 plain, hides;
    float mixed; uint look;
    float swell;
    __init() { sent = float3(0), left = 1.0, weight = 0.0, open = 0.0, near = 0.0, plain = float3(0), hides = float3(1), mixed = 0.0, look = 0u, swell = 1.0; }
    uint4 first() {
        const uint swells = uint(clamp(log2(max(swell, 1.0)) * 16.0 + 0.5, 0.0, float(AIR_SWELL)));
        return uint4(packHalf2(sent.r, sent.g), packHalf2(sent.b, left), packHalf2(weight, open), (asuint(near) & ~AIR_SWELL) | swells);
    }
    uint4 second() { return uint4(packHalf2(plain.r, plain.g), packHalf2(plain.b, hides.r), packHalf2(hides.g, hides.b), uint(saturate(mixed) * 8191.0 + 0.5) << 3u | (look & 0xffff0007u)); }
};

// The knots of one part of the shutter at a pixel, and what lies between two of them: evenly by one over the distance. A texel on an edge says so (its nearness is
// below 0, resolve_pixel.slang): there each sample has its own.
struct AirHere {
    float4 near, red, green, blue, left, weight, open;
    bool wide;
    uint look;
    float4 plain[3], hides[3], mixed, swell;
    __init() {
        near = red = green = blue = weight = open = mixed = float4(0), left = swell = float4(1), wide = false, look = 0u;
        [ForceUnroll] for (uint c = 0; c < 3u; ++c) plain[c] = float4(0), hides[c] = float4(1);
    }
    __init(uint4* knots, uint word, uint2 pixel, float at) {
        const uint parts = airParts(word), fars = airFars(word), records = airRecords(word);
        uint4* k = knots + airPlace(word, pixel, min(uint(max(at, 0.0) * float(parts)), parts - 1u));
        wide = records == 2u, look = 0u, mixed = float4(0);
        [ForceUnroll] for (uint c = 0; c < 3u; ++c) plain[c] = float4(0), hides[c] = float4(1);
        [ForceUnroll] for (uint i = 0; i < 4u; ++i) {
            const uint j = fars == 1u ? 0u : i;
            const uint4 a = k[j * records];
            const float2 x = unpackHalf2(a.x), y = unpackHalf2(a.y), z = unpackHalf2(a.z);
            red[i] = x.x, green[i] = x.y, blue[i] = y.x, left[i] = y.y, weight[i] = z.x, open[i] = z.y, near[i] = asfloat(a.w & ~AIR_SWELL), swell[i] = airSwell(a.w);
            if (!wide) continue;
            const uint4 b = k[j * records + 1u];
            const float2 u = unpackHalf2(b.x), v = unpackHalf2(b.y), w = unpackHalf2(b.z);
            mixed[i] = float(b.w >> 3u & 0x1fffu) / 8191.0, look = b.w & 0xffff0007u;
            plain[0][i] = u.x, plain[1][i] = u.y, plain[2][i] = v.x, hides[0][i] = v.y, hides[1][i] = w.x, hides[2][i] = w.y;
        }
    }
    AirKnot at(float n) {
        const float3 on = saturate((n - near.yzw) / max(near.xyz - near.yzw, 1e-20));
        const float4 share = float4(on.x, (1.0 - on.x) * on.y, (1.0 - on.y) * on.z, 1.0 - on.z);
        AirKnot o;
        o.sent = float3(dot(share, red), dot(share, green), dot(share, blue)), o.left = dot(share, left);
        o.weight = dot(share, weight), o.open = dot(share, open), o.near = n, o.swell = dot(share, swell);
        o.look = 0u, o.mixed = 0.0;
        if (wide) {
            o.look = look, o.mixed = dot(share, mixed);
            o.plain = float3(dot(share, plain[0]), dot(share, plain[1]), dot(share, plain[2]));
            o.hides = float3(dot(share, hides[0]), dot(share, hides[1]), dot(share, hides[2]));
        }
        return o;
    }
};
// Of the light beyond its cover that a thing sends, as much as is left beyond it (s.w of the next).
float airKeeps(AirKnot k) {
    const float rest = dot(k.hides, float3(0.2126, 0.7152, 0.0722));
    return k.left * k.left * (k.look != 0u && k.mixed > 0.0 ? 1.0 - k.mixed : rest * rest);
}
// The air over what a thing shows, summed over `m` instants: O with W, and S with C (regions/place_picture.slang). As resolve_pixel.slang lays it over a sample, but
// that where light of both kinds meets each keeps to itself.
void airOverSum(AirKnot k, bool wide, float m, inout float4 ow, inout float4 s) {
    const float own = lightLuminance(s.xyz);
    ow = k.left * ow + m * float4(0.0, 0.0, 0.0, k.weight);
    s = float4(k.left * s.xyz + m * k.sent, k.left * (k.weight * own + k.left * s.w) + m * k.open);
    if (!wide) return;
    if (k.look != 0u && k.mixed > 0.0) {
        // One share of the pixel can't say what is there then: it is a colour as it is shown. In the rest of the time no shown light is there.
        const float q = k.mixed;
        const AirMeets meets = airMeets(k.look, s.xyz / m, ow.w / m, saturate(s.w / max(lightLuminance(s.xyz), 1e-20)));
        const float3 shown = 1.0 - saturate(1.0 - (1.0 - k.hides) / q) * (1.0 - meets.over(ow.xyz / m + k.plain / q));
        ow = float4((1.0 - q) * ow.xyz + q * m * shown, (1.0 - q) * ow.w), s *= 1.0 - q;
        return;
    }
    ow.xyz += m * k.plain;
    const float rest = dot(k.hides, float3(0.2126, 0.7152, 0.0722));
    ow = float4(m - k.hides * (m - ow.xyz), rest * ow.w), s = float4(k.hides * s.xyz, rest * rest * s.w);
}
