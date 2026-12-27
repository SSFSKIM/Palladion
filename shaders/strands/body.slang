// How a body of strands is read (strands.h.slang has what it is): how much of it stands in light's way, and what light of any breadth becomes at a strand.
// To include: the kernels that find a body's light once, and those that light its strands in a frame.
//
// Places are counted in the body's finest cells from their corner, `at`, 0 to kGrid along each side; so are lengths, by the cells that a way goes through
// (Going): where cells are flat, the same way is more of them upwards than along.
#pragma once
#include "strands.h.slang"

struct BodyOf {
    float3 from; float cell;             // `at` = (p - from) / cell * per
    float3 least, most;                  // the box outside which there is nothing, in cells
    float3 per;
    LookCell* look;
    LookRow* rows;
    LookSides* sides;
    DescriptorHandle<Texture2D<float4>> cells;
    DescriptorHandle<SamplerState> smooth;  // linear, held at the edge
};
BodyOf bodyOf(BodyHead* head, uint* look, DescriptorHandle<Texture2D<float4>> cells, DescriptorHandle<SamplerState> smooth) {
    const BodyHead h = *head;
    const BodyOf o = { h.from, h.cell, h.least, h.most, h.per, (LookCell*)look, (LookRow*)(look + kLookCells * 5u), (LookSides*)(look + kLookCells * 5u + kCos * 17u), cells, smooth };
    return o;
}
float3 inCells(BodyOf b, float3 p) { return (p - b.from) / b.cell * b.per; }
float3 fromCells(BodyOf b, float3 at) { return b.from + at / b.per * b.cell; }
// A way, unit in the space of the rows, among the cells: where it goes to in one of them, and how many it goes through for a length of `cell`.
struct Going { float3 on; float many; };
Going goingOf(float3 per, float3 d) {
    const float3 on = d * per;
    const float many = length(on);
    const Going o = { on / many, many };
    return o;
}
static const float2 kPerCellsTexel = 1.0 / float2(kVolume.x, kVolumeWithLevels * kCellVolumes);
static const float kSolid = 8.0;         // what is solid through and through lets e^-kSolid through to a cell's length

