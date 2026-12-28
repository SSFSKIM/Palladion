//! targets spirv
// The light that keeps its way through thin sheets onto the opaque things that a view shows: a painted window's colours on the floor, the
// lighter ground behind a curtain. To a lamp's own rays a sheet is opaque (lamps.slang, asSheet), and this is laid into the shadow that they find.
//
// From a surface a ray goes toward a place on a lamp, turned aside as much as a sheet on the way would turn it, by GGX's lobe drawn together
// by how near the sheet is to the surface: x sees the sheet's lit places in that cone. Where it meets a sheet it bends, straight to that
// place on the lamp. The colour there, by all the sheet's tables, read as wide as the rays about it lie apart, times the lobe is what comes. What
// lies in the plain way to the lamp is not asked: that light is the lamp's own (shadows/arrives.slang), and both are there.
//
//   csMeasure  the boxes of sheets that the CPU doesn't know, formulas' and such
//   csPass     the rays, a few for each pixel and lamp that a sheet stands before, in even sets over 16 by 16 pixels; and how softly the light lies there
//   csShare    neighbours on the same thing take each other's rays, no further than that softness hides
//   csKeep     the product: view3d::kMirrorForm, with what engine.thrown gave added
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"
#include "light/ways.slang"
#include "light/reach.slang"
#include "common/palladion/even_numbers.slang"
#define GLASS
#define MET_WORDS words()
#define MET_THINGS g.frame->things
#define MET_TAKES g.frame->takes
#define MET_ROWS g.table->rows
#include "view3d/met.slang"
#include "rays/nearest.slang"

// In stream memory; cpp/render/sheets/src/sheets.cpp's. After it, at places told in words from its beginning, what the fields name.
struct SheetFrame {
    uint lit, lamps, lights;  // SurfaceCamera, which so many lamps follow; which light what (light/reach.slang), 0: every one all
    uint things, takes;       // met.slang's
    uint begins;              // how far off each draw's surface rays begin, or 0
    uint open;                // three words a draw: the lamps that it isn't in the way of, and whether light keeps its way through it
    uint sheets, count;       // Sheet, so many
    uint rays;                // for a pixel and a lamp
    uint2 casting;            // the lamps that throw shadows, a bit each
    uint moment, turn;        // of the shutter, as the structure's bit, and as a number
    uint room, before;        // records of the product's rest; and of the thrown light's, 0 where there is none
    uint shares;              // passes of csShare
    float least;              // of a lamp's light: a sheet that could bring less isn't asked
};
struct Sheet {
    float3 low;
    uint draw;
    float3 high;
    float wide;               // of its lobe, GGX's alpha
    uint corners;             // over 0: csMeasure finds the box, of so many corners
    uint pad0, pad1, pad2;
};
struct Table {
    uint4* seenRest;
    uint2* rest;
    uint2* beforeRest;
    uint64_t* rows;
    DescriptorHandle<Texture2D<uint2>> k, s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> before;
    DescriptorHandle<WTexture2D<float4>> light;
    DescriptorHandle<WTexture2D<float>> near;
    CastScene scene;
};
struct At { float depth; uint draw, flat; float soft; };  // of a pixel's first surface: draw one more than its number, 0 where none is lit; `soft` in metres, 0: no sheet
struct Passed {
    SheetFrame* frame;
    Shaded* shaded;
    Table* table;
    uint* boxes;     // six words a sheet
    At* at;
    uint2* sums;     // four halves a pixel: the light, and how much of it is on a sheet's far side; twice
    uint* count;     // how many records of the surfaces' `rest` there are, and how many are held
    uint pass, pad;
};
[[vk::push_constant]] ConstantBuffer<Passed> g;

