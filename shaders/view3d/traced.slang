//! targets spirv
// All the light of a view, by paths from the eye, each followed until it ends by chance (cpp/render/traced/traced.h says what goes in
// and comes out): the samples that a node adds to the sum that engine.light_sum holds, at the places that traced_sums.slang chose.
//
// A sample stands for a quarter of a pixel and a moment of the shutter. At each surface it meets, by what that scatters (light/ways.slang):
// what its lamps bring, weighed over many ways to them, of which one is asked what is in it; and one way on, along which come what the
// thing met there sends, by the same rule again, and the sky. A see-through thing is met or passed by chance, but takes its share of a
// lamp's light. So the mean is right, with only noise about it.
// There is no fill, and a sky gives all of its light.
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
#define MET_STILL g.frame->still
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
    uint later;                        // MET_STILL's
    float sends;                       // how much of what surfaces send on counts, as the scene says (Scene3::sends)
    uint pad[2];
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
    uint still;            // how many meshes have one shape for all moments
    uint says;             // for each draw how much of its glow lights others, with the sign set where it keeps no light out; 0: all of all, and each does
    float4 background;     // display-linear, as what is shown as written is: linear sRGB; all light is linear Rec. 2020 (light_colour.slang)
    TracedMoment moment[8];
};
struct Traced {
    TracedFrame* frame;
    Shaded* shaded;
    Lights* light;
    [MayBeNull] Quarters* shown;  // with `has` & 4
    float2* squares;       // of each pixel's samples' brightness, summed: of all, and of the glints among them
    More* more;            // the samples there are to follow
    float2* pieces;        // what is summed in pieces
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
static const uint kSpot = 0u, kMoment = 1u, kLens = 2u, kSteps = 4u, kEachStep = 4u;

struct Path {
    EvenNumbers numbers;
    uint bit;              // the moment's, as the structures have it
    uint veiled;           // whether it has come by something see-through, which it met or passed by chance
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
Hit firstOn(float3 from, float3 way, float begin, float end, inout Path path, uint step) {
    Hit o = { 1.0, 1.0, 1.0, 1e9, 0u, 0u, 0.0 };
    RayDesc r = rayOf(from, way, end);
    r.TMin = begin;
#ifdef GLASS
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(g.seen, RAY_FLAG_NONE, path.bit, r);
    float veil = end;
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const uint draw = q.CandidateInstanceID() + q.CandidateGeometryIndex(), triangle = q.CandidatePrimitiveIndex();
            const uint take = takes(draw, triangle, q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), 0.0);
            if (take != 0u && take < kTakesAll) veil = min(veil, q.CandidateTriangleRayT());
            if (meets(take, path, q.CandidateInstanceIndex(), draw, triangle, step)) q.CommitNonOpaqueTriangleHit();
        }
    if (veil < end && (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT || veil <= q.CommittedRayT())) path.veiled = 1u;
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(g.seen, RAY_FLAG_NONE, path.bit, r);
    q.Proceed();
#endif
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return o;
    o.far = q.CommittedRayT(), o.draw = q.CommittedInstanceID(), o.triangle = q.CommittedPrimitiveIndex(), o.corner = q.CommittedTriangleBarycentrics(), o.placed = q.CommittedObjectToWorld3x4(), o.instance = q.CommittedInstanceIndex();
    o.draw = drawOf(o.draw, q.CommittedGeometryIndex()), o.later = path.moment->later;
    return o;
}
uint casterOf(uint first, uint geometry) {
    uint* casting = MET_WORDS + g.frame->casting;
    return geometry == 0u ? first : casting[casting[first] + geometry - 1u];
}
// Whether a thing is in a lamp's way; kNoLamp: in that of what comes from beyond all things.
static const uint kNoLamp = ~0u;
bool blocks(uint draw, uint lamp) { return g.frame->reach == 0u || lamp == kNoLamp || hasLamp(lampsBlockedBy(MET_WORDS + g.frame->reach, draw), lamp); }
// How much of a lamp's light comes along a way.
float open(RayDesc way, Path path, uint lamp) {
    if ((g.frame->has & 1u) != 0u && g.frame->reach != 0u) {
        RayQuery<RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
        q.TraceRayInline(g.casters, RAY_FLAG_NONE, path.bit, way);
        while (q.Proceed())
            if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && blocks(casterOf(q.CandidateInstanceID(), q.CandidateGeometryIndex()), lamp)) q.CommitNonOpaqueTriangleHit();
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return 0.0;
    } else if ((g.frame->has & 1u) != 0u) {
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
        q.TraceRayInline(g.casters, RAY_FLAG_NONE, path.bit, way);
        q.Proceed();
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return 0.0;
    }
    uint took = 0u;
