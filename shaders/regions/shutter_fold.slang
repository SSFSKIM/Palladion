// TRIAL (docs/doperpowers/ledgers/2026-12-24-3d-picture-study-1-fold.md): the last step of a blurred frame from two views,
// one kernel for each class of its tiles, from what the raster left straight to the encoder's codes.
//
//   csFoldStill     nothing in the tile moves within the shutter: the raster's own samples, stored nowhere
//   csFoldShort     all that the tile can read moves as one and by few px: the group reads the pixels that its own need once, the
//                   first view's stored light or (Raw) the raster's samples, stored nowhere either, and each pixel looks its
//                   moments up there
//   csFoldOne       the same by any length: each pixel reads the stored light of the first view (view3d/motion.slang's csLight)
//   csFoldStillOver, csFoldOneOver   the same under an overlay, one or one a step
//   csFoldCodes     any other tile, whose picture shutter.slang's kernels have stored: its codes
//
// The tiles are shutter.slang's (csNeedFold, csKindsFold); the arithmetic is its own and compose_step.slang's, the codes are
// output_codes.slang's. A group is a tile and writes one cell of 16 x 16 (loop/row_cells.slang).
//
// The same work in lean kernels, for a comparison, with FOLD_STAGE defined; csFoldCodes follows either:
//   PICTURE  light, overlay and look in one kernel for a class, into a stored picture
//   LIGHT    those kernels leave a pixel's mean light alone, and
//   LOOK     csFoldLook lays the overlay over it and tone-maps, into the picture
#define PICTURE 1
#define LIGHT 2
#define LOOK 3
#ifndef FOLD_STAGE
#define FOLD_STAGE 0
#endif
#include "compose_step.slang"
#include "../common/palladion/msaa.slang"
#include "distinct.slang"
#include "../loop/output_codes.slang"
#include "../loop/row_cells.slang"

static const uint kTile = 16u, kKinds = 10u, kQueueHead = 4u * kKinds;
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
    uint bands;         // csKindsFold's: the tiles that hold still or move as one are listed by bands of so many rows of tiles
    uint bandRows;
    float2 room;        // one over the size of the views' textures
};
struct OverlayRef { uint4* pixels; uint4* tiles; };
// Of the flags. SHOW: a tile's class and the length of its way instead of the picture, to count them.
static const uint SHOW = 1u << 18u;
struct FoldPush {
    float* tables;
    FoldParams* p;
    uint* queue;
    uint* kinds;
    Fit* fits;
    OverlayRef* overlays;
    uint flags;         // compose_step.slang's view transform in bits 8 to 15
    uint which;         // the queue; the band in bits 8 to 23
#if FOLD_STAGE == 0
    uint* bytes;
    uint2* cells;
#endif
#if FOLD_STAGE != LOOK
    DescriptorHandle<SamplerState> between;
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<Texture2D<float4>> light;    // csFoldCodes': the picture
    DescriptorHandle<Texture2D<float4>> lightS;
#endif
#if FOLD_STAGE == PICTURE
    DescriptorHandle<RWTexture2D<float4>> picture;
#elif FOLD_STAGE == LIGHT
    DescriptorHandle<RWTexture2D<float4>> mean;
    DescriptorHandle<RWTexture2D<float4>> meanS;
#elif FOLD_STAGE == LOOK
    DescriptorHandle<Texture2D<float4>> mean;
    DescriptorHandle<Texture2D<float4>> meanS;
    DescriptorHandle<RWTexture2D<float4>> picture;
#endif
};
[[vk::push_constant]] ConstantBuffer<FoldPush> g;

// The tile of a group: what csKindsFold has listed.
uint listed(uint i) {
    const uint n = g.p->tiles.x * g.p->tiles.y, kind = g.which & 0xffu, band = g.which >> 8u;
    if (kind > 1u || g.p->bands == 0u) return g.queue[kQueueHead + kind * n + i];
    const uint from = kQueueHead + kKinds * n + 8u * g.p->bands;
    return g.queue[from + kind * n + band * g.p->bandRows * g.p->tiles.x + i];
}

#if FOLD_STAGE == 0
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

#endif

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
uint2 placeOf(uint tile) { return uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile; }  // in a view

