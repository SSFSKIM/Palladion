// The light of a cleaned pixel: each of its surfaces shaded once, in the middle of its places, and given to the pixel's four
// parts by its share, as edges_areas.slang has listed them. What is transparent and the overlay are laid over those parts as
// over any pixel's samples.
#include "surfaces.slang"
#ifdef VIEW_CARDS
#include "fragments.slang"
#endif

// A surface's part of a pixel, on the triangle that has most of it.
struct Piece {
    uint id;
    float2 place;   // in the pixel
    float3 normal;  // zero: the triangle's
};
#ifdef VIEW_LIT
// Radiance with alpha 1 or display-linear light with alpha 0; false where no pixel near says how much light arrives.
bool pieceLight(Piece piece, int2 p, out float4 colour) {
    Lit* lit = litOf(gRes.shaded);
    SurfaceCamera* camera = lit->camera;
    const Chunk chunk = chunkOf(gRes.shaded, piece.id);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(piece.id, chunk, place);
    float3 w = max(t.shares(float2(p) + piece.place, pictureSize()), 0.0);
    w /= max(w.x + w.y + w.z, 1e-30);
    const float3 at = place.point(t.point(w));
    StepUniforms* step = gRes.shaded->step;
    const float3 toEye = step->camPos.w > 0.5 ? step->camPos.xyz - at : step->camBack.xyz;
    Surface f;
    f.depth = dot(step->camPos.xyz - at, step->camBack.xyz);
    const float3 flat = place.normal(cross(t.pb - t.pa, t.pc - t.pa));
    f.flat = flat / max(length(flat), 1e-30);
    if (dot(f.flat, toEye) < 0.0) f.flat = -f.flat;
    f.normal = any(piece.normal != 0.0) ? piece.normal : normalize(place.normal(t.normal(w)));
    if (t.front == place.mirrored) f.normal = -f.normal;
    f.place = piece.place, f.samples = 0u, f.triangle = piece.id, f.index = kFirstSurface;
    f.lit = (chunk.looks & kFlagDisplay) == 0u;
    Surface from = f;
    int2 q = p;
    if (f.lit) {
        // From the pixel's own surface, else from the nearest pixel's that shows the same one.
        const float near = 1.5 * surfacePixel(camera, f);
        float best = 1e9;
        const int2 size = int2(step->size.xy);
        for (int ring = 0; ring < 3 && best > 1e8; ++ring)
            for (int y = -ring; y <= ring; ++y)
                for (int x = -ring; x <= ring; ++x) {
                    const int2 o = p + int2(x, y);
                    if (max(abs(x), abs(y)) != ring || any(o < 0) || any(o >= size)) continue;
                    const uint count = surfaceCount(lit->surfaces, o);
                    for (uint k = 0; k < count; ++k) {
                        const Surface s = surfaceAt(lit->surfaces, o, k);
                        if (drawOf(gRes.shaded, s.triangle) != chunk.draw || dot(s.normal, f.normal) < 0.8 || abs(dot(surfacePoint(camera, o, s) - at, f.flat)) > near * float(1 + ring)) continue;
                        const float far = distance(float2(o) + s.place, float2(p) + piece.place);
                        if (far < best) best = far, from = s, q = o;
                    }
                }
        if (best > 1e8) return false;
    }
    colour = surfaceLight(lit, f, p, from, q);
    return true;
}
#else
bool pieceLight(Piece piece, int2 p, out float4 colour) {
    colour = triangleColour<true>(piece.id, p, piece.place, piece.normal);
    return true;
}
#endif

// One more than the draw that each sample sees; 0 for nothing opaque.
void ownSamples(int2 p, out uint own[4]) {
    [ForceUnroll] for (uint s = 0; s < 4; ++s) own[s] = 0u;
#ifdef VIEW_LIT
    const Surfaces surfaces = litOf(gRes.shaded)->surfaces;
    const uint count = surfaceCount(surfaces, p);
    for (uint k = 0; k < count; ++k) {
        const Surface f = surfaceAt(surfaces, p, k);
        const uint draw = drawOf(gRes.shaded, f.triangle) + 1u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if ((f.samples >> s & 1u) != 0u) own[s] = draw;
    }
#else
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const uint id = loadMS(gRes.opaqueDraw, p, int(s));
        if (id != 0u) own[s] = drawOf(gRes.shaded, id) + 1u;
    }
#endif
}

