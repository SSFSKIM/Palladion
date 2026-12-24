// TRIAL (docs/doperpowers/ledgers/2026-12-24-3d-picture-study-1-fold.md): the last step of a blurred frame from two views,
// one kernel for each class of its tiles, from what the raster left straight to the encoder's codes.
//
//   csFoldStill   nothing in the tile moves within the shutter: the raster's own samples, stored nowhere
//   csFoldOne     all that the tile can read moves as one: the first view's light, looked up along that motion, which is one
//                 record a tile; the light of the pixels that such tiles read is stored (view3d/motion.slang's csLight)
//   csFoldCodes   any other tile, whose picture shutter.slang's kernels have stored: its codes
//
// The tiles are shutter.slang's (csNeedFold, csKindsFold); the arithmetic is its own and compose_step.slang's, the codes are
// output_codes.slang's. A group is a tile and writes one cell of 16 x 16 (loop/row_cells.slang).
#include "compose_step.slang"
#include "../common/palladion/msaa.slang"
#include "distinct.slang"
#include "../loop/output_codes.slang"
#include "../loop/row_cells.slang"

static const uint kTile = 16u, kKinds = 7u, kQueueHead = 4u * kKinds, kOverlays = 8u;
struct FoldParams {
    uint2 size, tiles;  // shutter.slang's Params, as far as they are read here
    float apart, tolerance;
    uint most, least;
    uint views, glass, fits, margin;
    float close, far;
    float range[2], depth[4];
    // The fold's own.
    float4 yRow, cbRow, crRow;
    uint2 extent;       // of the picture
    uint stride;        // words from a row to the next
    uint overlays;      // how many
};
struct OverlayRef { uint4* pixels; uint4* tiles; };
struct FoldPush {
    float* tables;
    FoldParams* p;
    uint* queue;
    uint* kinds;
    Fit* fits;
    OverlayRef* overlays;
    uint* bytes;
    uint2* cells;
    uint flags;         // compose_step.slang's view transform in bits 8 to 15
    uint which;         // the queue
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<Texture2D<float4>> light;
    DescriptorHandle<Texture2D<float4>> lightS;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<FoldPush> g;

// ---- a tile's codes
groupshared float3 groupPicture[kTile * kTile];
struct Kept : IPicture {
    uint2 origin;
    float3 kept(uint2 xy) {
        const uint2 at = xy - origin;
        return groupPicture[kTile * at.y + at.x];
    }
    float3 linearAt(uint2 xy) { return float3(0); }
    float3 valueAt(uint2 xy) { return kept(xy); }
    float3 encodedAt(uint2 xy) { return kept(xy); }
};
void codes(uint2 origin, uint i) {
    GroupMemoryBarrierWithGroupSync();
    const Kept picture = { origin };
    const VideoRows rows = { g.p->yRow, g.p->cbRow, g.p->crRow };
    const uint2 even = (g.p->extent + 1u) & ~1u;
    uint2 part = uint2(0u);
    if (i < 32u) {
        const uint2 t = uint2(origin.x / 4u + i % 4u, origin.y / 2u + i / 4u);
        if (t.x < (even.x + 3u) / 4u && 2u * t.y < even.y)
            part = cellPart(t, nv12Block(picture, g.p->extent, rows, g.bytes, g.p->stride, even.y * g.p->stride, t.y, t.x));
    }
    closeCell<32>(g.cells, part, i, origin.y / kTile * ((even.x + kTile - 1u) / kTile) + origin.x / kTile);
}

// ---- the overlay
uint4 overlayOf(uint k, uint2 out) {
    const OverlayRef r = g.overlays[k];
    return r.pixels == nullptr ? uint4(0u) : overlayRecord(r.pixels, r.tiles, out, g.p->extent.x);
}
// Whether a tile has none of it at any moment, and whether it is the same record all over the tile.
bool bare(uint2 out) {
    for (uint k = 0; k < g.p->overlays; ++k) {
        const OverlayRef r = g.overlays[k];
        if (r.pixels == nullptr) continue;
        if (r.tiles == nullptr || any(overlayTile(r.tiles, out, g.p->extent.x) != 0u)) return false;
    }
    return true;
}
struct Over { uint4 raw; bool varies; };
Over overAt(uint2 out) {
    Over o = { overlayOf(0u, out), false };
    for (uint k = 1; k < g.p->overlays; ++k) o.varies = o.varies || any(overlayOf(k, out) != o.raw);
    return o;
}
float3 background() { return float3(g.tables[0], g.tables[1], g.tables[2]); }

// ---- what holds still
struct Samples { float4 c[4]; };  // the raster's: radiance where w is over 0, else display-linear light
Samples samplesOf(uint2 xy) {
    Samples s;
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) s.c[j] = loadMS(g.raster, int2(xy), int(j));
    return s;
}
void through(Samples s, OverlayRec ov, out float4 ow, out float3 light) {
    const float4 q = sampleShares(ov);
    ow = float4(0);
    light = float3(0);
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
        if (s.c[j].w > 0.0) {
            ow.w += q[j];
            light += q[j] * s.c[j].xyz;
        } else ow.xyz += q[j] * s.c[j].xyz;
    }
}
// Steps in a row that have the same overlay as one run, as shutter.slang's shadeOver.
float3 stillOver(Samples s, uint2 out, uint4 raw) {
    const uint steps = g.p->overlays;
    float3 sum = float3(0);
    uint run = 0u;
    for (uint j = 0; j < steps; ++j) {
        ++run;
        const uint4 next = j + 1u < steps ? overlayOf(j + 1u, out) : uint4(0u);
        if (j + 1u < steps && all(next == raw)) continue;
        const OverlayRec ov = unpackOverlay(raw);
        float4 ow;
        float3 light;
        through(s, ov, ow, light);
        sum += float(run) * closeRun(ow, float4(light, 1), ov);
        run = 0u;
        raw = next;
    }
    return sum / float(steps);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldStill(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint tile = g.queue[kQueueHead + g.which * (g.p->tiles.x * g.p->tiles.y) + gid.x];
    const uint2 origin = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin, out = origin + lid.xy;
    if (all(out < g.p->extent)) {
        const Samples s = samplesOf(out + g.p->margin);
        Over o = { uint4(0u), false };
        if (!bare(origin)) o = overAt(out);
        float3 linear;
        if (o.varies) linear = stillOver(s, out, o.raw);
        else {
            const OverlayRec ov = unpackOverlay(o.raw);
            float4 ow;
            float3 light;
            through(s, ov, ow, light);
            linear = closeRun(ow, float4(light, 1), ov);
        }
        groupPicture[i] = finalValue(linear);
    }
    codes(origin, i);
}

// ---- what moves as one
float4 cubic(float f) {
    const float b = 1.0 - f;
    return float4(-0.5 * f * b * b, 1.0 + f * f * (1.5 * f - 2.5), 1.0 + b * b * (1.5 * b - 2.5), -0.5 * b * f * f);
}
// shutter.slang's lightOf.
void lightOf<let two : bool>(float2 at, out float4 c, out float3 d) {
    const float2 p = at - 0.5, floor_ = floor(p);
    const int2 from = int2(floor_) - 1;
    const float4 x = cubic(p.x - floor_.x), y = cubic(p.y - floor_.y);
    c = float4(0);
    d = float3(0);
    float4 low = float4(1e30), high = float4(-1e30);
    float3 lowS = float3(1e30), highS = float3(-1e30);
    for (uint j = 0; j < 16u; ++j) {
        const uint2 k = uint2(j & 3u, j >> 2u);
        const int3 on = int3(clamp(from + int2(k), int2(0), int2(g.p->size) - 1), 0);
        const float w = x[k.x] * y[k.y];
        const bool about = j == 5u || j == 6u || j == 9u || j == 10u;
        const float4 a = g.light.Load(on);
        c += w * a;
        if (about) low = min(low, a), high = max(high, a);
        if (two) {
            const float3 b = g.lightS.Load(on).xyz;
            d += w * b;
            if (about) lowS = min(lowS, b), highS = max(highS, b);
        }
    }
    c = clamp(c, low, high);
    if (two) d = clamp(d, lowS, highS);
    else {
        d = c.xyz;
        c.xyz = (1.0 - c.w) * background();
    }
}
// The mean of `n` moments of the part [from, to] of the shutter. The first view stands at a quarter of it, and the motion is
// over a half.
void lightDuring<let two : bool>(float2 at, float2 motion, float from, float to, uint n, out float4 ow, out float3 s) {
    ow = float4(0);
    s = float3(0);
    for (uint i = 0; i < n; ++i) {
        const float t = from + (to - from) * (float(i) + 0.5) / float(n);
        float4 c;
        float3 d;
        lightOf<two>(at - (2.0 * t - 0.5) * motion, c, d);
        ow += c;
        s += d;
    }
    ow /= float(n);
    s /= float(n);
}
void foldOne<let two : bool>(uint3 gid, uint2 lid, uint i) {
    const uint tile = g.queue[kQueueHead + g.which * (g.p->tiles.x * g.p->tiles.y) + gid.x];
    const uint2 origin = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin, out = origin + lid;
    if (all(out < g.p->extent)) {
        const float2 at = float2(out + g.p->margin) + 0.5, motion = fitted(g.fits[tile], lid);
        const uint n = g.kinds[tile] & 0xffu;
        Over o = { uint4(0u), false };
        if (!bare(origin)) o = overAt(out);
        float3 linear = float3(0);
        float4 ow;
        float3 s;
        if (!o.varies) {
            const OverlayRec ov = unpackOverlay(o.raw);
            if (ov.a == 1.0) linear = srgbDecode(ov.o);
            else {
                lightDuring<two>(at, motion, 0.0, 1.0, n, ow, s);
                linear = closeRun(ow, float4(s, 1), ov);
            }
        } else {
            const uint steps = g.p->overlays, each = (n + steps - 1u) / steps;
            uint4 raw = o.raw;
            float4 behind = float4(0);
            float3 light = float3(0);
            uint run = 0u;
            for (uint j = 0; j < steps; ++j) {
                lightDuring<two>(at, motion, float(j) / float(steps), float(j + 1u) / float(steps), each, ow, s);
                behind += ow;
                light += s;
                ++run;
                const uint4 next = j + 1u < steps ? overlayOf(j + 1u, out) : uint4(0u);
                if (j + 1u < steps && all(next == raw)) continue;
                linear += float(run) * closeRun(behind, float4(light, float(run)), unpackOverlay(raw));
                behind = float4(0);
                light = float3(0);
                run = 0u;
                raw = next;
            }
            linear /= float(steps);
        }
        groupPicture[i] = finalValue(linear);
    }
    codes(origin, i);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true>(gid, lid.xy, i); }

// ---- the rest
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldCodes(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint tile = g.queue[kQueueHead + g.which * (g.p->tiles.x * g.p->tiles.y) + gid.x];
    const uint2 origin = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin, out = origin + lid.xy;
    if (all(out < g.p->extent)) groupPicture[i] = finalValue(g.picture.Load(int3(out, 0)).xyz);
    codes(origin, i);
}
