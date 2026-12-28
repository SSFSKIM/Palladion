// A place that a ray meets as the surface that a view would show there: by which draw's triangle, that triangle's corners, the
// draw's own look with its numbers and images, and which side of it is seen. For every kernel that follows light from hit to hit.
//
// It reads what the raster reads (shade.slang), so a thing met is of the material that the picture shows. A package's own shader
// is not run here: a thing that wears one has its Look's plain colour. A formula's surface has no lines.
//
// The includer has shade.slang and lit.slang, and defines SHADED as for those, and where the frame's words are:
//   MET_WORDS    a uint*, which the RayImages of rays/let_by.slang are counted from too
//   MET_THINGS   from there, three words a draw: the number of its first triangle (shade.slang), or 0 and where, from these words'
//                beginning, the Chunk of a copied one is; and where the draws of a structure that begins with it are, the second first
//   MET_TAKES    with GLASS: from there, view3d::Takes
//   MET_ROWS     if at all: a uint64_t*, the addresses of products of engine.rows. Then after a copied one's Chunk comes an OwnLook, and a
//                copy met has its own colour, metalness, roughness and glow; without it all have the draw's. What it takes of the light by an
//                opacity of its own copyTakes says
#pragma once
#include "../rays/let_by.slang"
#include "../sky/leaves.slang"

struct Hit {
    float through;       // of light from beyond all things
    float before;        // and from what blocks: what the layers before it let by
    float fill;          // of a fill: what each thing on the way leaves of it by how far off it stands
    float far;           // of what blocks, which the rest is of; 1e9: nothing does
    uint draw, triangle; // the triangle by its place in the draw
    float2 corner;
    float3x4 placed;     // the thing, from its mesh to the scene
    uint instance;       // of the structure's
#ifdef SENDS_ONLY
    float layer;         // how far off the nearest of the layers before it is; 0: none is
#endif
};
#ifdef GLASS
uint takes(uint draw, uint triangle, float2 corner, float3 at, float3x4 placed, float wide) {
    const uint word = MET_WORDS[MET_TAKES + draw];
    return imaged(word) ? takenAt(uint64_t(MET_WORDS), word, triangle, corner, at, placed, wide) : word;
}
#endif
RayDesc rayOf(float3 from, float3 way, float end) {
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = 0.0, r.TMax = end;
    return r;
}
// The first thing that blocks a way, and what it passes before. `scene`: a structure of the frame's draws, rays/scene.h's; `reach`: what
// stands further off takes nothing of a fill; `moment`: of the shutter, as the structure's bit; `width`: how far apart, at each
// metre, the rays are that share an answer.
Hit hitOf(RaytracingAccelerationStructure scene, float reach, float3 from, float3 way, uint moment, float width) {
    Hit o = { 1.0, 1.0, 1.0, 1e9, 0u, 0u, 0.0 };
    const RayDesc r = rayOf(from, way, 1e6);
#ifdef GLASS
    bool some = false;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, moment, r);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), width * q.CandidateTriangleRayT());
            if (take >= kTakesAll) q.CommitNonOpaqueTriangleHit();
            else some = some || take != 0u;
        }
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, moment, r);
    q.Proceed();
#endif
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        o.through = 0.0, o.far = q.CommittedRayT(), o.fill = leaves(o.far, reach);
        o.draw = q.CommittedInstanceID(), o.triangle = q.CommittedPrimitiveIndex(), o.corner = q.CommittedTriangleBarycentrics(), o.placed = q.CommittedObjectToWorld3x4();
        o.instance = q.CommittedInstanceIndex();
        const uint geometry = q.CommittedGeometryIndex();
        if (geometry != 0u) {
            uint* things = MET_WORDS + MET_THINGS;
            o.draw = things[things[3u * o.draw + 2u] + geometry - 1u];
        }
    }
#ifdef GLASS
    if (some) {  // what the layers before it take, in whole numbers, whose sums are the same in any order
        uint took = 0u, filled = 0u;
        float layer = o.far;
        RayQuery<RAY_FLAG_CULL_OPAQUE> l;
        l.TraceRayInline(scene, RAY_FLAG_NONE, moment, rayOf(from, way, min(o.far, 1e6)));
        while (l.Proceed())
            if (l.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && l.CandidateTriangleRayT() < o.far) {
                const float at = l.CandidateTriangleRayT();
                const uint take = takes(l.CandidateInstanceID() + l.CandidateGeometryIndex(), l.CandidatePrimitiveIndex(), l.CandidateTriangleBarycentrics(), l.CandidateObjectRayOrigin() + l.CandidateTriangleRayT() * l.CandidateObjectRayDirection(), l.CandidateObjectToWorld3x4(), width * at);
                took = min(took + take, kTakesAll), layer = take != 0u ? min(layer, at) : layer;
                filled += uint(-log2(max(1.0 - (1.0 - lets(take)) * (1.0 - leaves(at, reach)), 1e-6)) * float(kTakes) + .5);
            }
        o.before = lets(took), o.through *= o.before, o.fill *= lets(filled);
#ifdef SENDS_ONLY
        o.layer = layer;
#endif
    }
