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
// A thread has one pixel and follows its samples one after another: as one path ends, the next begins, and the threads beside it
// need not wait for the longest path of each sample.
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
#include "view3d/traced_lit.slang"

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
    float guided;          // of the ways that aren't a lobe's, the share that goes where others found light
    float wide;            // a cell's side, in pixels at its distance
    uint tried;            // for trials
    float4 background;     // display-linear, as what is shown as written is: linear sRGB; all light is linear Rec. 2020 (light_colour.slang)
    TracedMoment moment[8];
};
struct Traced {
    TracedFrame* frame;
    Shaded* shaded;
    Quarters* light;
    Quarters* shown;
    float* squares;        // of each pixel's samples' brightness, summed
    More* more;            // the samples there are to follow
    float* pieces;         // what is summed in pieces
    Work* work;
    Things seen;           // all that a view shows of surfaces, in either way
    Things casters, veils; // what throws a lamp's shadow, opaque and not
    uint64_t* rows;        // where the values are that copies have of their own look (met.slang, OwnLook)
    Heard* heard;          // what the paths are told, for the next node's
    Cell* cells;           // what those before were; null: there were none
    LitPlace* lit;              // places that lamps shine on, and after them each one's LitHit; null: none
    uint dispatch;         // which of kDispatches
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Traced> g;

static const uint kLampCasts = 1u << 7;  // of a lamp's flags: things are in its way
static const uint kMostSteps = 256u;  // paths end by chance long before
// Which numbers of a sample say what.
static const uint kSpot = 0u, kMoment = 1u, kLens = 2u, kSteps = 4u, kEachStep = 4u;

struct Path {
    EvenNumbers numbers;
    uint bit;              // the moment's, as the structures have it
    TracedMoment* moment;
};
bool meets(uint take, Path path, uint draw, uint triangle, uint step) {
    if (take >= kTakesAll) return true;
    return take != 0u && unitOf(seedOf(seedOf(path.numbers.seed ^ path.numbers.index * 0x9e3779b9u, step), seedOf(draw, triangle))) >= lets(take);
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
            if (meets(takes(draw, triangle, q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), 0.0), path, draw, triangle, step)) q.CommitNonOpaqueTriangleHit();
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
                took = min(took + takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), 0.0), kTakesAll);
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

float brings(Scattering s, Lobe lobe, Lamp l) {
    const LampLight one = lampLight<kLitLamps>(s, lobe, l);
    return one.cosine > 0.0 ? max(dot(one.total(), float3(1)), 0.0) : 0.0;
}

// Where others found light, from where a path is.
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
    o.share = g.frame->guided * heard / (heard + 64.0), o.light = g.cells[o.cell].light;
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
    if (u.share > 0.0 && o.density > 0.0) o.density += (1.0 - ways.mirrored) * u.share * (guides(u, way) - dot(ways.axes[2], way) / kLampPi);
    return o;
}
bool taken(Ways ways, Guide u, float3 of, out float3 way) {
    if (!(of.z >= ways.mirrored && of.z - ways.mirrored < (1.0 - ways.mirrored) * u.share)) return taken(ways, of, way);
    way = guided(u, of.xy);
    return dot(way, ways.axes[2]) > 0.0;
}