static const uint kPieces = 8u;
void clean(int2 p, uint first, uint count) {
    // How many places each surface has: then how many of them each part of the pixel gets. A part is first of what its
    // sample sees, as far as that reaches, so that what is laid over the samples meets there what it met before; and
    // whatever is left goes where there is room. So the four add up to the places.
    uint own[4];
    ownSamples(p, own);
    float4 colour[kPieces];
    float has[kPieces];
    uint draw[kPieces];
    float all = 0.0;
    uint sky = 64u;
    for (uint k = 0; k < count; ++k) {
        const EdgeShare share = sharesOf(gRes.parts, gRes.room)[first + k];
        const uint n = count2(share.places);
        sky -= n;
        Piece piece;
        piece.id = share.triangle, piece.place = middleOf(share.places), piece.normal = share.normal != 0u ? fromOctahedral(share.normal, 16) : float3(0);
        has[k] = float(n), draw[k] = drawOf(gRes.shaded, share.triangle);
        if (!pieceLight(piece, p, colour[k])) has[k] = 0.0;  // the others have its places
        all += has[k];
    }
    all += float(sky);
    if (!(all > 0.0)) return;
    const float by = 1.0 / all;
    const float4 behind = float4(gScene.step[0].background.rgb, 0.0);
    float room[4] = {0.25, 0.25, 0.25, 0.25};
    float4 o[4];  // display-linear light and the weight of what has radiance
    float3 l[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) o[s] = 0.0, l[s] = 0.0;
    float left[kPieces + 1u];
    float rest = 0.0;
    for (uint k = 0; k <= count; ++k) {
        const float4 c = k < count ? colour[k] : behind;
        const float a = (k < count ? has[k] : float(sky)) * by;
        // Of one draw's pieces the first that a sample can be of.
        uint seen = 0u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) seen |= (k < count ? own[s] == draw[k] + 1u : own[s] == 0u) && room[s] > 0.0 ? 1u << s : 0u;
        float given = 0.0;
        if (seen != 0u && a > 0.0) {
            const float each = a / float(countbits(seen));
            [ForceUnroll] for (uint s = 0; s < 4; ++s)
                if ((seen >> s & 1u) != 0u) {
                    const float part = min(each, room[s]);
                    room[s] -= part, given += part;
                    o[s] += part * (c.a > 0.5 ? float4(0, 0, 0, 1) : float4(c.rgb, 0.0)), l[s] += part * (c.a > 0.5 ? c.rgb : float3(0));
                }
        }
        left[k] = max(a - given, 0.0);
    }
    const float open = room[0] + room[1] + room[2] + room[3];
    for (uint k = 0; k <= count; ++k) {
        if (!(left[k] > 0.0) || !(open > 0.0)) continue;
        const float4 c = k < count ? colour[k] : behind;
        const float part = left[k] / open;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const float here = part * room[s];
            o[s] += here * (c.a > 0.5 ? float4(0, 0, 0, 1) : float4(c.rgb, 0.0)), l[s] += here * (c.a > 0.5 ? c.rgb : float3(0));
        }
    }
    uint4 words[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float4 ow = roundHalf4(4.0 * o[s]);
        const float3 r = roundHalf3(4.0 * l[s]);
        words[s] = uint4(packHalf2(ow.r, ow.g), packHalf2(ow.b, min(ow.w, 1.0)), packHalf2(r.r, r.g), packHalf2(r.b, 0.0));
    }
#ifdef VIEW_CARDS
    const uint2 size = gScene.step[0].size.xy;
    if (gRes.heads[cellCount(size) + cellOf(uint2(p), size.x)] == 0u) flatsOver(p, words);
#endif
    filmsOver(p, words);
    storePixel(words, p, kNoDraw, true);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csCleaned(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    EdgeNamed* named = (EdgeNamed*)(gRes.pixels + 1);
    if (n == 0u)  // read back with the view's report
        gRes.counts->triangles = named->triangles, gRes.counts->cut = named->cut, gRes.counts->pixels = gRes.pixels->count, gRes.counts->shares = gRes.parts->shares;
    if (n >= min(gRes.pixels->count, gRes.room)) return;
    const uint at = ((EdgePixel*)(named + 1))[n].at, part = partsOf(gRes.parts)[n];
    if (part != 0u) clean(int2(at & 0xffffu, at >> 16u), part & 0xfffffffu, min(part >> 28u, kPieces));
}
