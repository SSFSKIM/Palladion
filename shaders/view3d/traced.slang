//! targets spirv
// All the light of a view, by paths from the eye, each followed until it ends by chance (cpp/render/traced/traced.h says what goes in
// and comes out): the samples that a node adds to the sum that engine.light_sum holds, at the places that traced_sums.slang chose.
//
// A sample stands for a quarter of a pixel and a moment of the shutter. At each surface it meets, by what that scatters (light/ways.slang):
// one lamp drawn by what it brings, at one of its places, with what is in its way; and one way on, along which come what the thing met there sends, by the same
// rule again, the sky, and the lamps that the way finds, each lamp's light by whichever of the two finds it more surely. A see-through
// thing is met or passed by chance, but takes its share of a lamp's light. So the mean is right, with only noise about it.
// There is no fill, and a sky gives all of its light.
//
// Light that keeps its way through a thin sheet comes from one way alone, which paths on from the floor behind it would hardly ever take. So a
// matte surface asks for a lamp's light once more, by a ray that ends at the sheet and turns there (pastSheets), and paths leave out what was found so.
//
// A thread has one pixel and follows its samples one after another: as one path ends, the next begins, and the threads beside it
// need not wait for the longest path of each sample.
//
// ASKS: some surfaces wear an author's shader, whose code only its own kernel has. A thread's paths go on until one meets such a surface.
// Then all that it was at is kept in its slot and it asks (asked.slang); the next wave of threads takes up those that asked. So a frame's
// paths are followed in waves, of which a node has a fixed number: in the last one such a surface is of its look's plain colour. The slots are as many
// as a round of places has pixels, and a node has as many rounds as it needs for its list.
#ifdef ASKS
import palladion.shader;
import palladion.graph.material_points;
#endif
import palladion.gpu.push;
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"
#include "light/ways.slang"
#include "light/reach.slang"
#include "common/palladion/even_numbers.slang"
#include "palladion/light_colour.slang"
#include "view3d/traced_state.slang"
#define MET_WORDS ((uint*)g.frame)
#define MET_THINGS g.frame->things
#define MET_TAKES g.frame->takes
#define MET_ROWS g.rows
#include "view3d/met.slang"
#include "view3d/traced_learned.slang"
#ifdef ASKS
#include "asked.slang"
#endif

typedef DescriptorHandle<RaytracingAccelerationStructure> Things;

// In stream memory; traced.cpp's. The words after them, at places told in words from the frame's beginning, are each moment's lamps, the lobes' table,
// view3d::Takes and what a hit is of (met.slang).
struct TracedMoment {
    SurfaceCamera camera;
    float4 overhead, horizon, ground;  // the sky, whole
    float4 mirrored[3];                // and what is mirrored of it, which its author may say apart
    float near, far;                   // along the camera's axis: what an eye sees lies between
    uint lamps;
    uint bit;                          // as the structures have it
};
struct TracedFrame {
    uint seed;
    uint lamps;            // how many
    uint lobes, takes, things;
    uint has;              // 1: `casters`, 2: `veils`, 4: something is shown as written, for which the sum has a place
    uint reach;            // which lamps light what, and what is in their way (light/reach.slang); 0: every one all
    uint casting;          // for `casters`, by the first draw of a structure where the others of it are, both counted from here
    uint steps;            // how many of `moment` there are, each for as many samples
    float cell;            // how wide the cells are that paths learn by, in pixels at their distance
    uint sheets;           // of light that keeps its way through sheets, 0: there is none. Between which widths their lobes lie that turn it aside, 0 for
                           // none; whether there are others; and sheets.h's three words a draw
    uint pad;
    float4 background;     // display-linear, as what is shown as written is: linear sRGB; all light is linear Rec. 2020 (light_colour.slang)
    TracedMoment moment[8];
};
struct Traced {
    TracedFrame* frame;
    Shaded* shaded;
    Quarters* light;
    [MayBeNull] Quarters* shown;  // with `has` & 4
    float* squares;        // of each pixel's samples' brightness, summed
    More* more;            // the samples there are to follow
    float* pieces;         // what is summed in pieces
    Work* work;
    Things seen;           // all that a view shows of surfaces, in either way
    Things casters, veils; // what throws a lamp's shadow, opaque and not
    [MayBeNull] uint64_t* rows;        // where the values are that copies have of their own look (met.slang, OwnLook)
    Heard* heard;          // what the paths are told, for the next node's
    [MayBeNull] Cell* cells;           // what those before were; null: there were none
    uint dispatch;         // which of kDispatches; ASKS: the round
    uint wave;             // ASKS: kResumes, kAsksNoMore, and the turn that it asks in
#ifdef ASKS
    Asks* asks;
#endif
};
[[vk::push_constant]] ConstantBuffer<Traced> g;
static const uint kTurn = 1u, kResumes = 2u, kAsksNoMore = 4u;

static const uint kLampCasts = 1u << 7;  // of a lamp's flags: things are in its way
static const uint kMostSteps = 4096u;  // paths end by chance long before: from kLong steps on, one in fifty at each
static const uint kLong = 64u;
// Which numbers of a sample say what.
static const uint kSpot = 0u, kMoment = 1u, kLens = 2u, kSteps = 4u, kEachStep = 4u, kTurns = 1u << 16;

