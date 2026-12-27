// How much of the light from all round arrives at a surface: engine.sky_light's product (view3d/lit.h), and what it says.
#pragma once

// The sky is three lights: from overhead by the sine of the height above the horizon, from the horizon by one less that,
// and from the ground, all of it, below. How much of each an open surface gets, over its half sphere by the cosine: with
// a fill's 1 it is what light/lamps.slang's skyLight and evenLight give. `up`: its normal's z.
float3 openSky(float up) {
    const float c2 = up * up;  // heightOverHorizon(up), there
    const float height = 2.0 / 3.0 * max(0.5 * up + 0.318422727 + c2 * (0.154850434 + c2 * (0.03902692 + c2 * (-0.046159983 + c2 * 0.033747063))), 0.0);
    return float3(height, max(0.5 + 0.5 * up - height, 0.0), 0.5 - 0.5 * up);
}

// What of `part` arrives where an image leans the surface: as much of the way it faces then is open as of its even one's.
float4 leantSky(float4 part, float even, float up) {
    return float4(max(part.xyz + (openSky(up) - openSky(even)) * (part.x + part.y + part.z), 0.0), part.w);
}

// The way about which a surface's half sphere is taken: its smooth normal up to 60 degrees off its triangle's own. One that
// leans further is no round shape's (a scene may keep its lamps' light in its normals), and what it faces says nothing of what
// stands about the surface: from there it goes back to the triangle's, and is that from 78 degrees on.
float3 facing(float3 normal, float3 flat) {
    const float t = saturate((dot(normal, flat) - .2) / .3);
    return t >= 1.0 ? normal : normalize(lerp(flat, normal, t));
}

// Where a surface is open, whatever the light: eight sums over its half sphere, of what gets through along each way by
// opensAlong's functions, which are orthonormal there. They tell how much of a lobe is open (mirrored.slang's mirroredOpen)
// without a ray, and they are the place's and not the view's, so that a key view holds them.
struct Opens {
    float4 a, b;
};
static const float kAllOpen = 2.5066283;  // a.x where nothing is in the way; the others are 0 there
// The axes that they are told in: the normal's last. They turn smoothly with it everywhere but at one way that no floor, wall
// or ceiling faces.
float3x3 openFrame(float3 normal) {
    static const float3 kFrom = float3(0.31021723, -0.57039942, 0.76053256), kAcross = float3(0.8784839, 0.47777195, 0), kDown = float3(-0.36336112, 0.66811561, 0.6492998);
    const float3 to = (kFrom + normal) / max(1.0 + dot(kFrom, normal), 1e-5);
    return float3x3(kAcross - to * dot(kAcross, normal), kDown - to * dot(kDown, normal), normal);
}
Opens opensAlong(float3 w) {  // in those axes
    Opens o;
    o.a = float4(.39894228, .69098830 * w.x, .69098830 * w.y, .44603103 * (3.0 * w.z * w.z - 1.0));
    o.b = float4(.77254840 * (w.x * w.x - w.y * w.y), 1.5450968 * w.x * w.y, float2(.64636036 * (5.0 * w.z * w.z - 1.0)) * w.xy);
    return o;
}
// By which way a surface gets even light: its normal, less what is shut by where that lies, so that it is the normal where all is
// open. Told by the functions above to 1 in 40.
float3 openToward(Opens o, float3 normal) {
    return mul(float3(.2591 * o.a.yz + .1616 * o.b.zw, .39893 * o.a.x + .35681 * o.a.w), openFrame(normal));
}
float evenlyOpen(Opens o) { return .39893 * o.a.x + .22301 * o.a.w; }
// Eight bytes. The first by its root in twelve bits: in a dark room a hundredth of the half sphere is open and all of the light,
// and what isn't told to a hundredth of that shows. The others over the most that they can be: what lets light through along one
// way has its sums over the first from -2.3 to 2.3, and so has what shuts, whose sums are these with the other sign. So where
// little is open and where little is shut they are told the finest. Those that openToward asks for have eight bits, the two
// besides six: in the shade of what is near most light comes aslant, what stands near takes most of it, and seven bits over the
// first alone brought the rest in stairs.
static const float kOpenWide = 4.6;
float opensMost(float first) { return kOpenWide * max(min(first, kAllOpen - first), .03 * first); }
uint2 packOpens(Opens v) {
    const uint first = uint(sqrt(saturate(v.a.x / kAllOpen)) * 4095.0 + .5);
    const float root = float(first) / 4095.0, most = opensMost(root * root * kAllOpen), over = most > 1e-9 ? 1.0 / most : 0.0;
    const uint3 p = uint3(saturate(v.a.yzw * over + 128.0 / 255.0) * 255.0 + .5);
    const uint2 q = uint2(saturate(v.b.zw * over + 128.0 / 255.0) * 255.0 + .5), few = uint2(saturate(v.b.xy * over + 32.0 / 63.0) * 63.0 + .5);
    return uint2(first | p.x << 12 | p.y << 20 | (few.x & 15u) << 28, p.z | q.x << 8 | q.y << 16 | few.y << 24 | (few.x >> 4) << 30);
}
Opens opensOf(uint2 r) {
    const float root = float(r.x & 4095u) / 4095.0, first = root * root * kAllOpen, most = opensMost(first);
    const float3 p = float3(uint3(r.x >> 12, r.x >> 20, r.y) & 255u) / 255.0 - 128.0 / 255.0;
    const float2 q = float2(uint2(r.y >> 8, r.y >> 16) & 255u) / 255.0 - 128.0 / 255.0;
    const float2 few = float2(uint2(r.x >> 28 | r.y >> 30 << 4, r.y >> 24 & 63u)) / 63.0 - 32.0 / 63.0;
    Opens o = { float4(first, p * most), float4(few, q) * most };
    return o;
}

