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
//   MET_ROWS     the addresses of the looks, the table of forms, then field layouts. A copy has its own colour, metalness, roughness and
//                glow, by the OwnLook that comes after its Chunk; without it all have the draw's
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
    uint instance;       // of a copied draw: its row
};
struct OwnLook {
    uint first, rows;   // the first instance of its copies: one for each row, and as many again for each further place in the shutter
    uint work;          // which of the products has the values; ~0: every copy has the draw's look
    uint own[4];        // of the first row, words in it: colour, metalness, roughness, glow; ~0: it is the draw's
    uint formWords;     // from one form of its mesh to the next, in words; 0: there is one
    uint forms, table;  // where in the frame's table of forms its rows' begin; and which of the products that is
    uint lists[3];      // of its mesh's coarser lists, by a word's upper four bits, from 1 on: where among its indices; 0: there are none
};
// A logical layer names the same copy whether the table's rows are instances or ranges of primitives.
// Return the address of its matrix in the field layout, or 0 on the ordinary path. For a partitioned
// field, first is the word at which the original row numbers begin; every reader wants that identity.
uint64_t unpackCopy(uint draw, inout uint instance, inout uint triangle) {
    uint* things = MET_WORDS + MET_THINGS;
    if (things[3u * draw] != 0u) return 0u;
    uint* of = things + things[3u * draw + 1u];
    Chunk* chunk = (Chunk*)of;
    OwnLook* look = (OwnLook*)(of + 8u);
    if (chunk->place == 0u) {
        instance = (instance - look->first) % look->rows;
        return 0u;
    }
    const uint64_t layout = MET_ROWS[chunk->place - 1u];
    const uint row = triangle / chunk->triangles;
    instance = look->first == 0u ? row : ((uint*)layout)[look->first + row];
    triangle %= chunk->triangles;
    return layout + 48u * row;
}
void locateCopy(inout Hit h) {
    const uint64_t field = unpackCopy(h.draw, h.instance, h.triangle);
    if (field == 0u) return;
    float4* m = (float4*)field;
    const float3x4 space = h.placed;
    [ForceUnroll] for (uint r = 0; r < 3; ++r)
        h.placed[r] = space[r].x * m[0] + space[r].y * m[1] + space[r].z * m[2] + float4(0.0, 0.0, 0.0, space[r].w);
}
#ifdef GLASS
// `way`: the ray's in the mesh's space, of one that sees; 0 of one that asks for light (let_by.slang).
uint takes(uint draw, uint triangle, float2 corner, float3 at, float3 way, float3x4 placed, float wide) {
    const uint word = MET_WORDS[MET_TAKES + draw];
    return imaged(word) ? takenAt(uint64_t(MET_WORDS), word, triangle, corner, at, placed, wide, way) : word;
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
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), width * q.CandidateTriangleRayT());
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
        locateCopy(o);
    }
#ifdef GLASS
    if (some) {  // what the layers before it take, in whole numbers, whose sums are the same in any order
        uint took = 0u, filled = 0u;
        RayQuery<RAY_FLAG_CULL_OPAQUE> l;
        l.TraceRayInline(scene, RAY_FLAG_NONE, moment, rayOf(from, way, min(o.far, 1e6)));
        while (l.Proceed())
            if (l.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && l.CandidateTriangleRayT() < o.far) {
                const float at = l.CandidateTriangleRayT();
                const uint take = takes(l.CandidateInstanceID() + l.CandidateGeometryIndex(), l.CandidatePrimitiveIndex(), l.CandidateTriangleBarycentrics(), l.CandidateObjectRayOrigin() + l.CandidateTriangleRayT() * l.CandidateObjectRayDirection(), l.CandidateObjectRayDirection(), l.CandidateObjectToWorld3x4(), width * at);
                took = min(took + take, kTakesAll);
                filled += uint(-log2(max(1.0 - (1.0 - lets(take)) * (1.0 - leaves(at, reach)), 1e-6)) * float(kTakes) + .5);
            }
        o.before = lets(took), o.through *= o.before, o.fill *= lets(filled);
    }
