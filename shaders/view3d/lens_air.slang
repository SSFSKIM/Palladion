// engine.lens in a frame that has something in its air: the kernels of lens.slang that ask it (air.slang), by whatever a place meets, along the place's own
// line and at its own moment; and those that ask it for what is in focus, which goes to the pixels about it by how much its small disc covers of them and not
// by places. That is done before it goes, pixel by pixel of the view, as a mean over the lens and the shutter.
//
//   csReach              lens.slang's, by how fine the air of a tile is too
//   csAsk0Air to ..2Air  lens.slang's csAsk0 to csAsk2, for any frame with air
//   csAirOf              the air before each pixel's near part and before its far one, where that is in focus, by a few places each
//   csAirMean            the mean of those of 4 x 4 pixels, which are an even set, of what stands as far off
#define LENS_AIR
#include "lens.slang"

// How many places a pixel has there, as a power of two.
uint airOften(uint2 tile) {
    const AirTile its = airTileOf(tile);
    return !its.there || its.spreads <= 0.5 ? 0u : its.spreads <= 2.0 ? 1u : its.spreads <= 4.0 ? 2u : 3u;
}
// The tile of the picture that a tile of the view lies in, or the nearest one.
uint2 pictureTile(uint2 tile) { return uint2(clamp(int2(tile) - int(lens()->margin / kTile), int2(0), int2(tilesOfPicture()) - 1)); }
// Whether the pixel's part e is there and in focus: its disc and its pose.
bool partInFocus(uint e, int3 q, out float c, out uint set) {
    Refs* r = refs();
    const float4 d = r->discs.Load(q);
    const uint2 sets = r->sets.Load(q);
    c = e == 0u ? d.x : d.y; set = e == 0u ? sets.x : sets.y;
    return abs(c) < kSoft && (e == 0u ? d.z > kNone : d.z < 0.996 || d.x != d.y || sets.x != sets.y);
}
void keepAir(uint e, uint2 at, AirLaid a) {
    Written* w = written();
    const uint high = lens()->size.y;
    const bool shows = (refs()->panes & kAirShows) != 0u;
    const float4 first = float4(roundHalf3(a.sent), a.left), second = float4(a.plain, a.weight), third = float4(a.hides, a.open);
    if (e == 0u) { w->airOne0.Store(at, first); if (shows) { w->airOne0.Store(at + uint2(0u, high), second); w->airOne0.Store(at + uint2(0u, 2u * high), third); } }
    else { w->airOne1.Store(at, first); if (shows) { w->airOne1.Store(at + uint2(0u, high), second); w->airOne1.Store(at + uint2(0u, 2u * high), third); } }
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csAirOf(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID) {
    Refs* r = refs();
    Lens* p = lens();
    if (any(group.xy >= tilesOfView()) || (r->own + ownIndex(group.xy))->focus < 0.0 || any(i.xy >= p->size)) return;
    const uint often = airOften(pictureTile(group.xy)), n = 1u << often;
    const int3 q = int3(i.xy, 0);
    const float2 px = float2(i.xy) + 0.5;
    const uint2 e = (i.xy ^ uint2(i.y, 0u)) & 3u;
    const uint turn = (e.x & 1u) | (i.y & 1u) << 1u | (e.x & 2u) << 1u | (i.y & 2u) << 2u;
    [loop] for (uint part = 0; part < 2u; ++part) {
        float c;
        uint set;
        if (!partInFocus(part, q, c, set)) continue;
        const bool bend = bends(set), goes_ = !bend && posesIn(set) > 1u;
        float4 way = 0.0;
        if (bend && part == 0u) way = wayAt(i.xy, 0u);
        const float deep = p->depth.x + p->depth.y * (c / p->kr + p->focus);
        AirLaid all = {};
        const float by = 1.0 / float(n);
        [loop] for (uint k = 0; k < n; ++k) {
            const float4 place = often == 0u ? float4(0.0, 0.0, 0.5, 0.0) : p->where[0][often - 1u][n * turn + k];
            float2 on = px;  // where the thing is then, and how near
            float near = nearOf(c);
            if (bend) on += onWay(way.xy, way.zw, 2.0 * place.z - 1.0);
            else if (goes_) {
                const float3 then = goes(poseAt(rowsOf(r->posed), set, place.z), px, deep);
                on = then.xy;
                if (near > 0.0) near = max((then.z - p->depth.x) / p->depth.y, 1e-6 * p->focus);
            }
            const AirLaid a = airLaid(on, place, near);
            all.sent += by * a.sent; all.plain += by * a.plain; all.hides += by * a.hides;
            all.left += by * a.left; all.weight += by * a.weight; all.open += by * a.open;
        }
        keepAir(part, i.xy, all);
    }
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csAirMean(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID) {
    Refs* r = refs();
    Lens* p = lens();
    if (any(group.xy >= tilesOfView()) || (r->own + ownIndex(group.xy))->focus < 0.0 || any(i.xy >= p->size)) return;
    const uint often = airOften(pictureTile(group.xy));
    const int3 q = int3(i.xy, 0);
    const uint parts = (r->panes & kAirShows) != 0u ? 3u : 1u;
    [loop] for (uint part = 0; part < 2u; ++part) {
        float c;
        uint set;
        if (!partInFocus(part, q, c, set)) continue;
        const float near = nearOf(c), within = 0.1 * near + 1e-4 * p->focus;
        const DescriptorHandle<Texture2D<float4>> from = part == 0u ? r->airOne0 : r->airOne1;
        float4 sum[3] = { float4(0), float4(0), float4(0) };
        float all = 0.0;
        [loop] for (uint k = 0; k < (often == 0u ? 1u : 16u); ++k) {
            const int3 on = often == 0u ? q : int3(q.xy + int2(k & 3u, k >> 2u) - 2, 0);
            float its;
            uint whose;
            if (any(on.xy < 0) || any(on.xy >= int2(p->size)) || !partInFocus(part, on, its, whose)) continue;
            const float off = (nearOf(its) - near) / within, w = exp(-off * off);
            if (w < 0.01) continue;
            for (uint j = 0; j < parts; ++j) sum[j] += w * from.Load(on + int3(0, int(j * p->size.y), 0));
            all += w;
        }
        for (uint j = 0; j < parts; ++j) {
            const uint2 to = i.xy + uint2(0u, j * p->size.y);
            if (part == 0u) written()->air0.Store(to, sum[j] / all); else written()->air1.Store(to, sum[j] / all);
        }
    }
}
