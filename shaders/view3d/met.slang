// A place that a ray meets as the surface that a view would show there: by which draw's triangle, that triangle's corners, the
// draw's own look with its numbers and images, and which side of it is seen. For every kernel that follows light from hit to hit.
//
// It reads what the raster reads (shade.slang), so a thing met is of the material that the picture shows. A package's own shader
// is not run here: a thing that wears one is as what stands for it, the mean of what the shader draws (cpp/eval stand_ins.h). Who
// asks shaders by place (asked.slang) puts their answer over what is met here. A formula's surface has no lines.
//
// The includer has shade.slang and lit.slang, and defines SHADED as for those, and where the frame's words are:
//   MET_WORDS    a uint*, which the RayImages of rays/let_by.slang are counted from too
//   MET_DRAWS    from there, a MetThing for each draw, and behind them what those say the place of. Read them by metThing alone:
//                a reader of its own, which counts the words, hung a graphics card when they became more
//   MET_TAKES    with GLASS: from there, view3d::Takes
//   MET_ROWS     if at all: a uint64_t*, the addresses of products of engine.rows. Then after a copied one's Chunk comes an OwnLook, and a
//                copy met has its own colour, metalness, roughness and glow; without it all have the draw's
#pragma once
#include "../rays/let_by.slang"
#include "../sky/leaves.slang"

// What is known of a draw beside its triangles: cpp/render/rays/src/met.cpp's Thing. Places are counted in words from the first draw's on.
struct MetThing {
    uint first;   // the number of its first triangle (shade.slang); 0 for a copied one
    uint chunk;   // and then where its Chunk is
    uint parts;   // where the draws of a structure that begins with it are, the second first
    uint stands;  // where the Look is that stands for one that wears a shader, or 0
};
MetThing metThing(uint draw) { return ((MetThing*)(MET_WORDS + MET_DRAWS))[draw]; }

struct Hit {
    float through;       // of light from beyond all things
    float before;        // and from what blocks: what the layers before it let by
    float fill;          // of a fill: what each thing on the way leaves of it by how far off it stands
    float far;           // of what blocks, which the rest is of; 1e9: nothing does
    uint draw, triangle; // the triangle by its place in the draw
    float2 corner;
    float3x4 placed;     // the thing, from its mesh to the scene
    uint instance;       // of the structure's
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
            o.draw = (MET_WORDS + MET_DRAWS)[metThing(o.draw).parts + geometry - 1u];
        }
    }
#ifdef GLASS
    if (some) {  // what the layers before it take, in whole numbers, whose sums are the same in any order
        uint took = 0u, filled = 0u;
        RayQuery<RAY_FLAG_CULL_OPAQUE> l;
        l.TraceRayInline(scene, RAY_FLAG_NONE, moment, rayOf(from, way, min(o.far, 1e6)));
        while (l.Proceed())
            if (l.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && l.CandidateTriangleRayT() < o.far) {
                const float at = l.CandidateTriangleRayT();
                const uint take = takes(l.CandidateInstanceID() + l.CandidateGeometryIndex(), l.CandidatePrimitiveIndex(), l.CandidateTriangleBarycentrics(), l.CandidateObjectRayOrigin() + l.CandidateTriangleRayT() * l.CandidateObjectRayDirection(), l.CandidateObjectToWorld3x4(), width * at);
                took = min(took + take, kTakesAll);
                filled += uint(-log2(max(1.0 - (1.0 - lets(take)) * (1.0 - leaves(at, reach)), 1e-6)) * float(kTakes) + .5);
            }
        o.before = lets(took), o.through *= o.before, o.fill *= lets(filled);
    }
#endif
    return o;
}

#ifdef MET_ROWS
struct OwnLook {
    uint first, rows;   // the first instance of its copies: one for each row, and as many again for each further place in the shutter
    uint work;          // which of the products has the values; ~0: every copy has the draw's look
    uint own[4];        // of the first row, words in it: colour, metalness, roughness, glow; ~0: it is the draw's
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
    const MetThing thing = metThing(h.draw);
    return thing.first != 0u ? chunkOf(SHADED, thing.first) : *(Chunk*)(MET_WORDS + MET_DRAWS + thing.chunk);
}
// The look of a thing for who runs no shader.
Look lookMet(Hit h, Chunk chunk) {
    uint* known = MET_WORDS + MET_DRAWS;
    const uint stands = metThing(h.draw).stands;
    if (stands == 0u) return lookOf(chunk);
    float4 of[3];  // words, which lie as they come
    [ForceUnroll] for (uint k = 0u; k < 3u; ++k) of[k] = asfloat(uint4(known[stands + 4u * k], known[stands + 4u * k + 1u], known[stands + 4u * k + 2u], known[stands + 4u * k + 3u]));
    const uint4 meta = uint4(known[stands + 12u], known[stands + 13u], known[stands + 14u], known[stands + 15u]);
    of[1].rgb *= SHADED->step->exposure;
    const Look l = { of[0], of[1], of[2], meta };
    return l;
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
};
// What a ray met, as the eye would see it from where the ray began. `wide`: the ray's width there.
// `holds`: it sends back no more than comes to it, or light that goes on and on between two would grow.
Met metAt(Hit h, float3 from, float3 way, float wide, bool holds = false) {
    Met o;
    const Chunk chunk = chunkOfHit(h);
    Look d = lookMet(h, chunk);
#ifdef MET_ROWS
    const MetThing thing = metThing(h.draw);
    if (thing.first == 0u) wearOwn(d, (OwnLook*)(MET_WORDS + MET_DRAWS + thing.chunk + 7u), h.instance);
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
    const float3 large = abs(at);
    o.from = at + o.flat * (8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, h.far)) + 1e-5 * h.far);
    return o;
}
