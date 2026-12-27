//! targets spirv
// How far each lamp's share goes to either side of its mean within the shutter, and for how much of it the share goes from its least to
// its greatest (goes_by.slang has the words); the mean itself is what the shares hold
// (shadows.h, engine.lamp_changes). Who shows colours of his own for so much light needs it: the picture is the mean of those
// colours and not the colour of the mean, and under a shadow that goes by fast the mean is a light that was never there.
//
//   csChanging  the surfaces that answer light, of which something that moves may take a part of a lamp: their share is
//               neither all nor nothing, and the way to the lamp goes by the box that what moves lies in, or they move themselves
//   csChanges   each of those: the share at every moment, by the same points of the lamp, so that a shadow that stands still has
//               no change at all
import palladion.gpu.push;
#define MOVES
#include "trace.slang"
#include "arrives.slang"
#include "goes_by.slang"

struct Moving { float3 low; float pad0; float3 high; float pad1; };  // after the frame's values
struct Push {
    ShadowFrame* frame;
    uint* list;          // kOwnHead words, and two a surface
    uint2* rest;         // what is written of pixels' other surfaces
    uint* shares;        // what arrives: engine.lamp_shares' two
    uint4* others;       // Surfaces::rest
    [MayBeNull] uint* copies;  // the product of engine.copies, where copies move
    DescriptorHandle<RWTexture2D<uint2>> first;
    DescriptorHandle<Texture2D<uint>> firstShares;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    CastScene scene, glass;
    uint sharesRoom, moving;  // records of `shares`; bytes from `frame` to Moving
};
[[vk::push_constant]] ConstantBuffer<Push> gChanges;
uint* copies() { return gChanges.copies; }
#ifdef SHADED  // csChanges once more, where shaders say what some things let by (rays/asks.slang)
ShadowFrame* frame() { return (ShadowFrame*)((RayAsks*)gChanges.frame)->values; }
#else
ShadowFrame* frame() { return gChanges.frame; }
#endif
static const uint kAsked = 16u, kFirst = 0x1824u;  // points of a lamp at each moment; and a bit for each of the four that are asked first

bool passes(Moving m, float3 from, float3 way, float far) {
    const float3 slope = select(abs(way) < 1e-12, float3(1e-12), way);
    const float3 a = (m.low - from) / slope, b = (m.high - from) / slope, near = min(a, b), beyond = max(a, b);
    return max(max(near.x, near.y), max(near.z, 0.0)) <= min(min(beyond.x, beyond.y), min(beyond.z, far));
}
Surface surfaceOf(int2 p, uint k, uint more) {
    if (k == 0u) return unpackSurface(gChanges.k.Load(int3(p, 0)), gChanges.s.Load(int3(p, 0)), kFirstSurface);
    const uint4 r = gChanges.others[more + k - 1u];
    return unpackSurface(r.xy, r.zw, more + k - 1u);
}