// The beams that this node's paths tell of, and those that its rays from lamps went by.
Beams* beamsTold() { return (Beams*)((Cell*)(g.heard + kCells) + kCells); }
float* falls() { return (float*)((Beams*)(g.cells + kCells) + 1); }
Beams* beamsKnown() { return (Beams*)(g.cells + kCells); }
struct Falling {           // of a place under a lamp that is no place, along the way to somewhere on its disc
    uint name, at;
    float thick;           // how thickly rays lie across that way
};
bool isFar(Lamp l) { return l.kind == kLampDirectional || l.kind == kLampSun; }
Falling fallingAt(Lamp l, float3 way, float3 at, bool known) {
    const float3x3 axes = axesAbout(l.at);
    const float3 to = mul(axes, at - g.frame->moment[0].camera.origin), slant = mul(axes, way);
    const Beam b = beamOf(to.xy - slant.xy * (to.z / slant.z));
    Falling o = { b.name, placeOf(b.name), 0.0 };
    if (known && beamsKnown()->name[o.at] == b.name) o.thick = (falls()[o.at] - (o.at != 0u ? falls()[o.at - 1u] : 0.0)) / (b.side * b.side);
    return o;
}
// How many of the places a path looks at from what it meets first, and from the others.
static const uint kLooks = 8u, kTries = 4u;
// How much a surface throws a lamp's light on as a bright shape, which the ways of paths find by luck alone: all that a polished
// thing mirrors, and nothing of one as rough as chalk.
float glintOf(Scattering s) { return lightLuminance(s.f0) * (1.0 - smoothstep(.3, .5, s.width)); }
// What a way that ended on a polished place counts by, `arrived` how thickly such ways lie there, against looking at such places.
float glintCounts(float arrived, float glint, Lamp l, float3 way, float3 at, float3 flat) {
    if (!(glint > 0.0) || g.lit == nullptr || !isFar(l)) return 1.0;
    return counts(arrived, float(kLooks) * fallingAt(l, way, at, true).thick * abs(dot(flat, way)) * glint);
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
    bool soft;                  // it has left a surface that sends light far apart
    float3 trial;
    bool missed;
    float density;              // how thickly the ways lie along which it came; 0: it came from the eye
    Found found;
};
// What came along the way that a cell gave or could have given.
void tell(inout Walk w, float light) {
    if (w.told == 0u) return;
    const uint at = w.told - 1u;
    const float whole = clamp(light + w.ahead, 0.0, kHeardMost), by = unitOf(seedOf(w.path.numbers.seed ^ w.path.numbers.index * 0x9e3779b9u, 0x100u + w.step));
    InterlockedAdd(g.heard[at / kWays].light[at % kWays], uint(whole * kHeardUnit + by));
    InterlockedAdd(g.heard[at / kWays].square[at % kWays], uint(whole * whole * kSquareUnit + by));
    InterlockedAdd(g.heard[at / kWays].count[at % kWays], 1u);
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
    w.part = 1.0, w.glint = 0.0, w.step = 0u, w.told = 0u, w.ahead = 0.0, w.density = 0.0, w.trial = 0.0, w.hope = 0.0, w.soft = false;
    w.found = { 0.0, f->background.rgb, false };
    return w;
}
// What a thing gets from one of the places that lamps shine on, and sends to the eye.
bool sees(float3 from, float3 way, float end, Path path) {
#ifdef GLASS
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(g.seen, RAY_FLAG_NONE, path.bit, rayOf(from, way, end));
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const uint draw = q.CandidateInstanceID() + q.CandidateGeometryIndex(), triangle = q.CandidatePrimitiveIndex();
            if (meets(takes(draw, triangle, q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), 0.0), path, draw, triangle, 0x77u)) q.CommitNonOpaqueTriangleHit();
        }
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(g.seen, RAY_FLAG_NONE, path.bit, rayOf(from, way, end));
    q.Proceed();