struct Path {
    EvenNumbers numbers;
    uint bit;              // the moment's, as the structures have it
    TracedMoment* moment;
};
// A number for each layer that a path meets on its way: copies of a thing have its draw and its triangles.
float byLayer(Path path, uint step, uint instance, uint draw, uint triangle) {
    return unitOf(seedOf(seedOf(path.numbers.seed ^ path.numbers.index * 0x9e3779b9u, step), seedOf(seedOf(draw, instance), triangle)));
}
bool meets(uint take, Path path, uint instance, uint draw, uint triangle, uint step) {
    if (take >= kTakesAll) return true;
    return take != 0u && byLayer(path, step, instance, draw, triangle) >= lets(take);
}
// Which draw a structure's part is of.
uint drawOf(uint first, uint geometry) {
    uint* things = MET_WORDS + MET_THINGS;
    return geometry == 0u ? first : things[things[3u * first + 2u] + geometry - 1u];
}
// The first thing on a way that is not passed.
Hit firstOn(float3 from, float3 way, float begin, float end, Path path, uint step) {
    Hit o = { 1.0, 1.0, 1.0, 1e9, 0u, 0u, 0.0 };
    RayDesc r = rayOf(from, way, end);
    r.TMin = begin;
#ifdef GLASS
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(g.seen, RAY_FLAG_NONE, path.bit, r);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const uint draw = q.CandidateInstanceID() + q.CandidateGeometryIndex(), triangle = q.CandidatePrimitiveIndex();
            if (meets(takes(draw, triangle, q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), 0.0), path, q.CandidateInstanceIndex(), draw, triangle, step)) q.CommitNonOpaqueTriangleHit();
        }
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(g.seen, RAY_FLAG_NONE, path.bit, r);
    q.Proceed();
#endif
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return o;
    o.far = q.CommittedRayT(), o.draw = q.CommittedInstanceID(), o.triangle = q.CommittedPrimitiveIndex(), o.corner = q.CommittedTriangleBarycentrics(), o.placed = q.CommittedObjectToWorld3x4(), o.instance = q.CommittedInstanceIndex();
    o.draw = drawOf(o.draw, q.CommittedGeometryIndex());
    return o;
}
uint casterOf(uint first, uint geometry) {
    uint* casting = MET_WORDS + g.frame->casting;
    return geometry == 0u ? first : casting[casting[first] + geometry - 1u];
}
// Whether a thing is in a lamp's way.
bool blocks(uint draw, uint lamp) { return g.frame->reach == 0u || hasLamp(lampsBlockedBy(MET_WORDS + g.frame->reach, draw), lamp); }
// How much of a lamp's light comes along a way as far as `end`.
float open(float3 from, float3 way, float end, Path path, uint lamp) {
    if ((g.frame->has & 1u) != 0u && g.frame->reach != 0u) {
        RayQuery<RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
        q.TraceRayInline(g.casters, RAY_FLAG_NONE, path.bit, rayOf(from, way, end));
        while (q.Proceed())
            if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && blocks(casterOf(q.CandidateInstanceID(), q.CandidateGeometryIndex()), lamp)) q.CommitNonOpaqueTriangleHit();
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return 0.0;
    } else if ((g.frame->has & 1u) != 0u) {
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
        q.TraceRayInline(g.casters, RAY_FLAG_NONE, path.bit, rayOf(from, way, end));
        q.Proceed();
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return 0.0;
    }
    uint took = 0u;
#ifdef GLASS
    if ((g.frame->has & 2u) != 0u) {
        RayQuery<RAY_FLAG_NONE> q;
        q.TraceRayInline(g.veils, RAY_FLAG_NONE, path.bit, rayOf(from, way, end));
        while (q.Proceed())
            if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && blocks(q.CandidateInstanceID() + q.CandidateGeometryIndex(), lamp))
                took = min(took + takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), 0.0, q.CandidateObjectToWorld3x4(), 0.0), kTakesAll);
        if (took >= kTakesAll) return 0.0;
    }
#endif
    return lets(took);
}
// A way as its ray goes: under the triangle's own plane, where a smooth normal still sees light, along it.
float3 above(float3 way, float3 flat) {
    const float over = dot(way, flat);
    return over < 0.0 ? normalize(way - flat * over) : way;
}
// What one of two ways to find the same light counts by, `mine` how thickly it looks there and `other` the other one.
float counts(float mine, float other) {
    const float share = other / mine;
    return 1.0 / (1.0 + share * share);
}
float arriving(Lamp l, uint lamp, Met m, LampWay to, Path path) {
    if ((l.flags & kLampCasts) == 0u) return 1.0;
    return open(m.from, above(to.way, m.flat), to.far * .99999, path, lamp);
}

// A surface as a way leaves it: a thin sheet from its other side, where the way goes there.
Met leftBy(Met m, float3 way) {
    if (dot(way, m.s.normal) < 0.0) m.from = 2.0 * m.s.position - m.from, m.flat = -m.flat;
    return m;
}

