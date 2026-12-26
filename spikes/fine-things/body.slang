// A body made of very many thin things, as cells in its own space: how much of it there is and which way it lies, and for each
// lamp what of its light arrives there by itself and what has come round from strand to strand.
//
// Strands scatter light round them on the cone on which it came: a strand turns light about itself and hardly along itself. So
// what a lamp's light becomes in a body is kept as lying on that cone: how much, from which side, how far it has spread.
#pragma once
#include "base.slang"

struct Grid { float3 from; float cell; uint3 size; uint levels; };
ConstantBuffer<Grid> gGrid;
SamplerState gLinear;

// ---- the look's table -----------------------------------------------------------------------------------------------
static const uint kCos = 33u, kTurns = 129u;
struct LookCell { float w0, w1, w2, m1, m2; };
struct LookRow {
    // Of the parts 0 to 2: what each sends back, and the means of the cosine of the turn, once and twice; with the loss' lengths.
    float3 all, once, twice;
    float2 inside;
    float3 rest;
};
RWStructuredBuffer<LookCell> gLookOut;
RWStructuredBuffer<LookRow> gRowOut;
StructuredBuffer<LookCell> gLook;
StructuredBuffer<LookRow> gRow;

[shader("compute")]
[numthreads(8, 1, 1)]
void csLook(uint3 t : SV_DispatchThreadID) {
    if (t.x >= kTurns || t.y >= kCos) return;
    const StrandCell c = strandCell(strandOf(g.roughness, g.tilt, g.specular), max(float(t.y) / float(kCos - 1u), 1e-3), PI * float(t.x) / float(kTurns - 1u));
    LookCell o = { c.about.x, c.about.y, c.about.z, c.inside.x, c.inside.y };
    gLookOut[t.y * kTurns + t.x] = o;
}
[shader("compute")]
[numthreads(1, 1, 1)]
void csRows(uint3 t : SV_DispatchThreadID) {
    if (t.x >= kCos) return;
    LookRow o = (LookRow)0;
    const StrandCell c = strandCell(strandOf(g.roughness, g.tilt, g.specular), max(float(t.x) / float(kCos - 1u), 1e-3), 0.0);
    for (uint k = 0; k < kTurns; ++k) {
        const LookCell x = gLook[t.x * kTurns + k];
        const float3 w = float3(x.w0, x.w1, x.w2) * ((k == 0u || k + 1u == kTurns ? 1.0 : 2.0) * PI / float(kTurns - 1u));
        const float a = PI * float(k) / float(kTurns - 1u);
        o.all += w, o.once += w * cos(a), o.twice += w * cos(2.0 * a), o.inside += w.yz * float2(x.m1, x.m2);
    }
    o.inside /= max(o.all.yz, 1e-20), o.rest = c.rest;
    gRowOut[t.x] = o;
}
LookRow rowAt(float cosine) {
    const float x = saturate(cosine) * float(kCos - 1u), i = min(floor(x), float(kCos - 2u)), f = x - i;
    const LookRow a = gRow[uint(i)], b = gRow[uint(i) + 1u];
    LookRow o = { lerp(a.all, b.all, f), lerp(a.once, b.once, f), lerp(a.twice, b.twice, f), lerp(a.inside, b.inside, f), lerp(a.rest, b.rest, f) };
    return o;
}
float3 restOf(float3 rest, float3 loss) {
    const float3 through = exp(-loss * rest.y / 3.0);
    return rest.x * through * through * through * (1.0 - rest.z) / (1.0 - rest.z * through);
}
// What each part sends back of an even light, by channel; and of light whose turn from the eye has the cosine's mean `once`
struct Parts4 { float3 of[4]; };
Parts4 partsOf(LookRow r, float3 loss, float cosTurn, float twice) {
    Parts4 o;
    const float3 a = max(r.all + 2.0 * r.once * cosTurn + 2.0 * r.twice * twice, 0.0);
    o.of[0] = a.x, o.of[1] = a.y * exp(-loss * r.inside.x), o.of[2] = a.z * exp(-loss * r.inside.y), o.of[3] = restOf(r.rest, loss);
    return o;
}

