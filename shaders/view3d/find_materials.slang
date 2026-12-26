// The points of a view's surfaces that wear a package's material, for the kernels round the authors' code (engine.materials;
// palladion/graph/material_points.slang has the layout): eight by eight pixels a group, whose points of one material lie one
// after another, in runs of at most 64. VIEW_PAINTED: for a frame where some of them are painted surfaces', whose points are
// followed by what arrives there; the view's Lit lies before its Shaded then. VIEW_THROUGH: of a view's see-through fragments
// (through.slang) in the place of its pixels, 256 of the list a group.
import palladion.shader;
import palladion.graph.material_points;
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#ifdef VIEW_PAINTED
#include "lamps_of.slang"
#include "painted_points.slang"
#else
#include "surfaces.slang"
#endif
#include "moved_place.slang"

// A material's runs lie in slabs of 1 << shift, each drawn by dispatches of its own, 64 groups to a row.
struct Code {
    uint reads;  // the type's, with kReadsOwnWays, and where it is an IPaintedSurface kPainted with its `lamps` from bit 8 on, and from bit 16
                 // on what of the light its code looks at (palladion/eval/shaders.h, ArrivingUses)
    uint shift;
    uint runs;   // its first, from the first of all
    uint slabs;  // likewise
};
static const uint kPainted = 1u << 31;
struct Slab { uint x; Atomic<uint> y; uint z; Atomic<uint> runs; };  // an indirect dispatch's three words, and how many runs it has
struct Find {
    Shaded* shaded;  // its step's record is followed by the draws' alone
    SurfaceCamera* camera;
    uint* tables;     // {codes, where the looks' materials begin, where their heads do, the runs each code has room for}, in
                      // words from here, and the first of the looks that places of copies have (copied_materials.slang); then from
                      // kTables on a Code for each material, a word for each draw, 0 or 1 + its look, and those two
    BumpCounter* pool;  // of the points, in blocks of kBlockWords
    uint* points;
    Atomic<uint>* counts;  // of each material's runs; and after them the records of `rest` that the view's would need, past `room`
    Slab* slabs;
    MaterialRun* runs;
    uint2 origin, end;  // px: a multiple of eight, and where the picture or the chunk ends
    uint4* rest;        // the view's Surfaces; VIEW_THROUGH: the entries, whose pool's counter is the second at `pool`, and the
                        // handles say nothing
    uint room;          // records that there will be for `rest`'s
    uint looks;         // how many: after their materials the lamps that each one's shader names lie, four places of 8 bits
    uint* moved;        // moved_place.slang's words, or null
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
static const uint kTables = 8u;
[[vk::push_constant]] ConstantBuffer<Find> g;

Surfaces surfacesOf() { const Surfaces v = { g.rest, g.k, g.s, g.more }; return v; }
Code codeOf(uint k) { return ((Code*)(g.tables + kTables))[k]; }

static const uint kNone = 0xffffffffu;
#ifdef VIEW_PAINTED
static const uint kBlockWords = 64u;     // cpp/render/materials/src/materials.cpp's
#else
static const uint kBlockWords = 32u;
#endif
groupshared Atomic<uint> gLeast;         // the least material not done yet
groupshared Atomic<uint> gMask[8];       // the surfaces of the one at hand
groupshared uint gFirst;                 // the first word of its points, or kNone

MaterialPoint pointOf(Surface s, int2 p, uint reads, uint look) {
    const Chunk chunk = chunkOf(SHADED, s.triangle);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(s.triangle, chunk, place);
    float3 wx, wy, w = sharesAt(t, float2(p) + s.place, pictureSize(), wx, wy);
    const uint2 size2 = uint2(pictureSize());
    const bool onto = g.moved != nullptr && unpackMoved(g.moved[s.index == kFirstSurface ? uint(p.y) * size2.x + uint(p.x) : size2.x * size2.y + s.index], w);
    if (!onto) {  // the surface's point may lie past its edge
        w = max(w, 0.0);
        w /= max(w.x + w.y + w.z, 1e-30);
    }
    MaterialPoint at = {};
    at.position = surfacePoint(g.camera, p, s);
    at.own = t.point(w);
    at.front = t.front != place.mirrored;
    const float side = at.front ? 1.0 : -1.0;
    at.flatNormal = s.flat;
    const float3 n = place.normal(t.normal(w)) * side;
    const float size = max(length(n), 1e-30);
    at.normal = onto ? s.normal : n / size;
    const float3 nx = place.normal(t.normal(wx)) * side / size, ny = place.normal(t.normal(wy)) * side / size;
    at.normalX = nx - at.normal * dot(at.normal, nx), at.normalY = ny - at.normal * dot(at.normal, ny);
    const ImageHead head = ((ImageHead*)(g.tables + g.tables[2]))[look];
    const uint rest = asuint(head.scale);
    if (rest != 0u) {
        uint* places = t.vertices + rest;
        const uint3 k = t.at * asuint(head.shift);
        const float3 a = float3(asfloat(places[k.x]), asfloat(places[k.x + 1u]), asfloat(places[k.x + 2u]));
        const float3 b = float3(asfloat(places[k.y]), asfloat(places[k.y + 1u]), asfloat(places[k.y + 2u]));
        const float3 c = float3(asfloat(places[k.z]), asfloat(places[k.z + 1u]), asfloat(places[k.z + 2u]));
        at.own = a * w.x + b * w.y + c * w.z;
        at.ownX = (b - a) * wx.y + (c - a) * wx.z, at.ownY = (b - a) * wy.y + (c - a) * wy.z;  // (a pixel's changes add up to 0)
    }
    if ((reads & (kReadsUv | kReadsUv2 | kReadsColor | kReadsValue)) == 0u) return at;
    [ForceUnroll] for (uint set = 0u; set < 2u; ++set) {
        if ((reads & (set == 0u ? kReadsUv : kReadsUv2)) == 0u) continue;
        const float2 a = cornerUv(head, t.vertices, t.at.x, set), b = cornerUv(head, t.vertices, t.at.y, set) - a, c = cornerUv(head, t.vertices, t.at.z, set) - a;
        const float2 uv = a + b * w.y + c * w.z, ux = b * wx.y + c * wx.z, uy = b * wy.y + c * wy.z;
        if (set == 0u) at.uv = uv, at.uvX = ux, at.uvY = uy;
        else at.uv2 = uv, at.uv2X = ux, at.uv2Y = uy;
    }
    if ((reads & kReadsColor) != 0u) {
        uint* colours = head.skin + head.color;
        at.color = cornerColour(colours, t.at.x) * w.x + cornerColour(colours, t.at.y) * w.y + cornerColour(colours, t.at.z) * w.z;
    }
    if ((reads & kReadsValue) != 0u) {
        uint* values = t.vertices + head.value;
        at.value = dot(w, float3(asfloat(values[t.at.x]), asfloat(values[t.at.y]), asfloat(values[t.at.z])));
    }
    if ((reads & kReadsUv) != 0u) {
        float4 a;
        float3 on;
        if (hasTangents(head)) {
            a = cornerTangent(head, t.vertices, t.at.x);
            on = a.xyz * w.x + cornerTangent(head, t.vertices, t.at.y).xyz * w.y + cornerTangent(head, t.vertices, t.at.z).xyz * w.z;
        } else a = triangleTangent(head, t, 0u), on = a.xyz;
        const float3 along = place.way(on);
        if (dot(along, along) > 0.0) at.tangent = float4(normalize(along), a.w * place.side);
    }
    return at;
}

#ifdef VIEW_THROUGH
struct TrianglesOf : IDrawOf {
    uint draw(uint triangle) { return drawOf(SHADED, triangle); }
}
// A see-through fragment as a surface: its triangle's plane, and its point in the middle of its samples.
Surface throughSurface(ThroughEntry e, uint index) {
    Surface s;
    s.triangle = e.triangle, s.index = index, s.samples = s.seen = e.samples, s.lit = true;
    float2 sum = 0.0;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
        if ((e.samples >> k & 1u) != 0u) sum += kSurfaceSamples[k];
    s.place = sum / float(max(countbits(e.samples), 1u));
    const Chunk chunk = chunkOf(SHADED, e.triangle);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(e.triangle, chunk, place);
    const float3 w = t.shares(float2(e.pixel & 0xffffu, e.pixel >> 16) + s.place, pictureSize()), at = place.point(t.point(w));
    const float3 eye = SHADED->step[0].camPos.xyz - at, flat = place.normal(cross(t.pb - t.pa, t.pc - t.pa));
    s.depth = dot(eye, SHADED->step[0].camBack.xyz);
    s.flat = flat / max(length(flat), 1e-30);
    if (dot(s.flat, SHADED->step[0].camPos.w > 0.5 ? eye : SHADED->step[0].camBack.xyz) < 0.0) s.flat = -s.flat;
    const float3 n = place.normal(t.normal(w));
    s.normal = n / max(length(n), 1e-30);
    if (t.front == place.mirrored) s.normal = -s.normal;
    return s;
}
// What arrives at it: as much as at its pixel's nearest of its class, where it is on that; and else all.
Arriving throughArriving(int2 p, Surface s, MaterialPoint at, uint uses, uint named, uint* to, uint lamps) {
    Lit* lit = litOf(g.shaded);
    const Chunk chunk = chunkOf(SHADED, s.triangle);
    const uint glass = (chunk.looks & kFlagGlass) != 0u ? 1u : 0u;
    Surface found;
    const TrianglesOf whose = {};
    if ((lit->kinds & kFrontLit << glass) != 0u && frontSurface(frontOf(lit)->surfaces[glass], lit->camera, whose, p, chunk.draw, s.samples, at.position, found))
        return arrivingAt(litOfFront(lit, glass), p, found, at, uses, named, to, lamps);
    return arrivingAt(lit, p, s, at, uses, named, to, lamps);
}
static const uint kAcross = 32768u;  // groups in a row
#endif

[shader("compute")]
[numthreads(8, 8, 1)]
void csFindMaterials(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
#ifdef VIEW_THROUGH
    ThroughEntry* entries = (ThroughEntry*)g.rest;
    const uint from = 256u * (g.origin.x + group.y * kAcross + group.x) + 4u * i, all_ = min(min(g.pool[1].used.load(), g.pool[1].capacity), 256u * g.end.x);
    const uint count = from < all_ ? min(all_ - from, 4u) : 0u;
#else
    const int2 p = int2(t.xy + g.origin);
    const Surfaces surfaces = surfacesOf();
    const uint count = all(uint2(p) < g.end) ? surfaceCount(surfaces, p) : 0u;
#endif
    uint look[4], code[4];
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        look[k] = 0u, code[k] = kNone;
        if (k >= count) continue;
#ifdef VIEW_THROUGH
        look[k] = g.tables[kTables + 4u * g.tables[0] + drawOf(SHADED, entries[from + k].triangle)];
        if (look[k] != 0u) code[k] = g.tables[g.tables[1] + look[k] - 1u];
#else
        const Surface s = surfaceAt(surfaces, p, k);
        look[k] = g.tables[kTables + 4u * g.tables[0] + drawOf(SHADED, s.triangle)];
        if (look[k] == 0u) continue;
        if (s.index == kFirstSurface || s.index < g.room) code[k] = g.tables[g.tables[1] + look[k] - 1u];
        else g.counts[g.tables[0]].max(s.index + 1u);  // the frame is drawn again
#endif
    }
    for (uint turn = 0u; turn < 256u; ++turn) {  // a turn for each material that the group shows
        if (i == 0u) {
            gLeast.store(kNone), gFirst = kNone;
            for (uint k = 0u; k < 8u; ++k) gMask[k].store(0u);
        }
        GroupMemoryBarrierWithGroupSync();
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
            if (code[k] != kNone) gLeast.min(code[k]);
        GroupMemoryBarrierWithGroupSync();
        const uint mine = gLeast.load();
        if (mine == kNone) break;
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
            if (code[k] == mine) gMask[2u * k + (i >> 5)].or(1u << (i & 31u));
        GroupMemoryBarrierWithGroupSync();
        const Code c = codeOf(mine);
        const uint reads = c.reads & 255u;
#ifdef VIEW_PAINTED
        const bool painted = (c.reads & kPainted) != 0u;
        const uint own = materialPointWords(reads), lamps = c.reads >> 8 & 15u, words = own + (painted ? arrivingWords(lamps) : 0u);
#else
        const uint words = materialPointWords(reads);
#endif
        uint before[4], total = 0u;
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            const uint low = gMask[2u * k].load(), high = gMask[2u * k + 1u].load();
            before[k] = total + (i < 32u ? countbits(low & ((1u << (i & 31u)) - 1u)) : countbits(low) + countbits(high & ((1u << (i & 31u)) - 1u)));
            total += countbits(low) + countbits(high);
        }
        if (i == 0u) {
            const uint block = bumpTakeGuarded(g.pool, (total * words + kBlockWords - 1u) / kBlockWords);
            if (!bumpRefused(block)) {  // else the frame is drawn again
                const uint first = block * kBlockWords;
                gFirst = first;
                for (uint done = 0u; done < total; done += kRunPoints) {
                    const uint run = g.counts[mine].add(1u);
                    if (run >= g.tables[3]) continue;  // likewise
                    const MaterialRun r = { first + done * words, min(total - done, kRunPoints) };
                    g.runs[c.runs + run] = r;
                    Slab* slab = g.slabs + c.slabs + (run >> c.shift);
                    slab->runs.add(1u);
                    if ((run & 63u) == 0u) slab->y.add(1u);  // a slab has 64 runs at least
                }
            }
        }
        GroupMemoryBarrierWithGroupSync();
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            if (code[k] != mine) continue;
            code[k] = kNone;
            if (gFirst == kNone) continue;
#ifdef VIEW_THROUGH
            const ThroughEntry e = entries[from + k];
            const Surface s = throughSurface(e, from + k);
            const int2 p = int2(e.pixel & 0xffffu, e.pixel >> 16);
            const uint target = kOfRest | s.index;
#else
            const Surface s = surfaceAt(surfaces, p, k);
            const uint target = k == 0u ? materialTarget(p) : kOfRest | s.index;
#endif
            uint* to = g.points + gFirst + before[k] * words;
            const MaterialPoint at = pointOf(s, p, reads, look[k] - 1u);
            const uint worn = isCopy(SHADED, s.triangle) ? g.tables[4] + chunkOf(SHADED, s.triangle).place : look[k] - 1u;
            writeMaterialPoint(to, reads, target, worn, at);
#ifdef VIEW_THROUGH
            if (painted) writeArriving(to + own, throughArriving(p, s, at, c.reads, g.tables[g.tables[1] + g.looks + look[k] - 1u], to + own, lamps));
#elif defined(VIEW_PAINTED)
            if (painted) writeArriving(to + own, arrivingAt(litOf(g.shaded), p, s, at, c.reads, g.tables[g.tables[1] + g.looks + look[k] - 1u], to + own, lamps));
#endif
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