// How a surface sends a lamp's light on to a path. What the path meets after a surface that sends light far apart is taken as rougher than
// it is, for that light alone and less so with each sample: that a polished thing throws a small lamp's light on what stands about it is
// found by few paths otherwise, and stands as a dot for each. A lobe so wide gathers the light from all of the thing that faces within it.
// Of a bent thing (a tube, a ball) that is a small part, which looks the same from the place that is lit, so it is as much light. On a flat
// one it would be all of a wall, and the bright shape that a box throws on the floor would be smeared over it: that one is left sharp.
static const float kSoftest = .35;  // the first sample's lobe is that wide at most, after a matte surface
static const float kSeenAs = .1;    // and no wider than what faces within it is seen, from the place that is lit
struct Shape {
    Scattering s;
    Lobe lobe;
};
// How far a lamp's own width spreads what a mirror throws on, squared, as a lobe's width has it.
float spreads(Lamp l, float3 at) {
    const float3 to = l.at - at;
    return .25 * (l.kind == kLampSun ? l.size * l.size : l.kind == kLampSphere ? l.size * l.size / dot(to, to) : l.kind == kLampRectangle ? min(dot(l.x, l.x), dot(l.y, l.y)) / dot(to, to) : 0.0);
}
Shape shapeFor(Scattering s, Lobe lobe, Lamp l, float least, LobeTableAt table) {
    Shape o = { s, lobe };
    if (least <= s.width) return o;
    const float wide2 = least * least - spreads(l, s.position);
    if (wide2 <= s.width * s.width) return o;
    o.s.width = sqrt(wide2), o.lobe = lobeOf(o.s, table);
    o.lobe.bounces = lobe.bounces * lobe.reflected / max(o.lobe.reflected, 1e-6), o.lobe.matte = lobe.matte;
    return o;
}
// `other`: of a thin sheet, what it sends of what comes to its other side.
float brings(Shape as, OtherSide other, Lamp l) {
    const LampLight one = lampLight<kLitLamps>(as.s, as.lobe, l);
    float all = one.cosine > 0.0 ? max(dot(one.total(), float3(1)), 0.0) : 0.0;
    if (other.any_()) all += max(dot(lampBehind<kLitLamps>(as.s, other, l, pointOn()), float3(1)), 0.0);
    return all;
}

// Where others found light, from where a path is.
static const float kGuided = .8;  // of the ways that aren't a lobe's, the share that goes there once enough is known
// How much has to be known for half of that: 64 ways for each part of the square. A guide that is wrong still gives most paths a little less than
// what is right and few of them many times it, over many things on the way: with 64 ways in all a white room lacked 3 % of its light after 1,024 samples.
static const float kKnown = 4096.0;
struct Guide {
    float3x3 axes;
    uint cell;
    float share, light;
};
Guide guideAt(float3 at, float3 normal, float edge, float3 aside) {
    Guide o;
    const uint side = facing(normal);
    o.axes = axesAbout(facingOf(side)), o.cell = cellOf(at, side, edge, aside), o.share = 0.0, o.light = 0.0;
    if (g.cells == nullptr) return o;
    const float heard = g.cells[o.cell].heard;
    o.share = kGuided * heard / (heard + kKnown), o.light = g.cells[o.cell].light;
    return o;
}
// Of a row's or a part's: where its own share of all ways begins and ends.
float2 rowOf(Cell* c, uint row) { return float2(row != 0u ? float(sixteen(c->rows[(row - 1u) / 2u], row - 1u)) : 0.0, float(sixteen(c->rows[row / 2u], row))) / 65535.0; }
float2 wayOf(Cell* c, uint row, uint k) {
    const uint at = row * kWaysAcross + k;
    return float2(k != 0u ? float(sixteen(c->ways[(at - 1u) / 2u], at - 1u)) : 0.0, float(sixteen(c->ways[at / 2u], at))) / 65535.0;
}
// How thickly its ways lie about one, to the unit of solid angle.
float guides(Guide u, float3 way) {
    const float3 to = mul(u.axes, way);
    if (to.z <= 0.0) return 0.0;
    const uint part = partOf(squareOf(to.xy));
    const float2 row = rowOf(g.cells + u.cell, part / kWaysAcross), of = wayOf(g.cells + u.cell, part / kWaysAcross, part % kWaysAcross);
    return (row.y - row.x) * (of.y - of.x) * float(kWays) * to.z / kLampPi;
}
float3 guided(Guide u, float2 of) {
    Cell* c = g.cells + u.cell;
    uint row = 0u, k = 0u;
    for (uint half = kWaysAcross / 2u; half != 0u; half /= 2u) row += of.y >= rowOf(c, row + half - 1u).y ? half : 0u;
    const float2 y = rowOf(c, row);
    for (uint half = kWaysAcross / 2u; half != 0u; half /= 2u) k += of.x >= wayOf(c, row, k + half - 1u).y ? half : 0u;
    const float2 x = wayOf(c, row, k);
    const float2 to = discOf((float2(k, row) + saturate(float2(of.x - x.x, of.y - y.x) / max(float2(x.y - x.x, y.y - y.x), 1e-6))) / float(kWaysAcross));
    return normalize(mul(float3(to, sqrt(max(1.0 - dot(to, to), 0.0))), u.axes));
}
Sends sendsAlong(Ways ways, Guide u, float3 way) {
    Sends o = sendsAlong(ways, way);
    // To a sheet's other side they go by the cosine alone.
    if (u.share > 0.0 && o.density > 0.0 && dot(ways.axes[2], way) > 0.0) o.density += (1.0 - ways.beyond) * (1.0 - ways.mirrored) * u.share * (guides(u, way) - dot(ways.axes[2], way) / kLampPi);
    return o;
}
// What a surface sends of a lamp's light along a way.
Sends sendsFrom(Ways ways, Scattering s, Lobe lobe, Lamp l, float least, LobeTableAt table, float3 way) {
    const Shape as = shapeFor(s, lobe, l, least, table);
    return sendsAlong(as.s.width == s.width ? ways : waysOf(as.s, as.lobe), way);
}
bool taken(Ways ways, Guide u, float3 of, out float3 way) {
    const float z = ways.beyond > 0.0 ? (of.z - ways.beyond) / (1.0 - ways.beyond) : of.z;
    if (!(z >= ways.mirrored && z - ways.mirrored < (1.0 - ways.mirrored) * u.share)) return taken(ways, of, way);
    way = guided(u, of.xy);
    return dot(way, ways.axes[2]) > 0.0;
}

// ---- a lamp's light that comes straight on through thin sheets -------------------------------------------------------

