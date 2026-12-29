// What arrives at the points of painted surfaces (palladion.shader's Arriving), over the runs that find_materials.slang lists, and
// before the authors' code reads it there. The light is asked for here and not where the points are found, so that what a point
// says of itself may go before the light: a place of its own that it is lit at (shadows/placed.slang).
// Where a shadow goes past in the shutter csFitted writes further records of it (material_points.slang).
//
//   csGather  every painted point. One whose lamps' shares are uneven round about goes on a list
//   csFitted  those: their shares are fitted to what is round them (arriving.slang), 32 neighbours for a lamp. Apart, since in one
//             kernel all the points of a group would wait for those that need it, and there is one along every edge of a shadow
//
// VIEW_THROUGH: of a view's see-through fragments.
import palladion.shader;
import palladion.graph.material_points;
import palladion.gpu.push;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lamps_of.slang"
#include "painted_points.slang"
#include "painted_asks.slang"
#ifdef VIEW_THROUGH
#include "through_surface.slang"
#endif

struct Slab { uint x; Atomic<uint> y; uint z; Atomic<uint> runs; };  // find_materials.slang's; of csFitted, how many points
struct Gather {
    Shaded* shaded;
    uint* tables;          // find_materials.slang's
    uint* points;
    MaterialRun* runs;     // the slab's first
    Slab* slab;            // its own dispatch; for csGather alone
    MaterialView* view;
    MaterialLook* looks;
    Slab* fit;             // csFitted's
    uint* fits;            // where in `points` each of its points is
    ThroughEntry* entries; // VIEW_THROUGH
    [MayBeNull] PlacedLight placed;  // where some of them state places: a point that asks at one has a number of it
    [MayBeNull] uint* changes;       // ShareChanges, of a blurred frame, else 0
    [MayBeNull] Earlier* earlier;        // the places that the view's other steps have made, where they are shared
    [MayBeNull] SurfaceCamera* middle;   // where a frame's marks are lit at the middle of its shutter
    uint from, pad;                      // of a part of csFitted: its first group. A Mac's are such parts, of one row each
};
[[vk::push_constant]] ConstantBuffer<Gather> g;