// ---- the cells -----------------------------------------------------------------------------------------------------
static const uint kKept = 9u;  // numbers added up in each cell: area by way (6), colour (3)
RWStructuredBuffer<Atomic<int>> gAdd;
StructuredBuffer<int> gAdded;
RWTexture3D<float4> gOutA, gOutB, gOutC;
Texture3D<float4> gA, gB, gC;  // density by way: xx yy zz (its sum the whole); xy xz yz; the colour, times the density
float unitOf() { return 65536.0; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csSplat(uint3 t : SV_DispatchThreadID) {
    const uint pieces = g.points - 1u;
    const uint i = t.x + g.row;
    if (i >= g.strands * pieces) return;
    const uint s = i / pieces, k = i % pieces;
    const float4 a = gP[s * g.points + k], b = gP[s * g.points + k + 1u];
    const float3 u = b.xyz - a.xyz;
    const float size = length(u);
    if (size <= 0.0) return;
    const float3 way = u / size;
    const uint parts = clamp(uint(ceil(size / (.5 * gGrid.cell))), 1u, 16u);
    for (uint j = 0; j < parts; ++j) {
        const float f = (float(j) + .5) / float(parts);
        const float area = 2.0 * lerp(a.w, b.w, f) * size / float(parts) / (gGrid.cell * gGrid.cell) * unitOf();  // of a cell's face
        const float3 colour = colourAt(s, (float(k) + f) / float(pieces));
        const float3 at = (a.xyz + u * f - gGrid.from) / gGrid.cell - .5, low = floor(at), in = at - low;
        float v[kKept] = { way.x * way.x, way.y * way.y, way.z * way.z, way.x * way.y, way.x * way.z, way.y * way.z, colour.x, colour.y, colour.z };
        for (uint c = 0; c < 8u; ++c) {
            const uint3 up = uint3(c, c >> 1, c >> 2) & 1u, cell = uint3(low) + up;
            if (any(cell >= gGrid.size)) continue;
            const float3 w = select(up != 0u, in, 1.0 - in);
            const float share = area * w.x * w.y * w.z;
            const uint at0 = (cell.x + gGrid.size.x * (cell.y + gGrid.size.y * cell.z)) * kKept;
            for (uint n = 0; n < kKept; ++n) gAdd[at0 + n].add(int(round(v[n] * share)));
        }
    }
}
[shader("compute")]
[numthreads(4, 4, 4)]
void csCells(uint3 t : SV_DispatchThreadID) {
    if (any(t >= gGrid.size)) return;
    const uint at = (t.x + gGrid.size.x * (t.y + gGrid.size.y * t.z)) * kKept;
    float v[kKept];
    for (uint n = 0; n < kKept; ++n) v[n] = float(gAdded[at + n]) / unitOf();  // the share of a cell's face that is covered, looking across the strands
    gOutA[t] = float4(v[0], v[1], v[2], 0.0);
    gOutB[t] = float4(v[3], v[4], v[5], 0.0);
    gOutC[t] = float4(v[6], v[7], v[8], 0.0);
}
Texture3D<float4> gFrom;
RWTexture3D<float4> gTo;
[shader("compute")]
[numthreads(4, 4, 4)]
void csHalf(uint3 t : SV_DispatchThreadID) {
    uint3 size;
    gTo.GetDimensions(size.x, size.y, size.z);
    if (any(t >= size)) return;
    uint3 whole;
    uint levels;
    gFrom.GetDimensions(0, whole.x, whole.y, whole.z, levels);
    gTo[t] = gFrom.SampleLevel(gLinear, (float3(t) + .5) / float3(size), 0);
}

struct Cell {
    float3 xx, xy;    // the density by way, to the unit of a cell's length
    float all;
    float3 colour;
};
Cell cellAt(float3 p, float level) {
    const float3 at = (p - gGrid.from) / (gGrid.cell * float3(gGrid.size));
    Cell o;
    o.xx = gA.SampleLevel(gLinear, at, level).xyz, o.xy = gB.SampleLevel(gLinear, at, level).xyz;
    o.all = o.xx.x + o.xx.y + o.xx.z, o.colour = 0.0;
    return o;
}
float form(Cell c, float3 a, float3 b) {  // the mean over the strands there of (a . t)(b . t), times the density
    return c.xx.x * a.x * b.x + c.xx.y * a.y * b.y + c.xx.z * a.z * b.z + c.xy.x * (a.x * b.y + a.y * b.x) + c.xy.y * (a.x * b.z + a.z * b.x) + c.xy.z * (a.y * b.z + a.z * b.y);
}
// How much of a cell's face strands cover along a way, before they hide one another.
float covers(Cell c, float3 way) { return sqrt(max(c.all * (c.all - form(c, way, way)), 0.0)); }
bool within(float3 p) { return all(p > gGrid.from) && all(p < gGrid.from + gGrid.cell * float3(gGrid.size)); }
float leaves(float3 p, float3 d) {  // how far till it leaves the cells
    const float3 i = 1.0 / select(abs(d) < 1e-9, 1e-9, d), a = (gGrid.from - p) * i, b = (gGrid.from + gGrid.cell * float3(gGrid.size) - p) * i, m = max(a, b);
    return min(m.x, min(m.y, m.z));
}
// What of light along `d` from `p` gets there through the strands: steps of a cell, then longer ones over coarser cells.
float through(float3 p, float3 d, float from, float far) {
    const float end = min(far, leaves(p, d));
    float at = from * gGrid.cell, step = gGrid.cell, sum = 0.0;
    for (uint k = 0; k < 40u && at < end && sum < 12.0; ++k) {
        const float now = min(step, end - at), level = max(log2(step / gGrid.cell), 0.0);
        sum += covers(cellAt(p + d * (at + .5 * now), level), d) * now / gGrid.cell;
        at += now, step = min(max(gGrid.cell, .12 * at), 6.0 * gGrid.cell);
    }
    return exp(-sum);
}

// ---- the light in them ----------------------------------------------------------------------------------------------
// By lamp, and last the sky: L: what has come round, by channel, and what of the lamp's own light arrives. D: the mean of its ways,
// and of the square of their part along the strands.
StructuredBuffer<uint> gList;         // cells with something near, x | y << 10 | z << 20
RWStructuredBuffer<uint> gListOut;
RWStructuredBuffer<Atomic<uint>> gCount;
RWTexture3D<float4> gLightOut, gWayOut;
Texture3D<float4> gLight[4], gWay[4];
Texture3D<float4> gLightIn, gWayIn;   // the lamp's own, of the round before

[shader("compute")]
[numthreads(4, 4, 4)]
void csList(uint3 t : SV_DispatchThreadID) {
    if (any(t >= gGrid.size)) return;
    float any_ = 0.0;
    for (int z = -1; z <= 1; ++z) for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const int3 at = int3(t) + int3(x, y, z);
        if (all(at >= 0) && all(at < int3(gGrid.size))) { const float3 a = gA[uint3(at)].xyz; any_ += a.x + a.y + a.z; }
    }
    if (any_ > 1e-4) gListOut[gCount[0].add(1u)] = t.x | t.y << 10 | t.z << 20;
}
float3 middleOf(uint3 cell) { return gGrid.from + (float3(cell) + .5) * gGrid.cell; }
// The way to a place of a lamp and the light from there.
float3 lampFrom(Lamp l, float3 at, float2 of, out float3 brought, out float far) {
    far = 1e6, brought = l.light;
    if (l.kind != 2u) return l.at;
    const float3 to = l.at + l.x * (2.0 * of.x - 1.0) + l.y * (2.0 * of.y - 1.0) - at, n = cross(l.x, l.y);
    far = length(to);
    brought = l.light * (4.0 * max(-dot(to, n), 0.0) / (far * far * far));
    return to / far;
}
bool open(float3 o, float3 d, float far) {  // past the solids
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE> q;
    RayDesc ray = { o, 0.0, d, far * .9999 };
    q.TraceRayInline(gScene, RAY_FLAG_NONE, 1, ray);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_NOTHING;
}
static const float2 kPlaces[4] = { float2(.25, .3), float2(.75, .2), float2(.3, .8), float2(.7, .7) };
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const uint w = gList[t.x + g.row];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 p = middleOf(cell);
    const Lamp l = gLamps[g.part];
    float arrives = 0.0;
    for (uint k = 0; k < 4u; ++k) {
        float3 brought;
        float far;
        const float3 to = lampFrom(l, p, kPlaces[k], brought, far);
        if (l.casts == 0u) arrives += .25;
        else if (open(p, to, far)) arrives += .25 * through(p, to, 0.0, far);
    }
    gLightOut[cell] = float4(0, 0, 0, arrives);
    gWayOut[cell] = 0.0;
}