static const float kTurnsNone = .00201;  // a lobe no wider turns nothing aside
static const float kWideGloss = .15;     // a gloss as wide sends light on as a matte surface does; what a narrower one mirrors finds the sheet by its own ways
bool turnsNone(Scattering s) { return s.straightWidth <= kTurnsNone; }
bool letsBy(uint draw, uint lamp) { uint* of = MET_WORDS + g.frame->sheets + 3u + 3u * draw; return hasLamp(uint2(of[0], of[1]), lamp); }
bool letsStraight(uint draw) { return MET_WORDS[g.frame->sheets + 5u + 3u * draw] != 0u; }
// Along a way: as far as the first sheet that turns light aside, or something that is in the lamp's way, or `far`. `part`: what the others before it let through.
struct Ahead {
    Met m;
    float3 part;
    bool turns, some;  // whether such a sheet was met; and whether another was
};
Ahead aheadOf(float3 from, float3 way, float far, uint lamp, Path path, uint step, LobeTableAt table) {
    Ahead o;
    o.part = 1.0, o.turns = o.some = false;
    float begin = 0.0;
    [loop] for (uint k = 0u; k < 16u; ++k) {
        const Hit h = firstOn(from, way, begin, far, path, step + (k << 12));
        if (h.far >= 1e9) return o;
        begin = asfloat(asuint(h.far) + 8u);
        if (letsBy(h.draw, lamp)) continue;
        if (!letsStraight(h.draw)) break;
        o.m = metAt(h, from, way, 0.0, true);
        if (!any(o.m.s.straight > 0.0)) break;
        if (!turnsNone(o.m.s)) { o.turns = true; return o; }
        const OtherSide past = otherSideOf(o.m.s, lobeOf(o.m.s, table).reflected);
        o.part *= past.straight * past.lobe.reflected * past.lobe.bounces, o.some = true;
        begin = max(begin, h.far + 2.0 * length(o.m.from - o.m.s.position));
    }
    o.part = 0.0;
    return o;
}
// What a surface sends on of a lamp's light so: of all but a narrow gloss. `place`: which of the lamp's.
float3 pastSheets(Walk w, Met m, Ways ways, Lamp l, uint lamp, float2 place, LobeTableAt table) {
    uint* of = MET_WORDS + g.frame->sheets;
    const float narrow = asfloat(of[0]), wide = asfloat(of[1]);
    const float2 a = w.path.numbers.pair(kTurns + 2u * w.step), b = w.path.numbers.pair(kTurns + 2u * w.step + 1u);
    const bool turns = wide > 0.0 && (of[2] == 0u || b.y < .5);
    const float by = wide > 0.0 && of[2] != 0u ? 2.0 : 1.0;
    const LampWay to = lampWay(l, m.from, place);
    float3 way = to.way;
    float density = to.density > 0.0 ? to.density : 1.0;
    if (turns) {  // by any of the lobes that lie between: each width as likely as its logarithm says
        const float width = narrow * pow(wide / narrow, b.x), h = width * width * a.x / max(1.0 - a.x, 1e-6);
        const float along = (1.0 - h) / (1.0 + h), across = 2.0 * sqrt(h) / (1.0 + h), turn = 2.0 * kLampPi * a.y;
        way = normalize(mul(float3(across * cos(turn), across * sin(turn), along), axesAbout(to.way)));
        density = (1.0 + h) * (1.0 + h) / (4.0 * kLampPi) * (1.0 / (narrow * narrow + h) - 1.0 / (wide * wide + h)) / (2.0 * log(wide / narrow));
    }
    const Sends sends = sendsAlong(ways, way);
    float3 light = sends.matte + (dot(way, m.s.normal) > 0.0 && m.s.width >= kWideGloss ? sends.mirrored : float3(0.0));
    if (!any(light > 0.0) || !(density > 0.0)) return 0.0;
    m = leftBy(m, way);
    const uint step = 0x400u + w.step;
    const Ahead first = aheadOf(m.from, above(way, m.flat), turns ? 1e6 : to.far * .99999, lamp, w.path, step, table);
    light *= first.part * (by / density);
    if (!turns) return first.some && !first.turns ? light * to.radiance : 0.0;
    if (!first.turns || !any(light > 0.0)) return 0.0;
    const Met there = leftBy(first.m, -first.m.s.normal);
    const LampWay on = lampWay(l, there.from, place);
    if (dot(on.way, first.m.s.normal) >= 0.0) return 0.0;  // the lamp stands on this side of the sheet
    light *= sendsAlong(waysOf(first.m.s, lobeOf(first.m.s, table)), on.way).mirrored * ((l.flags & kLampLessMirrored) != 0u ? l.less : 1.0) * on.radiance / (on.density > 0.0 ? on.density : 1.0);
    if (!any(light > 0.0)) return 0.0;
    const Ahead rest = aheadOf(there.from, above(on.way, there.flat), on.far * .99999, lamp, w.path, step + 0x200u, table);
    return rest.turns ? float3(0.0) : light * rest.part;
}
// Of what a sheet sends straight on of a lamp's light, what the path has to find itself.
Sends unasked(Sends s, Met m, float3 way, uint alone) {
    if (g.frame->sheets != 0u && dot(way, m.s.normal) < 0.0) s.mirrored *= turnsNone(m.s) ? unpackHalf2(alone).x : unpackHalf2(alone).y;
    return s;
}
// And how much of what the path carries on is of that kind: nothing of what a surface sent on that asked. One sheet that turns light aside is asked past, but no second.
uint aloneAfter(Sends s, Met m, float3 way, uint alone) {
    const float all = lightLuminance(s.light()), mirrored = all > 0.0 ? saturate(lightLuminance(s.mirrored) / all) : 0.0;
    float2 on = m.s.width < kWideGloss ? 1.0 : 0.0;
    if (dot(way, m.s.normal) < 0.0) on = turnsNone(m.s) ? unpackHalf2(alone) : float2(unpackHalf2(alone).y, 1.0);
    return packHalf2(on.x * mirrored, on.y * mirrored);
}

