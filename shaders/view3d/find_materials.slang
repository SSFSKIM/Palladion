// Where a view's surfaces wear a package's material, for the kernels round the authors' code (engine.materials;
// palladion/graph/material_points.slang has the layout): eight by eight pixels a group, whose points of one material lie one
// after another, in runs of at most 64. The author's kernel finds the point itself (found_points.slang), so a run says which
// tile, where one material shows all over the group; what is left goes on a list for each material, which surface of which pixel,
// that all groups fill together, so that its runs are full. The lists have a bounded room between them; what one has none left
// for goes into the pool, in runs of the group's own.
// VIEW_PAINTED: for painted surfaces keep the place and look, or the whole point for a stated place, tile or fragment,
// followed by room for what arrives there (gather_painted.slang). VIEW_THROUGH: of a view's see-through fragments
// (through.slang) in the place of its pixels, 256 of the list a group.
import palladion.shader;
import palladion.graph.material_points;
import palladion.gpu.bump;
import palladion.gpu.push;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "surfaces.slang"
#include "found_point.slang"
#include "painted_asks.slang"
#ifdef VIEW_TILES
#include "crowd_tiles.h.slang"
#include "tile_draws.slang"
#endif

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
                      // words from here, the first of the looks that places of copies have (copied_materials.slang), how many
                      // points each material's list has room for, and where in `points` the lists begin; then from
                      // kTables on a Code for each material, a word for each draw, 0 or 1 + its look, and those two;
                      // and after the heads three rows for each look: of a cut face the way into its body's own space (found_point.slang)
    BumpCounter* pool;  // of the points, in blocks of kBlockWords
    uint* points;
    Atomic<uint>* counts;  // of each material's runs; after them the records of `rest` that the view's would need, past `room`, with
                           // what else is reported; and after kTold words how many points each material's list has, and
                           // more that bends.slang counts, and last how many points each has in all
    Slab* slabs;
    MaterialRun* runs;
    uint2 origin, end;  // px: a multiple of eight, and where the picture or the chunk ends
#ifdef VIEW_TILES
    CrowdTiles* tiles;
    uint room, looks;   // texels, tiles
    uint64_t unused;
    uint* blocks;
    TileDraw* draws;
    uint64_t unusedToo;
#else
    uint4* rest;        // the view's Surfaces; VIEW_THROUGH: the entries, whose pool's counter is the second at `pool`, and the
                        // handles say nothing
    uint room;          // records that there will be for `rest`'s
    uint looks;         // how many: after their materials the lamps that each one's shader names lie, four places of 8 bits
    [MayBeNull] uint* moved;  // moved_place.slang's words, or null
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
#endif
};
[[vk::push_constant]] ConstantBuffer<Find> g;

#ifndef VIEW_TILES
Surfaces surfacesOf() { const Surfaces v = { g.rest, g.k, g.s, g.more }; return v; }
#endif
Code codeOf(uint k) { return ((Code*)(g.tables + kTables))[k]; }

static const uint kNone = 0xffffffffu;
static const uint kTold = 9u;  // cpp/render/materials/src/materials.cpp's
#ifdef VIEW_PAINTED
static const uint kBlockWords = 64u;     // cpp/render/materials/src/materials.cpp's
#else
static const uint kBlockWords = 32u;
#endif
groupshared Atomic<uint> gLeast;         // the least material not done yet
groupshared Atomic<uint> gMost;
groupshared Atomic<uint> gMask[8];       // the surfaces of the one at hand
groupshared uint gFirst;                 // where its points begin in its list
groupshared uint gPool;                  // and those that are not listed, a word; or kNone