uint* words() { return (uint*)g.frame; }
SurfaceCamera* camera() { return (SurfaceCamera*)(words() + g.frame->lit); }
Lamp* lamps() { return (Lamp*)(camera() + 1); }
Sheet* sheets() { return (Sheet*)(words() + g.frame->sheets); }
uint2 size() { return uint2(camera()->width, camera()->height); }
uint pixelOf(int2 p) { return uint(p.y) * size().x + uint(p.x); }
Surfaces opaque() { Surfaces o = { g.table->seenRest, g.table->k, g.table->s, g.table->more }; return o; }
uint2 lampsOf(uint draw) { return g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, draw) : uint2(~0u); }
bool openTo(uint draw, uint lamp) { uint* o = words() + g.frame->open + 3u * draw; return hasLamp(uint2(o[0], o[1]), lamp); }
bool keepsWay(uint draw) { return (words()[g.frame->open + 3u * draw + 2u] & 1u) != 0u; }
float bright(float3 c) { return dot(c, float3(0.2627, 0.678, 0.0593)); }
uint2 packHalves(float4 v) { v = min(v, 6e4); return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }
float4 fromHalves(uint2 v) { return float4(unpackHalf2(v.x), unpackHalf2(v.y)); }

// ---- the boxes ---------------------------------------------------------------------------------------------------------------

// Floats in the order of whole numbers, so that the greatest is found by many at once; of the lowest corner its opposite.
uint rankOf(float v) { const uint u = asuint(v); return (u >> 31) != 0u ? ~u : u | 0x80000000u; }
float ofRank(uint r) { return asfloat((r >> 31) != 0u ? r & 0x7fffffffu : ~r); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csMeasure(uint3 t : SV_DispatchThreadID) {
    if (t.y >= g.frame->count) return;
    const Sheet s = sheets()[t.y];
    if (t.x >= s.corners) return;
    const Chunk chunk = chunkOf(SHADED, (words() + g.frame->things)[3u * s.draw]);
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    const float3 at = placeOf(chunk).point(words3(mesh.vertices + 6u * (mesh.indices + chunk.indices)[t.x]));
    [ForceUnroll] for (uint c = 0; c < 3u; ++c) InterlockedMax(g.boxes[6u * t.y + c], rankOf(-at[c])), InterlockedMax(g.boxes[6u * t.y + 3u + c], rankOf(at[c]));
}
struct Box { float3 low, high; bool any_; };
Box boxOf(uint k) {
    const Sheet s = sheets()[k];
    Box o = { s.low, s.high, true };
    if (s.corners == 0u) return o;
    uint* b = g.boxes + 6u * k;
    o.any_ = b[3] != 0u;
    o.low = -float3(ofRank(b[0]), ofRank(b[1]), ofRank(b[2])), o.high = float3(ofRank(b[3]), ofRank(b[4]), ofRank(b[5]));
    return o;
}

// ---- the ways ----------------------------------------------------------------------------------------------------------------

static const float kSmooth = 0.00201;  // a lobe no wider turns nothing aside
static const float kMostTurn = 0.98;   // of the lobe's light, so much lies in the ways that are taken
static const uint kStands = 3u;        // sheets before one lamp that one pixel asks
// A sheet that may stand before a lamp: how far off, so much of the turn at it shows at the surface, and how wide the lobe is from there.
struct Before { float far, wide; bool turns; };

// How thickly the ways lie about the plain one, by the square of the tangent of half the angle between: the lobe's own shape, drawn together.
float thick(float wide, float half2) { const float a2 = wide * wide, one = 1.0 + half2, two = a2 + half2; return a2 * one * one / (4.0 * kLampPi * two * two * kMostTurn); }
float halfTurn2(float along) { return max(1.0 - along, 0.0) / max(1.0 + along, 1e-6); }

// Whether a sheet's box may have some of a lamp's light for a place, whose way there is `way`, the lamp so far off and `spread` its half width as a
// tangent; at most how much of it is `most`.
bool standsBefore(Box b, float wide, float3 at, float3 way, float far, float spread, float side, out Before o, out float most) {
    o = { 0.0, 0.0, false }, most = 0.0;
    if (!b.any_) return false;
    const float3 middle = 0.5 * (b.low + b.high);
    // Where the way comes nearest to the box, by going to and fro between the two.
    float along = clamp(dot(middle - at, way), 0.0, far);
    float3 on = clamp(at + way * along, b.low, b.high);
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) along = clamp(dot(on - at, way), 0.0, far), on = clamp(at + way * along, b.low, b.high);
    const float off = length(at + way * along - on);
    const float3 slope = select(abs(way) < 1e-12, float3(1e-12), way);
    const float3 x = (b.low - at) / slope, y = (b.high - at) / slope, first = min(x, y), last = max(x, y);
    const float enters = max(max(first.x, first.y), first.z), leaves = min(min(last.x, last.y), last.z);
    if (enters <= leaves && leaves > 0.0) along = enters > 0.0 ? min(enters, far) : 0.5 * min(leaves, far);
    along = max(along, 1e-6);
    const float aside = off / along - spread - 2.0 * side / along;  // as a tangent
    o.far = along, o.turns = wide > kSmooth, o.wide = o.turns ? max(wide * max(1.0 - along / far, 0.0), 0.05 * wide) : 0.0;
    if (!o.turns) { most = 1.0; return aside <= 0.0; }
    const float half = tan(0.5 * atan(max(aside, 0.0)));
    const float3 reach = 0.5 * (b.high - b.low);
    const float away2 = max(dot(on - at, on - at), 1e-12), solid = min(4.0 * kLampPi, kLampPi * dot(reach, reach) / away2);
    most = aside <= 0.0 ? 1.0 : min(thick(o.wide, half * half) * solid, 1.0);
    return most > g.frame->least;
}

