// What is seen through one another and goes different ways while the shutter is open: each surface looked up by its own motion, from the fragments that
// the views kept (kept_sheets.slang). Included by shutter.slang, whose lookup it uses, for the PARTED tiles.
//
// A tile's motions are in groups (distinct.slang's together()): a surface that bends has many, and parts from nothing by itself. At a moment the groups
// are gone through one by one. Where what goes by one of them is now, was seen by the view about four pixels, and there each pixel's fragments of that
// group, which are those that none of another group's motions is nearer to, are one layer. So much of the layers as lies before what is solid at that
// moment is laid over it, the nearest first.
#include "kept_sheets.slang"

// What a fragment takes of the light behind it.
float letsNot(uint w) { return h2f(w >> 16u); }

struct Sheet {
    float near;  // 0: nothing goes by this motion there
    Layer layer;
};
// Of the tile's groups the one that a fragment goes by.
uint groupAmong(uint slot, uint n, uint groups, float2 v) {
    uint nearest = 0u;
    float best = 1e30;
    for (uint m = 0; m < n; ++m) {
        const float d = distance(v, unpacked(g.views[0].parted[slot].v[m]));
        if (d < best) best = d, nearest = m;
    }
    return groupOf(groups, nearest);
}
struct Sheets {
    ViewRef r;
    uint slot, n, groups;  // the motions'
    // Those of group m at a pixel, laid over each other; `v` is left with the way of the one that goes by it the most closely.
    Sheet at(int3 on, uint m, inout float2 v) {
        Sheet to = { 0.0, noLayer() };
        const float2 want = v;
        float best = 1e30;
        const uint tile = uint(on.y) / kTile * g.p->tiles.x + uint(on.x) / kTile, base = r.sheets[tile];
        if (base == 0u) {  // all of it goes one way there
            const float near = r.near1.Load(on).x;
            if (near <= 0.0) return to;
            const float2 its = r.motion1.Load(on);
            if (groupAmong(slot, n, groups, its) != m) return to;
            float4 display = float4(0);
            if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
            to.near = near, to.layer = layerOf(r.glass.Load(on), display), v = its;
            return to;
        }
        uint* sheets = r.sheets + (tileCount() + base - 1u);
        const uint head = sheets[(uint(on.y) % kTile) * kTile + uint(on.x) % kTile];
        for (uint k = 0; k < (head & 31u); ++k) {
            uint* sheet = sheets + kSheetHeads + kSheetWords * ((head >> 5u) + k);
            const float2 its = unpacked(sheet[0]);
            if (groupAmong(slot, n, groups, its) != m) continue;
            const float d = distance(its, want);
            if (d < best) best = d, v = its;
            const uint w = sheet[1];
            if (to.near == 0.0) to.near = h2f(w & 0xffffu);
            const float a = letsNot(w), share = to.layer.through * a;
            const float3 light = share * unpackLight(sheet[2]);
            if (isShown(sheet[2])) to.layer.ow.xyz += light;
            else to.layer.s += light, to.layer.ow.w += share;
            to.layer.through *= 1.0 - a;
        }
        return to;
    }
};
// The layer of what goes by group m when `f` intervals have gone since the view's instant. False: something solid hides the place in this view, or it is
// outside.
bool sheetAt(Sheets of, float2 at, float f, uint m, out Sheet to, out float2 place) {
    to = { 0.0, noLayer() };
    float2 v = unpacked(g.views[0].parted[of.slot].v[m]);
    place = at - f * v;
    // The tile's motions are some of many alike: from the first of the group's that leads to something go on by that of the thing itself.
    uint found = m;
    for (uint i = 0; i < 3u;) {
        const float2 from = at - f * v;
        float2 its = v;
        if (!inside(from) || of.at(clamped(from), m, its).near == 0.0) {
            if (i != 0u) break;
            for (++found; found < of.n && groupOf(of.groups, found) != m;) ++found;
            if (found >= of.n) break;
            v = unpacked(g.views[0].parted[of.slot].v[found]);
            continue;
        }
        const float2 on = at - f * its;
        const bool there = all(abs(on - from) < 0.25);
        place = on, v = its, ++i;
        if (there) break;
    }
    if (!inside(place)) return false;
    const Bilinear b = bilinear(place);
    Sheet each[4];
    float solid[4];
    for (uint j = 0; j < 4u; ++j) {
        const int3 on = int3((j & 1u) != 0u ? b.b.x : b.a.x, (j & 2u) != 0u ? b.b.y : b.a.y, 0);
        float2 its = v;
        each[j] = of.at(on, m, its), solid[j] = solidNear(of.r, on);
        to.near = max(to.near, each[j].near);
    }
    // Where something solid is before it a pixel says nothing of it, though it goes on behind.
    float sum = 0.0;
    Layer all_ = { float4(0), float3(0), 0.0 };
    for (uint j = 0; j < 4u; ++j) {
        if (each[j].near == 0.0 && (to.near == 0.0 ? wholeThere(of.r, int3((j & 1u) != 0u ? b.b.x : b.a.x, (j & 2u) != 0u ? b.b.y : b.a.y, 0)) : solid[j] > to.near)) continue;
        const float share = ((j & 1u) != 0u ? b.f.x : 1.0 - b.f.x) * ((j & 2u) != 0u ? b.f.y : 1.0 - b.f.y);
        sum += share;
        all_.ow += share * each[j].layer.ow, all_.s += share * each[j].layer.s, all_.through += share * each[j].layer.through;
    }
    if (sum <= 1e-3) return false;
    if (to.near != 0.0) to.layer = { all_.ow / sum, all_.s / sum, all_.through / sum };
    return true;
}
struct PackedSheet {
    float near;
    uint a, b, c, d;
    __init(Sheet s) {
        near = s.near, a = packHalf2(s.layer.ow.x, s.layer.ow.y), b = packHalf2(s.layer.ow.z, s.layer.ow.w), c = packHalf2(s.layer.s.x, s.layer.s.y), d = packHalf2(s.layer.s.z, s.layer.through);
    }
    Layer layer() {
        const float2 z = unpackHalf2(d);
        return { float4(unpackHalf2(a), unpackHalf2(b)), float3(unpackHalf2(c), z.x), z.y };
    }
};
// All that is seen through at `t`, which is of view k's part of the shutter, before the nearness `solid`, as one layer. Its nearness is the nearest one's,
// or 0 where there is none.
Layer partedAt(uint k, uint tile, float2 at, float t, float solid, out float near, out float2 place) {
    const uint slot = slotOf(k, 0, 0, tile);
    const ViewRef r = g.views[k], o = g.views[1u - k];
    const uint motions = min(g.views[0].parted[slot].n & 0xffu, kMost), groups = together(g.views[0].parted[slot].v, motions, g.p->parts);
    const Sheets here = { r, slot, motions, groups }, there = { o, slot, motions, groups };
    PackedSheet all_[kMost];
    uint n = 0u;
    near = 0.0, place = at;
    for (uint m = 0; m < motions; ++m) {
        if (groupOf(groups, m) != m) continue;
        Sheet of;
        float2 on;
        if (!sheetAt(here, at, past(r, t), m, of, on) && !sheetAt(there, at, past(o, t), m, of, on)) continue;
        if (of.near == 0.0 || behind(of.near, solid)) continue;
        if (of.near > near) near = of.near, place = on;
        uint to = n++;
        for (; to > 0u && all_[to - 1u].near < of.near; --to) all_[to] = all_[to - 1u];
        all_[to] = PackedSheet(of);
    }
    Layer sum = noLayer();
    for (uint i = 0; i < n; ++i) {
        const Layer l = all_[i].layer();
        sum.ow += sum.through * l.ow, sum.s += sum.through * l.s, sum.through *= l.through;
    }
    return sum;
}
