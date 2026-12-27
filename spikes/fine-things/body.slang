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
static const uint kCos = 33u, kTurns = 129u, kSmooth = 5u;  // and as light from a lamp of a width has it: its turns spread by .15 a step
static const float kSpread = .15;
struct LookCell { float w0, w1, w2, m1, m2; };
struct LookRow {
    // Of the parts 0 to 2: what each sends back, and the means of the cosine of the turn, once, twice and three times; with the loss' lengths.
    float3 all, once, twice, thrice;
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
[numthreads(8, 1, 1)]
void csSmooth(uint3 t : SV_DispatchThreadID) {  // t.z: which, from 1 on
    if (t.x >= kTurns || t.y >= kCos) return;
    float sum[5] = { 0, 0, 0, 0, 0 }, all = 0.0;
    const float s = kSpread * float(t.z + 1u) * float(kTurns - 1u) / PI;
    for (int k = -int(ceil(3.5 * s)); k <= int(ceil(3.5 * s)); ++k) {
        int x = abs(int(t.x) + k) % int(2u * (kTurns - 1u));
        if (x >= int(kTurns)) x = int(2u * (kTurns - 1u)) - x;
        const LookCell c = gLookOut[t.y * kTurns + uint(x)];
        const float y = exp(-.5 * float(k * k) / (s * s));
        sum[0] += y * c.w0, sum[1] += y * c.w1, sum[2] += y * c.w2, sum[3] += y * c.w1 * c.m1, sum[4] += y * c.w2 * c.m2, all += y;
    }
    LookCell o = { sum[0] / all, sum[1] / all, sum[2] / all, sum[3] / max(sum[1], 1e-20), sum[4] / max(sum[2], 1e-20) };
    gLookOut[((t.z + 1u) * kCos + t.y) * kTurns + t.x] = o;
}
LookCell mixed(LookCell a, LookCell b, float f) { LookCell o = { lerp(a.w0, b.w0, f), lerp(a.w1, b.w1, f), lerp(a.w2, b.w2, f), lerp(a.m1, b.m1, f), lerp(a.m2, b.m2, f) }; return o; }
LookCell lookAt(float cosine, float turned, float spread) {
    const float x = cosine * float(kCos - 1u), y = turned / PI * float(kTurns - 1u), z = min(spread / kSpread, float(kSmooth) - 1.0);
    const uint i = min(uint(x), kCos - 2u), j = min(uint(y), kTurns - 2u), k = min(uint(z), kSmooth - 2u);
    LookCell of[2];
    [ForceUnroll] for (uint q = 0; q < 2u; ++q) {
        const uint at = ((k + q) * kCos + i) * kTurns + j;
        of[q] = mixed(mixed(gLook[at], gLook[at + 1u], y - float(j)), mixed(gLook[at + kTurns], gLook[at + kTurns + 1u], y - float(j)), x - float(i));
    }
    return mixed(of[0], of[1], z - float(k));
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
        o.all += w, o.once += w * cos(a), o.twice += w * cos(2.0 * a), o.thrice += w * cos(3.0 * a), o.inside += w.yz * float2(x.m1, x.m2);
    }
    o.inside /= max(o.all.yz, 1e-20), o.rest = c.rest;
    gRowOut[t.x] = o;
}
LookRow rowAt(float cosine) {
    const float x = saturate(cosine) * float(kCos - 1u), i = min(floor(x), float(kCos - 2u)), f = x - i;
    const LookRow a = gRow[uint(i)], b = gRow[uint(i) + 1u];
    LookRow o = { lerp(a.all, b.all, f), lerp(a.once, b.once, f), lerp(a.twice, b.twice, f), lerp(a.thrice, b.thrice, f), lerp(a.inside, b.inside, f), lerp(a.rest, b.rest, f) };
    return o;
}
float3 restOf(float3 rest, float3 loss) {
    const float3 through = exp(-loss * rest.y / 3.0);
    return rest.x * through * through * through * (1.0 - rest.z) / (1.0 - rest.z * through);
}
// What each part sends back of an even light, by channel; and of light whose turn from the eye has the cosine's mean `once`
struct Parts4 { float3 of[4]; };
// `turn`: the cosine of the turn from the eye to where most of the light comes from; `sure`: how far it all comes from there,
// the mean cosine of its turns from that, 1 for a lamp and 0 for light from all sides. Between, as a normal wrapped round has it.
Parts4 partsOf(LookRow r, float3 loss, float turn, float sure) {
    Parts4 o;
    const float s2 = sure * sure, two = 2.0 * turn * turn - 1.0;
    const float3 a = max(r.all + 2.0 * r.once * (sure * turn) + 2.0 * r.twice * (s2 * s2 * two) + 2.0 * r.thrice * (s2 * s2 * s2 * s2 * sure * turn * (2.0 * two - 1.0)), 0.0);
    o.of[0] = a.x, o.of[1] = a.y * exp(-loss * r.inside.x), o.of[2] = a.z * exp(-loss * r.inside.y), o.of[3] = restOf(r.rest, loss);
    return o;
}
Parts4 partsOf(LookRow r, float3 loss, float3 eye, float3 side) {  // eye: unit, across the strand; side: the mean of the light's ways there
    const float sure = min(length(side), 1.0);
    return partsOf(r, loss, dot(eye, side) / max(sure, 1e-6), sure);
}
float erf1(float x) { const float a = abs(x), t = 1.0 / (1.0 + .3275911 * a); return sign(x) * (1.0 - t * (.254829592 + t * (-.284496736 + t * (1.421413741 + t * (-1.453152027 + t * 1.061405429)))) * exp(-a * a)); }
float unerf(float u) { const float l = log(max(1.0 - u * u, 1e-9)), a = 4.3307467 + .5 * l; return sign(u) * sqrt(max(sqrt(max(a * a - l * 6.8026, 0.0)) - a, 0.0)); }