// How much of a lamp's light comes along the way from a sheet, and in what colour where it goes through others.
float3 comesAlong(float3 from, float3 way, float far, uint lamp, float wide) {
    float3 part = 1.0;
    float begin = 0.0;
    uint through = 0u;
    [loop] for (uint k = 0; k < 8u; ++k) {
        const Hit h = hitOf(g.table->scene, 1.0, from, way, g.frame->moment, 0.0, begin);
        part *= h.before;
        if (h.far >= far) return part;
        begin = asfloat(asuint(h.far) + 8u);
        if (openTo(h.draw, lamp)) continue;
        if (!keepsWay(h.draw) || ++through > 2u) return 0.0;
        const Met m = metAt(h, from, way, wide);
        const OtherSide other = otherSideOf(m.s, lobeOf(m.s).reflected);
        part *= other.straight * other.lobe.reflected * other.lobe.bounces;
        begin = max(begin, h.far + 2.0 * length(m.from - m.s.position));
        if (!any(part > 0.0)) return 0.0;
    }
    return 0.0;
}

// What a white matte surface sends of a lamp in the whole of its light.
float3 whiteLight(Scattering s, float3 normal, Lamp l) { s.normal = -normal; return lampBehind<kLitLamps>(s, float3(1.0), l, pointOn()); }