static const float SEEN = -1.0;  // in the place of a coverage: the pixel is done
#if FOLD_STAGE != LOOK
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
// What a kernel leaves of a pixel, whose light is `ow` and `s` under one overlay, or, where that varies, seen as `linear`.
void leave<let two : bool>(uint i, uint2 out, bool seen, float3 linear, float4 ow, float3 s, uint4 raw, float shown) {
#if FOLD_STAGE == LIGHT
    if (seen) g.mean[out] = roundHalf4(float4(linear, SEEN));
    else if (two) { g.mean[out] = roundHalf4(ow); g.meanS[out] = roundHalf4(float4(s, 0)); }
    else g.mean[out] = roundHalf4(float4(s, ow.w));
#else
    if (!seen) linear = closeRun(ow, float4(s, 1), unpackOverlay(raw));
#if FOLD_STAGE == PICTURE
    g.picture[out] = roundHalf4(float4(linear, 1));
#elif FOLD_STAGE == 0
    groupPicture[i] = (g.flags & SHOW) != 0u ? float3(shown) : finalValue(linear);
#endif
#endif
}
void finish(uint2 origin, uint i) {
#if FOLD_STAGE == 0
    codes(origin, i);
#endif
}
void foldStill<let two : bool, let over : bool>(uint3 gid, uint2 lid, uint i) {
    const uint2 view = placeOf(listed(gid.x)), origin = view - g.p->margin, out = origin + lid;
    if (all(out < g.p->extent)) {
        const Samples s = samplesOf(view + lid);
        Over o = { uint4(0u), false };
        if (over) o = overAt(out);
        float3 linear = float3(0), light = float3(0);
        float4 ow = float4(0);
        if (over && o.varies) linear = stillOver(s, out, o.raw);
        else through(s, unpackOverlay(o.raw), ow, light);
        leave<two>(i, out, o.varies, linear, ow, light, o.raw, 0.0);
    }
    finish(origin, i);
}