// The product: how much arrives of the light from overhead, from the horizon and from the ground, and of a fill, four halves;
// and Opens, eight halves. Three textures for the pixels' first surfaces, and a record of the others' by Surface::index, in
// which Opens has eight bytes. In form kKnottedForm a pixel's first surface is in the textures only where it says so, and
// else between the four knots about it (Knots).
struct Round {
    float4 part;
    Opens opens;
    float3 about;  // the normal that the two are told about
};
// Two halves in a word, with no type of 16 bits, which the device is not asked for.
uint halves(float2 v) { return packHalf2x16(v); }
float2 floats(uint w) { return unpackHalf2x16ToFloat(w); }
float4 aroundOf(uint2 r) { return float4(floats(r.x), floats(r.y)); }
uint2 packAround(float4 v) { return uint2(halves(v.xy), halves(v.zw)); }

// What arrives changes little from a pixel to the next along one surface. So it is known at every fourth pixel each way, a
// knot, as a record is, and a pixel between four that are of its own surface has what lies between theirs. Every other says so
// by a bit, of which come first two words for each 8 x 8 pixels, its rows in order.
static const uint kKnotsApart = 4u;
struct Knots {
    uint4* at;
    uint2 size;  // of the picture
    uint2 tiles() { return (size + 7u) / 8u; }
    uint2 count() { return (size - 1u) / kKnotsApart + 1u; }
    uint first() { return (tiles().x * tiles().y + 1u) / 2u; }
    // Whether the pixel's light lies apart, in the textures.
    bool apart(int2 p) {
        const uint2 q = uint2(p);
        const uint word = ((uint*)at)[2u * (q.y / 8u * tiles().x + q.x / 8u) + (q.y >> 2 & 1u)];
        return (word >> (q.x & 7u | (q.y & 3u) << 3) & 1u) != 0u;
    }
    // One past the last has no weight where it is asked for.
    uint4 knot(uint2 k) {
        const uint2 n = count(), q = min(k, n - 1u);
        return at[first() + q.y * n.x + q.x];
    }
    void between(int2 p, out float4 part, out Opens opens) {
        const uint2 low = uint2(p) / kKnotsApart;
        const float2 on = float2(uint2(p) - low * kKnotsApart) / float(kKnotsApart);
        part = 0.0, opens = (Opens)0;
        [ForceUnroll] for (uint c = 0; c < 4; ++c) {
            const uint4 v = knot(low + uint2(c & 1u, c >> 1));
            const float share = ((c & 1u) != 0u ? on.x : 1.0 - on.x) * ((c >> 1) != 0u ? on.y : 1.0 - on.y);
            const Opens o = opensOf(v.zw);
            part += aroundOf(v.xy) * share, opens.a += o.a * share, opens.b += o.b * share;
        }
    }
    // The first alone, each of its numbers so many times: and how that changes to the next pixel across and down.
    float3 between(int2 p, float4 times) {
        const uint2 low = uint2(p) / kKnotsApart;
        const float2 on = float2(uint2(p) - low * kKnotsApart) / float(kKnotsApart);
        float4 v;
        [ForceUnroll] for (uint c = 0; c < 4; ++c) v[c] = dot(aroundOf(knot(low + uint2(c & 1u, c >> 1)).xy), times);
        const float2 across = lerp(v.xy, v.zw, on.y), down = lerp(v.xz, v.yw, on.x);
        return float3(lerp(across.x, across.y, on.x), float2(across.y - across.x, down.y - down.x) / float(kKnotsApart));
    }
};