struct Got { float3 light; float behind, soft; };
Got passedAt(int2 p, Surface f) {
    Got o = { 0.0, 0.0, 0.0 };
    SheetFrame* frame = g.frame;
    const uint draw = drawOf(SHADED, f.triangle);
    const SurfaceCamera v = *camera();
    const Start start = startOf(v, float2(p) + f.place, f, f.normal, frame->begins == 0u ? 0.0 : asfloat(words()[frame->begins + draw]));
    const float side = surfacePixel(camera(), f);
    Scattering white = metalRough(float3(1.0), 0.0, 1.0, float3(0.0), start.at, f.normal, f.normal);
    // Morton's order over 16 by 16 pixels: any block of them has numbers that follow one another, and so lie evenly together.
    uint2 q = uint2(p) & 15u;
    q = (q | q << 2) & 0x33u, q = (q | q << 1) & 0x55u;
    const uint first = ((frame->turn << 8) + (q.x | q.y << 1)) * frame->rays;
    uint2 mine = frame->casting & lampsOf(draw);
    float soft = 0.0, all = 0.0, nearest = 1e30, behind = 0.0;
    while (any(mine != 0u)) {
        const uint lamp = nextLamp(mine);
        const Lamp l = lamps()[lamp];
        if (!isLamp<kLitLamps>(l, l.kind)) continue;
        const bool distant = l.kind == kLampDirectional || l.kind == kLampSun;
        const float3 to = l.at - start.at;
        const float away = distant ? 1e6 : max(length(to), 1e-6);
        const float3 plain = distant ? l.at : to / away;
        const float wide = l.kind == kLampRectangle ? max(length(l.x), length(l.y)) : l.size, spread = l.kind == kLampDirectional ? 0.0 : distant ? wide : wide / away;
        // The side that it lights: of a sheet either.
        const float over = dot(plain, f.normal) < 0.0 && f.sheet ? -1.0 : 1.0;
        const float3 normal = f.normal * over, flat = f.flat * over;
        const float3 whole = whiteLight(white, normal, l);
        if (!any(whole > 0.0)) continue;
        Before stands[kStands];
        float mosts[kStands] = { 0.0, 0.0, 0.0 }, close = 1e30;
        uint count = 0u;
        bool clear = false;  // some turn nothing aside: the plain way is all of theirs
        [loop] for (uint k = 0; k < frame->count; ++k) {
            Before b;
            float most;
            if (!standsBefore(boxOf(k), sheets()[k].wide, start.at, plain, away, spread, side, b, most)) continue;
            close = min(close, b.far * (1.5 * b.wide + spread) / max(1.0 - b.far / away, 0.05));
            if (!b.turns) { clear = true; continue; }
            // Of the others those that may bring the most; what else is met counts by how these are asked.
            uint least = 0u;
            [ForceUnroll] for (uint j = 1u; j < kStands; ++j) if (mosts[j] < mosts[least]) least = j;
            if (count < kStands) least = count++;
            else if (most <= mosts[least]) continue;
            [ForceUnroll] for (uint j = 0u; j < kStands; ++j) if (j == least) stands[j] = b, mosts[j] = most;
        }
        if (count == 0u && !clear) continue;
        nearest = min(nearest, close);
        const uint kinds = count + (clear ? 1u : 0u);
        EvenNumbers numbers = { 0u, seedOf(0x5ee7u, lamp) };
        float3 sum = 0.0;
        float weights = 0.0, met = 0.0, narrow = 0.0;
        [loop] for (uint k = 0; k < frame->rays; ++k) {
            numbers.index = first + k;
            const float2 inPixel = numbers.pair(2u) - 0.5;
            const float3 from = over > 0.0 ? start.start(inPixel) : start.startPast(inPixel);
            const LampWay lit = lampWay(l, from, numbers.pair(0u));
            const float cosine = dot(lit.way, normal);
            if (!(cosine > 0.0) || !any(lit.radiance > 0.0)) continue;
            const float weight = cosine * bright(lit.radiance) / (lit.density > 0.0 ? lit.density : 1.0);
            weights += weight;
            const uint which = min(uint(numbers.pair(3u).x * float(kinds)), kinds - 1u);
            Before b = { 0.0, 0.0, false };
            [ForceUnroll] for (uint j = 0u; j < kStands; ++j) if (j == which && j < count) b = stands[j];
            float3 way = lit.way;
            float half2 = 0.0;
            if (b.turns) {
                const float2 u = numbers.pair(1u);
                half2 = b.wide * b.wide * (kMostTurn * u.x) / (1.0 - kMostTurn * u.x);
                const float along = (1.0 - half2) / (1.0 + half2), across = 2.0 * sqrt(half2) / (1.0 + half2), turn = 2.0 * kLampPi * u.y;
                way = normalize(mul(float3(across * cos(turn), across * sin(turn), along), axesAbout(lit.way)));
            }
            const float leans = dot(way, normal);
            if (!(leans > 0.0) || dot(way, flat) <= 0.0) continue;
            const float begin = over > 0.0 ? 0.0 : pastOwn(g.table->scene, 1u + draw, 0u, from, way, ownNear(from - start.at, start.off), frame->moment);
            // The rays that share an answer lie so far apart where they meet the sheet.
            const float apart = 0.25 * (spread + 2.0 * b.wide);
            Hit h = hitOf(g.table->scene, 1.0, from, way, frame->moment, apart, begin);
            float3 part = h.before;
            [loop] for (uint j = 0; j < 4u && h.far < 1e9 && !keepsWay(h.draw) && openTo(h.draw, lamp); ++j) {
                h = hitOf(g.table->scene, 1.0, from, way, frame->moment, apart, asfloat(asuint(h.far) + 8u));
                part *= h.before;
            }
            if (h.far >= 1e9 || !keepsWay(h.draw) || openTo(h.draw, lamp)) continue;
            const Met m = metAt(h, from, way, side + apart * h.far);
            if (!any(m.s.straight > 0.0)) continue;
            // From the sheet on, to the same place on the lamp.
            const float3 there = m.s.position;
            float3 on = lit.way;
            float rest = kBeyond, by = 1.0;
            if (!distant) {
                const float3 place = l.kind == kLampRectangle ? from + lit.way * lit.far : l.at;
                on = place - there;
                const float before2 = max(dot(place - from, place - from), l.size * l.size), rest2 = max(dot(on, on), l.kind == kLampSphere ? l.size * l.size : 1e-12);
                rest = sqrt(rest2), on /= rest, by = before2 / rest2;
                if (l.kind == kLampRectangle) { const float3 out = normalize(cross(l.x, l.y)); by *= abs(dot(on, out)) / max(abs(dot(lit.way, out)), 1e-4); if (!shinesTo(l, on)) continue; rest *= 0.99999; }
                else rest = max(rest - l.size, 0.0);
            }
            if (dot(on, m.s.normal) >= 0.0) continue;  // the lamp stands on this side of the sheet
            const Lobe lobe = lobeOf(m.s);
            if (m.s.straightWidth <= kSmooth) {
                if (b.turns) continue;
                const OtherSide other = otherSideOf(m.s, lobe.reflected);
                part *= other.straight * other.lobe.reflected * other.lobe.bounces * float(kinds);
            } else {
                if (!b.turns) continue;
                float lies = 0.0;
                [ForceUnroll] for (uint j = 0u; j < kStands; ++j) if (j < count) lies += thick(stands[j].wide, half2);
                part *= sendsAlong(waysOf(m.s, lobe), on).mirrored * min(leans / cosine * by * float(kinds) / max(lies, 1e-20), 1e6);
            }
            if (!any(part > 0.0)) continue;
            part *= comesAlong(2.0 * there - m.from, on, rest, lamp, side + apart * h.far);
            // A way that few others stand for would show as a speck.
            const float much = max(part.r, max(part.g, part.b));
            sum += part * (weight * min(8.0 / max(much, 1e-6), 1.0));
            // Where the sheet is so far off, a step aside shows as much of another part of it.
            const float seen = h.far * 1.5 * m.s.straightWidth + (distant ? h.far : h.far / max(1.0 - h.far / away, 0.05)) * spread;
            met += much, narrow += much / max(seen, 1e-7);
        }
        const float3 light = weights > 0.0 ? whole * (sum / weights) : 0.0;
        const float b = bright(light);
        o.light += light, behind += over < 0.0 ? b : 0.0;
        if (met > 0.0) soft += b * narrow / met, all += b;
    }
    o.behind = all > 0.0 ? saturate(behind / all) : 0.0;
    o.soft = all > 0.0 ? all / max(soft, 1e-9) : nearest < 1e29 ? max(nearest, 1e-7) : 0.0;
    return o;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csPass(uint3 t : SV_DispatchThreadID) {
    if (all(t.xy == 0u)) g.count[1] = g.frame->room;
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const Surfaces seen = opaque();
    const uint n = surfaceCount(seen, p);
    At o = { 0.0, 0u, 0u, 0.0 };
    float4 light = 0.0;
    if (n > 1u) InterlockedMax(g.count[0], surfaceAt(seen, p, n - 1u).index + 1u);
    if (n != 0u) {
        const Surface f = surfaceAt(seen, p, 0u);
        if (f.lit) {
            const Got got = passedAt(p, f);
            o.depth = f.depth, o.draw = 1u + drawOf(SHADED, f.triangle), o.flat = octahedral(f.flat, 16), o.soft = got.soft;
            light = float4(got.light, got.behind);
        }
    }
    g.at[pixelOf(p)] = o;
    g.sums[pixelOf(p)] = packHalves(light);
}

float3 placeAt(float2 p, float depth) {
    const SurfaceCamera v = *camera();
    const float3 aside = v.across * p.x + v.down * p.y;
    return v.perspective == 0.0 ? v.origin + aside + v.ahead * depth : v.origin + (v.ahead + aside) * depth;
}
// So much wider than it is may the light's own softness look: the sum of the squares.
static const float kOver = 0.33;
[shader("compute")]
[numthreads(8, 8, 1)]
void csShare(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const uint cells = size().x * size().y, from = (g.pass & 1u) * cells, to = cells - from, here = pixelOf(p);
    const At w = g.at[here];
    const float4 mine = fromHalves(g.sums[from + here]);
    if (w.draw == 0u || w.soft == 0.0) { g.sums[to + here] = g.sums[from + here]; return; }
    const float3 at = placeAt(float2(p) + 0.5, w.depth), flat = fromOctahedral(w.flat, 16);
    const float side = camera()->perspective != 0.0 ? camera()->pixel * w.depth : camera()->pixel;
    const int step = 1 << g.pass;
    static const float kBy[3] = { 0.375, 0.25, 0.0625 };
    float4 sum = 0.0;
    float all = 0.0;
    [loop] for (int y = -2; y <= 2; ++y) [loop] for (int x = -2; x <= 2; ++x) {
        const int2 q = p + int2(x, y) * step;
        if (any(q < 0) || any(q >= int2(size()))) continue;
        const At b = g.at[pixelOf(q)];
        if (b.draw != w.draw) continue;
        const float3 off = placeAt(float2(q) + 0.5, b.depth) - at;
        if (abs(dot(off, flat)) > 0.1 * length(off) + 0.5 * side || dot(fromOctahedral(b.flat, 16), flat) < 0.9) continue;
        const float reach = kOver * (b.soft > 0.0 ? min(w.soft, b.soft) : w.soft);
        // The passes' widths add up as squares: each has its part.
        const float by = kBy[abs(x)] * kBy[abs(y)] * exp(-0.5 * dot(off, off) / max(reach * reach, 1e-20));
        float4 v = fromHalves(g.sums[from + pixelOf(q)]);
        v.a *= bright(v.rgb);
        sum += v * by, all += by;
    }
    sum /= max(all, 1e-20);
    sum.a = sum.a > 0.0 ? saturate(sum.a / max(bright(sum.rgb), 1e-20)) : 0.0;
    g.sums[to + here] = packHalves(all > 0.0 ? sum : mine);
}

float4 joined(float4 a, float3 thrown) { const float b = bright(a.rgb), c = bright(thrown); return float4(a.rgb + thrown, b + c > 0.0 ? a.a * b / (b + c) : 0.0); }
// And the other surfaces of a pixel have what lies on the same thing beside it.
[shader("compute")]
[numthreads(8, 8, 1)]
void csKeep(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const uint from = (g.frame->shares & 1u) * (size().x * size().y);
    const bool before = g.frame->before != 0u;
    g.table->light.Store(p, joined(fromHalves(g.sums[from + pixelOf(p)]), before ? g.table->before.Load(int3(p, 0)).rgb : float3(0.0)));
    g.table->near.Store(p, 0.0);
    const Surfaces seen = opaque();
    const uint count = surfaceCount(seen, p);
    [loop] for (uint k = 1u; k < count; ++k) {
        const Surface f = surfaceAt(seen, p, k);
        if (f.index >= g.frame->room) return;
        const uint draw = 1u + drawOf(SHADED, f.triangle);
        float4 sum = 0.0;
        float n = 0.0;
        [ForceUnroll] for (int y = -1; y <= 1; ++y) [ForceUnroll] for (int x = -1; x <= 1; ++x) {
            const int2 q = p + int2(x, y);
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const At w = g.at[pixelOf(q)];
            if (w.draw != draw || abs(w.depth - f.depth) > 0.02 * f.depth) continue;
            sum += fromHalves(g.sums[from + pixelOf(q)]), n += 1.0;
        }
        const float3 thrown = before && f.index < g.frame->before ? fromHalves(g.table->beforeRest[f.index]).rgb : float3(0.0);
        g.table->rest[f.index] = packHalves(joined(sum / max(n, 1.0), thrown));
    }
}