#ifdef VIEW_TILES
static const bool kThrough = true;
static const uint kAcross = 32768u;
// The crowd has already found each copy once. Every texel is a surface:
// its own coordinates, footprint and UVs come from the two sides of the tile.
void writeTile(uint* to, uint index, uint look, uint told, uint own) {
    const uint reads = told & 255u;
    const uint i = tileOf(g.tiles, g.blocks, index);
    const CrowdTile t = crowdTiles(g.tiles)[i];
    const TileShape shape = g.draws[look].shape;
    const uint2 size = tileSize(t);
    const uint texel = index - t.first;
    const float2 uv = float2(tileShare(texel % size.x, size.x), tileShare(texel / size.x, size.y));
    const float2 step = float2(tileStep(size.x), tileStep(size.y));
    MaterialPoint p = {};
    p.position = t.corner + uv.x * t.across + uv.y * t.up;
    p.own = shape.place[0].xyz + uv.x * shape.place[1].xyz + uv.y * shape.place[2].xyz;
    const float3 normal = cross(t.across, t.up);
    const float3 eye = g.camera->perspective != 0.0 ? g.camera->origin - p.position : -g.camera->ahead;
    const Placed placed = placedAt(g.shaded->runs[0].places + i, g.shaded->step);
    p.front = dot(eye, normal) * placed.side >= 0.0;
    p.normal = p.flatNormal = (dot(eye, normal) >= 0.0 ? 1.0 : -1.0) * normal / max(length(normal), 1e-30);
    if ((reads & kReadsUv) != 0u) {
        p.uv = shape.uv[0][0] + uv.x * shape.uv[0][1] + uv.y * shape.uv[0][2];
        p.uvX = step.x * shape.uv[0][1], p.uvY = step.y * shape.uv[0][2];
        const float det = shape.uv[0][1].x * shape.uv[0][2].y - shape.uv[0][2].x * shape.uv[0][1].y;
        const float3 tangent = t.across * shape.uv[0][2].y - t.up * shape.uv[0][1].y;
        if (det != 0.0) p.tangent = float4(normalize(tangent) * sign(det), sign(det * dot(normal, p.normal)));
    }
    if ((reads & kReadsUv2) != 0u) {
        p.uv2 = shape.uv[1][0] + uv.x * shape.uv[1][1] + uv.y * shape.uv[1][2];
        p.uv2X = step.x * shape.uv[1][1], p.uv2Y = step.y * shape.uv[1][2];
    }
    writeMaterialPoint(to, reads, kOfRest | index, g.tables[4] + i, p);
    tileFootprint(to, step.x * t.across, step.y * t.up);
    const PaintedAsk ask = { int2(0), 0u, kNone };
    writePaintedAsk(to + own, ask);
    if ((told & kStatesPlace) != 0u) writePlaceNormal(to + own, cross(shape.place[1].xyz, shape.place[2].xyz));
}

#elif defined(VIEW_THROUGH)
static const bool kThrough = true;
#include "through_surface.slang"
static const uint kAcross = 32768u;  // groups in a row
#else
static const bool kThrough = false;
#endif

// How many points a material has in all, which hangs on the picture alone; how many runs they make hangs on which group came to a list first.
void tellPoints(uint mine, uint n) { g.counts[(6u + kStrengths) * g.tables[0] + kTold + mine].add(n); }
// `mine`: whose the runs are that `c` is of.
void addRun(Code c, uint mine, MaterialRun r) {
    const uint run = g.counts[mine].add(1u);
    if (run >= g.tables[3]) return;  // the frame is drawn again
    g.runs[c.runs + run] = r;
    Slab* slab = g.slabs + c.slabs + (run >> c.shift);
    slab->runs.add(1u);
    if ((run & 63u) == 0u) slab->y.add(1u);  // a slab has 64 runs at least
}

#if defined(VIEW_PAINTED) && !defined(VIEW_THROUGH) && !defined(VIEW_TILES)
void writeHead(uint* to, int2 p, uint k, uint look) {
    uint triangle;
    if (k == 0u) triangle = g.s.Load(int3(p, 0)).y;
    else triangle = g.rest[g.more.Load(int3(p, 0)) + k - 1u].w;
    to[0] = materialPlace(p, k);
    to[1] = isCopy(SHADED, triangle) ? g.tables[4] + chunkOf(SHADED, triangle).place : look - 1u;
}
#endif