// The means of a light that is held so, at a strand: its middle and spread along it, its side.
struct Held { float3 much, side; float middle, spread; };
Held heldAt(float4 light, float4 way, float3 t) {
    Held o;
    o.much = light.rgb;
    o.middle = clamp(dot(way.xyz, t), -.98, .98);
    const float square = clamp(way.w, 0.0, 1.0);
    o.spread = clamp(square - o.middle * o.middle, 0.0, .3333);
    o.side = (way.xyz - t * dot(way.xyz, t)) * rsqrt(max(1.0 - square, .02));
    return o;
}

struct Meets { float far; bool any; float3 normal; };
Meets solid(float3 o, float3 d, float far) {
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    RayDesc ray = { o, 0.0, d, far };
    q.TraceRayInline(gScene, RAY_FLAG_NONE, 1, ray);
    q.Proceed();
    Meets m = { far, false, 0.0 };
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        const uint3 f = gF[q.CommittedPrimitiveIndex()];
        m.far = q.CommittedRayT(), m.any = true, m.normal = normalize(cross(gV[f.y] - gV[f.x], gV[f.z] - gV[f.x]));
        if (dot(m.normal, d) > 0.0) m.normal = -m.normal;
    }
    return m;
}
// One more round from strand to strand, for a lamp: each cell asks along its strands' cone for what the others send it.
static const uint kRing = 12u;
static const float kOff[12] = { -.12, .55, -.38, .08, -.75, .28, .0, -.22, .42, -.05, .18, -.5 };  // of the spread along
[shader("compute")]
[numthreads(64, 1, 1)]
void csRound(uint3 t3 : SV_DispatchThreadID) {
    if (t3.x >= g.rows) return;
    const uint w = gList[t3.x + g.row];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 p = middleOf(cell);
    const bool sky = g.part >= g.lamps;
    Lamp l = (Lamp)0;
    float3 lit = 0.0, to = float3(0, 0, 1);
    if (!sky) {
        l = gLamps[g.part];
        float far;
        to = lampFrom(l, p, .5, lit, far);
    }
    const Cell c = cellAt(p, 0.0);
    // The strands' main way here: the longest axis of the cell's sum.
    float3 t = float3(.37, .51, .77);
    for (uint k = 0; k < 6u; ++k) {
        t = float3(c.xx.x * t.x + c.xy.x * t.y + c.xy.y * t.z, c.xy.x * t.x + c.xx.y * t.y + c.xy.z * t.z, c.xy.y * t.x + c.xy.z * t.y + c.xx.z * t.z);
        t = t * rsqrt(max(dot(t, t), 1e-30));
    }
    if (c.all <= 1e-6) t = to;
    const float3x3 ax = axesOf(t);
    const float middle = dot(to, t);
    const Strand look = strandOf(g.roughness, g.tilt, g.specular);
    const float wide = sqrt(look.along.x) * 1.2;
    float3 much = 0.0;
    float4 ways = 0.0;
    float sum = 0.0;
    const uint n = sky ? 24u : kRing;
    for (uint k = 0; k < n; ++k) {
        float3 d;
        if (sky) {
            const float z = 1.0 - (2.0 * float(k) + 1.0) / float(n), a = 2.399963 * float(k), s = sqrt(1.0 - z * z);
            d = float3(s * cos(a), s * sin(a), z);
        } else {
            const float s = clamp(middle + kOff[k] * wide * 2.0, -.98, .98), a = 2.0 * PI * (float(k) + .5) / float(n), cc = sqrt(1.0 - s * s);
            d = ax[0] * (cc * cos(a)) + ax[1] * (cc * sin(a)) + t * s;
        }
        const Meets end = solid(p, d, leaves(p, d));
        float at = .25 * gGrid.cell, step = gGrid.cell, dark = 0.0;
        float3 got = 0.0;
        for (uint j = 0; j < 24u && at < end.far && dark < 9.0; ++j) {
            const float now = min(step, end.far - at), level = max(log2(step / gGrid.cell), 0.0);
            const float3 q = p + d * (at + .5 * now), in = (q - gGrid.from) / (gGrid.cell * float3(gGrid.size));
            const Cell y = cellAt(q, level);
            const float cover = covers(y, d);
            if (cover > 1e-5) {
                const float3 colour = gC.SampleLevel(gLinear, in, level).xyz / max(y.all, 1e-9), loss = strandLoss(look, colour);
                const float4 light = gLightIn.SampleLevel(gLinear, in, 0.0), way = gWayIn.SampleLevel(gLinear, in, 0.0);
                const float dd = form(y, d, d) / y.all;
                const LookRow row = rowAt(sqrt(max(1.0 - dd, 0.0)));
                // the strand there is seen along -d from here, so its eye is at -d
                float3 sends = 0.0;
                if (!sky) {
                    const float ll = form(y, to, to) / y.all, dl = form(y, d, to) / y.all;
                    const float cosTurn = clamp((-dot(d, to) + dl) * rsqrt(max((1.0 - dd) * (1.0 - ll), 1e-3)), -1.0, 1.0);
                    const Parts4 own = partsOf(row, loss, cosTurn, 2.0 * cosTurn * cosTurn - 1.0);
                    sends = (own.of[0] + own.of[1] + own.of[2] + own.of[3]) * lit * light.w;
                }
                const float3 side = way.xyz;  // its part across the strands there
                const float across = (-dot(side, d) + (dot(y.xx * side, d) + y.xy.x * (side.x * d.y + side.y * d.x) + y.xy.y * (side.x * d.z + side.z * d.x) + y.xy.z * (side.y * d.z + side.z * d.y)) / y.all) * rsqrt(max(1.0 - dd, 1e-2)) * 1.2;
                const Parts4 held = partsOf(row, loss, clamp(across, -1.0, 1.0), 0.0);
                sends += (held.of[0] + held.of[1] + held.of[2] + held.of[3]) * light.rgb;
                const float hides = 1.0 - exp(-cover * now / gGrid.cell);
                got += sends * (exp(-dark) * hides);
                dark += cover * now / gGrid.cell;
            }
            at += now, step = min(max(gGrid.cell, .18 * at), 8.0 * gGrid.cell);
        }
        // `got` is what comes along d with all angles along the strand in one; to the unit of the turn
        const float over = sky ? 4.0 * PI / float(n) / (2.0 * PI) / 2.0 : 1.0 / float(n);  // of the ring; a sky's by the solid angle, where a turn's light lies over 2 of the sine
        float3 in = got * over;
        if (sky && !end.any) in += skyAt(d) * exp(-dark) * (4.0 * PI / float(n));
        if (end.any) {
            const float3 q = (p + d * end.far - gGrid.from) / (gGrid.cell * float3(gGrid.size));
            const float4 light = gLightIn.SampleLevel(gLinear, q, 0.0), way = gWayIn.SampleLevel(gLinear, q, 0.0);
            const float3 falls = (sky ? 0.0 : lit * light.w * max(dot(end.normal, to), 0.0)) + light.rgb * max(.25 + .5 * dot(way.xyz, end.normal), 0.0);
            in += g.skin * falls / PI * exp(-dark) * (sky ? 4.0 * PI / float(n) : 4.0 * PI / float(n));
        }
        const float y = dot(in, float3(.2627, .6780, .0593));
        much += in, ways += y * float4(d, dot(d, t) * dot(d, t)), sum += y;
    }
    ways /= max(sum, 1e-20);
    if (!sky) ways.w += .5 * look.along.x;  // what the lobes spread that the ring's few ways don't
    gLightOut[cell] = float4(much, gLightIn[cell].w);
    gWayOut[cell] = ways;
}