struct Found {
    float3 light, shown;
    bool lit;
};
// A sample on its way.
struct Walk {
    Path path;
    float3 from, way, towards;  // `towards`: the light's own way, where the ray goes along the triangle
    float begin, end;
    float3 part, glint;         // of the light found next, what gets to the eye; and what of that the last surface mirrored
    uint step;
    uint told;                  // of whom the light that the next thing sends is told: a cell's part, counted from 1
    float ahead;                // and what of it is known already
    float hope;                 // how much light the first thing sends on, as its cell knows; 0: it doesn't
    uint back;                  // whom it tells at its end what came back in all: a cell, counted from 1
    float backOf, backBefore;   // what of that gets to the eye, and what the eye had before it
    float spread;               // how far apart the surfaces so far sent what comes along: 0 as a mirror does, 1 as a matte one
    float gone;                 // how long the path is so far
    uint alone;                 // two halves: how much of what a lamp sends straight on through the next sheet is found by the path alone, if that turns no light aside and if it does
    Found found;
};
// What came along the way that a cell gave or could have given.
void tell(inout Walk w, float light) {
    if (w.told == 0u) return;
    const uint at = w.told - 1u;
    const float whole = clamp(light + w.ahead, 0.0, kHeardMost), by = unitOf(seedOf(w.path.numbers.seed ^ w.path.numbers.index * 0x9e3779b9u, 0x100u + w.step));
    Heard* cell = g.heard + at / kWays;
    const uint k = at % kWays, light = uint(whole * kHeardUnit + by), square = uint(whole * whole * kSquareUnit + by);
    uint lights, squares;
    InterlockedAdd(cell->light[k], light, lights), InterlockedAdd(cell->square[k], square, squares);
    const uint over = past(lights, light) | past(squares, square) << 16;
    if (over != 0u) InterlockedAdd(cell->over[k], over);
    InterlockedAdd(cell->count[k], 1u);
    w.told = 0u;
}
Walk begun(uint2 p, uint n) {
    TracedFrame* f = g.frame;
    const uint quarter = n & 3u;
    Walk w;
    w.path.numbers = { n >> 2, seedOf(f->seed, seedOf(p.x | p.y << 16, quarter)) };
    w.path.moment = &g.frame->moment[min(uint(w.path.numbers.pair(kMoment).x * float(f->steps)), f->steps - 1u)];
    w.path.bit = w.path.moment->bit;
    const SurfaceCamera camera = w.path.moment->camera;
    const float2 px = float2(p) + (float2(quarter & 1u, quarter >> 1) + w.path.numbers.pair(kSpot)) * .5;
    const float3 aside = camera.across * px.x + camera.down * px.y;
    const bool perspective = camera.perspective != 0.0;
    w.from = camera.origin + (perspective ? 0.0 : aside), w.way = camera.ahead + (perspective ? aside : 0.0);
    const float along = length(w.way);
    w.way /= along, w.towards = w.way;
    w.begin = w.path.moment->near * along, w.end = w.path.moment->far * along;
    w.part = 1.0, w.glint = 0.0, w.step = 0u, w.told = 0u, w.ahead = 0.0, w.hope = 0.0, w.spread = 0.0, w.back = 0u, w.backOf = 0.0, w.backBefore = 0.0, w.gone = 0.0, w.alone = packHalf2(1.0, 1.0);
    w.found = { 0.0, f->background.rgb, false };
    return w;
}
static const uint kEnds = 0u, kGoesOn = 1u, kAsks = 2u;
// As far as the next surface, and what that sends. kAsks: that is the shader's to say that the surface wears.
uint follow(inout Walk w, inout Hit h) {
    TracedMoment* now = w.path.moment;
    if (w.step == kMostSteps) return kEnds;
    h = firstOn(w.from, w.way, w.begin, w.end, w.path, w.step);
    if (h.far >= 1e9) {
        tell(w, lightLuminance(skyRadiance(w.towards.z, now->overhead.rgb, now->horizon.rgb, now->ground.rgb)));
        if (w.step != 0u)
            w.found.light += (w.part - w.glint) * skyRadiance(w.towards.z, now->overhead.rgb, now->horizon.rgb, now->ground.rgb) + w.glint * skyRadiance(w.towards.z, now->mirrored[0].rgb, now->mirrored[1].rgb, now->mirrored[2].rgb);
        return kEnds;
    }
    Met m = metAt(h, w.from, w.way, 0.0, w.step != 0u);
    if (w.step == 0u && !m.front && !m.sided) {  // an eye doesn't see it from there
        uint past = 0u;
        do {
            w.begin = asfloat(asuint(h.far) + 8u);
            h = firstOn(w.from, w.way, w.begin, w.end, w.path, w.step);
            if (h.far >= 1e9 || ++past == 64u) return kEnds;
            m = metAt(h, w.from, w.way, 0.0, w.step != 0u);
        } while (!m.front && !m.sided);
    }
#ifdef ASKS
    if ((g.wave & kAsksNoMore) == 0u && askedLook(g.asks, h.draw) != kNoLook) return kAsks;
#endif
    return sendOn(w, h, m) ? kGoesOn : kEnds;
}
// What the surface that a path has met sends to where it came from; and a way on from there. False: the path ends.
bool sendOn(inout Walk w, Hit h, Met m) {
    TracedFrame* f = g.frame;
    TracedMoment* now = w.path.moment;
    if (m.shown) {
        if (w.step == 0u) w.found.shown = m.colour;
        else w.found.light += w.part * toLight(m.colour);
        tell(w, lightLuminance(toLight(m.colour)));
        return false;
    }
    if (w.step == 0u) w.found.lit = true, w.found.shown = 0.0;
    w.begin = 0.0, w.end = 1e6, w.gone += h.far;
    w.found.light += w.part * m.s.emitted;

    Lamp* lamps = (Lamp*)(MET_WORDS + now->lamps);
    const LobeTableAt table = { (uint4*)(MET_WORDS + f->lobes) };
    const Lobe lobe = lobeOf(m.s, table);
    const float least = min(min(w.spread, kSoftest), kSeenAs * m.bent * h.far) * pow(1.0 + float(w.path.numbers.index) / 16.0, -1.0 / 6.0);
    const uint2 mine = f->reach != 0u ? lampsThatLight(MET_WORDS + f->reach, h.draw) : uint2(~0u);
    const Ways ways = waysOf(m.s, lobe);
    const uint at = kSteps + kEachStep * w.step;
    const uint scattered = seedOf(w.path.numbers.seed ^ w.path.numbers.index * 0x9e3779b9u, 0x200u + w.step);
    const SurfaceCamera eye = g.frame->moment[0].camera;
    const float edge = max((eye.perspective != 0.0 ? length(m.from - eye.origin) : 1.0) * eye.pixel * f->cell, 1e-6);
    const Guide guide = guideAt(m.from, m.s.normal, edge, float3(scattered & 1023u, scattered >> 10 & 1023u, scattered >> 20 & 1023u) / 1024.0);
    float sentOn = lightLuminance(m.s.emitted) + lightLuminance(max(lobe.matte + lobe.reflected * lobe.bounces, 0.0)) * guide.light;
    const float2 of = w.path.numbers.pair(at), chance = w.path.numbers.pair(at + 1u);
    // A thin sheet stands in two cells, one at each side, and the way on from it is of one of them.
    const bool sheet = ways.beyond > 0.0, behind = sheet && chance.x < ways.beyond;
    Guide other = guide;
    if (sheet) other = guideAt(leftBy(m, -m.s.normal).from, -m.s.normal, edge, float3(scattered & 1023u, scattered >> 10 & 1023u, scattered >> 20 & 1023u) / 1024.0), sentOn += lightLuminance(ways.across) * other.light;
    OtherSide past = otherSideOf(m.s, lobe.reflected);
    if (past.keeps()) shapeLobe(past.lobe, past.on, table);

    // One lamp: of those so far, each as likely as what it brings.
    float all = 0.0, brought = 0.0, pick = w.path.numbers.pair(at + 3u).x;
    uint which = 0u;
    for (uint k = 0u; k < f->lamps; ++k) {
        const float one = k >= 64u || hasLamp(mine, k) ? brings(shapeFor(m.s, lobe, lamps[k], least, table), past, lamps[k]) : 0.0;
        if (!(one > 0.0)) continue;
        all += one;
        const float share = one / all;
        if (pick < share) which = k, brought = one, pick /= share;
        else pick = (pick - share) / (1.0 - share);
    }
    if (all > 0.0) {
        const float2 place = w.path.numbers.pair(at + 2u);
        const LampWay to = lampWay(lamps[which], m.from, place);
        const float3 sent = unasked(sendsFrom(ways, m.s, lobe, lamps[which], least, table, to.way), m, to.way, w.alone).of(lamps[which]) * to.radiance;
        if (any(sent != 0.0)) {
            const float share = brought / all;
            const float by = to.density == 0.0 ? 1.0 / share : counts(share * to.density, sendsAlong(ways, guide, to.way).density) / (share * to.density);
            const float3 light = sent * (by * arriving(lamps[which], which, leftBy(m, to.way), to, w.path));
            w.found.light += w.part * light, sentOn += lightLuminance(light);
        }
        if (f->sheets != 0u && (lamps[which].flags & kLampCasts) != 0u) {
            const float3 light = pastSheets(w, m, ways, lamps[which], which, place, table) * (all / brought);
            w.found.light += w.part * light, sentOn += lightLuminance(light);
        }
    }

    // And a way on, which may find a lamp too.
    tell(w, sentOn);
    // Whether it goes on at all, before a way is chosen: a way that is taken often because much light comes along it carries as much less, and
    // to end by what it carries would undo the choice. By what the light still to be found is of all that the pixel gets, as the cells know it.
    const float3 sendsBack = w.part * max(lobe.matte + lobe.reflected * lobe.bounces, 0.0), sendsPast = w.part * ways.across, sendsOn = sendsBack + sendsPast;
    const float hope = lightLuminance(sendsBack) * guide.light + lightLuminance(sendsPast) * other.light;
    // One surface of a path hears at its end what came back to it, each as likely; of a sheet the side that the way goes on from.
    const float hears = !sheet ? lightLuminance(sendsBack) : behind ? lightLuminance(sendsPast) / ways.beyond : lightLuminance(sendsBack) / (1.0 - ways.beyond);
    if (hears > 1e-6 && unitOf(scatterBits(scattered ^ 0x5bd1e995u)) * float(w.step + 1u) < 1.0)
        w.back = (behind ? other.cell : guide.cell) + 1u, w.backOf = hears, w.backBefore = lightLuminance(w.found.light);
    if (w.step == 0u) w.hope = guide.share > 0.0 ? hope : 0.0;
    else {
        const float goes = clamp(w.hope > 0.0 && guide.share > 0.0 ? hope / w.hope : w.step >= 2u ? max(sendsOn.r, max(sendsOn.g, sendsOn.b)) : 1.0, .05, w.step >= kLong ? .98 : 1.0);
        if (chance.y >= goes) return false;
        w.part /= goes;
    }
    if (!taken(ways, guide, float3(of, chance.x), w.towards)) return false;
    const Sends sends = sendsAlong(ways, guide, w.towards);
    if (!(sends.density > 0.0)) return false;
    const Guide on = behind ? other : guide;
    const float3 square = mul(on.axes, w.towards);
    if (square.z > 0.0) w.told = on.cell * kWays + partOf(squareOf(square.xy)) + 1u;
    w.ahead = 0.0;
    w.part /= sends.density;
    m = leftBy(m, w.towards);
    for (uint k = 0u; k < f->lamps; ++k) {
        LampWay to;
        if (lamps[k].kind == kLampDirectional || (k < 64u && !hasLamp(mine, k)) || !lampAlong(lamps[k], m.from, w.towards, to)) continue;
        const float by = all > 0.0 ? counts(sends.density, brings(shapeFor(m.s, lobe, lamps[k], least, table), past, lamps[k]) / all * to.density) : 1.0;
        if (!(by > 0.0)) continue;
        const float3 light = to.radiance * (by * arriving(lamps[k], k, m, to, w.path));
        w.found.light += w.part * unasked(sendsFrom(ways, m.s, lobe, lamps[k], least, table, w.towards), m, w.towards, w.alone).of(lamps[k]) * light, w.ahead += lightLuminance(light);
    }
    if (f->sheets != 0u) w.alone = aloneAfter(sends, m, w.towards, w.alone);
    w.part *= 1.0 - m.shut, w.glint = w.part * sends.mirrored, w.part *= sends.light();
    if (!(max(w.part.r, max(w.part.g, w.part.b)) > 0.0)) return false;
    w.spread = max(w.spread, behind ? chance.x < ways.beyond * ways.keeps ? m.s.straightWidth : 1.0 : (chance.x - ways.beyond) < ways.mirrored * (1.0 - ways.beyond) ? m.s.width : 1.0);
    w.from = m.from, w.way = above(w.towards, m.flat);
    ++w.step;
    return true;
}