#endif
    return o;
}

// What a way meets that has light of its own, the nearest first: the see-through layers, and what blocks it.
struct Crossed {
    uint what;     // whose it is, the copy too; 0: none
    float3 normal; // its triangle's, to the side that it is seen from
    float far;
    float gives;   // so much of what it sends comes past what lies before it
};
static const uint kCrossed = 4u;
float3 sideMet(uint draw, uint triangle, float3x4 placed, float3 way) {
    uint* things = MET_WORDS + MET_THINGS;
    const uint id = things[3u * draw];
    const Chunk chunk = id != 0u ? chunkOf(SHADED, id) : *(Chunk*)(things + things[3u * draw + 1u]);
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    uint* corners = mesh.indices + chunk.indices + 3u * triangle;
    const float3 a = words3(mesh.vertices + 6u * corners[0]), b = words3(mesh.vertices + 6u * corners[1]) - a, c = words3(mesh.vertices + 6u * corners[2]) - a;
    const float3 n = cross(mul(float3x3(placed), b), mul(float3x3(placed), c));
    return n * ((dot(n, way) > 0.0 ? -1.0 : 1.0) / max(length(n), 1e-20));
}
uint nameOf(uint draw, uint instance) { return (draw * 0x9e3779b1u ^ instance * 0x85ebca77u) | 1u; }
// How many. `o`: what hitOf says of the way; its thing becomes the one that `which` numbers, if any, and `before` 1.
uint crossedOn(RaytracingAccelerationStructure scene, float reach, float3 from, float3 way, uint moment, float width, uint which, inout Hit o, out Crossed all[kCrossed]) {
    for (uint k = 0u; k < kCrossed; ++k) all[k] = (Crossed)0;
    uint count = 0u;
    const Hit last = o;
#ifdef GLASS
    if (last.before < 1.0) {
        float takesOf[kCrossed];
        for (uint k = 0u; k < kCrossed; ++k) takesOf[k] = 0.0;
        RayQuery<RAY_FLAG_CULL_OPAQUE> l;
        l.TraceRayInline(scene, RAY_FLAG_NONE, moment, rayOf(from, way, min(last.far, 1e6)));
        while (l.Proceed())
            if (l.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && l.CandidateTriangleRayT() < last.far) {
                const float at = l.CandidateTriangleRayT();
                const uint draw = l.CandidateInstanceID() + l.CandidateGeometryIndex();
                const uint take = takes(draw, l.CandidatePrimitiveIndex(), l.CandidateTriangleBarycentrics(), l.CandidateObjectRayOrigin() + at * l.CandidateObjectRayDirection(), l.CandidateObjectToWorld3x4(), width * at);
                if (take == 0u || take >= kTakesAll) continue;
                uint to = count;
                while (to > 0u && all[to - 1u].far > at) --to;
                if (to >= kCrossed - 1u) continue;  // the last is for what blocks
                for (uint k = min(count, kCrossed - 2u); k > to; --k) all[k] = all[k - 1u], takesOf[k] = takesOf[k - 1u];
                all[to].what = nameOf(draw, l.CandidateInstanceIndex()), all[to].far = at, takesOf[to] = 1.0 - lets(take);
                all[to].normal = sideMet(draw, l.CandidatePrimitiveIndex(), l.CandidateObjectToWorld3x4(), way);
                count = min(count + 1u, kCrossed - 1u);
            }
        float left = 1.0;
        for (uint k = 0u; k < count; ++k) all[k].gives = left * takesOf[k], left *= 1.0 - takesOf[k];
        if (which < count) {
            RayQuery<RAY_FLAG_CULL_OPAQUE> again;
            again.TraceRayInline(scene, RAY_FLAG_NONE, moment, rayOf(from, way, min(last.far, 1e6)));
            while (again.Proceed()) {
                const float at = again.CandidateTriangleRayT();
                const uint draw = again.CandidateInstanceID() + again.CandidateGeometryIndex();
                if (again.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE || at != all[which].far || nameOf(draw, again.CandidateInstanceIndex()) != all[which].what) continue;
                o.far = at, o.draw = draw, o.triangle = again.CandidatePrimitiveIndex(), o.corner = again.CandidateTriangleBarycentrics();
                o.placed = again.CandidateObjectToWorld3x4(), o.instance = again.CandidateInstanceIndex(), o.fill = leaves(at, reach);
            }
        }
    }
#endif
    if (last.far < 1e6) {
        all[count].what = nameOf(last.draw, last.instance), all[count].far = last.far, all[count].gives = last.before;
        all[count].normal = sideMet(last.draw, last.triangle, last.placed, way);
        ++count;
    }
    o.before = 1.0;
    return count;
}

