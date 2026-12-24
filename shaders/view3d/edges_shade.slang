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

// The triangle that each sample sees, and one more than its draw; 0 for nothing opaque.
void ownSamples(int2 p, out uint id[4], out uint own[4]) {
    [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = 0u, own[s] = 0u;
#ifdef VIEW_LIT
    const Surfaces surfaces = litOf(gRes.shaded)->surfaces;
    const uint count = surfaceCount(surfaces, p);
    for (uint k = 0; k < count; ++k) {
        const Surface f = surfaceAt(surfaces, p, k);
        const uint draw = drawOf(gRes.shaded, f.triangle) + 1u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if ((f.samples >> s & 1u) != 0u) id[s] = f.triangle, own[s] = draw;
    }
#else
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        id[s] = loadMS(gRes.opaqueDraw, p, int(s));
        if (id[s] != 0u) own[s] = drawOf(gRes.shaded, id[s]) + 1u;
    }
#endif
}

// The mean of several lights that shows about what the mean of their pictures is: weighted by this.
float shownWeight(float3 light) { return 1.0 / (1.0 + max(light.r, max(light.g, light.b))); }

float3 pieceNormal(uint id, int2 p, float2 there) {
    const Chunk chunk = chunkOf(gRes.shaded, id);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(id, chunk, place);
    const float3 w = max(t.shares(float2(p) + there, pictureSize()), 0.0);
    return normalize(place.normal(t.normal(w / max(w.x + w.y + w.z, 1e-30))));
}
static const float kTurns = 0.9995;  // a surface whose normals differ by more shows something else at each of its places
static const float kOther = 0.9;     // and by more than this, another side of the thing
// What a surface shows in its places of a pixel, in display-linear light, and one light for all of them.
struct Shown {
    float3 light;
    bool radiant;  // the look makes the one of the other, or nearly
    float3 seen;
};
// Shaded once in the middle of the places, or where it turns within the pixel, as a narrow bevel or a thin wire does, once in
// each quarter, on the triangle that the sample there sees.
bool shareLight(EdgeShare share, int2 p, uint draw, uint id[4], uint own[4], out Shown shown) {
    Piece piece;
    float4 colour;
    piece.id = share.triangle, piece.place = middleOf(share.places), piece.normal = share.normal != 0u ? fromOctahedral(share.normal, 16) : float3(0);
    shown.light = 0.0, shown.radiant = true, shown.seen = 0.0;
    if ((chunkOf(gRes.shaded, share.triangle).looks & kFlagDisplay) == 0u) {
        const float3 whole = any(piece.normal != 0.0) ? piece.normal : pieceNormal(piece.id, p, piece.place);
        Piece part[4];
        uint many[4];
        bool turns = false;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const uint2 places = share.places & kQuarters[s];
            many[s] = count2(places);
            part[s] = piece;
            if (many[s] == 0u) continue;
            float3 way = 0.0;
            if (own[s] == draw + 1u) {
                way = pieceNormal(id[s], p, kSamplePos4[s]);
                if (dot(way, whole) > kOther) part[s].id = id[s], part[s].place = kSamplePos4[s], part[s].normal = 0.0;
                else way = 0.0;
            }
            if (all(way == 0.0)) {
                part[s].place = middleOf(places);
                way = any(piece.normal != 0.0) ? whole : pieceNormal(piece.id, p, part[s].place);
            }
            turns = turns || dot(way, whole) < kTurns;
        }
        if (turns) {
            float3 sum = 0.0;
            float weights = 0.0, all = 0.0;
            for (uint s = 0; s < 4; ++s) {
                if (many[s] == 0u || !pieceLight(part[s], p, colour)) continue;
                const float w = float(many[s]) * shownWeight(colour.rgb);
                sum += w * colour.rgb, weights += w;
                shown.seen += float(many[s]) * shownLight(colour.rgb, gRes.edges->look), all += float(many[s]);
            }
            shown.light = sum / max(weights, 1e-30), shown.seen /= max(all, 1.0);
            return all > 0.0;
        }
    }
    if (!pieceLight(piece, p, colour)) return false;
    shown.light = colour.rgb, shown.radiant = colour.a > 0.5, shown.seen = shown.radiant ? shownLight(colour.rgb, gRes.edges->look) : colour.rgb;
    return true;
}

static const uint kPieces = 8u;
// One of a pixel's four parts: what it shows, and the mean light of what has radiance in it, weighted so that the look makes
// nearly the same of it.
struct Part {
    float3 seen, light;
    float weight, radiant;
    [mutating] void add(float share, Shown s) {
        seen += share * s.seen;
        if (!s.radiant) return;
        const float w = share * shownWeight(s.light);
        light += w * s.light, weight += w, radiant += share;
    }
    // As a view stores it. A mean of light doesn't show the mean of the pictures, and least where a colour is strong, whose
    // other channels the look takes away: what is missing, or too much, lies beside it as light that is shown already.
    uint4 words(float share) {
        const float w = min(radiant / share, 1.0);
        const float3 one = weight > 0.0 ? light / weight : float3(0);
        const float3 o = seen / share - (w > 0.0 ? w * shownLight(one, gRes.edges->look) : float3(0));
        const float3 l = roundHalf3(w * one);
        const float4 ow = roundHalf4(float4(o, w));
        return uint4(packHalf2(ow.r, ow.g), packHalf2(ow.b, ow.w), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
    }
};
void clean(int2 p, uint first, uint count) {
    // How many places each surface has: then how many of them each part of the pixel gets. A part is first of what its
    // sample sees, as far as that reaches, so that what is laid over the samples meets there what it met before; and
    // whatever is left goes where there is room. So the four add up to the places.
    uint id[4], own[4];
    ownSamples(p, id, own);
    Shown shown[kPieces + 1u];
    float has[kPieces + 1u];
    uint draw[kPieces + 1u];
    float all = 0.0;
    uint sky = 64u;
    for (uint k = 0; k < count; ++k) {
        const EdgeShare share = sharesOf(gRes.parts, gRes.room)[first + k];
        const uint n = count2(share.places);
        sky -= n;
        has[k] = float(n), draw[k] = drawOf(gRes.shaded, share.triangle);
        if (!shareLight(share, p, draw[k], id, own, shown[k])) has[k] = 0.0;  // the others have its places
        all += has[k];
    }
    has[count] = float(sky), draw[count] = ~0u, all += float(sky);
    shown[count].seen = shown[count].light = gScene.step[0].background.rgb, shown[count].radiant = false;
    if (!(all > 0.0)) return;
    const float by = 1.0 / all;
    float room[4] = {0.25, 0.25, 0.25, 0.25};
    Part part[4] = {};
    float left[kPieces + 1u];
    for (uint k = 0; k <= count; ++k) {
        const float a = has[k] * by;
        uint seen = 0u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) seen |= own[s] == draw[k] + 1u && room[s] > 0.0 ? 1u << s : 0u;
        float given = 0.0;
        if (seen != 0u && a > 0.0) {
            const float each = a / float(countbits(seen));
            [ForceUnroll] for (uint s = 0; s < 4; ++s)
                if ((seen >> s & 1u) != 0u) {
                    const float here = min(each, room[s]);
                    room[s] -= here, given += here;
                    part[s].add(here, shown[k]);
                }
        }
        left[k] = max(a - given, 0.0);
    }
    const float open = room[0] + room[1] + room[2] + room[3];
    for (uint k = 0; k <= count; ++k) {
        if (!(left[k] > 0.0) || !(open > 0.0)) continue;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) part[s].add(left[k] / open * room[s], shown[k]);
    }
    uint4 words[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) words[s] = part[s].words(0.25);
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
