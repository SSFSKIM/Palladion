// The light that a body keeps at a moment (engine.inside_light): what falls on its places, and what of it comes out at each.
//   csSpots     where a place's spots are now, for the rays that ask the lamps of them (shadows/placed.slang, csOnce)
//   csFalls     the light on each place: the lamps' as that came back, the sky's by two rays a spot, the fill's and what surfaces send on
//   csGroups    and on each group of places, the mean of its members
//   csComes     through the shares: what comes out at each place, as the radiance that its skin sends
import palladion.gpu.push;
#include "common/palladion/even_numbers.slang"
#include "light/lamps.slang"
#include "view3d/sent_light.slang"
#include "body.slang"

// Of the body's triangles those of one mesh, which stand as `rows` has it. Where they bend their points as they are now lie at `points`, so
// many words each; else they are the body's own.
struct InsidePart {
    float4 rows[3];
    uint64_t points;
    uint stride;
    uint first, count;  // its vertices among the body's
    uint whose;         // LightPlace's
    uint pad[2];
};
struct LightPlace {  // shadows/placed.slang's
    float3 at;
    uint normal;
    float clear;
    uint whose, pad0, pad1;
};
struct LightPlaces { uint3 groups; uint count; uint pad[4]; };  // and then each
LightPlace* placesOf(LightPlaces* p) { return (LightPlace*)((uint*)p + 8u); }
struct InsideFrame {
    AroundLight around;       // first; as the matte part of a surface has it; overhead.w: whether surfaces send any light on
    float least;              // how far off things take from the fill
    uint has;                 // 1: a sky; 2: a scene to ask rays of
    uint moment;              // the bit by which the scene's structure knows it
    uint lamps, parts;
    uint lampsAt, partsAt, sharesAt;  // from here, in words: Lamp's; InsidePart's; of each lamp 1 + its place among the shares, or 0 where all of it arrives,
    uint2 mine;               // of a lamp, whether it lights the body, a bit each; those past 64 do
    uint2 pad;
};
struct Push {
    InsideHead* body;
    InsideFrame* frame;
    LightPlaces* spots;
    [MayBeNull] uint** shares;  // of each node of placed light: two words a spot
    float4* light;              // on places, then groups
    uint* comes;                // two words a place: what comes out, as halves
    DescriptorHandle<RaytracingAccelerationStructure> scene;
    SentGrid sent;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun | 1u << kLampRectangle | 1u << kLampSphere;
static const uint kSkyRays = 2u;  // of a spot
static const float kDeep = .4;    // ir/light.h kSentDeep

uint octahedral(float3 n) {  // view3d/surfaces.slang's, 16 bits a side
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const float2 o = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    const uint2 k = uint2(round(saturate(o * .5 + .5) * 65535.0));
    return k.x | k.y << 16;
}
float3 fromOctahedral(uint w) {
    const float2 o = float2(w & 0xFFFFu, w >> 16) / 65535.0 * 2.0 - 1.0;
    float3 n = float3(o, 1.0 - abs(o.x) - abs(o.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    return normalize(n);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSpots(uint3 id : SV_DispatchThreadID) {
    InsideHead* h = g.body;
    InsideFrame* f = g.frame;
    const uint many = h->places * kInsideSpots;
    if (id.x == 0u && id.y == 0u) {
        const uint groups = (many + 63u) / 64u;
        g.spots->groups = uint3(min(groups, 1024u), (groups + 1023u) / 1024u, 1u), g.spots->count = many;
    }
    const uint i = id.x + 65536u * id.y;
    if (i >= many) return;
    const InsideSpot s = ((InsideSpot*)wordsOf(h, h->spots))[i];
    uint* corners = wordsOf(h, h->corners + 3u * s.triangle);
    InsidePart* parts = (InsidePart*)wordsOf((InsideHead*)f, f->partsAt);
    uint k = 0u;
    while (k + 1u < f->parts && corners[0] >= parts[k].first + parts[k].count) ++k;
    const InsidePart part = parts[k];
    float3 at[3];
    for (uint c = 0u; c < 3u; ++c) {
        float* v = part.stride != 0u ? (float*)part.points + part.stride * (corners[c] - part.first) : (float*)wordsOf(h, h->points) + 3u * corners[c];
        const float4 x = float4(v[0], v[1], v[2], 1.0);
        at[c] = float3(dot(part.rows[0], x), dot(part.rows[1], x), dot(part.rows[2], x));
    }
    // The triangle's own normal: over a place's area its middle is the skin's.
    const float3 x = part.rows[0].xyz, y = part.rows[1].xyz, z = part.rows[2].xyz;
    const float3 normal = cross(at[1] - at[0], at[2] - at[0]) * (dot(x, cross(y, z)) < 0.0 ? -1.0 : 1.0);
    LightPlace o = {};
    o.at = at[0] * (1.0 - s.u - s.v) + at[1] * s.u + at[2] * s.v;
    o.normal = octahedral(dot(normal, normal) > 0.0 ? normalize(normal) : float3(0.0, 0.0, 1.0)), o.whose = part.whose;
    placesOf(g.spots)[i] = o;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csFalls(uint3 id : SV_DispatchThreadID) {
    InsideHead* h = g.body;
    InsideFrame* f = g.frame;
    const uint place = id.x;
    if (place >= h->places) return;
    Lamp* lamps = (Lamp*)wordsOf((InsideHead*)f, f->lampsAt);
    uint* where = wordsOf((InsideHead*)f, f->sharesAt);
    float3 light = 0.0, shut = 0.0, middle = 0.0, normal = 0.0;
    float open = 0.0;
    const float2 turn = float2(unitOf(scatterBits(place)), unitOf(scatterBits(place ^ 0x5bd1e995u)));  // always the same ways: what rests keeps its light
    for (uint k = 0u; k < kInsideSpots; ++k) {
        const uint i = place * kInsideSpots + k;
        const LightPlace p = placesOf(g.spots)[i];
        Scattering s = (Scattering)0;
        s.position = p.at, s.normal = s.toEye = fromOctahedral(p.normal), s.nv = s.width = 1.0;
        Lobe white = (Lobe)0;
        white.matte = 1.0;
        for (uint l = 0u; l < f->lamps; ++l) {
            if (l < 64u && (f->mine[l >> 5] >> (l & 31u) & 1u) == 0u) continue;
            const LampLight one = lampLight<kLitLamps>(s, white, lamps[l]);
            if (!(one.cosine > 0.0)) continue;
            float comes = 1.0;
            if (where[l] != 0u) {
                const uint at = where[l] - 1u;
                comes = float(g.shares[at >> 2][2u * i + (at >> 1 & 1u)] >> (16u * (at & 1u)) & 0xFFFFu) / 65535.0;
            }
            light += one.diffusePart() * comes;
        }
        // What of the sky and of the fill comes, by the same rays.
        const float3 from = p.at + s.normal * (1e-5 * max(max(abs(p.at.x), abs(p.at.y)), max(abs(p.at.z), .1)));
        for (uint m = 0u; m < kSkyRays; ++m) {
            const uint n = k * kSkyRays + m;
            const float2 u = frac(turn + float2((float(n) + .5) / float(kInsideSpots * kSkyRays), float(n) * .618033989));
            RayDesc r;
            r.Origin = from, r.Direction = byCosine(s.normal, u), r.TMin = 0.0, r.TMax = 1e6;
            float far = 1e6;
            if ((f->has & 2u) != 0u) {
                RayQuery<RAY_FLAG_CULL_NON_OPAQUE> q;
                q.TraceRayInline(g.scene, RAY_FLAG_CULL_NON_OPAQUE, f->moment, r);
                q.Proceed();
                if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) far = q.CommittedRayT();
            }
            if ((f->has & 1u) != 0u && far >= 1e6) light += skyRadiance(r.Direction.z, f->around.overhead.rgb, f->around.horizon.rgb, f->around.ground.rgb) / float(kSkyRays);
            const float stops = far < f->least ? 1.0 - far / (2.0 * f->least) : 0.0;
            open += (1.0 - stops) / float(kSkyRays), shut += r.Direction * (stops / float(kSkyRays));
        }
        middle += p.at, normal += s.normal;
    }
    const float each = 1.0 / float(kInsideSpots);
    light *= each, open *= each, middle *= each, normal = normalize(normal);
    const float3 toward = normal - shut * (1.5 * each), color = h->color.rgb;
    // lamps_of.slang's openByBounces and sentBack.
    const float3 keeps = open / (1.0 - .9 * saturate(color) * (1.0 - open));
    light += f->around.fill.rgb * keeps;
    if (f->around.overhead.w > 0.0) {
        const SentSums sums = sentIn(g.sent, (AroundLight*)f, middle);
        const float3 even = float3(sums.red.x, sums.green.x, sums.blue.x);
        const float3 along = float3(dot(sums.red.yzw, toward), dot(sums.green.yzw, toward), dot(sums.blue.yzw, toward));
        const float3 whole = max(even + float3(dot(sums.red.yzw, normal), dot(sums.green.yzw, normal), dot(sums.blue.yzw, normal)), 0.0), lifted = keeps / max(open, 1e-4);
        light += max(min(even + along * lifted - sums.lacks * (1.0 - keeps), whole * lifted), 0.0) * min(open / kDeep, 1.0);
    }
    g.light[place] = float4(light, 1.0);
}

// Level by level, one group of threads for all: some two thousand groups of places.
[shader("compute")]
[numthreads(64, 1, 1)]
void csGroups(uint thread : SV_GroupIndex) {
    InsideHead* h = g.body;
    uint* first = wordsOf(h, h->first);
    uint* members = wordsOf(h, h->members);
    for (uint level = 1u; level < kInsideLevels; ++level) {
        for (uint j = h->level[level] + thread; j < h->level[level + 1u]; j += 64u) {
            float4 sum = 0.0;
            for (uint k = first[j]; k < first[j + 1u]; ++k) {
                const uint m = members[k];
                const float area = nodeOf(h, m).normal.w;
                sum += float4(g.light[m].rgb, 1.0) * area;
            }
            g.light[j] = float4(sum.rgb / max(sum.w, 1e-30), 1.0);
        }
        AllMemoryBarrierWithGroupSync();
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csComes(uint3 id : SV_DispatchThreadID) {
    InsideHead* h = g.body;
    const uint place = id.x;
    if (place >= h->places) return;
    InsideEntry* row = (InsideEntry*)wordsOf(h, h->rows) + h->entries * place;
    float3 comes = 0.0;
    for (uint k = 0u; k < h->entries && row[k].whose != kNoneInside; ++k) comes += sharesIn(row[k].weights) * g.light[row[k].whose].rgb;
    const float3 held = min(comes, 65504.0);
    g.comes[2u * place] = f32tof16(held.r) | f32tof16(held.g) << 16, g.comes[2u * place + 1u] = f32tof16(held.b) | f32tof16(1.0) << 16;
}