// Whether it needs a fit, where `Longer` is false.
bool gathered<let Longer : bool>(uint* from) {
    MaterialLook look = g.looks[from[1] & 0x7fffffffu];
    const uint told = codeReads(g.tables, look.code), reads = told & 255u, lamps = told >> 8 & 15u;
    uint* to = from + materialPointWords(reads);
    const PaintedAsk ask = readPaintedAsk(to);
    MaterialPoint at = readMaterialPoint(from, reads, g.view, look);
    at.position -= g.view->scene;
    Lit* lit = litOf(g.shaded);
    const uint place = placeNumber((PlacesHead*)g.placed.places, ask.place);
    LitSpot spot;
    if (place == kNoPlace) spot = spotOf(at.position, at.normal);
    else if ((place & kEarlier) == 0u) spot = spotOf(g.placed, place);
    else {
        const Earlier old = g.earlier[(place & ~kEarlier) >> 24];
        const PlacedLight prior = { (uint*)old.places, old.shares };
        spot = spotOf(prior, place & kEarlierIndex);
    }
    if (spot.stated) spot.middle = g.middle;
    bool fits = false;
    Varied varied = variesNot();
#ifdef VIEW_TILES
    Surface s = {};
    s.triangle = 1u + ((from[1] & 0x7fffffffu) - g.tables[4]);
    s.flat = at.flatNormal, s.normal = at.normal;
    const Arriving light = arrivingAt<Longer>(lit, ask.pixel, s, at, spot, told, look.lamps, to, lamps, varied, fits);
    uint next = 0u;
#elif defined(VIEW_THROUGH)
    const uint index = from[0] & ~kOfRest;
    const Surface s = throughSurface(g.entries[index], index);
    const Arriving light = throughArriving<Longer>(ask.pixel, s, at, spot, told, look.lamps, to, lamps, varied, fits);
    uint next = 0u;
#else
    const Surface s = surfaceAt(lit->surfaces, ask.pixel, ask.surface);
    if (Longer) varied = variedAt(lit, (ShareChanges*)g.changes, ask.pixel, s, spot);
    else fits = changes((ShareChanges*)g.changes, ask.pixel, s);
    Arriving light = arrivingAt<Longer>(lit, ask.pixel, s, at, spot, told, look.lamps, to, lamps, varied, fits);
    uint next = 0u;
    if (Longer) next = writeWhile((ShareChanges*)g.changes, g.points, to, told, light, varied, look.lamps);
#endif
    writeArriving(to, told, light, next);
    return fits;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csGather(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint n = group.x + 64u * group.y;
    if (n >= g.slab->runs.load()) return;
    const MaterialRun run = g.runs[n];
    if (i >= writtenIn(run)) return;
    const uint told = codeReads(g.tables, g.looks[g.points[run.first + 1u] & 0x7fffffffu].code);
    const uint at = run.first + i * (materialPointWords(told & 255u) + arrivingWords(told));
    // The ask lies where the answer goes: it is kept for the second time.
    uint* to = g.points + at + materialPointWords(told & 255u);
    const uint ask[kAskWords] = { to[0], to[1] };
    if (!gathered<false>(g.points + at)) return;
    for (uint k = 0u; k < kAskWords; ++k) to[k] = ask[k];
    const uint place = g.fit->runs.add(1u);
    g.fits[place] = at;
    if ((place & 4095u) == 0u) g.fit->y.add(1u);  // 64 groups to a row
}

uint firstGroup() {
    __target_switch {
    case metal: return g.from;
    default: return 0u;
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csFitted(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint n = 64u * (firstGroup() + group.x + 64u * group.y) + i;
    if (n < g.fit->runs.load()) gathered<true>(g.points + g.fits[n]);
}

#if !defined(VIEW_THROUGH) && !defined(VIEW_TILES)
#include "found_point.slang"

// A shader which only sums the lamps and matte light needs no fit, lobes or normal derivatives. Whole tiles
// bring just the first pixel. Leave each place beside its answer for the package kernel, including its repeats.
[shader("compute")]
[numthreads(64, 1, 1)]
void csAffine(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint n = group.x + 64u * group.y;
    if (n >= g.slab->runs.load()) return;
    const MaterialRun run = g.runs[n];
    if (i >= writtenIn(run)) return;
    const uint told = codeReads(g.tables, g.looks[g.points[run.first + 1u]].code);
    const uint lamps = told >> 8 & 15u;
    uint* from = g.points + (run.first + i * (kPaintedHead + arrivingWords(told)));
    const bool fills = (run.count & kFills) != 0u;
    const uint place = fills ? g.points[run.first] + (i & 7u) + (i >> 3 << 15) : from[0];
    const int2 p = int2(place & 32767u, place >> 15 & 32767u);
    Lit* lit = litOf(g.shaded);
    const Surface s = surfaceAt(lit->surfaces, p, place >> 30);
    const Chunk chunk = chunkOf(g.shaded, s.triangle);
    const uint draw = g.tables[kTables + 4u * g.tables[0] + chunk.draw] - 1u;
    const uint look = isCopy(g.shaded, s.triangle) ? g.tables[4] + chunk.place : draw;
    if (fills && i != 0u) from[0] = place, from[1] = look;
    ImageHead* of = (ImageHead*)(g.tables + g.tables[2]) + draw;
    const uint moved = movedWord(lit->moved, uint2(pictureSize()), s, p);
    MaterialPoint at = pointOf(g.shaded, chunk, of, s, surfacePoint(lit->camera, p, s), p, 0u, moved);
    at.normal = heldPoint(at, 0u, g.view->none).normal;
    at.position = (at.position + g.view->scene) - g.view->scene;
    const uint uses = (told & (kUsesAround | kUsesRest | kUsesUnshaded | (15u << 8))) | kAffineShares;
    bool fits = false;
    Varied varied = variesNot();
    uint* to = from + kPaintedHead;
    const Arriving light = arrivingAt<false>(lit, p, s, at, spotOf(at.position, at.normal), uses, g.looks[look].lamps, to, lamps, varied, fits);
    writeArriving(to, uses, light, 0u);
}
#endif