// ---- how much there is ------------------------------------------------------------------------------------------------
struct Cell {
    float3 along, across;                // by their ways: xx, yy, zz; xy, xz, yz
    float all;                           // of strands
    float solid;
};
float4 cellsAt(BodyOf b, float3 at, uint volume, uint level) { return volumeAt(b.cells, b.smooth, kPerCellsTexel, at / float(1u << level), volume, level, true); }
Cell cellAt(BodyOf b, float3 at, uint level) {
    const float4 x = cellsAt(b, at, CELLS_ALONG, level);
    const Cell o = { x.xyz, cellsAt(b, at, CELLS_ACROSS, level).xyz, x.x + x.y + x.z, x.w };
    return o;
}
// The mean over the strands there of (a . t)(b . t), times how much there is.
float form(Cell c, float3 a, float3 b) {
    return c.along.x * a.x * b.x + c.along.y * a.y * b.y + c.along.z * a.z * b.z + c.across.x * (a.x * b.y + a.y * b.x) + c.across.y * (a.x * b.z + a.z * b.x) + c.across.z * (a.y * b.z + a.z * b.y);
}
// What strands cover of a way's cross-section to a length of `cell` along it, before they hide one another; without what is solid.
float covers(Cell c, float3 way) { return sqrt(max(c.all * (c.all - form(c, way, way)), 0.0)); }
// How far it is from `at` along Going::on till nothing more comes.
float leaves(BodyOf b, float3 at, float3 d) {
    const float3 i = 1.0 / select(abs(d) < 1e-9, 1e-9, d), m = max((b.least - at) * i, (b.most - at) * i);
    return max(min(m.x, min(m.y, m.z)), 0.0);
}
// What of light along `d` comes to `at` through the strands and what is solid, of those from `from` to `to` cells away: by steps of a cell, and farther off of
// two and four over the coarser cells. `reach`: from where on.
float through(BodyOf b, float3 at, float3 d, float from, float to, uint least = 0u, float2 reach = float2(10.0, 26.0)) {
    const Going way = goingOf(b.per, d);
    const float end = min(to, leaves(b, at, way.on)), strands = 1.0 / way.many;
    float s = from, sum = 0.0;
    [loop] for (uint k = 0; k < 64u && s < end && sum < 12.0; ++k) {
        const uint level = max(s < reach.x ? 0u : s < reach.y ? 1u : 2u, least);
        const float now = min(float(1u << level), end - s);
        const Cell c = cellAt(b, at + way.on * (s + 0.5 * now), level);
        sum += (covers(c, d) * strands + c.solid) * now, s += now;
    }
    return exp(-sum);
}
// The strands' main way there, from a guess: the longest axis of the cell's sum, whichever end of it; and how much of them lies along it, 1/3 to 1.
float3 mainWay(Cell c, float3 t, uint n, out float along) {
    along = 1.0;
    if (c.all <= 1e-6) return t;
    [loop] for (uint k = 0; k < n; ++k) {
        t = float3(c.along.x * t.x + c.across.x * t.y + c.across.y * t.z, c.across.x * t.x + c.along.y * t.y + c.across.z * t.z, c.across.y * t.x + c.across.z * t.y + c.along.z * t.z);
        const float s = dot(t, t);
        if (s < 1e-30) return float3(0, 0, 1);
        t *= rsqrt(s);
    }
    along = clamp(form(c, t, t) / c.all, 0.3333, 1.0);  // halves near nothing are coarse
    return t;
}
static const float3 kGuess = float3(0.40824829, 0.56, 0.7208);  // no axis of a body that somebody made
uint3 cellOf(uint word) { return uint3(word, word >> 8, word >> 16) & 255u; }
// How much of a cell is solid, from how it lets light through over the cell's length.
float fullOf(float solid, uint level) { return 1.0 - exp(-solid * float(1u << level)); }
// Where the light of a cell is asked for: its middle, or outside what is solid as far as that reaches past it. What is solid begins half a cell under its face
// (cells.slang), and how much of a cell it fills tells how deep the cell's middle lies in it.
float3 askedAt(BodyOf b, uint3 cell, uint level = 0u) {
    const float side = float(1u << level);
    const float3 at = (float3(cell) + 0.5) * side;
    const float full = fullOf(b.cells.Load(int3(texelOf(cell, CELLS_ALONG, level, true), 0)).w, level);
    if (full < 0.02) return at;
    const float3 n = b.cells.Load(int3(texelOf(cell, CELLS_FACES, level, true), 0)).xyz;
    const float under = 0.6 + side * (full < 0.5 ? sqrt(2.0 * full) - 1.0 : 1.0 - sqrt(2.0 * (1.0 - full)));
    return at + goingOf(b.per, n * rsqrt(max(dot(n, n), 1e-12)) + 1e-9).on * max(under, 0.0);
}

