// engine.strands, first: which cells of the bodies somebody sees, from where a sky reaches them, and what of each lamp's own light does.
//
//   csOpen     of a few places in each body, which of kWays ways lead out past the scene's things
//   csSeen     of each cell with strands in it: whether light that it sends comes to the eye; and marks it and those beside it
//   csWanted   lists the marked ones: light is asked for these alone
//   csArgs     and says how many, and where the cells are
//   csFirst    of each such cell and a lamp, what of its light arrives there from beyond what is near (strands.h.slang's kNear)
//
// The solid that strands grow on is in their cells, so that which the scene holds is passed by: a ray goes on where it meets something in cells that are solid.
import palladion.gpu.push;
#include "shade.h.slang"
typedef DescriptorHandle<RaytracingAccelerationStructure> CastScene;

struct Push {
    StrandsHead* head;
    StrandsBody* bodies;
    StrandsWork* work;
    uint2* lists;                 // kListed for each body
    uint body, lamp;
    uint casts, which;            // whether anything stands in light's way; and 1 + the part of the shades' picture that is the lamp's, or 0: it casts none
    [MayBeNull] StrandShade* shades;  // engine.strands.shade's: none where no lamp casts
    float2 perTexel;              // of its picture
    DescriptorHandle<SamplerState> smooth;
    CastScene scene;
    DescriptorHandle<RWTexture2D<float4>> to;
    DescriptorHandle<Texture2D<float2>> shade;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

static const float kFills = 24.0;   // so many times what strands cover in a cell's length: where that is little they send next to nothing
static const float kSeen = 0.004;  // of the light that a cell sends: where less of it comes to the eye nobody sees it
BodyOf bodyIn(StrandsBody* b) { return bodyOf(b->head, b->look, b->cells, g.smooth); }

// Whether light comes along a way, in the scene, past all but the solid under the strands themselves.
bool openWay(StrandsBody* b, BodyOf c, float3 from, float3 way, float far) {
    if (g.casts == 0u) return true;
    const float half_ = 0.5 * c.cell * b->scale / goingOf(c.per, normalize(turned3(b->own, way))).many;
    float at = 0.0;
    [loop] for (uint k = 0; k < 4u; ++k) {
        RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
        RayDesc ray = { from, at, way, far };
        q.TraceRayInline(g.scene, RAY_FLAG_NONE, kOwnMoment, ray);
        q.Proceed();
        if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return true;
        const float hit = q.CommittedRayT();
        const float3 cell = inCells(c, mapped(b->own, from + way * hit));
        if (any(cell < c.least - 1.0) || any(cell > c.most + 1.0) || cellsAt(c, cell, CELLS_ALONG, 0u).w < 0.02 * kSolid) return false;
        at = hit + half_;
        if (at >= far) return true;
    }
    return true;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csOpen(uint3 t : SV_DispatchThreadID) {
    const uint probe = t.x / kStrandWays, k = t.x % kStrandWays;
    if (probe >= kProbes * kProbes * kProbes) return;
    StrandsBody* b = g.bodies + g.body;
    const BodyOf c = bodyIn(b);
    const uint3 p = uint3(probe % kProbes, probe / kProbes % kProbes, probe / (kProbes * kProbes));
    const float3 from = mapped(b->scene, fromCells(c, lerp(c.least, c.most, (float3(p) + 0.5) / float(kProbes))));
    StrandsWork* w = g.work + g.body;
    if (openWay(b, c, from, normalize(turned3(b->scene, g.head->ways[k].xyz)), 1e6)) InterlockedOr(w->open[2u * probe + (k >> 5)], 1u << (k & 31u));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSeen(uint3 t : SV_DispatchThreadID) {
    StrandsBody* b = g.bodies + g.body;
    if (t.x >= min(b->head->active, b->head->room)) return;
    const BodyOf c = bodyIn(b);
    const uint3 cell = cellOf(b->list[t.x]);
    const float3 at = float3(cell) + 0.5, p = fromCells(c, at);
    const float much = cellAt(c, at, 0u).all;
    if (much <= 1.001e-4) return;  // over cells.slang's activeAt: then all about it are listed too, and the light that is read between them is written
    // In the picture at any time while the shutter is open?
    const bool deep = g.head->perspective != 0.0;
    const float2 size = float2(g.head->width, g.head->height);
    const float r = 1.8 * c.cell * b->scale;
    bool in = false;
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) {
        const float3 q = mapped(b->picture[k], p);
        const float z = deep ? q.z : 1.0, px = r * b->pixel;
        in = in || (deep && abs(q.z) < 2.0 * r) || (q.z > 0.0 && all(q.xy > -px) && all(q.xy < size * z + px));
    }
    if (!in) return;
    if (through(c, at, deep ? normalize(b->eye - p) : b->eye, 1.5, 1e6) < kSeen) return;
    StrandsWork* w = g.work + g.body;
    const uint bit = bitOf(cell);
    InterlockedOr(w->seen[bit >> 2], max(uint(round(255.0 * (1.0 - exp(-kFills * much)))), 1u) << 8u * (bit & 3u));
    [loop] for (uint k = 0; k < 9u; ++k) {  // a row of three at a time
        const int y = int(cell.y) + int(k % 3u) - 1, z = int(cell.z) + int(k / 3u) - 1;
        if (y < 0 || z < 0 || y >= int(kGrid) || z >= int(kGrid)) continue;
        const uint from = bitOf(uint3(cell.x > 0u ? cell.x - 1u : 0u, uint(y), uint(z))), end = bitOf(uint3(min(cell.x + 1u, kGrid - 1u), uint(y), uint(z)));
        [loop] for (uint i = from; i <= end; ++i) InterlockedOr(w->beside[i >> 5], 1u << (i & 31u));
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csWanted(uint3 t : SV_DispatchThreadID) {
    StrandsBody* b = g.bodies + g.body;
    if (t.x >= min(b->head->active, b->head->room)) return;
    const uint cell = b->list[t.x], bit = bitOf(cellOf(cell));
    StrandsWork* w = g.work + g.body;
    if ((w->beside[bit >> 5] >> (bit & 31u) & 1u) == 0u) return;
    uint at;
    InterlockedAdd(w->wanted, 1u, at);
    g.lists[g.body * kListed + at] = uint2(cell, t.x);
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csArgs(uint3 t : SV_DispatchThreadID) {
    StrandsWork* w = g.work + t.x;
    w->groups[0] = (w->wanted + 63u) / 64u, w->groups[1] = 1u, w->groups[2] = 1u;
    const BodyHead h = *g.bodies[t.x].head;
    w->from = h.from, w->cell = h.cell, w->least = h.least, w->most = h.most, w->per = h.per;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csFirst(uint3 t : SV_DispatchThreadID) {
    StrandsBody* b = g.bodies + g.body;
    StrandsWork* w = g.work + g.body;
    if (t.x >= w->wanted) return;
    const BodyOf c = bodyIn(b);
    const uint3 cell = cellOf(g.lists[g.body * kListed + t.x].x);
    const float3 at = askedAt(c, cell), from = mapped(b->scene, fromCells(c, at));
    const StrandLamp l = g.head->lamp[g.lamp];
    const LampSeen s = lampSeen(l, from);
    float sum = 1.0;
    if (g.which != 0u) {
        // Through the body as the lamp's shade has it, from as far towards the lamp as what is near goes; and past the scene's things, from four places of the
        // lamp: two that lie across from each other, and the others where those don't agree.
        static const float2 places[4] = { float2(-0.5, -0.4), float2(0.4, 0.4), float2(0.5, -0.6), float2(-0.4, 0.6) };
        const Going to = goingOf(c.per, normalize(turned3(b->own, s.way)));
        const StrandShade shade = g.shades[g.body * kStrandLamps + g.lamp];
        const float3 row = fromCells(c, at + to.on * kNear);
        sum = pastShade(shade, row) ? through(c, at, normalize(turned3(b->own, s.way)), kNear, s.far * to.many / (c.cell * b->scale))
                                    : shadesAt(shade, g.shade, g.smooth, g.perTexel, g.which - 1u, row).y;
        uint open = 0u, asked = 0u;
        [loop] for (uint k = 0; k < 4u && sum > 1e-3 && (k < 2u || open == 1u || k == 3u); ++k) {
            float far;
            const float3 way = lampWay(l, s, places[k], far);
            open += openWay(b, c, from, way, far * 0.9999) ? 1u : 0u, ++asked;
        }
        sum = asked != 0u ? sum * float(open) / float(asked) : 0.0;
    }
    // csLamp lays what has come round beside it.
    g.to[lightTexel(cell, b->volumes + 2u * countbits(b->lamps & ((1u << g.lamp) - 1u)))] = float4(0.0, 0.0, 0.0, sum);
}