// What a sample has found at its end, which one of the cells that it went by is told.
float3 ended(Walk w, uint n) {
    const float3 got = select(isfinite(w.found.light), w.found.light, 0.0);
    if (w.back != 0u) {
        Heard* cell = g.heard + (w.back - 1u);
        const uint came = uint(clamp((lightLuminance(got) - w.backBefore) / w.backOf, 0.0, kHeardMost) * kBackUnit + unitOf(scatterBits(w.path.numbers.seed ^ n)));
        uint backs;
        InterlockedAdd(cell->back, came, backs);
        if (past(backs, came) != 0u) InterlockedAdd(cell->backOver, 1u);
        InterlockedAdd(cell->paths, 1u);
    }
    return got;
}

#ifdef ASKS
// The answer of the shader that the surface wears which a path has met. An occlusion of the author's holds nothing back of what is followed from thing to thing.
uint answered(inout Walk w, Hit h, uint4 words) {
    Met m = metAt(h, w.from, w.way, 0.0, w.step != 0u);
    const MaterialRecord r = unpackMaterial(words, m.s.normal);
    if (r.opacity < 1.0 && byLayer(w.path, 0x300u + w.step, h.instance, h.draw, h.triangle) >= r.opacity) {
        w.begin = asfloat(asuint(h.far) + 8u);
        return kGoesOn;
    }
    if (r.alone) {
        if (w.step == 0u) w.found.lit = true, w.found.shown = 0.0;
        w.found.light += w.part * r.emitted;
        tell(w, lightLuminance(r.emitted));
        return kEnds;
    }
    const float3 normal = r.bent ? towardsViewer(r.normal, -w.way) : m.s.normal;
    // What the eye sees is as its author has it, and what goes on to others is no more than came.
    m.s = metalRough(w.step == 0u ? r.base : min(r.base, 1.0), r.metal, r.roughness, r.emitted, m.s.position, normal, -w.way, m.specular);
    m.s.width = widthInPixel(m.s.width, 0.0, r.spread);
    m.shown = false, m.shut = 0.0;
    return sendOn(w, h, m) ? kGoesOn : kEnds;
}
// How a path meets a thing: what the eye sees straight as its camera's pixels lie there, and the rest as wide as a pixel at the length of the whole path.
SeenBy seenBy(Walk w, Hit h) {
    const SurfaceCamera eye = w.path.moment->camera;
    SeenBy by = {};
    by.way = w.way;
    if (w.step != 0u) {
        by.wide = eye.pixel * (eye.perspective != 0.0 ? w.gone + h.far : 1.0);
        waysAcross(w.way, by.x, by.y);
        return by;
    }
    const float3 axis = cross(eye.down, eye.across);
    const float deep = eye.perspective != 0.0 ? h.far * dot(w.way, axis) / dot(eye.ahead, axis) : 1.0;  // a line's way for each unit of it adds `across` a pixel
    by.wide = max(length(eye.across), length(eye.down)) * deep;
    by.x = eye.across * (deep / by.wide), by.y = eye.down * (deep / by.wide);
    return by;
}
// A thread that waits for an answer.
struct Waits {
    Walk walk;
    Hit hit;
    uint at, index, n;     // whose samples it follows: the list's entry, the pixel's place in it and the sample
};
struct Kept { uint4 words[16]; };  // as many as traced.cpp's kWaits: a float3 that begins inside of 16 bytes can't lie in memory as it is
static const uint kWaits = 64u;
Kept* keptAt(uint slot) { return (Kept*)((uint*)g.asks + (g.asks->own + kWaits * slot)); }
static const uint kAskersAcross = 128u;  // traced.cpp's