#endif
    return q.CommittedStatus() != COMMITTED_TRIANGLE_HIT;
}
float3 lookedAt(Met m, Ways ways, Guide guide, Lamp* lamps, LobeTableAt table, Path path, uint scattered) {
    Lamp lamp = lamps[0];  // to be: the one that the ray is from
    const uint first = scatterBits(scattered ^ 0x51ab3u) % (kLit / kLooks) * kLooks;
    float pick = unitOf(scatterBits(scattered ^ 0x9d2c1u)), all = 0.0, mine = 0.0;
    uint which = 0u;
    for (uint k = 0u; k < kLooks; ++k) {
        const LitPlace one = g.lit[first + k];
        if (!(one.over > 0.0)) continue;
        const float3 to = one.at - m.from, flat = normalIn(one.normal);
        const float far2 = max(dot(to, to), 1e-12);
        const float3 way = to * rsqrt(far2);
        const float leaving = -dot(flat, way);
        if (!(leaving > 0.0) || dot(way, m.flat) <= 0.0) continue;
        const float3 sent = sendsAlong(ways, way).light();
        const float width = float(one.look >> 16u) / 65535.0, a2 = width * width, z = saturate(dot(normalIn(one.smooth), normalize(normalIn(one.from) - way))), d = z * z * (a2 - 1.0) + 1.0;
        const float from = float(one.look >> 8u & 255u) / 255.0 * a2 / (kLampPi * d * d) * .25;
        const float one_ = lightLuminance(sent) * from * leaving / far2 * one.over;
        if (!(one_ > 0.0)) continue;
        all += one_;
        const float share = one_ / all;
        if (pick < share) which = first + k, mine = one_ / one.over, pick /= share;
        else pick = (pick - share) / (1.0 - share);
    }
    if (!(all > 0.0)) return 0.0;
    const LitPlace one = g.lit[which];
    LitHit there = ((LitHit*)(g.lit + kLit))[which];
    const float3 to = one.at - m.from;
    const float far = length(to);
    const float3 way = to / far;
    Hit h = { 1.0, 1.0, 1.0, far, there.draw, there.triangle, there.corner, float3x4(there.placed[0], there.placed[1], there.placed[2]), there.instance };
    Met y = metAt(h, m.from, way, 0.0);
    const float3 off = normalIn(one.from);
    if (lamp.kind == kLampSun) lamp.light = sunRadiance(lamp) * sunWide(lamp);
    const float thick = fallingAt(lamp, off, y.from, true).thick, falls = dot(y.flat, off), leaving = -dot(y.flat, way);
    if (y.shown || !(falls > 0.0) || !(leaving > 0.0)) return 0.0;
    lamp.at = off, lamp.kind = kLampDirectional;
    const LampLight light = lampLight<kLitLamps>(y.s, lobeOf(y.s, table), lamp);
    const Sends sends = sendsAlong(ways, guide, way);
    if (!(light.cosine > 0.0) || !(sends.density > 0.0)) return 0.0;
    if (!(thick > 0.0) || !(glintOf(y.s) > 0.0)) return 0.0;
    const float glint = glintOf(y.s);
    const float3 got = sends.light() * light.mirroredPart() * (leaving / (far * far) / falls * all / (float(kLooks) * mine) * (1.0 - m.shut));
    if (!any(got > 0.0) || !sees(m.from, way, far * .9999, path)) return 0.0;
    return got * counts(float(kLooks) * thick * falls * glint, sends.density * leaving / (far * far));
}
// As far as the next surface, and what that sends. False: it ends there.
bool follow1(inout Walk w) {
    TracedFrame* f = g.frame;
    TracedMoment* now = w.path.moment;
    if (w.step == kMostSteps) return false;
    Hit h = firstOn(w.from, w.way, w.begin, w.end, w.path, w.step);
    w.missed = h.far >= 1e9;
    if (h.far >= 1e9) {
        tell(w, lightLuminance(skyRadiance(w.towards.z, now->overhead.rgb, now->horizon.rgb, now->ground.rgb)));
        if (w.step != 0u)
            w.found.light += (w.part - w.glint) * skyRadiance(w.towards.z, now->overhead.rgb, now->horizon.rgb, now->ground.rgb) + w.glint * skyRadiance(w.towards.z, now->mirrored[0].rgb, now->mirrored[1].rgb, now->mirrored[2].rgb);
        return false;
    }
    Met m = metAt(h, w.from, w.way, 0.0);
    if (w.step == 0u && !m.front && !m.sided) {  // an eye doesn't see it from there
        uint past = 0u;
        do {
            w.begin = asfloat(asuint(h.far) + 8u);
            h = firstOn(w.from, w.way, w.begin, w.end, w.path, w.step);
            if (h.far >= 1e9 || ++past == 64u) return false;
            m = metAt(h, w.from, w.way, 0.0);
        } while (!m.front && !m.sided);
    }
    if (m.shown) {
        if (w.step == 0u) w.found.shown = m.colour;
        else w.found.light += w.part * toLight(m.colour);
        tell(w, lightLuminance(toLight(m.colour)));
        return false;
    }
    // What such a path meets is taken as rougher than it is, less so with each sample: a polished thing's glint on what stands about it is
    // found by few paths otherwise, and stands as a dot. It leaves out how sharp such light is, and gives all of it.
    if (w.step == 0u) w.found.lit = true, w.found.shown = 0.0;
    w.begin = 0.0, w.end = 1e6;
    w.found.light += w.part * m.s.emitted;

    Lamp* lamps = (Lamp*)(MET_WORDS + now->lamps);
    const LobeTableAt table = { (uint4*)(MET_WORDS + f->lobes) };
    Lobe lobe = lobeOf(m.s, table);
    if (w.soft && (f->tried & 0x20000u) != 0u) {
        const uint start = f->tried >> 20u & 15u;
        const float wide = (start == 0u ? .5 : .05 * float(start)) * pow(1.0 + float(w.path.numbers.index) / 16.0, -1.0 / 6.0);
        if (wide > m.s.width) {
            const Lobe sharp = lobe;
            m.s.width = wide, lobe = lobeOf(m.s, table);
            if ((f->tried & 0x40000u) != 0u) lobe.bounces = sharp.bounces * sharp.reflected / max(lobe.reflected, 1e-6), lobe.matte = sharp.matte;  // as much light as before, any way it lies
        }
    }
    const uint2 mine = f->reach != 0u ? lampsThatLight(MET_WORDS + f->reach, h.draw) : uint2(~0u);
    const Ways ways = waysOf(m.s, lobe);
    const uint at = kSteps + kEachStep * w.step;
    const uint scattered = seedOf(w.path.numbers.seed ^ w.path.numbers.index * 0x9e3779b9u, 0x200u + w.step);
    const SurfaceCamera eye = g.frame->moment[0].camera;
    const float edge = max((eye.perspective != 0.0 ? length(m.from - eye.origin) : 1.0) * eye.pixel * f->wide, 1e-6);
    const Guide guide = guideAt(m.from, m.s.normal, edge, float3(scattered & 1023u, scattered >> 10 & 1023u, scattered >> 20 & 1023u) / 1024.0);
    float sentOn = lightLuminance(m.s.emitted) + lightLuminance(max(lobe.matte + lobe.reflected * lobe.bounces, 0.0)) * guide.light;
    const float2 of = w.path.numbers.pair(at), chance = w.path.numbers.pair(at + 1u);

    const float arrived = w.density * max(abs(dot(m.flat, w.way)), 1e-6) / (h.far * h.far), glint = w.density > 0.0 ? glintOf(m.s) : 0.0;
    // One lamp: of those so far, each as likely as what it brings.
    float all = 0.0, brought = 0.0, pick = w.path.numbers.pair(at + 3u).x;
    uint which = 0u;
    for (uint k = 0u; k < f->lamps; ++k) {
        const float one = k >= 64u || hasLamp(mine, k) ? brings(m.s, lobe, lamps[k]) : 0.0;
        if (!(one > 0.0)) continue;
        all += one;
        const float share = one / all;
        if (pick < share) which = k, brought = one, pick /= share;
        else pick = (pick - share) / (1.0 - share);
    }
    if (all > 0.0) {
        const float2 place = w.path.numbers.pair(at + 2u);
        const LampWay to = lampWay(lamps[which], m.from, place);
        Sends sends = sendsAlong(ways, guide, to.way);
        if ((f->tried & 1u) != 0u && w.step != 0u) sends.mirrored = 0.0;
        if ((f->tried & 2u) != 0u && w.step != 0u) sends.matte = 0.0;
        const float3 sent = sends.of(lamps[which]) * to.radiance;
        if (any(sent != 0.0)) {
            const float share = brought / all;
            const float by = to.density == 0.0 ? 1.0 / share : counts(share * to.density, sends.density) / (share * to.density);
            const float3 light = sent * (by * arriving(lamps[which], which, m, to, w.path));
            if (glint > 0.0 && isFar(lamps[which]) && any(light != 0.0)) {  // a place for rays from this lamp
                const Falling falling = fallingAt(lamps[which], to.way, m.from, false);
                InterlockedAdd(beamsTold()->light[falling.at], uint(glint * saturate(lightLuminance(w.part)) * kBeamUnit + unitOf(scattered)));
                InterlockedMax(beamsTold()->name[falling.at], falling.name);
            }
            const float3 shines = sends.mirrored * ((lamps[which].flags & kLampLessMirrored) != 0u ? lamps[which].less : 1.0) * to.radiance;
            const float less = 1.0 - glintCounts(arrived, glint, lamps[which], to.way, m.from, m.flat);
            const float3 counted = light - (less > 0.0 ? shines * (by * less * arriving(lamps[which], which, m, to, w.path)) : 0.0);
            w.found.light += w.part * counted, sentOn += lightLuminance(counted);
        }
    }

    if (g.lit != nullptr) w.found.light += w.part * lookedAt(m, ways, guide, lamps, table, w.path, scattered);

    // And a way on, which may find a lamp too.
    tell(w, sentOn);
    // Whether it goes on at all, before a way is chosen: a way that is taken often because much light comes along it carries as much less, and
    // to end by what it carries would undo the choice. By what the light still to be found is of all that the pixel gets, as the cells know it.
    const float3 sendsOn = w.part * max(lobe.matte + lobe.reflected * lobe.bounces, 0.0);
    const float hope = lightLuminance(sendsOn) * guide.light;
    if (w.step == 0u) w.hope = guide.share > 0.0 && (f->tried & 0x10000u) == 0u ? hope : 0.0;
    else {
        const float goes = clamp(w.hope > 0.0 && guide.share > 0.0 ? hope / w.hope : w.step >= 2u ? max(sendsOn.r, max(sendsOn.g, sendsOn.b)) : 1.0, .05, 1.0);
        if (chance.y >= goes) return false;
        w.part /= goes;
    }
    if (!taken(ways, guide, float3(of, chance.x), w.towards)) return false;
    const Sends sends = sendsAlong(ways, guide, w.towards);
    if (!(sends.density > 0.0)) return false;
    const float3 square = mul(guide.axes, w.towards);
    if (square.z > 0.0) w.told = guide.cell * kWays + partOf(squareOf(square.xy)) + 1u;
    w.ahead = 0.0, w.density = sends.density;
    w.part /= sends.density;
    for (uint k = 0u; k < f->lamps; ++k) {
        LampWay to;
        if (lamps[k].kind == kLampDirectional || (k < 64u && !hasLamp(mine, k)) || !lampAlong(lamps[k], m.from, w.towards, to)) continue;
        const float by = all > 0.0 ? counts(sends.density, brings(m.s, lobe, lamps[k]) / all * to.density) : 1.0;
        if (!(by > 0.0)) continue;
        const float3 light = to.radiance * (by * arriving(lamps[k], k, m, to, w.path));
        const float3 shines = sends.mirrored * ((lamps[k].flags & kLampLessMirrored) != 0u ? lamps[k].less : 1.0);
        w.found.light += w.part * (sends.of(lamps[k]) - shines * (1.0 - glintCounts(arrived, glint, lamps[k], to.way, m.from, m.flat))) * light, w.ahead += lightLuminance(light);
    }
    w.part *= 1.0 - m.shut, w.glint = w.part * sends.mirrored, w.part *= sends.light();
    if ((f->tried & 4u) != 0u) w.part -= w.glint, w.glint = 0.0;
    if ((f->tried >> 8u & 255u) != 0u && w.step + 1u >= (f->tried >> 8u & 255u)) return false;
    if (!(max(w.part.r, max(w.part.g, w.part.b)) > 0.0)) return false;
    w.soft = w.soft || !(chance.x < ways.mirrored && m.s.width < .3);
    w.from = m.from, w.way = above(w.towards, m.flat);
    ++w.step;
    return true;
}