#ifdef MET_ROWS
struct OwnLook {
    uint first, rows;   // the first instance of its copies: one for each row, and as many again for each further place in the shutter
    uint work;          // which of the products has the values; ~0: every copy has the draw's look
    uint own[5];        // of the first row, words in it: colour, metalness, roughness, glow, opacity; ~0: it is the draw's
};
bool numbers(float3 v) { return all((asuint(v) & 0x7F800000u) != 0x7F800000u); }
// As copies.slang makes a copy's look for the raster, and lookOf takes it.
void wearOwn(inout Look d, OwnLook* o, uint instance) {
    if (o->work == ~0u) return;
    const uint row = (instance - o->first) % o->rows;
    float* values = (float*)MET_ROWS[o->work];
    const bool lit = (d.meta.x & LOOK_SHOWN) == 0u;
    if (o->own[0] != ~0u) {
        const float3 v = words3((uint*)values + o->own[0] + 3u * row);
        if (numbers(v)) d.base.rgb = lit && !lookTurnsAtPixel(d.meta.x) ? toLight(v) : v;
    }
    if (o->own[3] != ~0u) {
        const float3 v = words3((uint*)values + o->own[3] + 3u * row);
        if (numbers(v)) d.emission.rgb = (lit && !emissionTurnsAtPixel(d.meta.x) ? toLight(v) : v) * SHADED->step->exposure;
    }
    if (o->own[1] != ~0u && numbers(values[o->own[1] + row])) d.params.x = values[o->own[1] + row];
    if (o->own[2] != ~0u && numbers(values[o->own[2] + row])) d.emission.w = values[o->own[2] + row];
}
#ifdef GLASS
// What a copy of a draw takes of the light where the draw takes `take`: one may have an opacity of its own, which is of the draw's.
// `instance`, `first`: the one that was hit, and the first of the draw's copies in that structure; kInSeen: it is the one of all that is seen.
static const uint kInSeen = ~0u;
uint copyTakes(uint take, uint draw, uint instance, uint first) {
    uint* things = MET_WORDS + MET_THINGS;
    if (take == 0u || things[3u * draw] != 0u) return take;
    OwnLook* o = (OwnLook*)(things + things[3u * draw + 1u] + 7u);
    if (o->work == ~0u || o->own[4] == ~0u) return take;
    const float v = ((float*)MET_ROWS[o->work])[o->own[4] + (instance - (first == kInSeen ? o->first : first)) % o->rows];
    if (!numbers(v) || v >= 1.0) return take;
    return uint(-log2(max(1.0 - (1.0 - lets(take)) * max(v, 0.0), 1e-6)) * float(kTakes) + .5);
}
#endif
#endif

// The triangle that a ray met, in the scene.
struct MetTriangle {
    Placed place;
    Corners c;          // without what is of a picture
    float3 w;           // the corners' shares of the place
    float3 b, e, n;     // two of its sides, and across them, to its front
    float area;         // `n`'s square
    // How the shares change along a way in its plane.
    float3 shares(float3 x) {
        const float3 turned = n * place.side;
        const float2 dx = float2(dot(cross(x, e), turned), dot(cross(b, x), turned)) / area;
        return float3(-dx.x - dx.y, dx);
    }
};
Chunk chunkOfHit(Hit h) {
    uint* things = MET_WORDS + MET_THINGS;
    const uint id = things[3u * h.draw];
    return id != 0u ? chunkOf(SHADED, id) : *(Chunk*)(things + things[3u * h.draw + 1u]);
}
MetTriangle triangleOf(Hit h, Chunk chunk) {
    MetTriangle o;
    o.place.x = h.placed._m00_m10_m20, o.place.y = h.placed._m01_m11_m21, o.place.z = h.placed._m02_m12_m22, o.place.at = h.placed._m03_m13_m23;
    o.place.side = dot(cross(o.place.x, o.place.y), o.place.z) < 0.0 ? -1.0 : 1.0, o.place.mirrored = false;
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    uint* corners = mesh.indices + chunk.indices + 3u * h.triangle;
    o.c = (Corners)0;
    o.c.vertices = mesh.vertices, o.c.at = uint3(corners[0], corners[1], corners[2]);
    o.c.pa = words3(o.c.vertices + 6u * o.c.at.x), o.c.pb = words3(o.c.vertices + 6u * o.c.at.y), o.c.pc = words3(o.c.vertices + 6u * o.c.at.z);
    o.w = float3(1.0 - h.corner.x - h.corner.y, h.corner);
    o.b = o.place.way(o.c.pb - o.c.pa), o.e = o.place.way(o.c.pc - o.c.pa), o.n = cross(o.b, o.e) * o.place.side;
    o.area = max(dot(o.n, o.n), 1e-30);
    return o;
}

