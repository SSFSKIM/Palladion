//! targets spirv
// All the light of a view, by paths from the eye, each followed until it ends by chance (cpp/render/traced/traced.h says what goes in
// and comes out): the sum over samples that engine.light_sum holds, and the view's picture made of it.
//
// A sample stands for a quarter of a pixel and a moment of the shutter. At each surface it meets, by what that scatters (light/ways.slang):
// one lamp drawn by what it brings, at one of its places, with what is in its way; and one way on, along which come what the thing met there sends, by the same
// rule again, the sky, and the lamps that the way finds, each lamp's light by whichever of the two finds it more surely. A see-through
// thing is met or passed by chance, but takes its share of a lamp's light. So the mean is right, with only noise about it.
// There is no fill, and a sky gives all of its light.
//
//   csSum   the sum before, with so many samples more
//   csShow  the picture, in the form that a view is stored in (graph/forms.h)
import palladion.gpu.push;
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"
#ifdef VIEW_LAYERS
#include "light/ways_layers.slang"
#else
#include "light/ways.slang"
#endif
#include "light/reach.slang"
#include "common/palladion/even_numbers.slang"
#include "palladion/light_colour.slang"
#define MET_WORDS ((uint*)g.frame)
#define MET_THINGS g.frame->things
#define MET_TAKES g.frame->takes
#define MET_ROWS g.rows
#include "view3d/met.slang"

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
    SkyPicture picture;                // the sky where it is one, in place of the six
};
struct TracedFrame {
    uint first, count;     // the samples to add, by kRows of a picture's rows (unitsBefore)
    uint seed;
    uint lamps;            // how many
    uint lobes, takes, things;
    uint has;              // 1: `casters`, 2: `veils`, 4: something is shown as written, for which the sum has a place, 8: there is a sum before
    uint reach;            // which lamps light what, and what is in their way (light/reach.slang); 0: every one all
    uint casting;          // for `casters`, by the first draw of a structure where the others of it are, both counted from here
    uint steps;            // how many of `moment` there are, each for as many samples
    uint pad;
    float4 background;     // display-linear, as what is shown as written is: linear sRGB; all light is linear Rec. 2020 (light_colour.slang)
    TracedMoment moment[8];
};
// A sum over a pixel's samples, whose quarters take turns.
struct Quarters {
    float4 of[4];          // light, and how many samples have met some; or what is shown as written
};
struct Told {              // of the pixel
    float squares;         // of its parts' means of brightness, each by how many samples it has: with the light, how far the mean may be off
    float parts;           // each what one node added
    uint samples;
    uint pad;
};
struct Traced {
    TracedFrame* frame;
    Shaded* shaded;
    Quarters* light;
    [MayBeNull] Quarters* beforeLight;  // and the next two that begin so: with `has` & 8
    [MayBeNull] Quarters* shown;  // and before it: with `has` & 4
    [MayBeNull] Quarters* beforeShown;
    Told* told;
    [MayBeNull] Told* beforeTold;
    Things seen;           // all that a view shows of surfaces, in either way
    Things casters, veils; // what throws a lamp's shadow, opaque and not
    [MayBeNull] uint64_t* rows;        // where the values are that copies have of their own look (met.slang, OwnLook)
};
[[vk::push_constant]] ConstantBuffer<Traced> g;

static const uint kRows = 16u;
// Samples come in units, one for each pixel of every kRows-th part of the rows: how many a row has once `units` of them are done.
uint samplesBy(uint units, uint row, uint height) { return (units + kRows - 1u - row * kRows / height) / kRows; }

static const uint kLampCasts = 1u << 7;  // of a lamp's flags: things are in its way
static const uint kMostSteps = 256u;  // paths end by chance long before
// Which numbers of a sample say what.
static const uint kPlace = 0u, kMoment = 1u, kLens = 2u, kSteps = 4u, kEachStep = 4u;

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
            if (meets(takes(draw, triangle, q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), 0.0), path, draw, triangle, step)) q.CommitNonOpaqueTriangleHit();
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
// What one of two ways to find the same light counts by, `mine` how thickly it looks there and `other` the other one.
float counts(float mine, float other) {
    const float share = other / mine;
    return 1.0 / (1.0 + share * share);
}
float arriving(Lamp l, uint lamp, Met m, LampWay to, Path path) {
    if ((l.flags & kLampCasts) == 0u) return 1.0;
    return open(m.from, above(to.way, m.flat), to.far * .99999, path, lamp);
}