// ---- what a strand makes of light -------------------------------------------------------------------------------------
LookCell mixed(LookCell a, LookCell b, float f) {
    const LookCell o = { lerp(a.w0, b.w0, f), lerp(a.w1, b.w1, f), lerp(a.w2, b.w2, f), lerp(a.m1, b.m1, f), lerp(a.m2, b.m2, f) };
    return o;
}
// About a strand, over its width: parts 0 to 2 where light turns by `turned` from the eye (0 to half a turn) and is spread by `spread` about that; m1 and m2: by how
// much of the loss parts 1 and 2 are dimmed. `cosine`: of the eye's angle from the plane across the strand.
LookCell lookAt(BodyOf b, float cosine, float turned, float spread) {
    const float x = saturate(cosine) * float(kCos - 1u), y = saturate(turned / kStrandPi) * float(kTurns - 1u), z = min(spread / kSpread, float(kSmooth) - 1.0);
    const uint i = min(uint(x), kCos - 2u), j = min(uint(y), kTurns - 2u), k = min(uint(z), kSmooth - 2u);
    LookCell of[2];
    [ForceUnroll] for (uint q = 0; q < 2u; ++q) {
        const uint n = ((k + q) * kCos + i) * kTurns + j;
        of[q] = mixed(mixed(b.look[n], b.look[n + 1u], y - float(j)), mixed(b.look[n + kTurns], b.look[n + kTurns + 1u], y - float(j)), x - float(i));
    }
    return mixed(of[0], of[1], z - float(k));
}
// And over all turns: what each part sends back of an even light, and that times the cosine of the turn, of twice and three times it; how far on the mean light goes
// inside for parts 1 and 2; and what strandCell says of the rest.
struct Turns { float3 all, once, twice, thrice; float2 inside; float3 rest; };
Turns rowAt(BodyOf b, float cosine) {
    const float x = saturate(cosine) * float(kCos - 1u);
    const uint i = min(uint(x), kCos - 2u);
    float v[17];
    const LookRow p = b.rows[i], q = b.rows[i + 1u];
    [ForceUnroll] for (uint n = 0; n < 17u; ++n) v[n] = lerp(p.of[n], q.of[n], x - float(i));
    const Turns o = { float3(v[0], v[1], v[2]), float3(v[3], v[4], v[5]), float3(v[6], v[7], v[8]), float3(v[9], v[10], v[11]), float2(v[12], v[13]), float3(v[14], v[15], v[16]) };
    return o;
}
// Whereabouts over the strand's width parts 0 to 2 come from, at a turn from 0 to half of one: the means of h and of (3 h h - 1) / 2. h runs from 1 at a quarter
// turn the other way to -1 at one this way.
void sidesAt(BodyOf b, float cosine, float turned, out float3 side, out float3 rim) {
    const float y = saturate(turned / kStrandPi) * float(kTurns - 1u);
    const uint i = min(uint(saturate(cosine) * float(kCos - 1u) + 0.5), kCos - 1u), j = min(uint(y), kTurns - 2u);
    const LookSides p = b.sides[i * kTurns + j], q = b.sides[i * kTurns + j + 1u];
    const float2 a = lerp(unpackHalf2x16ToFloat(p.a), unpackHalf2x16ToFloat(q.a), y - float(j)), o = lerp(unpackHalf2x16ToFloat(p.b), unpackHalf2x16ToFloat(q.b), y - float(j)), c = lerp(unpackHalf2x16ToFloat(p.c), unpackHalf2x16ToFloat(q.c), y - float(j));
    side = float3(a, o.x), rim = float3(o.y, c);
}
float3 restOf(float3 rest, float3 loss) {
    const float3 third = exp(-loss * rest.y / 3.0);
    return rest.x * third * third * third * (1.0 - rest.z) / (1.0 - rest.z * third);
}
// What each part sends back, by colour, of light of any breadth: `turn` is the cosine of the turn from the eye to where most of it comes from, `sure` how far it
// all comes from there: the mean cosine of its turns from that, 1 for a lamp and 0 for light from all round. Between, as a normal wrapped round has it.
struct Parts4 { float3 of[4]; };
Parts4 partsOf(Turns r, float3 loss, float turn, float sure) {
    const float s2 = sure * sure, two = 2.0 * turn * turn - 1.0;
    const float3 one = 2.0 * sure * r.once, second = 2.0 * s2 * s2 * r.twice, third = 2.0 * s2 * s2 * s2 * s2 * sure * r.thrice;
    // Three terms of a narrow one go below 0 beside it. What is held up to 0 there is taken off the rest, so that all turns together send back what they do: the
    // mean over a turn, by twelve of them.
    const float h = 0.8660254;
    const float3 all = max(r.all + one + second + third, 0.0) + max(r.all - one + second - third, 0.0) +
                       2.0 * (max(r.all + h * one + 0.5 * second, 0.0) + max(r.all - h * one + 0.5 * second, 0.0) + max(r.all + 0.5 * one - 0.5 * second - third, 0.0) +
                              max(r.all - 0.5 * one - 0.5 * second + third, 0.0) + max(r.all - second, 0.0));
    const float3 a = max(r.all + one * turn + second * two + third * (turn * (2.0 * two - 1.0)), 0.0) * (12.0 * r.all / max(all, 1e-20));
    Parts4 o;
    o.of[0] = a.x, o.of[1] = a.y * exp(-loss * r.inside.x), o.of[2] = a.z * exp(-loss * r.inside.y), o.of[3] = restOf(r.rest, loss);
    return o;
}
Parts4 partsOf(Turns r, float3 loss, float3 eye, float3 side) {  // eye: unit, across the strand; side: the mean of the light's ways there
    const float sure = min(length(side), 1.0);
    return partsOf(r, loss, dot(eye, side) / max(sure, 1e-6), sure);
}