bool follow(inout Walk w) {
    const float3 before = w.found.light;
    const uint step = w.step, tried = g.frame->tried >> 4u & 15u;
    const bool on = follow1(w);
    if (tried == 7u) {  // how often the first way on meets the sky
        if (step == 1u && !on && w.missed) w.trial = 1.0;
        if (step == 0u && g.cells == nullptr) w.trial = 0.0;
    } else if (tried != 0u && (tried < 8u ? step == tried : step >= tried - 8u)) w.trial += w.found.light - before;  // what is found at that step alone, or from it on
    return on;
}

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
    for (;;) {
        if (follow(w)) continue;
        const uint tried = g.frame->tried >> 4u & 15u;
        if (tried != 0u) w.found.light = w.trial;
        const float3 got = select(isfinite(w.found.light), w.found.light, 0.0);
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

// The rays from the lamps, by what the nodes before told of where their light is of use.
[shader("compute")]
[numthreads(64, 1, 1)]
void csFall(uint3 id : SV_DispatchThreadID) {
    TracedFrame* f = g.frame;
    LitPlace o = {};
    LitHit there = {};
    float* sums = falls();
    float all = 0.0, mine = 0.0, pick = unitOf(seedOf(seedOf(f->seed, id.x), 0x12u + g.pad));
    for (uint k = 0u; k < kTries && sums[kBeams - 1u] > 0.0; ++k) {  // one of a few, by what it throws on
        const EvenNumbers numbers = { id.x * kTries + k, seedOf(f->seed, 0x11u + g.pad) };
        const float of = numbers.pair(0u).x;
        uint at = 0u;
        for (uint half = kBeams / 2u; half != 0u; half /= 2u) at += of >= sums[at + half - 1u] ? half : 0u;
        const uint name = beamsKnown()->name[at];
        TracedMoment* now = &f->moment[min(uint(numbers.pair(2u).x * float(f->steps)), f->steps - 1u)];
        const Lamp lamp = ((Lamp*)(MET_WORDS + now->lamps))[0];
        if (name == 0u || !isFar(lamp)) continue;
        Path path;
        path.numbers = numbers, path.bit = now->bit, path.moment = now;
        const float3 off = lampWay(lamp, 0.0, numbers.pair(3u)).way, from = g.frame->moment[0].camera.origin + mul(float3(inBeam(name, numbers.pair(1u)), 0.0), axesAbout(lamp.at)) + off * 1000.0;
        const Hit h = firstOn(from, -off, 0.0, 1e6, path, 0x99u);
        if (h.far >= 1e9) continue;
        const Met m = metAt(h, from, -off, 0.0);
        const float thick = fallingAt(lamp, off, m.from, true).thick, glint = glintOf(m.s);
        if (m.shown || !(thick > 0.0) || !(glint > 0.0)) continue;
        const float one = glint / thick;
        all += one;
        const float share = one / all;
        if (pick >= share) {
            pick = (pick - share) / (1.0 - share);
            continue;
        }
        pick /= share, mine = glint;
        o.from = packedNormal(off), o.at = from - off * h.far, o.normal = packedNormal(m.flat), o.smooth = packedNormal(m.s.normal);
        o.look = uint(saturate(lightLuminance(m.s.f0)) * 254.0 + 1.0) << 8u | uint(saturate(m.s.width) * 65535.0) << 16u;
        there.placed[0] = h.placed[0], there.placed[1] = h.placed[1], there.placed[2] = h.placed[2], there.draw = h.draw, there.triangle = h.triangle, there.corner = h.corner, there.instance = h.instance;
    }
    if (all > 0.0) o.over = all / (float(kTries) * mine);
    g.lit[id.x] = o;
    ((LitHit*)(g.lit + kLit))[id.x] = there;
}