[shader("compute")]
[numthreads(8, 8, 1)]
void csFindMaterials(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
#ifdef VIEW_TILES
    if (g.tiles->tiles > g.looks) return;
    const uint from = 256u * (g.origin.x + group.y * kAcross + group.x) + 4u * i, all_ = min(min(g.tiles->texels, g.room), 256u * g.end.x);
    const uint count = from < all_ ? min(all_ - from, 4u) : 0u;
#elif defined(VIEW_THROUGH)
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
#ifdef VIEW_TILES
        const uint tile = tileOf(g.tiles, g.blocks, from + k);
        look[k] = g.tables[kTables + 4u * g.tables[0] + crowdTiles(g.tiles)[tile].draw];
        if (look[k] != 0u) code[k] = g.tables[g.tables[1] + look[k] - 1u];
#elif defined(VIEW_THROUGH)
        look[k] = g.tables[kTables + 4u * g.tables[0] + drawOf(SHADED, entries[from + k].triangle)];
        if (look[k] != 0u) code[k] = g.tables[g.tables[1] + look[k] - 1u];
#else
        const uint index = k == 0u ? 0u : g.more.Load(int3(p, 0)) + k - 1u;
        look[k] = g.tables[kTables + 4u * g.tables[0] + drawOf(SHADED, k == 0u ? g.s.Load(int3(p, 0)).y : g.rest[index].w)];
        if (look[k] == 0u) continue;
        if (k == 0u || index < g.room) code[k] = g.tables[g.tables[1] + look[k] - 1u];
        else g.counts[g.tables[0]].max(index + 1u);  // the frame is drawn again
#endif
    }
#if !defined(VIEW_THROUGH) && !defined(VIEW_TILES)
    // Most groups show one surface of one material at every pixel, or nothing that wears one.
    if (i == 0u) gLeast.store(kNone), gMost.store(0u);
    GroupMemoryBarrierWithGroupSync();
    gLeast.min(count > 1u ? 0u : code[0]), gMost.max(count > 1u ? kNone : code[0]);
    GroupMemoryBarrierWithGroupSync();
    const uint one = gLeast.load();
    const bool alone = one == gMost.load();
    if (alone) {
        if (one == kNone) return;
        const Code c = codeOf(one);
        if ((c.reads & kPainted) == 0u) {
            const MaterialRun r = { materialPlace(p, 0u), kRunPoints | kWholeTile | kFills };
            if (i == 0u) addRun(c, one, r), tellPoints(one, kRunPoints);
            return;
        }
#ifdef VIEW_PAINTED
        if ((c.reads & kAffineShares) != 0u) {
            // No masks, scans or list traffic on a whole tile. One 64-point run occupies an exact number of blocks.
            const uint words = kPaintedHead + arrivingWords(c.reads);
            if (i == 0u) {
                tellPoints(one, kRunPoints);
                const uint block = bumpTakeGuarded(g.pool, words);
                if (!bumpRefused(block)) {
                    const MaterialRun r = { block * kBlockWords, kRunPoints | kFills };
                    writeHead(g.points + r.first, p, 0u, look[0]);  // the other 63 places follow from this one
                    addRun(c, one, r);
                }
            }
            return;
        }
#endif
    }
    GroupMemoryBarrierWithGroupSync();  // before the next turn writes what this one read