float erf1(float x) { const float a = abs(x), t = 1.0 / (1.0 + 0.3275911 * a); return sign(x) * (1.0 - t * (0.254829592 + t * (-0.284496736 + t * (1.421413741 + t * (-1.453152027 + t * 1.061405429)))) * exp(-a * a)); }
float unerf(float u) { const float l = log(max(1.0 - u * u, 1e-9)), a = 4.3307467 + 0.5 * l; return sign(u) * sqrt(max(sqrt(max(a * a - l * 6.8026, 0.0)) - a, 0.0)); }
float4 erf4(float4 x) { const float4 a = min(abs(x), 9.0); return sign(x) * sqrt(1.0 - exp(-a * a * (1.2732395 + 0.147 * a * a) / (1.0 + 0.147 * a * a))); }  // within .00013
// A normal's weight on the sines from -1 to 1, for one as wide as those and wider too: `x` from its middle, at the sine `at`, `square` its variance.
float4 cutNormal(float4 x, float at, float4 square) {
    const float4 r = rsqrt(square), g = exp(-0.5 * x * x / square) * (0.39894228 * r), t = 0.70710678 * r, middle = at - x;
    return g / max(0.5 * (erf4((1.0 - middle) * t) + erf4((1.0 + middle) * t)), 1e-4);
}
// The variance of a normal whose part between the sines -1 and 1 has the variance `spread`, which is a third at most.
float uncut(float spread) { return spread / max(1.0 - 9.0 * spread * spread, 0.02); }

// A strand seen from where its angle has this sine, that leans by `tips` of its scales' tilt (1: towards its tip, -1: the other way about), its parts' lobes wider by
// `more`: for strandAlong, which is right at any width.
StrandSeen seenAs(Strand s, float sine, float tips, float4 more) {
    StrandSeen o;
    o.cosine = strandCosine(sine), o.along = s.along + more;
    [ForceUnroll] for (uint p = 0; p < 4; ++p) {
        const float x = tips * s.lean[p].x, y = sqrt(1.0 - x * x);
        o.sines[p] = sine * y + o.cosine * x, o.cosines[p] = abs(o.cosine * y - sine * x);
    }
    return o;
}

// The lobe along a strand, its middle's sine and its variance (strandAlong's), that light has whose sines to the strand have this mean and mean square: of a lobe of the
// variance v they are A m and a + m m (1 - 3 a), with a = v A, A = coth(1 / v) - v, and A A within .004 of 1 - 2 a - 9 a a a.
struct Lobe { float middle, wide; };
Lobe lobeOf(float mean, float square) {
    const float m2 = min(mean * mean, 1.0);
    // No lobe has such a mean and is wider than one whose middle is the strand's own way: 1 - 2 a - 9 a a a is m2.
    float most = 0.5 * (1.0 - m2), a = clamp(square - m2, 0.0, 0.3333);
    [ForceUnroll] for (uint n = 0; n < 3u; ++n) most -= (2.0 * most + 9.0 * most * most * most - 1.0 + m2) / (2.0 + 27.0 * most * most);
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const float f = 1.0 + a + 3.0 * a * a;
        a = clamp(a - (a + m2 / f - square) / max(1.0 - m2 * (1.0 + 6.0 * a) / (f * f), 0.15), 0.0, most);
    }
    const float r = rsqrt(max(1.0 - 2.0 * a - 9.0 * a * a * a, 1e-4));
    const Lobe o = { clamp(mean * r, -1.0, 1.0), max(a * r, 1e-4) };
    return o;
}

float3x3 axesOf(float3 n) {  // the third of them n
    const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    return float3x3(float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), float3(b, s + n.y * n.y * a, -n.y), n);
}