[shader("compute")]
[numthreads(8, 8, 1)]
void csPaths(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex) {
    if (sizeof(Waits) > 4u * kWaits) return;  // and no picture comes of it
    Waits o;
    uint slot = 64u * (group.y * kGroupsAcross + group.x) + index;
    const bool resumes = (g.wave & kResumes) != 0u;
    if (resumes) {
        const uint turn = (g.wave & kTurn) ^ 1u, i = 64u * (group.y * kAskersAcross + group.x) + index;
        if (i >= min(g.asks->counts[turn][g.asks->codes].load(), g.asks->slots)) return;
        slot = listOf(g.asks, turn, g.asks->codes)[i];
        o = reinterpret<Waits>(*keptAt(slot));
    } else {
        o.at = kRoundOf * g.dispatch + slot / 64u, o.index = index;
        if (o.at >= g.work->count || slot >= g.asks->slots) return;
        o.n = g.more[o.at].first;
    }
    const uint2 size = uint2(g.frame->moment[0].camera.width, g.frame->moment[0].camera.height);
    const More more = g.more[o.at];
    const uint across = (size.x + 7u) / 8u;
    const uint2 p = uint2(more.place % across, more.place / across) * 8u + uint2(o.index % 8u, o.index / 8u);
    if (any(p >= size)) return;
    const uint here = p.y * size.x + p.x, piece = (more.piece - 1u) * 64u + o.index, last = more.first + more.count;
    const bool both = (g.frame->has & 4u) != 0u;
    if (!resumes) {
        if (o.n == last) return;
        if (more.piece != 0u) {
            pieceLight(g.pieces)[piece] = {}, g.pieces[piece] = 0.0;
            if (both) pieceShown(g.pieces)[piece] = {};
        }
        o.walk = begun(p, o.n);
    }
    uint does = resumes ? answered(o.walk, o.hit, answerOf(g.asks, slot)) : kGoesOn;
    for (;;) {
        if (does == kGoesOn) does = follow(o.walk, o.hit);
        if (does == kGoesOn) continue;
        if (does == kAsks) {
            *keptAt(slot) = reinterpret<Kept>(o);
            ask(g.asks, g.wave & kTurn, slot, askedLook(g.asks, o.hit.draw), o.hit, o.walk.from, seenBy(o.walk, o.hit));
            return;
        }
        const float3 got = ended(o.walk, o.n);
        const float4 light = float4(got, o.walk.found.lit ? 1.0 : 0.0), shown = float4(o.walk.found.shown, 0.0);
        const float bright = brightness(got, o.walk.found.shown);
        const uint q = o.n & 3u;
        if (more.piece == 0u) {
            g.light[here].of[q] += light, g.squares[here] += bright * bright;
            if (both) g.shown[here].of[q] += shown;
        } else {
            pieceLight(g.pieces)[piece].of[q] += light, g.pieces[piece] += bright * bright;
            if (both) pieceShown(g.pieces)[piece].of[q] += shown;
        }
        if (++o.n == last) return;
        o.walk = begun(p, o.n), does = kGoesOn;
    }
}
#else
[shader("compute")]
[numthreads(8, 8, 1)]
void csPaths(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex) {
    // The groups of all dispatches in a row are the list in its order.
    const uint all = g.work->count, at = all / kDispatches * g.dispatch + min(g.dispatch, all % kDispatches) + group.y * kGroupsAcross + group.x;
    if (at >= all / kDispatches * (g.dispatch + 1u) + min(g.dispatch + 1u, all % kDispatches)) return;
    const uint2 size = uint2(g.frame->moment[0].camera.width, g.frame->moment[0].camera.height);
    const More more = g.more[at];
    const uint across = (size.x + 7u) / 8u;
    const uint2 p = uint2(more.place % across, more.place / across) * 8u + local.xy;
    if (any(p >= size)) return;

    const uint here = p.y * size.x + p.x;
    const bool both = (g.frame->has & 4u) != 0u;
    // The sum of these alone first, so that a long one loses nothing of them.
    Quarters light = {}, shown = {};
    float squares = 0.0;
    const uint last = more.first + more.count;
    uint n = more.first;
    if (n == last) return;
    Walk w = begun(p, n);
    Hit h;
    for (;;) {
        if (follow(w, h) == kGoesOn) continue;
        const float3 got = ended(w, n);
        // An array that a number indexes would lie in the slowest memory an L4 has.
        [ForceUnroll] for (uint q = 0u; q < 4u; ++q)
            if (q == (n & 3u)) light.of[q] += float4(got, w.found.lit ? 1.0 : 0.0), shown.of[q] += float4(w.found.shown, 0.0);
        const float bright = brightness(got, w.found.shown);
        squares += bright * bright;
        ++n;
        if (more.piece == 0u && ((n - more.first) % kPiece == 0u || n == last)) {
            [ForceUnroll] for (uint q = 0u; q < 4u; ++q) {
                g.light[here].of[q] += light.of[q], light.of[q] = 0.0;
                if (both) g.shown[here].of[q] += shown.of[q];
                shown.of[q] = 0.0;
            }
            g.squares[here] += squares, squares = 0.0;
        }
        if (n == last) break;
        w = begun(p, n);
    }
    if (more.piece == 0u) return;
    const uint to = (more.piece - 1u) * 64u + index;
    pieceLight(g.pieces)[to] = light, g.pieces[to] = squares;
    if (both) pieceShown(g.pieces)[to] = shown;
}
#endif