#endif
    for (uint turn = 0u; turn < 256u; ++turn) {  // a turn for each material that the group shows
        if (i == 0u) {
            gLeast.store(kNone), gFirst = 0u, gPool = kNone;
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
        const uint own = (c.reads & kAffineShares) == 0u ? materialPointWords(reads) : kPaintedHead, words = painted ? own + arrivingWords(c.reads) : kThrough ? kThroughWords : 1u;
#else
        const bool painted = false;
        const uint words = 1u;
#endif
        const uint room = painted || kThrough ? 0u : g.tables[5];  // of its list
        uint before[4], total = 0u;
#if defined(VIEW_THROUGH) || defined(VIEW_TILES)
        const bool whole = false;
#else
        const bool whole = !painted && (gMask[0].load() & gMask[1].load()) == kNone;  // all of the pixels' first surfaces, which are not listed
#endif
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            const uint low = whole && k == 0u ? 0u : gMask[2u * k].load(), high = whole && k == 0u ? 0u : gMask[2u * k + 1u].load();
            before[k] = total + (i < 32u ? countbits(low & ((1u << (i & 31u)) - 1u)) : countbits(low) + countbits(high & ((1u << (i & 31u)) - 1u)));
            total += countbits(low) + countbits(high);
        }
        if (i == 0u) {
            tellPoints(mine, total + (whole ? kRunPoints : 0u));
#if !defined(VIEW_THROUGH) && !defined(VIEW_TILES)
            if (whole) {
                const MaterialRun r = { materialPlace(p, 0u), kRunPoints | kWholeTile };
                addRun(c, mine, r);
            }
#endif
#if !defined(VIEW_THROUGH) && !defined(VIEW_TILES)
            if (!painted) {
                gFirst = g.counts[g.tables[0] + kTold + mine].add(total);
                for (uint n = (gFirst + kRunPoints - 1u) / kRunPoints; kRunPoints * n < min(gFirst + total, room); ++n) {  // those that begin here
                    const MaterialRun r = { n, kPacked | mine };
                    addRun(c, mine, r);
                }
            }
#endif
#if defined(VIEW_THROUGH) || defined(VIEW_TILES)
            const bool fills = false;
#else
            const bool fills = alone && total == kRunPoints;  // the tile, in its order
#endif
            const uint rest = gFirst + total - min(gFirst + total, max(gFirst, room));
            if (rest != 0u) {
                const uint block = bumpTakeGuarded(g.pool, (rest * words + kBlockWords - 1u) / kBlockWords);
                if (!bumpRefused(block)) {  // else the frame is drawn again
                    const uint first = block * kBlockWords;
                    gPool = first;
                    for (uint done = 0u; done < rest; done += kRunPoints) {
                        const MaterialRun r = { first + done * words, min(rest - done, kRunPoints) | (fills ? kFills : 0u) };
                        addRun(c, mine, r);
                    }
                }
            }
        }
        GroupMemoryBarrierWithGroupSync();
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            if (code[k] != mine) continue;
            code[k] = kNone;
            if (whole && k == 0u) continue;
#if !defined(VIEW_THROUGH) && !defined(VIEW_TILES)
            if (!painted) {
                const uint place = gFirst + before[k];
                if (place < room) g.points[g.tables[6] + room * mine + place] = materialPlace(p, k);
                else if (gPool != kNone) g.points[gPool + place - max(gFirst, room)] = materialPlace(p, k);
                continue;
            }
#endif
            if (gPool == kNone) continue;
#ifdef VIEW_TILES
            writeTile(g.points + gPool + before[k] * words, from + k, look[k] - 1u, c.reads, own);
#else
#ifdef VIEW_THROUGH
            uint* to = g.points + gPool + before[k] * words;
            const ThroughEntry e = entries[from + k];
            const Surface s = throughSurface(e, from + k);
            const int2 p = int2(e.pixel & 0xffffu, e.pixel >> 16);
            const uint target = kOfRest | s.index;
            if (!painted) {
                writeThrough(to, p, s.depth, s.flat, s.samples, s.triangle, s.index);
                continue;
            }
#endif
#ifdef VIEW_PAINTED
#if !defined(VIEW_THROUGH) && !defined(VIEW_TILES)
            uint* to = g.points + gPool + before[k] * words;
            if (own == kPaintedHead) {
                writeHead(to, p, k, look[k]);
                continue;
            }
            const Surface s = surfaceAt(surfaces, p, k);
            const uint target = k == 0u ? materialTarget(p) : kOfRest | s.index;
#endif
            const Chunk chunk = chunkOf(SHADED, s.triangle);
            float3 ownNormal;
            const MaterialPoint at = pointOf(SHADED, chunk, (ImageHead*)(g.tables + g.tables[2]) + (look[k] - 1u), s, surfacePoint(g.camera, p, s), p, reads, kThrough ? 0u : movedWord(g.moved, uint2(pictureSize()), s, p), ownNormal);
            writeMaterialPoint(to, reads, target, isCopy(SHADED, s.triangle) ? g.tables[4] + chunk.place : look[k] - 1u, at);
            const PaintedAsk ask = { p, k, kNone };
            writePaintedAsk(to + own, ask);
            if ((c.reads & kStatesPlace) != 0u) writePlaceNormal(to + own, ownNormal);
#endif
#endif
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