struct Met {
    Scattering s;
    float3 flat, from;  // its triangle's normal, to the side that it is seen from; and where rays begin
    float shut;         // of the light from all round, what its images take
    float bent;         // how much its smooth normal turns in a metre, over all ways along it
    bool front, sided;  // whether its front is met; and whether an eye sees it from behind too
    bool shown;         // it isn't lit: it shows `colour`, display-linear
    float3 colour;      // its base colour, once all that is on it is counted in
    float specular;     // what its look says of how much it mirrors (specularOf)
#ifdef VIEW_LAYERS
    Layers over;        // what lies over it
#endif
};
// What a ray met, as the eye would see it from where the ray began. `wide`: the ray's width there.
// `holds`: it sends back no more than comes to it, or light that goes on and on between two would grow.
Met metAt(Hit h, float3 from, float3 way, float wide, bool holds = false) {
    Met o;
    const Chunk chunk = chunkOfHit(h);
    Look d = lookOf(chunk);
#ifdef MET_ROWS
    uint* things = MET_WORDS + MET_THINGS;
    if (things[3u * h.draw] == 0u) wearOwn(d, (OwnLook*)(things + things[3u * h.draw + 1u] + 7u), h.instance);
#endif
    const MetTriangle t = triangleOf(h, chunk);
    const Placed place = t.place;
    const Corners c = t.c;
    const float3 w = t.w, b = t.b, e = t.e, n = t.n;
    const float area = t.area;
    const bool front = dot(n, way) < 0.0;
    o.flat = n * ((front ? 1.0 : -1.0) / sqrt(area));
    if (d.meta.w != 0u) d.base.rgb = surfaceColour(d, dot(d.base.rgb, c.point(w)) + d.params.y);
    float3 normal = place.normal(c.normal(w)), leant;
#ifdef VIEW_LAYERS
    sLayers = (LayersHere)0;
    const float3 smooth = normalize(normal);
#endif
    if (hasImages(chunk.looks)) {
        const float3 x = normalize(b) * wide, y = cross(o.flat, x);
        if (wearImagesAt(d, place, SHADED->draws, c, w, t.shares(x), t.shares(y), leant)) normal = leant;
    }
    const float3 of = normalize(place.normal(c.normal(float3(1.0, 0.0, 0.0)))), beside = normalize(place.normal(c.normal(float3(0.0, 1.0, 0.0)))) - of,
                 over = normalize(place.normal(c.normal(float3(0.0, 0.0, 1.0)))) - of;
    const float side = length(b), along = dot(b, e) / (side * side);
    const float3 turnsX = beside / side, turnsY = (over - beside * along) * (side / sqrt(area));
    o.bent = sqrt(.5 * (dot(turnsX, turnsX) + dot(turnsY, turnsY)));
    normal = normalize(normal);
    if (!front) normal = -normal;
    holdMaterial(d);
    if (holds) d.base.rgb = min(d.base.rgb, 1.0);
    o.front = front, o.sided = (chunk.looks & kFlagDoubleSided) != 0u, o.shown = (chunk.looks & kFlagDisplay) != 0u, o.colour = d.base.rgb;
    const float3 at = from + way * h.far;
    o.specular = specularOf(d);
    o.s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, normal, -way, o.specular);
    o.shut = d.params.z;
#ifdef VIEW_LAYERS
    o.over = layersHeld(normal, front ? smooth : -smooth, !front);
#endif
    const float3 large = abs(at);
    o.from = at + o.flat * (8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, h.far)) + 1e-5 * h.far);
    return o;
}