#ifdef GLASS
    if ((g.frame->has & 2u) != 0u) {
        RayQuery<RAY_FLAG_NONE> q;
        q.TraceRayInline(g.veils, RAY_FLAG_NONE, path.bit, way);
        while (q.Proceed())
            if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && blocks(q.CandidateInstanceID() + q.CandidateGeometryIndex(), lamp))
                took = min(took + takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), 0.0), kTakesAll);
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
float arriving(Lamp l, uint lamp, Met m, LampWay to, Path path) {
    if ((l.flags & kLampCasts) == 0u) return 1.0;
    return open(rayOf(m.from, above(to.way, m.flat), to.far * .99999), path, lamp);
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
float brings(Shape as, Lamp l) {
    const LampLight one = lampLight<kLitLamps>(as.s, as.lobe, l);
    return one.cosine > 0.0 ? max(dot(one.total(), float3(1)), 0.0) : 0.0;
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
    if (u.share > 0.0 && o.density > 0.0) o.density += (1.0 - ways.mirrored) * u.share * (guides(u, way) - dot(ways.axes[2], way) / kLampPi);
    return o;
}
// The light of lamps on a surface, unblocked: weighed over many ways, half of them to places on a lamp laid out evenly and half as the
// surface sends light, each counted by how thickly both kinds lie there (Veach's balance). A ray costs as much as hundreds of such weights,
// so what a lamp brings is known nearly without chance, whatever its shape and however sharply the surface mirrors, and one of the ways,
// each as likely as what it brings, is asked for what is in it: the only chance left in a lamp's light is that of its shadow.
static const uint kOffers = 8u;    // of each kind
static const uint kWeighed = 4u;   // so many lamps are all weighed so; of more, one is drawn first by what it brings in closed form
static const float kOfAll = .05;   // or, this often, any of them: the closed form may miss what a lobe's far reaches send
struct Offered {
    float3 light;      // along the way that was taken, over how likely it was
    LampWay to;
    uint lamp;
    float all, pick;
    float3 matte, mirrored;
    [mutating] void also(Sends sends, Lamp l, float3 by) { matte += sends.matte * ((l.flags & kLampLessMatte) != 0u ? l.less : 1.0) * by, mirrored += sends.mirrored * ((l.flags & kLampLessMirrored) != 0u ? l.less : 1.0) * by; }
    // One way more, whose light is `sent`.
    [mutating] void offer(float3 sent, uint which, LampWay way) {
        const float one = dot(sent, float3(1));
        if (!(one > 0.0) || isinf(one)) return;
        all += one;
        const float share = one / all;
        if (pick < share) light = sent / one, to = way, lamp = which, pick /= share;
        else pick = (pick - share) / (1.0 - share);
    }
    // All that a lamp could send, times `by`.
    [mutating] void lampOf(Ways ways, Lamp l, uint which, float3 at, float2 place, float lobe, float by) {
        if (l.kind == kLampDirectional) {
            const LampWay way = lampWay(l, at, place);
            offer(sendsAlong(ways, way.way).of(l) * way.radiance * by, which, way), also(sendsAlong(ways, way.way), l, way.radiance * by);
            return;
        }
        for (uint k = 0u; k < kOffers; ++k) {
            const float2 of = frac(place + float2(k, 5u * k % kOffers) / float(kOffers));  // Fibonacci's lattice
            const LampWay way = lampWay(l, at, of);
            const Sends sends = sendsAlong(ways, way.way);
            if (sends.density > 0.0) offer(sends.of(l) * way.radiance * (by / (float(kOffers) * (way.density + sends.density))), which, way), also(sends, l, way.radiance * (by / (float(kOffers) * (way.density + sends.density))));
        }
        for (uint k = 0u; k < kOffers; ++k) {
            const float2 of = frac(place.yx + float2(k, 5u * k % kOffers) / float(kOffers));
            float3 along;
            LampWay way;
            if (!taken(ways, float3(of, (float(k * 3u % kOffers) + lobe) / float(kOffers)), along) || !lampAlong(l, at, along, way)) continue;
            const Sends sends = sendsAlong(ways, along);
            if (sends.density > 0.0) offer(sends.of(l) * way.radiance * (by / (float(kOffers) * (way.density + sends.density))), which, way), also(sends, l, way.radiance * (by / (float(kOffers) * (way.density + sends.density))));
        }
    }
};
bool taken(Ways ways, Guide u, float3 of, out float3 way) {
    if (!(of.z >= ways.mirrored && of.z - ways.mirrored < (1.0 - ways.mirrored) * u.share)) return taken(ways, of, way);
    way = guided(u, of.xy);
    return dot(way, ways.axes[2]) > 0.0;
}

struct Found {
    float3 light, shown;
    uint marks;                 // kLit and the rest
};
// Of a sample: it has met something that light falls on; it goes from a surface that spreads light, and what it meets there sends on is
// what `sends` counts; that has been counted, once and for all; what the eye sees there is a glint (traced_state.slang); and it has been
// followed to its end, and only looks at its place at another moment.
static const uint kLit = 1u, kSpread = 2u, kCounted = 4u, kGlints = 8u, kLooksAgain = 16u;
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
    Found found;
    float3 first, share;        // DIAGNOSTIC: the first surface's own light, and how much of the rest it mirrored
    uint quarter, n, seed, hits2;
    float3 second, share2;      // the same of the surface that is mirrored
    // Samples come in twos of one look: one goes on as the matte part sends light, the other as the mirrored one, each for twice as much.
    uint member() { return n >> 2 & 1u; }
    [mutating] void draws(uint stream) { path.numbers.index = n >> 3, path.numbers.seed = stream == 0u ? seed : seedOf(seed, stream); }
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
// From the eye through a sample's place of the pixel, `after` so many moments later than its own.
void aim(inout Walk w, uint2 p, uint quarter, uint after) {
    TracedFrame* f = g.frame;
    w.path.moment = &g.frame->moment[(min(uint(w.path.numbers.pair(kMoment).x * float(f->steps)), f->steps - 1u) + after) % f->steps];
    w.path.bit = w.path.moment->bit, w.path.veiled = 0u;
    const SurfaceCamera camera = w.path.moment->camera;
    const float2 px = float2(p) + (float2(quarter & 1u, quarter >> 1) + w.path.numbers.pair(kSpot)) * .5;
    const float3 aside = camera.across * px.x + camera.down * px.y;
    const bool perspective = camera.perspective != 0.0;
    w.from = camera.origin + (perspective ? 0.0 : aside), w.way = camera.ahead + (perspective ? aside : 0.0);
    const float along = length(w.way);
    w.way /= along, w.towards = w.way;
    w.begin = w.path.moment->near * along, w.end = w.path.moment->far * along, w.step = 0u;
}
Walk begun(uint2 p, uint n) {
    TracedFrame* f = g.frame;
    Walk w;
    w.path.numbers = { n >> 3, seedOf(f->seed, seedOf(p.x | p.y << 16, n & 3u)) };
    w.n = n, w.seed = w.path.numbers.seed, w.second = 0.0, w.share2 = 0.0, w.hits2 = 0u;
    aim(w, p, n & 3u, 0u);
    w.part = 1.0, w.glint = 0.0, w.told = 0u, w.ahead = 0.0, w.hope = 0.0, w.spread = 0.0, w.back = 0u, w.backOf = 0.0, w.backBefore = 0.0, w.gone = 0.0;
    w.found = { 0.0, f->background.rgb, 0u };
    w.first = 0.0, w.share = 0.0, w.quarter = n & 3u;
    return w;
}
// What reaches a place while the shutter is open is averaged as light, and the look is of that: a glint that passes over a place is a streak,
// and only one that stays there is held to white. So a sample that has met a glint looks at the same place at another moment, when it is
// at its end, and is one of a glint if there is one as well. Whether it goes to look.
bool looksAgain(inout Walk w, uint2 p, uint n) {
    const uint steps = g.frame->steps;
    if (steps == 1u || (w.found.marks & (kGlints | kLooksAgain)) != kGlints) return false;
    w.found.marks ^= kGlints | kLooksAgain;
    w.draws(0u);
    aim(w, p, n & 3u, 1u + uint(unitOf(scatterBits(w.path.numbers.seed ^ w.path.numbers.index * 0x9e3779b9u)) * float(steps - 1u)) % (steps - 1u));
    return true;
}
float3 skyOf(TracedMoment* now, float up) { return skyRadiance(up, now->overhead.rgb, now->horizon.rgb, now->ground.rgb); }
uint saysOf(uint draw) { return g.frame->says == 0u ? asuint(1.0) : (MET_WORDS + g.frame->says)[draw]; }
// What of a thing's glow gets to the eye: all of it where a sample sees it straight or in a mirror, and to what it lights as much as its
// author says; a mirror as rough as .4 is as a matte surface in this (mirror.slang, thrown).
float3 glowOf(Walk w, uint draw, float3 light) {
    const float throws = abs(asfloat(saysOf(draw)));
    if (w.step == 0u || throws == 1.0) return w.part * light;
    const float t = saturate((sqrt(w.spread) - .1) / .3);
    return (w.glint * lerp(1.0, throws, t * t * (3.0 - 2.0 * t)) + (w.part - w.glint) * throws) * light;
}
// A thing that throws no shadow keeps nothing off, of a sky's light no more than of a lamp's: what comes from behind it lights a matte place as well as
// the thing itself does. A mirror shows the thing.
void past(inout Walk w, Hit h) {
    if (w.step == 0u || (saysOf(h.draw) >> 31) == 0u) return;
    const float3 part = w.part - w.glint, light = skyOf(w.path.moment, w.towards.z);
    if (!(max(part.r, max(part.g, part.b)) > 0.0) || !(lightLuminance(light) > 0.0)) return;
    RayDesc way = rayOf(w.from, w.way, 1e6);
    way.TMin = asfloat(asuint(h.far) + 8u);
    const float comes = open(way, w.path, kNoLamp);
    w.found.light += part * light * comes, w.ahead += lightLuminance(light) * comes;
}
static Lights* gTold;
void told3(uint at, float3 x) { [ForceUnroll] for (uint k = 0u; k < 3u; ++k) gTold->v[at + k] += x[k]; }
void told1(uint at, float x) { gTold->v[at] += x; }
void toldAtEnd(Walk w, float3 got) {
    const float3 rest = got - w.first, mirrored = rest * w.share, matte = rest - mirrored;
    told3(33u, matte), told3(36u, mirrored), told3(62u, w.found.shown);
    told1(59u, lightLuminance(matte) * lightLuminance(matte)), told1(60u, lightLuminance(mirrored) * lightLuminance(mirrored));
    if (w.member() == 0u) return;
    if (w.hits2 == 0u) { told3(101u, rest); return; }  // the sky, and what is no light's
    const float3 after = got - w.second, r2 = after * w.share2, e2 = after - r2;
    told3(104u, e2), told3(107u, r2), told1(110u, lightLuminance(e2) * lightLuminance(e2)), told1(111u, lightLuminance(r2) * lightLuminance(r2));
}
static const uint kEnds = 0u, kGoesOn = 1u, kAsks = 2u;
// As far as the next surface, and what that sends. kAsks: that is the shader's to say that the surface wears.
uint follow(inout Walk w, inout Hit h) {
    TracedMoment* now = w.path.moment;
    if (w.step == kMostSteps) return kEnds;
    h = firstOn(w.from, w.way, w.begin, w.end, w.path, w.step);
    if (h.far >= 1e9) {
        tell(w, lightLuminance(skyOf(now, w.towards.z)));
        if (w.step != 0u)
            w.found.light += (w.part - w.glint) * skyOf(now, w.towards.z) + w.glint * skyRadiance(w.towards.z, now->mirrored[0].rgb, now->mirrored[1].rgb, now->mirrored[2].rgb);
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
    past(w, h);
    return sendOn(w, h, m) ? kGoesOn : kEnds;
}
// What the surface that a path has met sends to where it came from; and a way on from there. False: the path ends.
bool sendOn(inout Walk w, Hit h, Met m) {
    TracedFrame* f = g.frame;
    TracedMoment* now = w.path.moment;
    const bool looks = (w.found.marks & kLooksAgain) != 0u;
    if (looks && m.shown) return false;
    if (m.shown) {
        if (w.step == 0u) w.found.shown = m.colour;
        else w.found.light += w.glint * toLight(m.colour);  // what keeps its own colours is no light: a mirror shows it, and a matte place has nothing of it
        tell(w, 0.0);
        return false;
    }
    if (w.step == 0u && !looks) w.found.marks |= kLit, w.found.shown = 0.0;
    w.begin = 0.0, w.end = 1e6, w.gone += h.far;
    if (!looks) w.found.light += glowOf(w, h.draw, m.s.emitted);
    if ((w.found.marks & kSpread) != 0u) {
        w.found.marks ^= kSpread | kCounted;
        w.part *= now->sends;
        if (now->sends == 0.0) {
            tell(w, lightLuminance(m.s.emitted));
            return false;
        }
    }

    Lamp* lamps = (Lamp*)(MET_WORDS + now->lamps);
    const LobeTableAt table = { (uint4*)(MET_WORDS + f->lobes) };
    const Lobe lobe = lobeOf(m.s, table);
    const float least = min(min(w.spread, kSoftest), kSeenAs * m.bent * h.far) * pow(1.0 + float(w.path.numbers.index) / 16.0, -1.0 / 6.0);
    const uint2 mine = f->reach != 0u ? lampsThatLight(MET_WORDS + f->reach, h.draw) : uint2(~0u);
    Ways ways = waysOf(m.s, lobe);
    if (w.step == 0u) ways.mirrored = float(w.member());
    const uint at = kSteps + kEachStep * w.step;
    w.draws(w.step == 0u ? 1u + w.member() : 8u + w.member());
    const uint scattered = seedOf(w.path.numbers.seed ^ w.path.numbers.index * 0x9e3779b9u, 0x200u + w.step);
    const SurfaceCamera eye = g.frame->moment[0].camera;
    const float edge = max((eye.perspective != 0.0 ? length(m.from - eye.origin) : 1.0) * eye.pixel * f->cell, 1e-6);
    const Guide guide = guideAt(m.from, m.s.normal, edge, float3(scattered & 1023u, scattered >> 10 & 1023u, scattered >> 20 & 1023u) / 1024.0);
    float sentOn = lightLuminance(m.s.emitted) + lightLuminance(max(lobe.matte + lobe.reflected * lobe.bounces, 0.0)) * guide.light;
    const float2 of = w.path.numbers.pair(at), chance = w.path.numbers.pair(at + 1u);

    Offered o = {};
    if (f->lamps != 0u) {
        if (w.step == 0u) w.draws(4u + w.member());
        const float2 place = w.path.numbers.pair(at + 2u), picks = w.path.numbers.pair(at + 3u);
        if (w.step == 0u) w.draws(1u + w.member());
        const bool few = f->lamps <= kWeighed;
        uint which = 0u;
        float by = 1.0;
        if (!few) {  // one lamp: of those so far, each as likely as what it brings
            float all = 0.0, brought = 0.0, pick = picks.x, lit = 0.0;
            for (uint pass = 0u; pass < 2u; ++pass) {
                // First what all bring, and then the one.
                float so = 0.0;
                for (uint k = 0u; k < f->lamps; ++k) {
                    if (k < 64u && !hasLamp(mine, k)) continue;
                    const float one = brings(shapeFor(m.s, lobe, lamps[k], least, table), lamps[k]);
                    if (pass == 0u) { all += one, lit += 1.0; continue; }
                    const float share = (all > 0.0 ? (1.0 - kOfAll) * one / all : 0.0) + (all > 0.0 ? kOfAll : 1.0) / lit;
                    so += share;
                    which = k, brought = share;
                    if (pick < so) break;
                }
            }
            by = brought > 0.0 ? 1.0 / brought : 0.0;
        }
        o.pick = picks.y;
        if (by > 0.0)
            for (uint k = few ? 0u : which; k < (few ? f->lamps : which + 1u); ++k) {
                if (k < 64u && !hasLamp(mine, k)) continue;
                const Shape as = shapeFor(m.s, lobe, lamps[k], least, table);
                o.lampOf(waysOf(as.s, as.lobe), lamps[k], k, m.from, place, chance.x, by);
            }
    }
    // With nothing in the lamps' way.
    if (w.step == 0u && w.path.veiled == 0u && lightLuminance(m.s.emitted) + lightLuminance(o.light) * o.all > kGlint) w.found.marks |= kGlints;
    if (looks) return false;
    float3 lit = 0.0;
    if (o.all > 0.0) {
        const float3 light = o.light * (o.all * arriving(lamps[o.lamp], o.lamp, m, o.to, w.path));
        w.found.light += w.part * light, sentOn += lightLuminance(light);
        lit = light;
    }
    if (w.step == 1u && w.member() != 0u) {
        const float3 t = w.part, quiet2 = select(isfinite(o.matte + o.mirrored), o.matte + o.mirrored, 0.0);
        w.hits2 = 1u, w.second = w.found.light;
        told3(80u, t * (m.s.emitted + quiet2)), told3(83u, t * (m.s.emitted + lit)), told3(86u, t * lobe.matte), told3(89u, t * lobe.reflected * lobe.bounces);
        told3(92u, m.s.normal), told3(95u, m.from), told1(98u, 1.0), told1(99u, m.s.width);
        const float l2 = lightLuminance(t * lit);
        told1(100u, l2 * l2);
    }
    if (w.step == 1u && h.far > 0.0) told1(54u, (1.0 - lightLuminance(w.share)) / h.far), told1(55u, lightLuminance(w.share) / h.far);
    if (w.step == 0u) {
        const float3 quiet = select(isfinite(o.matte + o.mirrored), o.matte + o.mirrored, 0.0);
        w.first = w.found.light;
        told3(3u * w.quarter, m.s.emitted + quiet), told3(12u + 3u * w.quarter, w.found.light);
        told3(24u, m.s.emitted), told3(27u, o.matte), told3(30u, o.mirrored), told3(39u, lobe.matte), told3(42u, lobe.reflected * lobe.bounces), told3(45u, m.s.normal), told3(48u, m.from);
        told1(51u, h.far), told1(52u, h.far * h.far), told1(53u, m.s.width), told1(61u, 1.0);
        told1(57u, lightLuminance(quiet) * lightLuminance(quiet)), told1(58u, lightLuminance(lit) * lightLuminance(lit));
        gTold->id[0] = max(gTold->id[0], ~h.draw), gTold->id[1] = max(gTold->id[1], h.draw + 1u);
        if (w.path.numbers.index == 0u && w.quarter == 0u) {
            gTold->id[2] = (h.draw + 1u) | (uint(w.path.numbers.pair(kMoment).x * float(f->steps)) << 28), gTold->id[3] = h.instance;
            [ForceUnroll] for (uint k = 0u; k < 3u; ++k) {
                gTold->v[65u + k] = m.from[k];
                [ForceUnroll] for (uint j = 0u; j < 4u; ++j) gTold->v[68u + 4u * k + j] = h.placed[k][j];
            }
        }
    }

    // And a way on, whose light is what things and the sky send: that of lamps is all counted above.
    tell(w, sentOn);
    // Whether it goes on at all, before a way is chosen: a way that is taken often because much light comes along it carries as much less, and
    // to end by what it carries would undo the choice. By what the light still to be found is of all that the pixel gets, as the cells know it.
    const float3 sendsOn = w.part * max(lobe.matte + lobe.reflected * lobe.bounces, 0.0);
    const float hope = lightLuminance(sendsOn) * guide.light;
    // One surface of a path hears at its end what came back to it, each as likely.
    if (lightLuminance(sendsOn) > 1e-6 && unitOf(scatterBits(scattered ^ 0x5bd1e995u)) * float(w.step + 1u) < 1.0)
        w.back = guide.cell + 1u, w.backOf = lightLuminance(sendsOn), w.backBefore = lightLuminance(w.found.light);
    if (w.step == 0u) w.hope = guide.share > 0.0 ? hope : 0.0;
    else {
        const float goes = clamp(w.hope > 0.0 && guide.share > 0.0 ? hope / w.hope : w.step >= 2u ? max(sendsOn.r, max(sendsOn.g, sendsOn.b)) : 1.0, .05, w.step >= kLong ? .98 : 1.0);
        if (chance.y >= goes) return false;
        w.part /= goes;
    }
    if (!taken(ways, guide, float3(of, chance.x), w.towards)) return false;
    const Sends sends = sendsAlong(ways, guide, w.towards);
    if (!(sends.density > 0.0)) return false;
    const float3 square = mul(guide.axes, w.towards);
    if (square.z > 0.0) w.told = guide.cell * kWays + partOf(squareOf(square.xy)) + 1u;
    w.ahead = 0.0;
    w.part /= sends.density;
    w.part *= 1.0 - m.shut, w.glint = w.part * sends.mirrored, w.part *= sends.light();
    if (w.step == 0u && w.member() != 0u) w.glint *= 2.0, w.part = w.glint;
    else if (w.step == 0u) w.part = 2.0 * (w.part - w.glint), w.glint = 0.0;
    if (now->sends != 1.0 && (w.found.marks & kCounted) == 0u) {
        // What it finds counts one way for what is mirrored and another for the rest: it goes on for one of the two, as likely as each brings light.
        const float share = saturate(lightLuminance(w.glint) / max(lightLuminance(w.part), 1e-30));
        if (unitOf(scatterBits(scattered ^ 0x2545f491u)) < share) w.glint /= share, w.part = w.glint;
        else w.part = (w.part - w.glint) / (1.0 - share), w.glint = 0.0, w.found.marks |= kSpread;
    }
    if (!(max(w.part.r, max(w.part.g, w.part.b)) > 0.0)) return false;
    if (w.step == 0u) w.share = saturate(w.glint / max(w.part, 1e-30)), told1(56u, lightLuminance(w.share));
    if (w.step == 1u) w.share2 = saturate(w.glint / max(w.part, 1e-30));
    w.spread = max(w.spread, chance.x < ways.mirrored ? m.s.width : 1.0);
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
    if (r.opacity < 1.0) w.path.veiled = 1u;
    if (r.opacity < 1.0 && byLayer(w.path, 0x300u + w.step, h.instance, h.draw, h.triangle) >= r.opacity) {
        w.begin = asfloat(asuint(h.far) + 8u);
        return kGoesOn;
    }
    past(w, h);
    if (r.alone) {
        if (w.step == 0u && w.path.veiled == 0u && lightLuminance(r.emitted) > kGlint) w.found.marks |= kGlints;
        if ((w.found.marks & kLooksAgain) != 0u) return kEnds;
        if (w.step == 0u) w.found.marks |= kLit, w.found.shown = 0.0;
        w.found.light += glowOf(w, h.draw, r.emitted);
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
struct Kept { uint4 words[24]; };  // as many as traced.cpp's kWaits: a float3 that begins inside of 16 bytes can't lie in memory as it is
static const uint kWaits = 96u;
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
    gTold = g.light + here;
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
        if (looksAgain(o.walk, p, o.n)) {
            does = kGoesOn;
            continue;
        }
        const float3 got = ended(o.walk, o.n);
        toldAtEnd(o.walk, got);
        const float4 light = float4(got, (o.walk.found.marks & kLit) != 0u ? 1.0 : 0.0), shown = float4(o.walk.found.shown, 0.0);
        const float2 glint = (o.walk.found.marks & kGlints) != 0u ? float2(lightLuminance(got), 1.0) : 0.0;
        const float bright = brightness(got, o.walk.found.shown);
        const float2 square = bright * bright * float2(1.0, glint.y);
        const uint q = o.n & 3u;
        if (more.piece == 0u) {
            g.light[here].of[q] += light, g.light[here].glints[q] += glint, g.squares[here] += square;
            if (both) g.shown[here].of[q] += shown;
        } else {
            pieceLight(g.pieces)[piece].of[q] += light, pieceLight(g.pieces)[piece].glints[q] += glint, g.pieces[piece] += square;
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
    gTold = g.light + here;
    // The sum of these alone first, so that a long one loses nothing of them.
    Quarters light = {}, shown = {};
    float2 glints[4] = {};
    float2 squares = 0.0;
    const uint last = more.first + more.count;
    uint n = more.first;
    if (n == last) return;
    Walk w = begun(p, n);
    Hit h;
    for (;;) {
        if (follow(w, h) == kGoesOn || looksAgain(w, p, n)) continue;
        const float3 got = ended(w, n);
        toldAtEnd(w, got);
        // An array that a number indexes would lie in the slowest memory an L4 has.
        [ForceUnroll] for (uint q = 0u; q < 4u; ++q)
            if (q == (n & 3u)) light.of[q] += float4(got, (w.found.marks & kLit) != 0u ? 1.0 : 0.0), glints[q] += (w.found.marks & kGlints) != 0u ? float2(lightLuminance(got), 1.0) : 0.0, shown.of[q] += float4(w.found.shown, 0.0);
        const float bright = brightness(got, w.found.shown);
        squares += bright * bright * float2(1.0, (w.found.marks & kGlints) != 0u ? 1.0 : 0.0);
        ++n;
        if (more.piece == 0u && ((n - more.first) % kPiece == 0u || n == last)) {
            [ForceUnroll] for (uint q = 0u; q < 4u; ++q) {
                g.light[here].of[q] += light.of[q], light.of[q] = 0.0;
                g.light[here].glints[q] += glints[q], glints[q] = 0.0;
                if (both) g.shown[here].of[q] += shown.of[q];
                shown.of[q] = 0.0;
            }
            g.squares[here] += squares, squares = 0.0;
        }
        if (n == last) break;
        w = begun(p, n);
    }
    if (more.piece == 0u) return;
}
#endif
