// The forms of a frame's clouds (cloud.slang), from the balls that they are made of: a dispatch for each cloud, a group for each
// block of 8 x 8 x 8 cells, which first finds the balls that say anything about it.
//
// The surface is the balls' common one, moved in and out by lumps whose sizes go on from the balls' to the billows' (the noise's
// first look, a few times larger than the walk's); less where it faces down and where it has stopped growing, which the same
// noise says, larger still; and cut at one height, a little ragged, with a round rim.
#include "cloud.slang"

struct Ball {
    float3 at; float radius;  // in cells
    float flat;               // its height to its width
    float lumps;              // how much lumps move its surface
    float torn, thin;         // as cloud.slang's mood
    float sheet;              // 1: lumps are drawn out along the wind
    uint pad0, pad1, pad2;
};
struct Form {
    uint3 cells; uint perRow;
    uint2 at; uint count;
    float blend;              // over how many cells the surfaces of balls that meet run into each other; 0: a cloud of soft balls
    float3 low; float lump;   // where the grid begins in the cloud's own space; the largest lumps, 0: none. All in cells.
    float3 seed; float billow;
    float2 wind;
    float floor, high;        // where all of it ends below, and how high it is from there
    float torn; uint pad0, pad1, pad2;  // how much of what has stopped growing is
};
struct Cell { float form; uint mood; };
struct Push {
    Form* head;
    Ball* balls;
    DescriptorHandle<Texture2D<float4>> noise;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<WTexture2D<float2>> form;
    DescriptorHandle<WTexture2D<float4>> mood;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

static const float kOut = 0.12, kMove = 1.4, kNear = 0.3;  // of a lump: how far out, how much in all; and over what way balls share a place
static const uint kBlock = 8u, kThreads = kBlock * kBlock * kBlock, kMost = 1024u;
groupshared uint gsCount;
groupshared uint gsList[kMost];
static const uint kMade = kBlock * kBlock * (kBlock + 1u);  // one slice more, which the last one stands beside
groupshared Cell gsMade[kMade];
groupshared uint gsLeast;  // of a distance and kShift, as a float's bits, which are in order above 0
static const float kShift = 4096.0;

// What the balls say of a place: how far it is to the nearest, and to their common surface, which is round where they meet;
// and what those near there are like. All that changes slowly, so it is asked for at every other corner of the cells.
struct Said { float away, common, faces, sheet; float2 lumpsTorn; float thin; };
static const uint kAcross = 5u, kSaid = kAcross * kAcross * (kAcross + 1u);
groupshared Said gsSaid[kSaid];
Said mix(Said a, Said b, float t) {
    Said o;
    o.away = lerp(a.away, b.away, t), o.common = lerp(a.common, b.common, t), o.faces = lerp(a.faces, b.faces, t), o.sheet = lerp(a.sheet, b.sheet, t);
    o.lumpsTorn = lerp(a.lumpsTorn, b.lumpsTorn, t), o.thin = lerp(a.thin, b.thin, t);
    return o;
}

float far(Ball b, float3 p, out float up) {  // about how far to its surface, and how much that faces up
    float3 d = p - b.at;
    d.z /= b.flat;
    const float l = max(length(d), 1e-6);
    float3 n = d / l;
    n.z /= b.flat;
    const float k = length(n);
    up = n.z / k;
    return (l - b.radius) / k;
}
Said said(Form h, float3 p, uint many, float width, float nearest) {
    Said o;
    o.away = 1e30, o.common = o.faces = o.sheet = o.thin = 0.0, o.lumpsTorn = float2(0);
    float all = 0.0;
    [loop] for (uint n = 0u; n < many; ++n) {
        const Ball b = g.balls[gsList[n]];
        float up;
        const float d = far(b, p, up), mine = exp((nearest - d) / width);
        o.away = min(o.away, d), o.common += exp((nearest - d) / h.blend);
        all += mine, o.lumpsTorn += mine * float2(b.lumps, b.torn), o.thin += mine * b.thin, o.sheet += mine * b.sheet, o.faces += mine * up;
    }
    const float k = 1.0 / max(all, 1e-30);
    o.lumpsTorn *= k, o.thin *= k, o.sheet *= k, o.faces *= k, o.common = min(nearest - h.blend * log(max(o.common, 1e-30)), o.away);
    return o;
}
Cell soft(float3 p, uint many) {  // a cloud of soft balls, which fill each other up
    float sum = 0.0, away = 1e30;
    [loop] for (uint n = 0u; n < many; ++n) {
        const Ball b = g.balls[gsList[n]];
        const float3 d = p - b.at;
        const float square = dot(d, d), left = saturate(1.0 - square / (b.radius * b.radius));
        sum += left * left, away = min(away, sqrt(square) - b.radius);
    }
    return {sum > 0.0 ? min(sum, 1.0) : -max(away - 1.0, 0.0) / kFree, 0xffff0000u};
}
Cell made(Form h, float3 p, Said o) {
    float under = -o.common, torn = o.lumpsTorn.y, base = p.z - h.floor;
    if (h.lump > 0.0) {
        if (under > -0.2 * h.lump) {  // else no lump comes as far
            const float tile = 0.25 / h.lump, high = saturate(base / h.high);
            const float3 at = p + h.low, q = at * tile + h.seed;
            const float2 wide = cloudBillows(g.noise, g.linear, q * 0.21 + float3(0.3, 0.6, 0.1));
            const float grows = saturate(1.5 * wide.x - 0.3 + 0.5 * (high - 0.5) + 0.3 * o.faces);
            torn = saturate(torn + h.torn * smoothstep(0.65, 0.2, grows) * smoothstep(0.75, 0.25, high) * (1.0 - o.sheet));
            float2 a = cloudBillows(g.noise, g.linear, q);
            if (o.sheet > 0.01) {
                const float3 drawn = at - float3(h.wind, 0.0) * (0.85 * dot(at.xy, h.wind));
                a = lerp(a, cloudBillows(g.noise, g.linear, drawn * (1.6 * tile) + float3(0.4, 0.2, 0.9) + h.seed), o.sheet);
            }
            const float much = o.lumpsTorn.x * lerp(0.35, 1.0, smoothstep(-0.6, 0.2, o.faces)) * lerp(0.6, 1.1, grows);
            under += (kOut - lerp(1.0 - a.x, a.y, torn)) * kMove * h.lump * much;
            const float rim = 0.35 * h.lump;
            base = 1.4 * base + ((a.y - 0.5) + (wide.y - 0.5)) * 0.5 * h.lump;
            const float meet = max(rim - abs(under - base), 0.0) / rim;
            under = min(under, base) - 0.25 * meet * meet * rim;
        }
    } else {
        under = min(under, base);
    }
    if (under <= 0.0) under = min(under, -(o.away - 0.45 * h.lump - 1.0) / kFree);
    return {under / h.billow, uint(saturate(torn) * 65535.0 + 0.5) | uint(saturate(o.thin) * 65535.0 + 0.5) << 16u};
}
[shader("compute")]
[numthreads(8, 8, 8)]
void csCloudForm(uint3 group : SV_GroupID, uint3 t : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const Form h = *g.head;
    // The balls that any cell of the block may ask: those not much farther than the nearest.
    const float3 middle = (float3(group) + 0.5) * float(kBlock);
    const float round = 8.3;  // from there to the farthest place that is asked for
    const float width = max(kNear * h.lump, h.blend);
    float up;
    if (i == 0u) gsCount = 0u, gsLeast = asuint(1e30);
    GroupMemoryBarrierWithGroupSync();
    float least = 1e30;
    for (uint k = i; k < h.count; k += kThreads) least = min(least, far(g.balls[k], middle, up));
    if (least < 1e29) InterlockedMin(gsLeast, asuint(max(least + kShift, 0.0)));
    GroupMemoryBarrierWithGroupSync();
    const float nearest = asfloat(gsLeast) - kShift, most = nearest + 2.8 * round + 4.0 * width;
    for (uint k = i; k < h.count; k += kThreads)
        if (far(g.balls[k], middle, up) <= most) {
            uint at;
            InterlockedAdd(gsCount, 1u, at);
            if (at < kMost) gsList[at] = k;
        }
    GroupMemoryBarrierWithGroupSync();
    const uint many = min(gsCount, kMost);
    const uint3 base = group * kBlock;
    const bool hard = h.blend != 0.0;
    if (hard && i < kSaid) gsSaid[i] = said(h, float3(base) + 2.0 * float3(uint3(i % kAcross, i / kAcross % kAcross, i / (kAcross * kAcross))), many, width, nearest);
    GroupMemoryBarrierWithGroupSync();
    for (uint k = i; k < kMade; k += kThreads) {
        const uint3 in = uint3(k % kBlock, k / kBlock % kBlock, k / (kBlock * kBlock)), at = base + in;
        if (any(at >= h.cells)) continue;
        const float3 p = float3(at) + 0.5;
        if (!hard) {
            gsMade[k] = soft(p, many);
            continue;
        }
        const uint3 o = in / 2u;
        const float3 f = 0.5 * (float3(in) + 0.5) - float3(o);
        const uint n = (o.z * kAcross + o.y) * kAcross + o.x, up = kAcross * kAcross;
        gsMade[k] = made(h, p, mix(mix(mix(gsSaid[n], gsSaid[n + 1u], f.x), mix(gsSaid[n + kAcross], gsSaid[n + kAcross + 1u], f.x), f.y),
                                   mix(mix(gsSaid[n + up], gsSaid[n + up + 1u], f.x), mix(gsSaid[n + up + kAcross], gsSaid[n + up + kAcross + 1u], f.x), f.y), f.z));
    }
    GroupMemoryBarrierWithGroupSync();
    // Each beside the one of the next slice, for the looks between them.
    const uint3 at = base + t;
    if (any(at >= h.cells)) return;
    const Cell a = gsMade[i], b = gsMade[at.z + 1u < h.cells.z ? i + kBlock * kBlock : i];
    const uint2 to = h.at + uint2(at.z % h.perRow, at.z / h.perRow) * h.cells.xy + at.xy;
    g.form.Store(to, float2(a.form, b.form));
    g.mood.Store(to, float4(float2(a.mood & 0xffffu, a.mood >> 16u), float2(b.mood & 0xffffu, b.mood >> 16u)) / 65535.0);
}
