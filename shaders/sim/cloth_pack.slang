// A sample of a cloth, in the form in which a frame reads it (cpp/ir shape_block.h), but for its head.
#include "cloth_scene.slang"
groupshared float gFar, gFast, gBad;
groupshared float gWide, gMost;
groupshared float3 gx[64];
groupshared float3 gv[64];
groupshared uint gWords[96];

float3 whole(uint v) { return placeOf(v) + of(now()[v].u); }
float3 lowest(uint n) { float3 a = gx[0]; for (uint i = 1; i < n; i++) a = min(a, gx[i]); return a; }

// How far the points lie from the last stored sample, how fast they are, and whether all are numbers.
[shader("compute")]
[numthreads(64, 1, 1)]
void clothFar(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const uint v = 64 * gid.x + l;
    const float3 x = v < G.cloth ? whole(v) : 0, s = v < G.cloth ? of(now()[v].v) : 0;
    gx[l] = v < G.cloth ? x - of(G.stored[v]) : 0, gv[l] = s;
    GroupMemoryBarrierWithGroupSync();
    if (l != 0) return;
    float far = 0, fast = 0;
    uint bad = 0;
    for (uint i = 0; i < 64; i++) {
        const float a = dot(gx[i], gx[i]), b = dot(gv[i], gv[i]);
        if (!(a < 1e12) || !(b < 1e12)) bad++;
        else far = max(far, a), fast = max(fast, b);
    }
    InterlockedMax(G.count[12], asuint(fast));
    InterlockedMax(G.count[13], asuint(far));
    InterlockedAdd(G.count[14], bad);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void clothStore(uint v : SV_DispatchThreadID) {
    if (v < G.cloth && asfloat(G.count[13]) > P.b.x) G.stored[v] = to(whole(v));
}

// A place, or a way, in the space that samples lie in.
float3 home(float3 x, float one) {
    float3 a;
    for (uint k = 0; k < 3; k++) a[k] = G.home[4 * k] * x.x + G.home[4 * k + 1] * x.y + G.home[4 * k + 2] * x.z + G.home[4 * k + 3] * one;
    return a;
}
float above(float x) { return x < 1e-37 ? 0 : asfloat(asuint(x) + 1); }
[shader("compute")]
[numthreads(64, 1, 1)]
void clothPack(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const uint first = 64 * gid.x;
    if (first >= G.cloth) return;
    const uint n = min(G.cloth - first, 64), v = first + min(l, n - 1);
    gx[l] = home(whole(v), 1), gv[l] = home(of(G.way[v]), 0);
    GroupMemoryBarrierWithGroupSync();
    float3 low = gx[0], high = gx[0], slow = gv[0], quick = gv[0];
    for (uint i = 1; i < 64; i++) low = min(low, gx[i]), high = max(high, gx[i]), slow = min(slow, gv[i]), quick = max(quick, gv[i]);
    const float3 wide = high - low, middle = (slow + quick) * .5, off = max(quick - middle, middle - slow);
    const float step = above(max(wide.x, max(wide.y, wide.z)) / 65535), rate = above(max(off.x, max(off.y, off.z)) / 1022);
    const uint3 p = step > 0 ? min(uint3(round((gx[l] - low) / step)), 65535) : 0;
    const float3 r = rate > 0 ? clamp((gv[l] - middle) / rate, -1022, 1022) : 0;
    if (l < 32) {  // two points in three words
        gWords[3 * l] = 0, gWords[3 * l + 1] = 0, gWords[3 * l + 2] = 0;
    }
    GroupMemoryBarrierWithGroupSync();
    if (l < n) {
        for (uint k = 0; k < 3; k++) {
            uint old;
            InterlockedOr(gWords[(3 * l + k) / 2], p[k] << 16 * ((3 * l + k) & 1), old);
        }
        G.out[P.which + v] = uint(int(round(r.x)) + 1024) | uint(int(round(r.y)) + 1024) << 11 | uint(int(round(r.z / 2)) + 512) << 22;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i = l; i < (3 * n + 1) / 2; i += 64) G.out[P.sub + 96 * gid.x + i] = gWords[i];
    if (l == 0) {
        uint* g = G.out + 8 * gid.x;
        g[0] = asuint(low.x), g[1] = asuint(low.y), g[2] = asuint(low.z), g[3] = asuint(step);
        g[4] = asuint(middle.x), g[5] = asuint(middle.y), g[6] = asuint(middle.z), g[7] = asuint(rate);
    }
}