#ifdef VIEW_LAYERS
// About, by an even gloss, which only says how often a lamp is asked.
float brings(Scattering s, Lobe lobe, Over over, Lamp l) {
    const LampLight one = lampLight<kLitLamps>(s, lobe, l);
    return max(dot((one.cosine > 0.0 ? one.total() * over.under : 0.0) + layersLight<kLitLamps>(over, s, l, pointOn()), float3(1)), 0.0);
}
#define BRINGS(l) brings(m.s, lobe, over, l)
#else
float brings(Scattering s, Lobe lobe, Lamp l) {
    const LampLight one = lampLight<kLitLamps>(s, lobe, l);
    return one.cosine > 0.0 ? max(dot(one.total(), float3(1)), 0.0) : 0.0;
}
#define BRINGS(l) brings(m.s, lobe, l)
#endif

struct Found {
    float3 light, shown;
    bool lit;
};
Found follow(uint2 p, uint n) {
    TracedFrame* f = g.frame;
    const uint quarter = n & 3u;
    Path path;
    path.numbers = { n >> 2, seedOf(f->seed, seedOf(p.x | p.y << 16, quarter)) };
    path.moment = &g.frame->moment[min(uint(path.numbers.pair(kMoment).x * float(f->steps)), f->steps - 1u)];
    path.bit = path.moment->bit;
    const TracedMoment now = *path.moment;
    const float2 px = float2(p) + (float2(quarter & 1u, quarter >> 1) + path.numbers.pair(kPlace)) * .5;
    const float3 aside = now.camera.across * px.x + now.camera.down * px.y;
    const bool perspective = now.camera.perspective != 0.0;
    float3 from = now.camera.origin + (perspective ? 0.0 : aside), way = now.camera.ahead + (perspective ? aside : 0.0);
    const float along = length(way);
    way /= along;
    Lamp* lamps = (Lamp*)(MET_WORDS + now.lamps);
    const LobeTableAt table = { (uint4*)(MET_WORDS + f->lobes) };

    Found o = { 0.0, f->background.rgb, false };
    float begin = now.near * along, end = now.far * along;
    float3 part = 1.0, glint = 0.0, towards = way;  // `glint`: of `part`, what the last surface mirrored; `towards`: the light's own way, where the ray goes along the triangle
    for (uint step = 0u; step < kMostSteps; ++step) {
        Hit h = firstOn(from, way, begin, end, path, step);
        if (h.far >= 1e9) {
            if (step != 0u) {
                const Along there = { towards, 1e7 };
                const float3 seen = now.picture.color.w > 0.0 ? pictureAlong(now.picture, there) : skyRadiance(towards.z, now.mirrored[0].rgb, now.mirrored[1].rgb, now.mirrored[2].rgb);
                o.light += (part - glint) * skyBy(now.picture, now.overhead.rgb, now.horizon.rgb, now.ground.rgb, towards, 1e-3) + glint * seen;
            }
            break;
        }
        Met m = metAt(h, from, way, 0.0);
        if (step == 0u && !m.front && !m.sided) {  // an eye doesn't see it from there
            uint past = 0u;
            do {
                begin = asfloat(asuint(h.far) + 8u);
                h = firstOn(from, way, begin, end, path, step);
                if (h.far >= 1e9 || ++past == 64u) return o;
                m = metAt(h, from, way, 0.0);
            } while (!m.front && !m.sided);
        }
        if (m.shown) {
            if (step == 0u) o.shown = m.colour;
            else o.light += part * toLight(m.colour);
            break;
        }
        if (step == 0u) o.lit = true, o.shown = 0.0;
        begin = 0.0, end = 1e6;
#ifdef VIEW_LAYERS
        const Scattering drawn = drawnOut(m.s, m.over);
        if (drawn.widthAlong > 0.0) m.s.width = sqrt(drawn.widthAlong * drawn.width);
        Over over = layersOver(m.s, m.over);
        shapeLobe(over.coatLobe, over.coat, table);
        m.s.emitted *= over.under;
#endif
        o.light += part * m.s.emitted;

        Lobe lobe = lobeOf(m.s, table);
        const uint2 mine = f->reach != 0u ? lampsThatLight(MET_WORDS + f->reach, h.draw) : uint2(~0u);
#ifdef VIEW_LAYERS
        const LayerWays ways = waysOf(over, drawn, lobe);
#else
        const Ways ways = waysOf(m.s, lobe);
#endif
        const uint at = kSteps + kEachStep * step;
        const float2 of = path.numbers.pair(at), chance = path.numbers.pair(at + 1u);

        // One lamp: of those so far, each as likely as what it brings.
        float all = 0.0, brought = 0.0, pick = path.numbers.pair(at + 3u).x;
        uint which = 0u;
        for (uint k = 0u; k < f->lamps; ++k) {
            const float one = k >= 64u || hasLamp(mine, k) ? BRINGS(lamps[k]) : 0.0;
            if (!(one > 0.0)) continue;
            all += one;
            const float share = one / all;
            if (pick < share) which = k, brought = one, pick /= share;
            else pick = (pick - share) / (1.0 - share);
        }
        if (all > 0.0) {
            const float2 place = path.numbers.pair(at + 2u);
            const LampWay to = lampWay(lamps[which], m.from, place);
            const Sends sends = sendsAlong(ways, to.way);
            const float3 sent = sends.of(lamps[which]) * to.radiance;
            if (any(sent != 0.0)) {
                const float share = brought / all;
                const float by = to.density == 0.0 ? 1.0 / share : counts(share * to.density, sends.density) / (share * to.density);
                o.light += part * sent * (by * arriving(lamps[which], which, m, to, path));
            }
        }

        // And a way on, which may find a lamp too.
        if (!taken(ways, float3(of, chance.x), towards)) break;
        const Sends sends = sendsAlong(ways, towards);
        if (!(sends.density > 0.0)) break;
        part /= sends.density;
        for (uint k = 0u; k < f->lamps; ++k) {
            LampWay to;
            if (lamps[k].kind == kLampDirectional || (k < 64u && !hasLamp(mine, k)) || !lampAlong(lamps[k], m.from, towards, to)) continue;
            const float by = all > 0.0 ? counts(sends.density, BRINGS(lamps[k]) / all * to.density) : 1.0;
            if (by > 0.0) o.light += part * sends.of(lamps[k]) * to.radiance * (by * arriving(lamps[k], k, m, to, path));
        }
        part *= 1.0 - m.shut, glint = part * sends.mirrored, part *= sends.light();
        const float most = max(part.r, max(part.g, part.b));
        if (!(most > 0.0)) break;
        if (step >= 2u && most < 1.0) {
            const float goes = max(most, .02);
            if (chance.y >= goes) break;
            part /= goes, glint /= goes;
        }
        from = m.from, way = above(towards, m.flat);
    }
    return o;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSum(uint3 id : SV_DispatchThreadID) {
    const uint2 size = uint2(g.frame->moment[0].camera.width, g.frame->moment[0].camera.height), p = id.xy;
    if (any(p >= size)) return;
    const uint here = p.y * size.x + p.x;
    Quarters light = {}, shown = {};
    Told told = {};
    const uint has = g.frame->has;
    if ((has & 8u) != 0u) {
        light = g.beforeLight[here], told = g.beforeTold[here];
        if ((has & 4u) != 0u) shown = g.beforeShown[here];
    }
    // The samples of these alone first, so that a long sum loses nothing of them.
    Quarters more = {}, moreShown = {};
    float bright = 0.0;
    const uint from = samplesBy(g.frame->first, p.y, size.y), to = samplesBy(g.frame->first + g.frame->count, p.y, size.y);
    for (uint n = from; n < to; ++n) {
        const Found one = follow(p, n);
        const float3 got = select(isfinite(one.light), one.light, 0.0);
        // An array that a number indexes would lie in the slowest memory an L4 has.
        [ForceUnroll] for (uint q = 0u; q < 4u; ++q)
            if (q == (n & 3u)) more.of[q] += float4(got, one.lit ? 1.0 : 0.0), moreShown.of[q] += float4(one.shown, 0.0);
        bright += lightLuminance(got);
    }
    [ForceUnroll] for (uint q = 0u; q < 4u; ++q) light.of[q] += more.of[q], shown.of[q] += moreShown.of[q];
    if (to > from) told.squares += bright * bright / float(to - from), told.parts += 1.0, told.samples += to - from;
    g.light[here] = light, g.told[here] = told;
    if ((has & 4u) != 0u) g.shown[here] = shown;
}
