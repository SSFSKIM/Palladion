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
//
// The same work in lean kernels, for a comparison, with FOLD_STAGE defined; csFoldCodes follows either:
//   PICTURE  light, overlay and look in one kernel for a class, into a stored picture
//   LIGHT    csFoldStill and csFoldOne leave a pixel's mean light alone, and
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
#include "../view3d/moves.slang"
#include "../view3d/draw_code.slang"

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
    uint bands;         // csKindsFold's: the tiles that hold still or move as one are listed by bands of so many rows of tiles
    uint bandRows;
    float2 room;        // one over the size of the views' textures
};
struct OverlayRef { uint4* pixels; uint4* tiles; };
// Of the flags. BENT: a surface's way through the shutter bends (distinct.slang's Fit). SHOW: a tile's class and the length of
// its way instead of the picture, to count them.
static const uint OWN_MOTION = 1u << 16u, BENT = 1u << 17u, SHOW = 1u << 18u, UNTONED = 1u << 19u /* no view transform, for what that costs */;
struct FoldPush {
    float* tables;
    FoldParams* p;
    uint* queue;
    uint* kinds;
    Fit* fits;
    OverlayRef* overlays;
    DrawMotion* draws;
    uint flags;         // compose_step.slang's view transform in bits 8 to 15; OWN_MOTION: each pixel's motion, not the tile's record
    uint which;         // the queue; the band in bits 8 to 23
#if FOLD_STAGE == 0
    uint* bytes;
    uint2* cells;
#endif
#if FOLD_STAGE != LOOK
    DescriptorHandle<SamplerState> between;
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<Texture2DMS<float4>> shapes;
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
    groupPicture[i] = (g.flags & SHOW) != 0u ? float3(shown) : (g.flags & UNTONED) != 0u ? linear : finalValue(linear);
#endif
#endif
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldStill(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldStill<false>(gid, lid.xy, i); }
#if FOLD_STAGE == LIGHT
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldStillTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldStill<true>(gid, lid.xy, i); }
#endif
void foldStill<let two : bool>(uint3 gid, uint2 lid, uint i) {
    const uint tile = listed(gid.x);
    const uint2 origin = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin, out = origin + lid;
    if (all(out < g.p->extent)) {
        const Samples s = samplesOf(out + g.p->margin);
        Over o = { uint4(0u), false };
        if (!bare(origin)) o = overAt(out);
        float3 linear = float3(0);
        float4 ow = float4(0);
        float3 light = float3(0);
        if (o.varies) linear = stillOver(s, out, o.raw);
        else through(s, unpackOverlay(o.raw), ow, light);
        leave<two>(i, out, o.varies, linear, ow, light, o.raw, 0.0);
    }
#if FOLD_STAGE == 0
    codes(origin, i);
#endif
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
// Where a surface is at `t` of the shutter, from where the first view shows it, which stands at a quarter; the motion is over
// a half.
struct Way {
    float2 motion, bend;
    float2 at(float t) { const float u = t - 0.25; return 2.0 * u * motion + u * u * bend; }
};
// The mean of `n` moments of the part [from, to] of the shutter.
void lightDuring<let two : bool>(float2 at, Way way, float from, float to, uint n, out float4 ow, out float3 s) {
    ow = float4(0);
    s = float3(0);
    for (uint i = 0; i < n; ++i) {
        float4 c;
        float3 d;
        lightOf<two>(at - way.at(from + (to - from) * (float(i) + 0.5) / float(n)), c, d);
        ow += c;
        s += d;
    }
    ow /= float(n);
    s /= float(n);
}
void parted<let two : bool>(float4 c, inout float4 ow, inout float3 s) {
    if (two) return;
    s = c.xyz;
    ow = float4((1.0 - c.w) * background(), c.w);
}
// The same of reads through the hardware's filter, one a moment.
void readsDuring<let two : bool>(float2 at, Way way, uint n, out float4 ow, out float3 s) {
    float4 c = float4(0);
    s = float3(0);
    for (uint i = 0; i < n; ++i) {
        const float2 on = (at - way.at((float(i) + 0.5) / float(n))) * g.p->room;
        c += g.light.SampleLevel(g.between, on, 0.0);
        if (two) s += g.lightS.SampleLevel(g.between, on, 0.0).xyz;
    }
    ow = c / float(n);
    s /= float(n);
    parted<two>(ow, ow, s);
}
// The whole shutter at once: an image that moves along a way leaves in a pixel the image's integral along it, which is a
// fixed weight for each texel about the way. Along its longer side the way is two straight pieces, opening to middle and
// middle to close, and a column of texels has the weight that the cubic filter has when it goes along each, exactly; across,
// a column is read where the way passes it.
// The cubic filter's integral from 0 to x.
float integral(float x) {
    const float a = min(abs(x), 2.0);
    const float r = a < 1.0 ? a * (1.0 + a * a * (0.375 * a - 0.8333333)) : -0.16666667 + a * (2.0 + a * (-2.0 + a * (0.8333333 - 0.125 * a)));
    return x < 0.0 ? -r : r;
}
struct Piece {
    float low, high, at, slope;  // along the columns; the row where it is at `low`, and how that goes on
    __init(float2 a, float2 b) {
        const float2 from = a.x < b.x ? a : b, to = a.x < b.x ? b : a;
        const float way = to.x - from.x, least = 1.0 / 64.0, more = max(least - way, 0.0) * 0.5;
        slope = way > least ? (to.y - from.y) / way : 0.0;
        low = from.x - more, high = to.x + more;
        at = way > least ? from.y : 0.5 * (from.y + to.y);
    }
    float share(float column) { return 0.5 * (integral(high - column) - integral(low - column)) / (high - low); }
    float row(float column) { return at + slope * (clamp(column, low, high) - low); }
};
static const uint kColumns = 40u;
void columns<let two : bool, let filtered : bool>(float2 at, Way way, out float4 ow, out float3 s) {
    float2 a = at - 0.5 - way.at(0.0), m = at - 0.5 - way.at(0.5), b = at - 0.5 - way.at(1.0);
    const bool steep = abs(b.y - a.y) > abs(b.x - a.x);
    if (steep) a = a.yx, m = m.yx, b = b.yx;
    const Piece early = Piece(a, m), late = Piece(m, b);
    const int first = int(floor(min(early.low, late.low))) - 1, last = min(int(floor(max(early.high, late.high))) + 2, first + int(kColumns) - 1);
    float4 c = float4(0), low = float4(1e30), high = float4(-1e30);
    float3 d = float3(0), lowS = float3(1e30), highS = float3(-1e30);
    for (int k = first; k <= last; ++k) {
        const float column = float(k), w0 = early.share(column), w1 = late.share(column), w = w0 + w1;
        const float r0 = abs(w0), r1 = abs(w1), row = (r0 * early.row(column) + r1 * late.row(column)) / max(r0 + r1, 1e-6);
        if (filtered) {
            const float2 on = ((steep ? float2(row, column) : float2(column, row)) + 0.5) * g.p->room;
            const float4 x = g.light.SampleLevel(g.between, on, 0.0);
            c += w * x;
            low = min(low, x), high = max(high, x);
            if (two) {
                const float3 y = g.lightS.SampleLevel(g.between, on, 0.0).xyz;
                d += w * y;
                lowS = min(lowS, y), highS = max(highS, y);
            }
            continue;
        }
        const int r = int(floor(row));
        const float4 across = cubic(row - float(r));
        float4 x[4];
        float3 y[4];
        [ForceUnroll] for (int j = 0; j < 4; ++j) {
            const int2 xy = steep ? int2(r - 1 + j, k) : int2(k, r - 1 + j);
            const int3 on = int3(clamp(xy, int2(0), int2(g.p->size) - 1), 0);
            x[j] = g.light.Load(on);
            if (two) y[j] = g.lightS.Load(on).xyz;
        }
        const float4 lo = min(x[1], x[2]), hi = max(x[1], x[2]);
        c += w * clamp(across.x * x[0] + across.y * x[1] + across.z * x[2] + across.w * x[3], lo, hi);
        low = min(low, lo), high = max(high, hi);
        if (two) {
            const float3 loS = min(y[1], y[2]), hiS = max(y[1], y[2]);
            d += w * clamp(across.x * y[0] + across.y * y[1] + across.z * y[2] + across.w * y[3], loS, hiS);
            lowS = min(lowS, loS), highS = max(highS, hiS);
        }
    }
    ow = clamp(c, low, high);
    s = clamp(d, lowS, highS);
    parted<two>(ow, ow, s);
}
// Which of them: MOMENTS, 16 texels at each moment; READS, one filtered read a moment; COLUMNS, 4 texels a column; FILTERED,
// one filtered read a column; MIXED: FILTERED where the way is longer than kSharp px, COLUMNS where it is not.
// ONE_TEXEL: a single read, for what all else costs.
static const uint MOMENTS = 0u, READS = 1u, COLUMNS = 2u, FILTERED = 3u, MIXED = 4u, ONE_TEXEL = 5u;
static const float kSharp = 3.0;
void lightOver<let two : bool, let how : uint>(float2 at, Way way, uint n, out float4 ow, out float3 s) {
    if (how == ONE_TEXEL) {
        ow = g.light.Load(int3(int2(at - way.at(0.5)), 0));
        s = float3(0);
        if (two) s = g.lightS.Load(int3(int2(at - way.at(0.5)), 0)).xyz;
        parted<two>(ow, ow, s);
    } else if (how == READS) readsDuring<two>(at, way, n, ow, s);
    else if (how == COLUMNS) columns<two, false>(at, way, ow, s);
    else if (how == FILTERED) columns<two, true>(at, way, ow, s);
    else if (how == MIXED) {
        if (length(way.motion) * 2.0 > kSharp) columns<two, true>(at, way, ow, s);
        else columns<two, false>(at, way, ow, s);
    } else lightDuring<two>(at, way, 0.0, 1.0, n, ow, s);
}
// A pixel's own motion from its nearest sample, as view3d/motion.slang finds it.
float2 motionHere(int2 xy) {
    float code[4];
    uint draw[4];
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        code[k] = loadMS(g.raster, xy, int(k)).w;
        draw[k] = code[k] != 0.0 ? drawOf(code[k]) : ~0u;
    }
    float near = loadMS(g.depth, xy, 0);
    uint at = 0u;
    if (draw[1] != draw[0] || draw[2] != draw[0] || draw[3] != draw[0])
        for (uint k = 1; k < 4u; ++k) {
            const float z = loadMS(g.depth, xy, int(k));
            if (z > near) near = z, at = k;
        }
    if (draw[at] == ~0u) return float2(0);
    const DrawMotion d = g.draws[draw[at]];
    if (changes(d)) return shapeMotion(g.shapes, xy, code[at]);
    return motionOf(d, xy, near, 1.0);
}
void foldOne<let two : bool, let how : uint>(uint3 gid, uint2 lid, uint i) {
    const uint tile = listed(gid.x);
    const uint2 origin = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin, out = origin + lid;
    if (all(out < g.p->extent)) {
        const float2 at = float2(out + g.p->margin) + 0.5;
        const Way way = {(g.flags & OWN_MOTION) != 0u ? motionHere(int2(out + g.p->margin)) : fitted(g.fits[tile], lid), (g.flags & BENT) != 0u ? unpacked(g.fits[tile].bend) : float2(0)};
        const uint n = g.kinds[tile] & 0xffu;
        Over o = { uint4(0u), false };
        if (!bare(origin)) o = overAt(out);
        float3 linear = float3(0);
        float4 ow = float4(0);
        float3 s = float3(0);
        if (!o.varies) {
            // An opaque overlay shows nothing of it.
            if (unpackOverlay(o.raw).a != 1.0) lightOver<two, how>(at, way, n, ow, s);
        } else {
            const uint steps = g.p->overlays, each = (n + steps - 1u) / steps;
            uint4 raw = o.raw;
            float4 behind = float4(0);
            float3 light = float3(0);
            uint run = 0u;
            for (uint j = 0; j < steps; ++j) {
                lightDuring<two>(at, way, float(j) / float(steps), float(j + 1u) / float(steps), each, ow, s);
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
        leave<two>(i, out, o.varies, linear, ow, s, o.raw, (10.0 + min(8.0 * length(way.at(1.0) - way.at(0.0)), 200.0)) / 255.0);
    }
#if FOLD_STAGE == 0
    codes(origin, i);
#endif
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 0>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneReads(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 1>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneColumns(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 2>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneFiltered(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 3>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneMixed(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 4>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTexel(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<false, 5>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTwo(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 0>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTwoReads(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 1>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTwoColumns(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 2>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTwoFiltered(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 3>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTwoMixed(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 4>(gid, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFoldOneTwoTexel(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { foldOne<true, 5>(gid, lid.xy, i); }

#endif

#if FOLD_STAGE == LOOK
void look<let two : bool>(uint3 gid, uint2 lid) {
    const uint tile = listed(gid.x);
    const uint2 origin = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin, out = origin + lid;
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
    const uint tile = listed(gid.x);
    const uint2 origin = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin, out = origin + lid.xy;
    if (all(out < g.p->extent)) groupPicture[i] = (g.flags & SHOW) != 0u ? float3(1) : finalValue(g.light.Load(int3(out, 0)).xyz);
    codes(origin, i);
}
#endif