#endif
    return o;
}


#ifdef MET_ROWS
bool numbers(float3 v) { return all((asuint(v) & 0x7F800000u) != 0x7F800000u); }
// As copies.slang makes a copy's look for the raster, and lookOf takes it.
void wearOwn(inout Look d, OwnLook* o, uint row) {
    if (o->work == ~0u) return;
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
    if (id != 0u) return chunkOf(SHADED, id);
    Chunk chunk = *(Chunk*)(things + things[3u * h.draw + 1u]);
#ifdef MET_ROWS
    const OwnLook own = *(OwnLook*)(things + things[3u * h.draw + 1u] + 8u);
    if ((own.formWords | own.lists[0]) != 0u) {
        const uint said = ((uint*)MET_ROWS[own.table])[own.forms + h.instance];
        chunk.points = own.formWords * (said & 0x0FFFFFFFu);
        if (said >> 28 != 0u) chunk.indices = own.lists[(said >> 28) - 1u];
    }
#endif
    return chunk;
}
MetTriangle triangleOf(Hit h, Chunk chunk) {
    MetTriangle o;
    o.place.x = h.placed._m00_m10_m20, o.place.y = h.placed._m01_m11_m21, o.place.z = h.placed._m02_m12_m22, o.place.at = h.placed._m03_m13_m23;
    o.place.side = dot(cross(o.place.x, o.place.y), o.place.z) < 0.0 ? -1.0 : 1.0, o.place.mirrored = false;
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    uint* corners = mesh.indices + chunk.indices + 3u * h.triangle;
    o.c = (Corners)0;
    o.c.vertices = mesh.vertices + chunk.points, o.c.at = uint3(corners[0], corners[1], corners[2]);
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
};
// Of all that a surface sends, what it mirrors too, what the shade painted on it leaves.
Scattering shadeUnder(Scattering s) {
    const float3 shade = underShade(float3(1.0));
    s.emitted *= shade, s.diffuse *= shade, s.f0 *= shade, s.f90 *= max(shade.r, max(shade.g, shade.b));
    return s;
}
// What a ray met, as the eye would see it from where the ray began. `wide`: the ray's width there.
// `holds`: it sends back no more than comes to it, or light that goes on and on between two would grow.
Met metAt(Hit h, float3 from, float3 way, float wide, bool holds = false) {
    Met o;
    const Chunk chunk = chunkOfHit(h);
    forgetMarks();
    Look d = lookOf(chunk);
#ifdef MET_ROWS
    uint* things = MET_WORDS + MET_THINGS;
    if (things[3u * h.draw] == 0u) wearOwn(d, (OwnLook*)(things + things[3u * h.draw + 1u] + 8u), h.instance);
#endif
    const MetTriangle t = triangleOf(h, chunk);
    const Placed place = t.place;
    Corners c = t.c;
    const float3 w = t.w, b = t.b, e = t.e, n = t.n;
    const float area = t.area;
    const bool front = dot(n, way) < 0.0;
    c.front = front;  // place.mirrored is false: `n` looks out of a mirrored one too
    o.flat = n * ((front ? 1.0 : -1.0) / sqrt(area));
    if (d.meta.w != 0u) d.base.rgb = surfaceColour(d, dot(d.base.rgb, c.point(w)) + d.params.y);
    float3 normal = place.normal(c.normal(w)), leant;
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
    o.front = front, o.sided = (chunk.looks & kFlagDoubleSided) != 0u, o.shown = (chunk.looks & kFlagDisplay) != 0u, o.colour = underShade(d.base.rgb, true);
    const float3 at = from + way * h.far;
    o.specular = specularOf(d);
    o.s = shadeUnder(metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, normal, -way, o.specular));
    o.shut = d.params.z;
    const float3 large = abs(at);
    o.from = at + o.flat * (8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, h.far)) + 1e-5 * h.far);
    return o;
}