// ---- what moves as one
// Where a surface is at `t` of the shutter, from where the first view shows it, which stands at a quarter; a motion is over
// a half.
float2 gone(float2 motion, float t) { return (2.0 * t - 0.5) * motion; }
float shownWay(float2 motion) { return (10.0 + min(16.0 * length(motion), 200.0)) / 255.0; }
void parted<let two : bool>(float4 c, inout float4 ow, inout float3 s) {
    if (two) return;
    s = c.xyz;
    ow = float4((1.0 - c.w) * background(), c.w);
}
float4 cubic(float f) {
    const float b = 1.0 - f;
    return float4(-0.5 * f * b * b, 1.0 + f * f * (1.5 * f - 2.5), 1.0 + b * b * (1.5 * b - 2.5), -0.5 * b * f * f);
}
// shutter.slang's lightOf: 16 texels, kept between the least and the most of the four about the place.
interface ITexels { float4 at(int2 xy); float3 atS(int2 xy); }
struct Stored : ITexels {
    int3 on(int2 xy) { return int3(clamp(xy, int2(0), int2(g.p->size) - 1), 0); }
    float4 at(int2 xy) { return g.light.Load(on(xy)); }
    float3 atS(int2 xy) { return g.lightS.Load(on(xy)).xyz; }
};
void lightOf<let two : bool, T : ITexels>(T from, float2 place, out float4 c, out float3 d) {
    const float2 p = place - 0.5, floor_ = floor(p);
    const int2 low_ = int2(floor_) - 1;
    const float4 x = cubic(p.x - floor_.x), y = cubic(p.y - floor_.y);
    c = float4(0);
    d = float3(0);
    float4 low = float4(1e30), high = float4(-1e30);
    float3 lowS = float3(1e30), highS = float3(-1e30);
    [ForceUnroll] for (uint j = 0; j < 16u; ++j) {
        const uint2 k = uint2(j & 3u, j >> 2u);
        const int2 xy = low_ + int2(k);
        const float w = x[k.x] * y[k.y];
        const bool about = j == 5u || j == 6u || j == 9u || j == 10u;
        const float4 a = from.at(xy);
        c += w * a;
        if (about) low = min(low, a), high = max(high, a);
        if (two) {
            const float3 b = from.atS(xy);
            d += w * b;
            if (about) lowS = min(lowS, b), highS = max(highS, b);
        }
    }
    c = clamp(c, low, high);
    if (two) d = clamp(d, lowS, highS);
}
// The mean of `n` moments of the part [from, to] of the shutter.
void lightDuring<let two : bool, T : ITexels>(T texels, float2 at, float2 motion, float from, float to, uint n, out float4 ow, out float3 s) {
    ow = float4(0);
    s = float3(0);
    for (uint i = 0; i < n; ++i) {
        float4 c;
        float3 d;
        lightOf<two, T>(texels, at - gone(motion, from + (to - from) * (float(i) + 0.5) / float(n)), c, d);
        ow += c;
        s += d;
    }
    ow /= float(n);
    s /= float(n);
    parted<two>(ow, ow, s);
}
// The same of reads through the hardware's filter, one a moment.
void readsDuring<let two : bool>(float2 at, float2 motion, uint n, out float4 ow, out float3 s) {
    ow = float4(0);
    s = float3(0);
    for (uint i = 0; i < n; ++i) {
        const float2 on = (at - gone(motion, (float(i) + 0.5) / float(n))) * g.p->room;
        ow += g.light.SampleLevel(g.between, on, 0.0);
        if (two) s += g.lightS.SampleLevel(g.between, on, 0.0).xyz;
    }
    ow /= float(n);
    s /= float(n);
    parted<two>(ow, ow, s);
}
// The whole shutter at once: an image that moves along a line leaves in a pixel the image's integral along it, which is a
// fixed weight for each texel about the line. Along its longer side a column of texels has the weight that the cubic filter
// has when it goes along the line, exactly; across, a column is read by the hardware's filter where the line passes it.
float integral(float x) {  // the cubic filter's, from 0 to x
    const float a = min(abs(x), 2.0);
    const float r = a < 1.0 ? a * (1.0 + a * a * (0.375 * a - 0.8333333)) : -0.16666667 + a * (2.0 + a * (-2.0 + a * (0.8333333 - 0.125 * a)));
    return x < 0.0 ? -r : r;
}
static const uint kColumns = 40u;
void columns<let two : bool>(float2 at, float2 motion, out float4 ow, out float3 s) {
    float2 a = at - 0.5 - gone(motion, 0.0), b = at - 0.5 - gone(motion, 1.0);
    const bool steep = abs(b.y - a.y) > abs(b.x - a.x);
    if (steep) a = a.yx, b = b.yx;
    if (a.x > b.x) { const float2 c = a; a = b; b = c; }
    const float way = b.x - a.x, least = 1.0 / 64.0, more = max(least - way, 0.0) * 0.5, slope = way > least ? (b.y - a.y) / way : 0.0;
    const float low = a.x - more, high = b.x + more, row = way > least ? a.y : 0.5 * (a.y + b.y), over = 1.0 / (high - low);
    const int first = int(floor(low)) - 1, last = min(int(floor(high)) + 2, first + int(kColumns) - 1);
    float before = integral(high - float(first)), begun = integral(low - float(first));
    float4 c = float4(0), least4 = float4(1e30), most4 = float4(-1e30);
    float3 d = float3(0), leastS = float3(1e30), mostS = float3(-1e30);
    for (int k = first; k <= last; ++k) {
        const float column = float(k), w = (integral(high - column) - integral(low - column)) * over;
        const float r = row + slope * (clamp(column, low, high) - low);
        const float2 on = ((steep ? float2(r, column) : float2(column, r)) + 0.5) * g.p->room;
        const float4 x = g.light.SampleLevel(g.between, on, 0.0);
        c += w * x;
        least4 = min(least4, x), most4 = max(most4, x);
        if (two) {
            const float3 y = g.lightS.SampleLevel(g.between, on, 0.0).xyz;
            d += w * y;
            leastS = min(leastS, y), mostS = max(mostS, y);
        }
    }
    ow = clamp(c, least4, most4);
    s = clamp(d, leastS, mostS);
    parted<two>(ow, ow, s);
}
// MOMENTS: 16 texels at each moment; READS: one filtered read a moment; FILTERED: one a column; ONE_TEXEL: a single read, for
// what all else costs.
static const uint MOMENTS = 0u, READS = 1u, FILTERED = 2u, ONE_TEXEL = 3u;
void foldOne<let two : bool, let how : uint, let over : bool>(uint3 gid, uint2 lid, uint i) {
    const uint tile = listed(gid.x);
    const uint2 view = placeOf(tile), origin = view - g.p->margin, out = origin + lid;
    if (all(out < g.p->extent)) {
        const float2 at = float2(view + lid) + 0.5, motion = fitted(g.fits[tile], lid);
        const uint n = g.kinds[tile] & 0xffu;
        const Stored stored = {};
        Over o = { uint4(0u), false };
        if (over) o = overAt(out);
        float3 linear = float3(0), s = float3(0);
        float4 ow = float4(0);
        if (over && o.varies) {
            const uint steps = g.p->overlays, each = (n + steps - 1u) / steps;
            uint4 raw = o.raw;
            float4 behind = float4(0);
            float3 light = float3(0);
            uint run = 0u;
            for (uint j = 0; j < steps; ++j) {
                lightDuring<two>(stored, at, motion, float(j) / float(steps), float(j + 1u) / float(steps), each, ow, s);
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
        } else if (!over || unpackOverlay(o.raw).a != 1.0) {  // an opaque overlay shows nothing of it
            if (how == ONE_TEXEL) {
                const int2 on = int2(at - gone(motion, 0.5));
                ow = stored.at(on);
                if (two) s = stored.atS(on);
                parted<two>(ow, ow, s);
            } else if (how == READS) readsDuring<two>(at, motion, n, ow, s);
            else if (how == FILTERED) columns<two>(at, motion, ow, s);
            else lightDuring<two>(stored, at, motion, 0.0, 1.0, n, ow, s);
        }
        leave<two>(i, out, o.varies, linear, ow, s, o.raw, shownWay(motion));
    }
    finish(origin, i);
}

// The pixels that a group's own read, once: for ways of shutter.slang's kReach px at most.
static const uint kSide = 32u;
groupshared uint2 region[kSide * kSide], regionS[kSide * kSide];
uint2 packed4(float4 c) { return uint2(packHalf2(c.x, c.y), packHalf2(c.z, c.w)); }
struct Region : ITexels {
    int2 low;
    uint across;
    uint on(int2 xy) { const uint2 k = uint2(xy - low); return min(k.y * across + k.x, kSide * kSide - 1u); }
    float4 at(int2 xy) { const uint2 w = region[on(xy)]; return float4(unpackHalf2(w.x), unpackHalf2(w.y)); }
    float3 atS(int2 xy) { const uint2 w = regionS[on(xy)]; return float3(unpackHalf2(w.x), unpackHalf2(w.y).x); }
};
void foldShort<let two : bool, let raw : bool>(uint3 gid, uint2 lid, uint i) {
    const uint tile = listed(gid.x);
    const uint2 view = placeOf(tile), origin = view - g.p->margin, out = origin + lid;
    const Fit fit = g.fits[tile];
    const uint n = g.kinds[tile] & 0xffu;
    // Between the first moment and the last.
    const float2 middle = unpacked(fit.middle), about = abs(unpacked(fit.across)) + abs(unpacked(fit.down));
    const float t = 0.5 / float(n);
    const float2 a = gone(middle - about, t), b = gone(middle + about, t), c = gone(middle - about, 1.0 - t), d = gone(middle + about, 1.0 - t);
    Region held;
    held.low = int2(floor(float2(view) - max(max(a, b), max(c, d)))) - 1;
    const uint2 size = min(uint2(int2(floor(float2(view + 15u) - min(min(a, b), min(c, d)))) + 3 - held.low), kSide);
    held.across = size.x;
    for (uint k = i; k < size.x * size.y; k += 256u) {
        const int2 xy = clamp(held.low + int2(k % size.x, k / size.x), int2(0), int2(g.p->size) - 1);
        if (raw) {
            const Samples s = samplesOf(uint2(xy));
            float4 ow;
            float3 light;
            through(s, unpackOverlay(uint4(0u)), ow, light);
            region[k] = packed4(two ? ow : float4(light, ow.w));
            if (two) regionS[k] = packed4(float4(light, 0));
        } else {
            region[k] = packed4(g.light.Load(int3(xy, 0)));
            if (two) regionS[k] = packed4(g.lightS.Load(int3(xy, 0)));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (all(out < g.p->extent)) {
        const float2 motion = fitted(fit, lid);
        float4 ow;
        float3 s;
        lightDuring<two>(held, float2(view + lid) + 0.5, motion, 0.0, 1.0, n, ow, s);
        leave<two>(i, out, false, float3(0), ow, s, uint4(0u), shownWay(motion));
    }
    finish(origin, i);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldStill(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldStill<false, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldStillOver(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldStill<false, true>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneMoments(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 0, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneReads(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 1, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneFiltered(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 2, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTexel(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 3, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneOver(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, MOMENTS, true>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldShort(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldShort<false, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldShortRaw(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldShort<false, true>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldStillTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldStill<true, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldStillOverTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldStill<true, true>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneMomentsTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 0, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneReadsTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 1, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneFilteredTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 2, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTexelTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 3, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneOverTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, MOMENTS, true>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldShortTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldShort<true, false>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldShortRawTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldShort<true, true>(gid, lid.xy, i); }
#endif

#if FOLD_STAGE == LOOK
void look<let two : bool>(uint3 gid, uint2 lid) {
    const uint2 origin = placeOf(listed(gid.x)) - g.p->margin, out = origin + lid;
    if (any(out >= g.p->extent)) return;
    float4 ow = g.mean.Load(int3(out, 0));
    float3 linear = ow.xyz;
    if (ow.w != SEEN) {
        float3 s = ow.xyz;
        if (two) s = g.meanS.Load(int3(out, 0)).xyz;
        else ow.xyz = (1.0 - ow.w) * background();
        linear = closeRun(ow, float4(s, 1), unpackOverlay(bare(origin) ? uint4(0u) : overlayOf(0u, out)));
    }
    g.picture[out] = roundHalf4(float4(linear, 1));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldLook(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { look<false>(gid, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldLookTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { look<true>(gid, lid.xy); }
#endif

#if FOLD_STAGE == 0
// ---- the rest
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldCodes(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint2 origin = placeOf(listed(gid.x)) - g.p->margin, out = origin + lid.xy;
    if (all(out < g.p->extent)) groupPicture[i] = (g.flags & SHOW) != 0u ? float3(float(230u + 2u * (g.which & 0xffu)) / 255.0) : finalValue(g.light.Load(int3(out, 0)).xyz);
    codes(origin, i);
}
#endif
