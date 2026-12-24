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
// Eight bits each: the first from 0 to kAllOpen, the others from -2.6 to 2.6 with a 0 of their own.
static const float kNoWay = 128.0 / 255.0, kOpenWide = 5.2;
float4 openTold(float4 a) { return saturate(float4(a.x / kAllOpen, a.yzw / kOpenWide + kNoWay)); }
float4 openTold2(float4 b) { return saturate(b / kOpenWide + kNoWay); }
Opens opensOf(float4 a, float4 b) {
    Opens o = { float4(a.x * kAllOpen, (a.yzw - kNoWay) * kOpenWide), (b - kNoWay) * kOpenWide };
    return o;
}
uint bytes4(float4 v) {
    const uint4 w = uint4(v * 255.0 + .5);
    return w.x | w.y << 8 | w.z << 16 | w.w << 24;
}
float4 ofBytes4(uint w) { return float4(w & 0xffu, w >> 8 & 0xffu, w >> 16 & 0xffu, w >> 24) / 255.0; }

// The product: how much arrives of the light from overhead, from the horizon and from the ground, and of a fill, four halves;
// and Opens, eight bytes. A texture each for the pixels' first surfaces, and a record of the others' by Surface::index.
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
Opens opensOf(uint2 r) { return opensOf(ofBytes4(r.x), ofBytes4(r.y)); }
uint2 packOpens(Opens v) { return uint2(bytes4(openTold(v.a)), bytes4(openTold2(v.b))); }