// ---- the cells -----------------------------------------------------------------------------------------------------
static const uint kKept = 12u;  // numbers added up in each cell: area by way (6), colour (3), area times the way to the tips (3)
RWStructuredBuffer<Atomic<int>> gAdd;
StructuredBuffer<int> gAdded;
RWTexture3D<float4> gOutA, gOutB, gOutC, gOutD;
Texture3D<float4> gA, gB, gC, gD;  // density by way: xx yy zz (its sum the whole); xy xz yz; the colour, times the density; the way to the tips, times it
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
        float v[kKept] = { way.x * way.x, way.y * way.y, way.z * way.z, way.x * way.y, way.x * way.z, way.y * way.z, colour.x, colour.y, colour.z, way.x, way.y, way.z };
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
StructuredBuffer<float4> gNear, gFit;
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
    gOutD[t] = float4(v[9], v[10], v[11], 0.0);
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

// What stands within so many cells of a strand is too near for the cells, whose light changes over a strand's distance to the next.
// So each of a strand's points has a number and a way of its own for that: near things let exp(-exp(x - way . d)) of the light
// from d through.
static const float kNear = 2.0;
StructuredBuffer<float4> gWays;       // 64 ways evenly round a place
StructuredBuffer<uint4> gMask;        // of each strand's point: along which of them its near is open, and how sharp its shadows are
static const float kApart = .45;      // from one of them to the next
float nearLets(float4 near, float3 d) { return exp(-exp(near.w - dot(near.xyz, d))); }

float moreNear(float4 near, float4 cells, float3 d) { return min((1.0 - nearLets(near, d)) / max(1.0 - nearLets(cells, d), .02), 3.0); }

struct Near { float4 lets, cells; uint a, b; float f, h; };  // between two of a strand's points; h: where across it, 2: all of it
float maskLets(uint i, float3 to) {
    const uint4 m = gMask[i];
    float sum = 0.0, all = 1e-6;
    for (uint k = 0; k < 64u; ++k) {
        const float w = max(dot(gWays[k].xyz, to) - .87, 0.0);
        all += w, sum += (m[k >> 5] >> (k & 31u) & 1u) != 0u ? w : 0.0;
    }
    return sum / all;
}
// What of a lamp's light comes through what is near: the smooth form, with the shadows of single strands where they are wide enough.
float nearLamp(Near n, float3 to) {
    const float base = nearLets(n.lets, to);
    const float sharp = lerp(asfloat(gMask[n.a].z), asfloat(gMask[n.b].z), n.f) * g.spare0;
    if (!(sharp > .02)) return base;
    return saturate(base + sharp * (lerp(maskLets(n.a, to), maskLets(n.b, to), n.f) - base));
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
// Of each lamp, what arrives: all the way, and from beyond a strand's near. (Kept as a sum of what is in the way, which goes evenly
// from cell to cell where the light falls off within one, it was further from the truth: too dark in every scene.)
RWTexture3D<float4> gOwnOut;
Texture3D<float4> gOwn[4];
Texture3D<float4> gOwnIn;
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
// A cell whose middle is inside a solid asks from outside it, at the nearest place.
Texture3D<float4> gMove;
RWTexture3D<float4> gMoveOut;
float3 placeOf(uint3 cell) { return middleOf(cell) + gMove[cell].xyz * gGrid.cell; }
[shader("compute")]
[numthreads(64, 1, 1)]
void csMove(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const uint w = gList[t.x + g.row];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 p = middleOf(cell);
    float best = 1e6;
    float3 to = 0.0;
    int inside = 0;
    for (uint k = 0; k < 26u; ++k) {
        const uint j = k < 13u ? k : k + 1u;
        const float3 d = normalize(float3(float(j % 3u), float(j / 3u % 3u), float(j / 9u)) - 1.0);
        RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
        RayDesc ray = { p, 0.0, d, 1e6 };
        q.TraceRayInline(gScene, RAY_FLAG_NONE, 1, ray);
        q.Proceed();
        if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) { --inside; continue; }
        const uint3 f = gF[q.CommittedPrimitiveIndex()];
        const float3 n = normalize(cross(gV[f.y] - gV[f.x], gV[f.z] - gV[f.x]));
        if (dot(n, d) <= 0.0) { --inside; continue; }
        ++inside;
        if (q.CommittedRayT() < best) best = q.CommittedRayT(), to = d * best + n * (.1 * gGrid.cell);
    }
    gMoveOut[cell] = float4(inside > 0 && best < 4.0 * gGrid.cell ? to / gGrid.cell : 0.0, inside > 0 ? 1.0 : 0.0);
}
// The way to a place of a lamp and the light from there.
float3 lampBrings(Lamp l, float3 at) {  // the light from all of it, by its places at three by three points of Gauss
    if (l.kind != 2u) return l.light;
    const float3 n = cross(l.x, l.y);
    float sum = 0.0;
    [ForceUnroll] for (int k = 0; k < 9; ++k) {
        const int2 q = int2(k % 3, k / 3) - 1;
        const float3 to = l.at + l.x * (.77459667 * float(q.x)) + l.y * (.77459667 * float(q.y)) - at;
        const float r = rsqrt(dot(to, to));
        sum += (q.x == 0 ? 4.0 / 9.0 : 5.0 / 18.0) * (q.y == 0 ? 4.0 / 9.0 : 5.0 / 18.0) * max(-dot(to, n), 0.0) * r * r * r;
    }
    return l.light * (4.0 * sum);
}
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
    const float3 p = placeOf(cell);
    const Lamp l = gLamps[g.part];
    float2 sum = 0.0;
    for (uint k = 0; k < 4u; ++k) {
        float3 brought;
        float far;
        const float3 to = lampFrom(l, p, kPlaces[k], brought, far);
        if (l.casts == 0u) { sum += .25; continue; }
        if (open(p, to, far)) sum.x += .25 * through(p, to, 0.0, far);
        if (open(p + to * kNear * gGrid.cell, to, far)) sum.y += .25 * through(p, to, kNear, far);
    }
    gLightOut[cell] = float4(0, 0, 0, sum.x);
    gWayOut[cell] = 0.0;
    gOwnOut[cell] = float4(sum, 0.0, 0.0);
}