#ifndef SHADED
groupshared uint groupRest;
[shader("compute")]
[numthreads(8, 8, 1)]
void csChanging(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    ShadowFrame* f = frame();
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) gChanges.list[1] = gChanges.list[2] = 1u, gChanges.list[kOwnGiven] = f->list, gChanges.list[kOwnGiven + 1u] = f->room;
    if (all(id.xy < uint2(f->camera.width, f->camera.height))) {
        const int2 p = int2(id.xy);
        gChanges.first.Store(p, uint2(0u));
        const Moving moving = *(Moving*)(uint64_t(f) + uint64_t(gChanges.moving));
        const uint count = gChanges.k.Load(int3(p, 0)).y >> 28, more = count > 1u ? gChanges.more.Load(int3(p, 0)) : 0u;
        if (count > 1u) InterlockedMax(groupRest, more + count - 1u);
        for (uint k = 0u; k < count; ++k) {
            const Surface s = surfaceOf(p, k, more);
            if (k != 0u && s.index < f->room) gChanges.rest[s.index] = 0u;
            if (!s.lit || !answersLight(f, s)) continue;
            const uint word = k == 0u ? gChanges.firstShares.Load(int3(p, 0)) : s.index < gChanges.sharesRoom ? gChanges.shares[s.index] : ~0u;
            const Spot spot = spotOf(f, id.xy, s);
            uint lamps = 0u;
            const uint mine = lightsOf(f, s.triangle);
            for (uint j = 0u; j < f->lamps; ++j) {
                const uint share = word >> (10u * j) & 1023u;
                if ((mine >> j & 1u) == 0u || share < 5u || share > 1018u || !everFaces(f, j, spot)) continue;
                const CastLamp l = f->lamp[j];
                const bool sun = l.kind == kCastSun;
                // One way to the lamp's middle, and the box as much wider as the lamp is seen from there: a panel by its corners.
                const float wide = max(l.halfU, l.halfV);
                const bool panel = l.kind != kCastSun && l.kind != kCastBall;
                const float3 reach = sun ? float3(wide * length(max(abs(moving.low - spot.at), abs(moving.high - spot.at)))) : panel ? abs(l.u) * l.halfU + abs(l.v) * l.halfV : float3(wide);
                Moving wider = moving;
                wider.low -= reach, wider.high += reach;
                if (spot.mover != 0u || spot.only < kMoments || f->turning != 0u || passes(wider, spot.at, sun ? -l.away : l.at - spot.at, sun ? 1e30 : 1.0)) lamps |= 1u << j;
            }
            if (lamps == 0u) continue;
            uint place;
            InterlockedAdd(gChanges.list[kOwnCount], 1u, place);
            if (place >= f->list) continue;  // the frame is drawn again
            gChanges.list[kOwnHead + 2u * place] = id.x | id.y << 16, gChanges.list[kOwnHead + 2u * place + 1u] = k | lamps << 2;
            if ((place & 63u) == 0u) InterlockedAdd(gChanges.list[0], 1u);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(gChanges.list[kOwnRest], groupRest);
}
#endif

// Points over a lamp that are even where they are few: a spiral over a disc, a lattice over a square. `own`: a pixel's, 0 to 1, by which they
// are turned or shifted: what sixteen can't tell of a slow change, a pixel's neighbours do (painted_points.slang, variedAt).
float2 pointOn(uint kind, uint k, float own) {
    const float part = (float(k) + .5) / float(kAsked);
    if (kind != kCastSun && kind != kCastBall) return float2(frac(part + own * .754877666), frac(float(k) * .618033989 + own)) * 2.0 - 1.0;
    float2 turn;
    sincos(float(k) * 2.39996323 + own * 6.28318531, turn.y, turn.x);
    return turn * sqrt(part);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csChanges(uint3 id : SV_DispatchThreadID) {
#ifdef SHADED
    sAsks = (RayAsks*)gChanges.frame;
#endif
    ShadowFrame* f = frame();
    if (id.x >= min(gChanges.list[kOwnCount], f->list)) return;
    const uint at = gChanges.list[kOwnHead + 2u * id.x], what = gChanges.list[kOwnHead + 2u * id.x + 1u], k = what & 3u;
    const uint2 px = uint2(at & 0xffffu, at >> 16);
    const int2 p = int2(px);
    const Surface s = surfaceOf(p, k, k != 0u ? gChanges.more.Load(int3(p, 0)) : 0u);
    const Spot spot = spotOf(f, px, s);
    const float own = frac(dot(float2(px), float2(.754877666, .569840291)));
    uint2 word = 0u;
    for (uint j = 0u; j < f->lamps; ++j) {
        if ((what >> (2u + j) & 1u) == 0u) continue;
#ifdef SHADED
        sWaits = false;
#endif
        // Four points tell whether much goes past. Of what hardly does they say a quarter here and nothing there, right in the mean of
        // some pixels (painted_points.slang, Goes), and that it goes evenly; of what does all sixteen say how.
        float arrived[kMoments], sent[kMoments];
        for (uint m = 0u; m < kMoments; ++m) arrived[m] = sent[m] = 0.0;
        float low, high, moments, sum, squares;
        for (uint part = 0u; part < 2u; ++part) {
            low = 1.0, high = moments = sum = squares = 0.0;
            for (uint m = 0u; m < kMoments; ++m) {
                Asked o = {};
                for (uint n = 0u; n < kAsked; ++n) {
                    if ((kFirst >> n & 1u) != 1u - part) continue;
                    CastPoint a = {};
                    a.lamp = pointOn(f->lamp[j].kind, n, own), a.moment = (float(m) + .5) / float(kMoments);
#ifdef SHADED
                    asking(id.x, j, kNodeLamps, m * kAsked + n, kMoments * kAsked);
#endif
                    ask<Asks::Both, false>(gChanges.scene, gChanges.glass, f, j, spot, a, o);
                }
                arrived[m] += o.arrived, sent[m] += o.sent;
                if (sent[m] <= 0.0) continue;
                const float share = arrived[m] / sent[m];
                low = min(low, share), high = max(high, share), moments += 1.0, sum += share, squares += share * share;
            }
#ifdef SHADED
            if (writesAsks() && sWaits) continue;  // what is not known yet may be much
#endif
            if (high - low < .4) break;
        }
        const float more = high - low;
        if (more <= .02) continue;
        // Of a share that goes evenly from the least to the greatest the mean of (share - least) (greatest - share) is a sixth of the
        // square of the whole way; while it stands at either it is nothing.
        const float mean = sum / moments, turning = more < .4 ? 1.0 : saturate(6.0 * ((low + high) * mean - squares / moments - low * high) / (more * more));
        const GoesBy by = { mean - low, high - mean, turning, more >= .5 && low <= .02, more >= .5 && high >= .98 };
        word |= packed(by, j);
    }
#ifdef SHADED
    if (writesAsks()) return;
#endif
    if (k == 0u) gChanges.first.Store(p, word);
    else if (s.index < f->room) gChanges.rest[s.index] = word;
}