// ---- a strand in them ---------------------------------------------------------------------------------------------
// What a strand at p sends to v, over its width.
float3 strandLit(float3 p, float3 t, float3 v, float3 colour, uint which) {
    const Strand look = strandOf(g.roughness, g.tilt, g.specular);
    const float3 loss = strandLoss(look, colour), in = (p - gGrid.from) / (gGrid.cell * float3(gGrid.size));
    float3 e, b, sum = 0.0;
    across(t, v, e, b);
    const StrandSeen seen = strandSeen(look, dot(v, t));
    const LookRow row = rowAt(seen.cosine);
    for (uint k = 0; k <= g.lamps; ++k) {
        const float4 light = gLight[k].SampleLevel(gLinear, in, 0.0), way = gWay[k].SampleLevel(gLinear, in, 0.0);
        if (k < g.lamps && (which & 1u) != 0u) {
            const Lamp l = gLamps[k];
            const uint n = l.kind == 2u ? 4u : 1u;
            float3 one = 0.0;
            for (uint i = 0; i < n * n; ++i) {
                float3 brought;
                float far;
                const float3 to = lampFrom(l, p, (float2(i % n, i / n) + .5) / float(n), brought, far);
                const float turned = abs(atan2(dot(to, b), dot(to, e))), x = seen.cosine * float(kCos - 1u), y = turned / PI * float(kTurns - 1u);
                const uint i0 = min(uint(x), kCos - 2u), j0 = min(uint(y), kTurns - 2u);
                const float fx = x - float(i0), fy = y - float(j0);
                const LookCell c00 = gLook[i0 * kTurns + j0], c01 = gLook[i0 * kTurns + j0 + 1u], c10 = gLook[(i0 + 1u) * kTurns + j0], c11 = gLook[(i0 + 1u) * kTurns + j0 + 1u];
                const float3 a = lerp(lerp(float3(c00.w0, c00.w1, c00.w2), float3(c01.w0, c01.w1, c01.w2), fy), lerp(float3(c10.w0, c10.w1, c10.w2), float3(c11.w0, c11.w1, c11.w2), fy), fx);
                const float2 m = lerp(lerp(float2(c00.m1, c00.m2), float2(c01.m1, c01.m2), fy), lerp(float2(c10.m1, c10.m2), float2(c11.m1, c11.m2), fy), fx);
                const float4 along = strandAlong(seen, dot(to, t));
                one += brought * (a.x * along.x + a.y * along.y * exp(-loss * m.x) + a.z * along.z * exp(-loss * m.y) + restOf(row.rest, loss) * along.w / (2.0 * PI));
            }
            sum += one / float(n * n) * light.w;
        }
        if ((which & 2u) != 0u) {
            const Held h = heldAt(light, way, t);
            if (k == g.lamps) {
                // Even light, with a side and an end: over the lobes by their means of the sine and the cosine.
                const Parts4 all = partsOf(row, loss, 0.0, 0.0), turn = partsOf(row, loss, 1.0, 0.0);
                for (uint q = 0; q < 4u; ++q) {
                    const float over = 1.0 / look.along[q], much = 1.0 / tanh(min(over, 40.0)) - look.along[q];  // Langevin: how far a lobe's middle is out
                    const float s = -seen.sines[q] * much, cc = seen.cosines[q] * much;
                    sum += light.rgb / (4.0 * PI) * max(all.of[q] * (1.0 + 3.0 * dot(way.xyz, t) * s) + (turn.of[q] - all.of[q]) * .5 * 3.0 * dot(way.xyz, e) * cc, 0.0);
                }
            } else {
                const float side = dot(h.side, e);
                const Parts4 part = partsOf(row, loss, side, 0.0);
                const float widen = min(h.spread / max(1.0 - 9.0 * h.spread * h.spread, .02), 30.0);
                StrandSeen wider = seen;
                wider.along = seen.along + widen;
                const float4 m = strandAlong(wider, h.middle);
                [ForceUnroll] for (uint q = 0; q < 4; ++q) sum += part.of[q] * light.rgb * (m[q] / (2.0 * PI));
            }
        }
    }
    return sum;
}
float3 solidLit(float3 p, float3 n) {
    const float3 in = (p + n * gGrid.cell * .5 - gGrid.from) / (gGrid.cell * float3(gGrid.size));
    float3 falls = 0.0;
    for (uint k = 0; k <= g.lamps; ++k) {
        const float4 light = gLight[k].SampleLevel(gLinear, in, 0.0), way = gWay[k].SampleLevel(gLinear, in, 0.0);
        falls += light.rgb * max(.25 + .5 * dot(way.xyz, n), 0.0);
        if (k < g.lamps) {
            float3 brought;
            float far;
            const float3 to = lampFrom(gLamps[k], p, .5, brought, far);
            falls += brought * max(dot(to, n), 0.0) * light.w;
        }
    }
    return g.skin * falls / PI;
}