// What of the sky arrives, all the way (0) and from beyond a strand's near (1), with the means of its ways.
RWTexture3D<float4> gSkyOut[4];
Texture3D<float4> gSky[4];
float3 skyWay(uint k, uint n) {
    const float z = 1.0 - (2.0 * float(k) + 1.0) / float(n), a = 2.399963 * float(k), s = sqrt(1.0 - z * z);
    return float3(s * cos(a), s * sin(a), z);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSky(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const uint w = gList[t.x + g.row];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 p = placeOf(cell), luma = float3(.2627, .6780, .0593);
    float3 all = 0.0, beyond = 0.0;
    float4 ways = 0.0, waysBeyond = 0.0;
    for (uint k = 0; k < 32u; ++k) {
        const float3 d = skyWay(k, 32u), light = skyAt(d) * (4.0 * PI / 32.0);
        const float3 a = open(p, d, 1e6) ? light * through(p, d, 0.0, 1e6) : 0.0;
        const float3 b = open(p + d * kNear * gGrid.cell, d, 1e6) ? light * through(p, d, kNear, 1e6) : 0.0;
        all += a, beyond += b, ways += float4(d, 1.0) * dot(a, luma), waysBeyond += float4(d, 1.0) * dot(b, luma);
    }
    gSkyOut[0][cell] = float4(all, 0.0), gSkyOut[1][cell] = float4(ways.xyz / max(ways.w, 1e-20), 0.0);
    gSkyOut[2][cell] = float4(beyond, 0.0), gSkyOut[3][cell] = float4(waysBeyond.xyz / max(waysBeyond.w, 1e-20), 0.0);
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

// The light of a body of larger cells over the same place, to begin from.
Texture3D<float4> gCoarseLight, gCoarseWay;
ConstantBuffer<Grid> gCoarse;
[shader("compute")]
[numthreads(64, 1, 1)]
void csFrom(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const uint w = gList[t.x + g.row];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 in = (middleOf(cell) - gCoarse.from) / (gCoarse.cell * float3(gCoarse.size));
    gLightOut[cell] = float4(gCoarseLight.SampleLevel(gLinear, in, 0.0).rgb, gLightIn[cell].w);
    gWayOut[cell] = gCoarseWay.SampleLevel(gLinear, in, 0.0);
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
// The strands' main way in a cell, from a guess: the longest axis of the cell's sum; and how much of them lies along it.
float3 mainWay(Cell c, float3 t, uint n, out float along) {
    along = 1.0;
    if (c.all <= 1e-6) return t;
    for (uint k = 0; k < n; ++k) {
        t = float3(c.xx.x * t.x + c.xy.x * t.y + c.xy.y * t.z, c.xy.x * t.x + c.xx.y * t.y + c.xy.z * t.z, c.xy.y * t.x + c.xy.z * t.y + c.xx.z * t.z);
        const float s = dot(t, t);
        if (s < 1e-30) return float3(0, 0, 1);
        t *= rsqrt(s);
    }
    along = clamp(form(c, t, t) / c.all, 0.3333, 1.0);  // halves near nothing are coarse
    return t;
}
float4 erf4(float4 x) { const float4 a = min(abs(x), 9.0); return sign(x) * sqrt(1.0 - exp(-a * a * (1.2732395 + .147 * a * a) / (1.0 + .147 * a * a))); }  // within .00013
// A normal's weight on the sines from -1 to 1, for one as wide as those and wider too. x: from its middle; at: the sine asked for.
float4 cutNormal(float4 x, float at, float4 square) {
    const float4 r = rsqrt(square), g = exp(-.5 * x * x / square) * (.39894228 * r), t = .70710678 * r, middle = at - x;
    return g / max(.5 * (erf4((1.0 - middle) * t) + erf4((1.0 + middle) * t)), 1e-4);
}
// One more round from strand to strand, for a lamp: each cell asks for what the others send it, more often along its strands'
// cone, where most of it is.
static const uint kWays = 32u;
[shader("compute")]
[numthreads(64, 1, 1)]
void csRound(uint3 t3 : SV_DispatchThreadID) {
    if (t3.x >= g.rows) return;
    const uint w = gList[t3.x + g.row];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 p = placeOf(cell), luma = float3(.2627, .6780, .0593);
    const bool sky = g.part >= g.lamps;
    float3 lit = 0.0, to = float3(0, 0, 1), sideX = 0.0, sideY = 0.0;  // the lamp's own spread of ways, by its two sides
    if (!sky) {
        float far;
        const Lamp l = gLamps[g.part];
        to = lampFrom(l, p, .5, lit, far), lit = lampBrings(l, p);
        if (l.kind == 2u) sideX = (l.x - to * dot(l.x, to)) * (.57735 / far), sideY = (l.y - to * dot(l.y, to)) * (.57735 / far);
    }
    float coherent;
    const float3 t = mainWay(cellAt(p, 0.0), normalize(float3(.37, .51, .77)), 8u, coherent);
    const float3x3 ax = axesOf(t);
    const Strand look = strandOf(g.roughness, g.tilt, g.specular);
    float middle = clamp(dot(to, t), -.95, .95), wide2 = min(.75 * look.along.x + 2.0 * (1.0 - coherent) + .01, 4.0);  // the ways' own spread
    if (!sky && gLightIn[cell].y > 0.0) {  // once light is known here, by that light's own middle and spread
        const float4 way = gWayIn[cell];
        const float m = dot(way.xyz, t), spread = clamp(way.w - m * m, 0.0, .3333);
        middle = clamp(m, -.95, .95), wide2 = clamp(spread / max(1.0 - 9.0 * spread * spread, .02), wide2, 8.0);
    }
    float3 much = 0.0;
    float4 ways = 0.0;
    float sum = 0.0;
    const uint n = kWays;
    for (uint k = 0; k < n; ++k) {
        float3 d;
        float over;  // the solid angle that this way stands for
        if (sky) {
            d = skyWay(k, n), over = 4.0 * PI / float(n);
        } else {
            // As a spiral over the band of a cut normal about the lamp's cone: each way at a height and a turn of its own.
            const float low = -1.0 - middle, high = 1.0 - middle, r = rsqrt(wide2) * .70710678;
            const float e0 = erf1(low * r), e1 = erf1(high * r), u = lerp(e0, e1, (float(k) + .5) / float(n));
            const float s = clamp(middle + unerf(u) / r, -.99, .99), cc = sqrt(1.0 - s * s), a = 2.0 * PI * frac(.61803399 * float(k) + .25);
            d = ax[0] * (cc * cos(a)) + ax[1] * (cc * sin(a)) + t * s;
            const float density = exp(-.5 * (s - middle) * (s - middle) / wide2) * rsqrt(wide2) * .39894228 * 2.0 / max(e1 - e0, 1e-6);
            over = 2.0 * PI / density / float(n);
        }
        const Meets end = solid(p, d, leaves(p, d));
        float at = 0.0, step = gGrid.cell, dark = 0.0;
        float3 got = 0.0;
        for (uint j = 0; j < 24u && at < end.far && dark < 9.0; ++j) {
            const float now = min(step, end.far - at), level = max(log2(step / gGrid.cell), 0.0);
            const float3 q = p + d * (at + .5 * now), in = (q - gGrid.from) / (gGrid.cell * float3(gGrid.size));
            const Cell y = cellAt(q, level);
            const float cover = covers(y, d);
            if (cover > 1e-5) {
                const float3 colour = gC.SampleLevel(gLinear, in, level).xyz / max(y.all, 1e-9), loss = strandLoss(look, colour);
                // The light is read where strands meet the way on the mean in this step: near its beginning where they are dense, or
                // light would go a cell a round where it truly goes a hair's breadth.
                const float thick = cover * now / gGrid.cell, lost = exp(-thick);
                const float mean0 = thick > .01 ? 1.0 / thick - lost / (1.0 - lost) : .5;
                const float3 met = in + d * ((mean0 - .5) * now) / (gGrid.cell * float3(gGrid.size));
                const float4 light = gLightIn.SampleLevel(gLinear, met, 0.0), way = gWayIn.SampleLevel(gLinear, met, 0.0);
                float one;
                const float3 ty = mainWay(y, t, 3u, one), v = -d;
                const float stray = .5 * (1.0 - one);  // the variance of its strands' ways, to each side
                const float sv = dot(v, ty), cv = sqrt(max(1.0 - sv * sv, 1e-3));
                const float3 side = (v - ty * sv) / cv;
                const LookRow row = rowAt(cv);
                const float4 lean = float4(look.lean[0].x, look.lean[1].x, look.lean[2].x, 0.0) * (cv * clamp(dot(gD.SampleLevel(gLinear, in, level).xyz, ty) / y.all, -1.0, 1.0));
                const float4 wide = look.along * max(1.0 - sv * sv, .05);
                float3 sends = 0.0;
                if (!sky) {
                    const float sl = dot(to, ty), x = sv + sl;
                    const float3 both = v + to, off = both - ty * x;
                    const Parts4 own = partsOf(row, loss, dot(side, to - ty * sl) * rsqrt(max(1.0 - sl * sl, 1e-3)), 1.0);
                    const float4 m = cutNormal(x + lean, sv, wide + stray * dot(off, off) + dot(sideX, ty) * dot(sideX, ty) + dot(sideY, ty) * dot(sideY, ty));
                    sends = (own.of[0] * m[0] + own.of[1] * m[1] + own.of[2] * m[2] + own.of[3] * m[3]) * lit * gOwnIn.SampleLevel(gLinear, met, 0.0).x;
                }
                const float mean = dot(way.xyz, ty), spread = clamp(way.w - mean * mean, 0.0, .3333);
                const Parts4 held = partsOf(row, loss, side, (way.xyz - ty * mean) * rsqrt(max(1.0 - way.w, .05)));
                const float4 m = cutNormal(sv + mean + lean, sv, wide + spread / max(1.0 - 9.0 * spread * spread, .02) + stray * cv * cv);
                sends += (held.of[0] * m[0] + held.of[1] * m[1] + held.of[2] * m[2] + held.of[3] * m[3]) * light.rgb;
                got += sends * (exp(-dark) * (1.0 - lost) / (2.0 * PI));
                dark += thick;
            }
            at += now, step = min(max(gGrid.cell, .18 * at), 8.0 * gGrid.cell);
        }
        if (end.any) {
            const float3 q = (p + d * end.far - gGrid.from) / (gGrid.cell * float3(gGrid.size));
            const float4 light = gLightIn.SampleLevel(gLinear, q, 0.0), way = gWayIn.SampleLevel(gLinear, q, 0.0);
            float3 own = 0.0;  // the lamp's own light on the solid, as the picture's solids have it
            if (!sky) {
                const float3 s = p + d * end.far + end.normal * (.02 * gGrid.cell);
                float3 there;
                float far;
                const float3 toLamp = lampFrom(gLamps[g.part], s, .5, there, far);
                const float up = dot(end.normal, toLamp);
                if (up > 0.0) own = there * up * (gLamps[g.part].casts == 0u ? 1.0 : open(s, toLamp, far) ? through(s, toLamp, .5, far) : 0.0);
            }
            const float3 falls = own + light.rgb * max(.25 + .5 * dot(way.xyz, end.normal), 0.0);
            got += g.skin * falls / PI * exp(-dark);
        } else if (sky) got += skyAt(d) * exp(-dark);
        const float3 in = got * over;
        const float y = dot(in, luma);
        much += in, ways += y * float4(d, dot(d, t) * dot(d, t)), sum += y;
    }
    gLightOut[cell] = float4(much, gLightIn[cell].w);
    gWayOut[cell] = ways / max(sum, 1e-20);
}

// ---- a body's answer to light from each of many ways, once for all --------------------------------------------------
// By cell and way: the light that has come round for a light of 1 from there, its ways and the square along the strands, and what of
// the light itself arrives, all the way and from beyond a strand's near.
struct Answer { uint a, b, c; };
RWStructuredBuffer<Answer> gAnswersOut;
StructuredBuffer<Answer> gAnswers;
StructuredBuffer<float4> gFrom_;      // the ways
uint inBytes(float4 x) { const uint4 v = uint4(round(saturate(x) * 255.0)); return v.x | v.y << 8 | v.z << 16 | v.w << 24; }
float4 ofBytes(uint x) { return float4(x & 255u, x >> 8 & 255u, x >> 16 & 255u, x >> 24) / 255.0; }
[shader("compute")]
[numthreads(64, 1, 1)]
void csKeep(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const uint at = t.x + g.row, w = gList[at];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 light = gLightIn[cell].rgb;
    const float4 way = gWayIn[cell], own = gOwnIn[cell];
    const float most = max(light.x, max(light.y, light.z));
    Answer o;  // the amount as a half, two bytes of its colour, and the two of what arrives
    o.a = f32tof16(most) | uint(round(255.0 * light.x / max(most, 1e-9))) << 16 | uint(round(255.0 * light.z / max(most, 1e-9))) << 24;
    o.b = inBytes(float4(way.xyz * .5 + .5, way.w));
    o.c = inBytes(float4(own.xy, light.y / max(most, 1e-9), 0.0));
    gAnswersOut[at * g.samples + g.part] = o;
}
struct Told { float3 much; float4 way; float2 own; };
Told toldOf(Answer x) {
    const float4 b = ofBytes(x.b), c = ofBytes(x.c);
    const float most = f16tof32(x.a);
    Told o = { most * float3(float(x.a >> 16 & 255u) / 255.0, c.z, float(x.a >> 24) / 255.0), float4(b.xyz * 2.0 - 1.0, b.w), c.xy };
    return o;
}
float3 turned(float3 x, float3 a, float3 b) {  // by the shortest turn that takes a to b
    const float3 n = cross(a, b);
    const float c = dot(a, b);
    return x * c + cross(n, x) + n * (dot(n, x) / (1.0 + c));
}
// A lamp's light that has come round, from the ways next to the lamp's.
[shader("compute")]
[numthreads(64, 1, 1)]
void csMix(uint3 t3 : SV_DispatchThreadID) {
    if (t3.x >= g.rows) return;
    const uint at = t3.x + g.row, w = gList[at];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 p = placeOf(cell);
    float3 brought;
    float far, along;
    const Lamp l = gLamps[g.part];
    const float3 to = lampFrom(l, p, .5, brought, far), t = mainWay(cellAt(p, 0.0), normalize(float3(.37, .51, .77)), 4u, along);
    brought = lampBrings(l, p);
    float3 much = 0.0;
    float4 ways = 0.0;
    float all = 0.0, sum = 0.0;
    for (uint k = 0; k < g.samples; ++k) {
        const float3 from = gFrom_[k].xyz;
        const float c = dot(from, to) - g.spare1;
        if (c <= 0.0) continue;
        const Told a = toldOf(gAnswers[at * g.samples + k]);
        const float3 way = turned(a.way.xyz, from, to);
        const float before = dot(a.way.xyz, t), after = dot(way, t), y = c * c * dot(a.much, float3(.2627, .6780, .0593));
        much += a.much * (c * c), all += c * c;
        ways += y * float4(way, a.way.w - before * before + after * after), sum += y;
    }
    gLightOut[cell] = float4(much / max(all, 1e-9) * brought, 0.0);
    gWayOut[cell] = ways / max(sum, 1e-20);
}
// The sky's, from all ways: what has come round with the sky's own light, and that alone.
[shader("compute")]
[numthreads(64, 1, 1)]
void csMixSky(uint3 t3 : SV_DispatchThreadID) {
    if (t3.x >= g.rows) return;
    const uint at = t3.x + g.row, w = gList[at];
    const uint3 cell = uint3(w, w >> 10, w >> 20) & 1023u;
    const float3 luma = float3(.2627, .6780, .0593);
    float3 round_ = 0.0, own = 0.0, beyond = 0.0;
    float4 ways = 0.0, ownWays = 0.0, beyondWays = 0.0;
    for (uint k = 0; k < g.samples; ++k) {
        const float3 d = gFrom_[k].xyz, light = skyAt(d) * (4.0 * PI / float(g.samples));
        const Told a = toldOf(gAnswers[at * g.samples + k]);
        const float3 x = a.much * light, y = light * a.own.x, z = light * a.own.y;
        round_ += x, own += y, beyond += z;
        ways += dot(x, luma) * a.way, ownWays += dot(y, luma) * float4(d, 1.0), beyondWays += dot(z, luma) * float4(d, 1.0);
    }
    gLightOut[cell] = float4(round_ + own, 0.0);
    gWayOut[cell] = float4((ways.xyz + ownWays.xyz) / max(dot(round_ + own, luma), 1e-20), .3333);
    gSkyOut[0][cell] = float4(own, 0.0), gSkyOut[1][cell] = float4(ownWays.xyz / max(ownWays.w, 1e-20), 0.0);
    gSkyOut[2][cell] = float4(beyond, 0.0), gSkyOut[3][cell] = float4(beyondWays.xyz / max(beyondWays.w, 1e-20), 0.0);
}

// What a strand makes of light that is held so; e: from it towards the eye, across it.
float3 answers(Strand look, StrandSeen seen, LookRow row, float3 loss, Held h, float3 e) {
    const Parts4 part = partsOf(row, loss, e, h.side);
    const float widen = min(h.spread / max(1.0 - 9.0 * h.spread * h.spread, .02), 30.0);
    StrandSeen wider = seen;
    wider.along = seen.along + widen;
    const float4 m = strandAlong(wider, h.middle);
    float3 sum = 0.0;
    [ForceUnroll] for (uint q = 0; q < 4; ++q) sum += part.of[q] * h.much * (m[q] / (2.0 * PI));
    return sum;
}

// Near strands send light from where they are, not from where the cells have them: a light that is held so, put right for that.
void putRight(inout float4 light, inout float4 way, float4 near, float4 fit, float3 t, float3 e, float3 b, bool sky) {
    float whole_ = 0.0;
    float3 mean_ = 0.0;
    if (sky) {
        const float3 six[3] = { t, e, b };
        [ForceUnroll] for (uint q = 0; q < 3u; ++q) {
            const float a1 = max(1.0 + 3.0 * dot(way.xyz, six[q]), 0.0) * moreNear(near, fit, six[q]) / 6.0, a2 = max(1.0 - 3.0 * dot(way.xyz, six[q]), 0.0) * moreNear(near, fit, -six[q]) / 6.0;
            whole_ += a1 + a2, mean_ += six[q] * (a1 - a2);
        }
        way.xyz = mean_ / max(whole_, 1e-6);
    } else {
        const Held h = heldAt(light, way, t);
        const float c = sqrt(1.0 - h.middle * h.middle), sure = min(length(h.side), 1.0);
        const float3 to = h.side / max(sure, 1e-6);
        const float s2 = sure * sure;
        [ForceUnroll] for (uint q = 0; q < 6u; ++q) {
            const float3 d = (e * cos(PI / 3.0 * float(q)) + b * sin(PI / 3.0 * float(q)));
            const float x = dot(d, to), two = 2.0 * x * x - 1.0;
            const float a = max(1.0 + 2.0 * sure * x + 2.0 * s2 * s2 * two + 2.0 * s2 * s2 * s2 * s2 * sure * x * (2.0 * two - 1.0), 0.0) / 6.0 * moreNear(near, fit, d * c + t * h.middle);
            whole_ += a, mean_ += d * a;
        }
        way.xyz = t * h.middle + mean_ / max(whole_, 1e-6) * sqrt(max(1.0 - clamp(way.w, 0.0, 1.0), .02));
    }
    light.rgb *= whole_;
}

// ---- a strand in them ---------------------------------------------------------------------------------------------
// What a strand at p sends to v, over its width.
// `for_`: how many strands it stands for. What it has of its own fades as the mean of so many does.
float3 strandLit(float3 p, float3 t, float3 v, float3 colour, Near about, uint which, float for_ = 1.0) {
    const float4 near = about.lets, fit = about.cells;
    const Strand look = strandOf(g.roughness, g.tilt, g.specular);
    const float3 in = (p - gGrid.from) / (gGrid.cell * float3(gGrid.size));
    float stray = 0.0;
    if (for_ > 1.0) {
        // What is near it stays its own: those that are seen stand freer than the mean of their cell.
        const float own = rsqrt(for_);
        const Cell c = cellAt(p, 0.0);
        colour = lerp(gC.SampleLevel(gLinear, in, 0.0).rgb / max(c.all, 1e-6), colour, own);
        float along;
        const float3 mean = mainWay(c, t, 3u, along);
        stray = .5 * (1.0 - along) * (1.0 - 1.0 / for_);
        t = normalize(lerp(mean, t, own));
    }
    const float3 loss = strandLoss(look, colour);
    float3 e, b, sum = 0.0;
    across(t, v, e, b);
    StrandSeen seen = strandSeen(look, dot(v, t));
    seen.along += stray * dot(v - t * dot(v, t), v - t * dot(v, t)) * 2.0;
    const LookRow row = rowAt(seen.cosine);
    for (uint k = 0; k <= g.lamps; ++k) {
        float4 light = gLight[k].SampleLevel(gLinear, in, 0.0), way = gWay[k].SampleLevel(gLinear, in, 0.0);
        if (k < g.lamps && (which & 1u) != 0u) {
            const Lamp l = gLamps[k];
            const uint n = g.lampPlaces;  // a lamp as one way, spread by as much as it is wide; or in many, to try that against
            float3 one = 0.0;
            for (uint i = 0; i < n * n; ++i) {
                float3 brought;
                float far;
                const float3 to = lampFrom(l, p, (float2(i % n, i / n) + .5) / float(n), brought, far);
                if (n == 1u) brought = lampBrings(l, p);
                const float up = dot(to, t), c2 = max(1.0 - up * up, 1e-4);
                float along2 = 0.0, about2 = 0.0;
                if (l.kind == 2u) {
                    const float3 x = (l.x - to * dot(l.x, to)) / (far * float(n)), y = (l.y - to * dot(l.y, to)) / (far * float(n)), round = cross(t, to);
                    along2 = (dot(x, t) * dot(x, t) + dot(y, t) * dot(y, t)) / 3.0, about2 = (dot(x, round) * dot(x, round) + dot(y, round) * dot(y, round)) / (3.0 * c2 * c2);
                }
                StrandSeen wider = seen;
                wider.along = seen.along + along2;
                const LookCell c = lookAt(seen.cosine, abs(atan2(dot(to, b), dot(to, e))), sqrt(about2));
                const float4 along = strandAlong(wider, up);
                if (abs(about.h) < 1.0) {
                    const StrandAcross at = strandAcross(look, seen.cosine, about.h);
                    const StrandSends x = strandSends(look, wider, at, strandParts(at, loss), up, atan2(dot(to, b), dot(to, e)));
                    one += brought * (l.casts == 0u ? 1.0 : nearLamp(about, to)) * (x.outside + x.inside);
                    continue;
                }
                one += brought * (l.casts == 0u ? 1.0 : nearLamp(about, to)) * (c.w0 * along.x + c.w1 * along.y * exp(-loss * c.m1) + c.w2 * along.z * exp(-loss * c.m2) + restOf(row.rest, loss) * along.w / (2.0 * PI));
            }
            sum += one / float(n * n) * gOwn[k].SampleLevel(gLinear, in, 0.0).y;
        }
        if ((which & 2u) != 0u) {
            const float3 luma = float3(.2627, .6780, .0593);
            float3 first = 0.0, firstWay = 0.0;
            float firstMuch = 0.0;
            if (k == g.lamps) {
                const float3 whole = light.rgb, own = gSky[0].SampleLevel(gLinear, in, 0.0).rgb, ownWay = gSky[1].SampleLevel(gLinear, in, 0.0).xyz;
                light.rgb = max(whole - own, 0.0);
                way.xyz = (way.xyz * dot(whole, luma) - ownWay * dot(own, luma)) / max(dot(light.rgb, luma), 1e-9);
                // The sky from beyond, let through by what is near: asked in six ways about the strand.
                const float3 far = gSky[2].SampleLevel(gLinear, in, 0.0).rgb, farWay = gSky[3].SampleLevel(gLinear, in, 0.0).xyz;
                const float3 six[3] = { t, e, b };
                float got = 0.0;
                [ForceUnroll] for (uint q = 0; q < 3u; ++q) {
                    const float a1 = max(1.0 + 3.0 * dot(farWay, six[q]), 0.0) * nearLets(near, six[q]) / 6.0, a2 = max(1.0 - 3.0 * dot(farWay, six[q]), 0.0) * nearLets(near, -six[q]) / 6.0;
                    got += a1 + a2, firstWay += six[q] * (a1 - a2);
                }
                first = far * got, firstMuch = got;
            }
            putRight(light, way, near, fit, t, e, b, k == g.lamps);
            if (k == g.lamps) {
                const float3 most = light.rgb + first, mean = (way.xyz * dot(light.rgb, luma) + firstWay / max(firstMuch, 1e-9) * dot(first, luma)) / max(dot(most, luma), 1e-9);
                // Even light, with a side and an end: over the lobes by their means of the sine and the cosine.
                const Parts4 all = partsOf(row, loss, 0.0, 0.0), turn = partsOf(row, loss, 1.0, .3);
                for (uint q = 0; q < 4u; ++q) {
                    const float over = 1.0 / look.along[q], much = 1.0 / tanh(min(over, 40.0)) - look.along[q];  // Langevin: how far a lobe's middle is out
                    const float s = -seen.sines[q] * much, cc = seen.cosines[q] * much;
                    sum += most / (4.0 * PI) * max(all.of[q] * (1.0 + 3.0 * dot(mean, t) * s) + (turn.of[q] - all.of[q]) * (.5 / .3 * 3.0) * dot(mean, e) * cc, 0.0);
                }
            } else sum += answers(look, seen, row, loss, heldAt(light, way, t), e);
        }
    }
    return sum;
}
// A solid's place, matte: the lamps' own light asked by a few rays and through the strands, and what the cells next to it hold.
float3 solidLit(float3 p, float3 n) {
    const float3 at = (p + n * gGrid.cell * .5 - gGrid.from) / (gGrid.cell * float3(gGrid.size)), in = saturate(at);
    float3 falls = 0.0;
    for (uint k = 0; k <= g.lamps; ++k) {
        const float4 light = gLight[k].SampleLevel(gLinear, in, 0.0), way = gWay[k].SampleLevel(gLinear, in, 0.0);
        falls += light.rgb * max(.25 + .5 * dot(way.xyz, n), 0.0) * exp(-4.0 * length(at - in));
        if (k < g.lamps) for (uint q = 0; q < 16u; ++q) {
            float3 brought;
            float far;
            const float3 to = lampFrom(gLamps[k], p, (float2(q & 3u, q >> 2) + .5) / 4.0, brought, far);
            const float up = dot(to, n);
            if (up > 0.0 && (gLamps[k].casts == 0u || open(p + n * .02 * gGrid.cell, to, far))) falls += brought * up / 16.0 * (gLamps[k].casts == 0u ? 1.0 : through(p, to, .25, far));
        }
    }
    return g.skin * falls / PI;
}
