// What is the same for every cloud and every frame: the noise that their heads and their edges are made of, in tiles of 128 a
// side that go on at their ends (cloud.slang), and how much of a sun's light a place in a cloud sends toward the eye.
#include "cloud.slang"
struct Push {
    DescriptorHandle<WTexture2D<float4>> noise;
    DescriptorHandle<WTexture2D<float>> sent;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

uint hash(uint3 p, uint seed) {
    uint h = p.x * 0x8da6b343u ^ p.y * 0xd8163841u ^ p.z * 0xcb1ab31fu ^ seed * 0x9e3779b9u;
    h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u, h ^= h >> 15;
    return h;
}
float unit(uint h) { return float(h & 0xffffffu) / 16777216.0; }
// One at a cell's point, falling as a parabola to where the next one's begins: round lumps with sharp furrows between them.
float lumps(float3 p, int cells, uint seed) {
    const float3 q = p * float(cells);
    const int3 at = int3(floor(q));
    float least = 9.0;
    for (int n = 0; n < 27; ++n) {
        const int3 k = at + int3(n % 3, n / 3 % 3, n / 9) - 1;
        const uint3 w = uint3((k + cells) % cells);
        const float3 d = float3(k) + float3(unit(hash(w, seed)), unit(hash(w, seed + 77u)), unit(hash(w, seed + 991u))) - q;
        least = min(least, dot(d, d));
    }
    return saturate(1.0 - least);
}
float value(float3 p, int cells, uint seed) {
    const float3 q = p * float(cells), f = floor(q), t = q - f, s = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
    const int3 at = int3(f);
    float r = 0.0;
    for (int n = 0; n < 8; ++n) {
        const int3 k = int3(n & 1, n >> 1 & 1, n >> 2);
        const float3 w = select(k == 1, s, 1.0 - s);
        r += (unit(hash(uint3((at + k + cells) % cells), seed)) * 2.0 - 1.0) * w.x * w.y * w.z;
    }
    return r;
}
float swirl(float3 p, uint k) { p = frac(p); return value(p, 3, 40u + 13u * k) + 0.5 * value(p, 6, 45u + 13u * k); }
float3 curl(float3 p) {
    const float e = 0.5 / float(CLOUD_TILE);
    const float3 x = float3(e, 0, 0), y = float3(0, e, 0), z = float3(0, 0, e);
    return float3(swirl(p + y, 2) - swirl(p - y, 2) - swirl(p + z, 1) + swirl(p - z, 1), swirl(p + z, 0) - swirl(p - z, 0) - swirl(p + x, 2) + swirl(p - x, 2),
                  swirl(p + x, 1) - swirl(p - x, 1) - swirl(p + y, 0) + swirl(p - y, 0)) / (2.0 * e * 9.0);
}
float2 billows(uint3 at) {
    const float3 p = (float3(at) + 0.5) / float(CLOUD_TILE), q = frac(p + curl(p) * 0.035);
    const float round = (lumps(p, 4, 1) + 0.5 * lumps(p, 8, 2) + 0.25 * lumps(p, 16, 3)) / 1.75;  // each as high for its width as the one before
    const float torn = 1.0 - (lumps(q, 6, 7) + 0.5 * lumps(q, 12, 8) + 0.25 * lumps(q, 24, 9)) / 1.75;
    return saturate((float2(round, torn) - float2(0.343, 0.069)) / float2(0.588, 0.577));  // from the least to the most that comes about
}
// A head for each cell, some smaller than others: how high it stands, one at a cell's point and falling as a parabola, where
// it is higher than all others; and the way to that point, in cells.
float4 heads(uint3 at) {
    const float3 q = (float3(at) + 0.5) * (float(CLOUD_HEADS) / float(CLOUD_TILE));
    const int3 of = int3(floor(q));
    float4 best = float4(0);
    for (int n = 0; n < 27; ++n) {
        const int3 k = of + int3(n % 3, n / 3 % 3, n / 9) - 1;
        const uint3 w = uint3((k + int(CLOUD_HEADS)) % int(CLOUD_HEADS));
        const float3 d = float3(k) + float3(unit(hash(w, 31u)), unit(hash(w, 108u)), unit(hash(w, 1022u))) - q;
        const float high = 1.0 - 0.45 * unit(hash(w, 555u)) - dot(d, d);
        if (high > best.x) best = float4(high, d);
    }
    return float4(best.x, best.yzw * 0.5 + 0.5);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csCloudNoise(uint3 t : SV_DispatchThreadID) {
    const bool second = t.y >= CLOUD_ROWS;
    const uint2 from = uint2(t.x, second ? t.y - CLOUD_ROWS : t.y), slice = from / CLOUD_RIM, in = (from % CLOUD_RIM + CLOUD_TILE - 1u) % CLOUD_TILE;
    const uint z = slice.y * CLOUD_TILES_ACROSS + slice.x;
    if (slice.x >= CLOUD_TILES_ACROSS || z >= CLOUD_TILE) return;
    g.noise.Store(t.xy, second ? heads(uint3(in, z)) : float4(billows(uint3(in, z)), billows(uint3(in, (z + 1u) % CLOUD_TILE))));
}

// What the light of a sun sends toward the eye from a place, for each unit of optical depth there: having come through so much
// cloud on both ways together, `tau`, and turned by an angle. All that is thrown forward again and again on either way is in
// it, by the moments of what a droplet does: exp(-tau (1 - m)) of each is left after tau, of which exp(-tau) was never
// thrown. Each path is counted once, though any of its throws may be taken for the corner: hence the 1 / tau.
[shader("compute")]
[numthreads(8, 8, 1)]
void csCloudSent(uint3 t : SV_DispatchThreadID) {
    const uint2 size = uint2(256u, 160u);  // cloud_sent.slang's
    if (any(t.xy >= size)) return;
    const float root = float(t.x) / float(size.x - 1u), third = float(t.y) / float(size.y - 1u);
    const float c = cos(3.14159265 * root * root), tau = max(150.0 * third * third * third, 1e-3);
    float before = 1.0, now = 1.0, sum = 0.0;  // Legendre's, of l - 1 and l
    float g2 = 0.0, g1 = 0.0, g0 = 1.0;        // the wide lobe's: its mean cosine to the power l - 2 (from 2 on), l, narrow's l
    float narrow = 1.0, wide = 1.0;
    const float all = 1.0 + kBack * (1.0 + 2.0 * kWide * kWide) / 3.0;
    [loop] for (uint l = 0u; l <= 200u; ++l) {
        const float n = float(l);
        if (l == 1u) now = c;
        else if (l > 1u) { const float next = ((2.0 * n - 1.0) * c * now - (n - 1.0) * before) / n; before = now, now = next; }
        // c^2 P_l in P_(l-2), P_l and P_(l+2)
        const float up = (n + 1.0) / (2.0 * n + 1.0), down = n / (2.0 * n + 1.0), up1 = (n + 2.0) / (2.0 * n + 3.0), down1 = (n + 1.0) / (2.0 * n + 3.0);
        const float upBefore = l > 0u ? n / (2.0 * n - 1.0) : 0.0, downBefore = l > 0u ? (n - 1.0) / (2.0 * n - 1.0) : 0.0;
        const float twice = up * up1 * wide * kWide * kWide + (up * down1 + down * upBefore) * wide + (l > 1u ? down * downBefore * wide / (kWide * kWide) : 0.0);
        const float m = 0.5 * narrow + 0.5 * (wide + kBack * twice) / all;
        float much;
        if (l == 0u) much = exp(-tau * (1.0 - kThrown)) * ((1.0 - kThrown) + kThrown * (1.0 - exp(-0.75 * tau)) / (0.75 * tau));
        else much = tau < 0.02 ? m * (1.0 - tau * (1.0 - 0.5 * m)) : (exp(-tau * (1.0 - m)) - exp(-tau)) / tau;
        sum += (2.0 * n + 1.0) / (4.0 * 3.14159265) * now * much;
        narrow *= kNarrow, wide *= kWide;
    }
    g.sent.Store(t.xy, max(sum, 0.0));
}
