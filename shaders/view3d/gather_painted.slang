// What arrives at the points of painted surfaces (palladion.shader's Arriving), over the runs that find_materials.slang lists, and
// before the authors' code reads it there. The light is asked for here and not where the points are found, so that what a point
// says of itself may go before the light: a place of its own that it is lit at (shadows/placed.slang).
// Where a shadow goes past in the shutter csFitted writes further records of it (material_points.slang).
//
//   csGather  every painted point. One whose lamps' shares are uneven round about goes on a list
//   csFitted  those: their shares are fitted to what is round them (arriving.slang), 32 neighbours for a lamp. Apart, since in one
//             kernel all the points of a group would wait for those that need it, and there is one along every edge of a shadow
//   csEvened  those of a frame of many lamps: how much of all their light arrives is fitted, once (arriving.slang's EvenShares), and the
//             shares of those that the shader names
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
    uint* fits;            // where in `points` each of its points is, and its pixel and which surface of that, as PaintedAsk has them
    ThroughEntry* entries; // VIEW_THROUGH
    [MayBeNull] PlacedLight placed;  // where some of them state places: a point that asks at one has a number of it
    [MayBeNull] uint* changes;       // ShareChanges, of a blurred frame, else 0
    [MayBeNull] uint* even;          // EvenShares', of a frame of many lamps; of see-through surfaces a picture for each class
    uint evenRoom, pad;              // and its room
};
[[vk::push_constant]] ConstantBuffer<Gather> g;

static const float2 kEvenGrain = float2(0.004, 0.05);
EvenShares evenShares(Lit* lit, uint kind) {
    const uint first = lit->camera->width * lit->camera->height;
    const EvenShares o = { g.even + kind * first, lit->camera->width, first, g.evenRoom };
    return o;
}
// The surface that a point is of, and whose shares are its; `kind`: 1 of see-through ones of glass.
Lit* surfaceOf(uint* from, int2 pixel, uint k, float3 at, out Surface s, out uint kind) {
#ifdef VIEW_THROUGH
    const uint index = from[0] & ~kOfRest;
    s = throughSurface(g.entries[index], index);
    return throughLit(pixel, s, at, kind);
#else
    Lit* lit = litOf(g.shaded);
    kind = 0u, s = surfaceAt(lit->surfaces, pixel, k);
    return lit;
#endif
}

// Whether it needs a fit, where `Longer` is false.
bool gathered<let Longer : bool>(uint* from) {
    MaterialLook look = g.looks[from[1] & 0x7fffffffu];
    const uint told = codeReads(g.tables, look.code), reads = told & 255u, lamps = told >> 8 & 15u;
    uint* to = from + materialPointWords(reads);
    const PaintedAsk ask = readPaintedAsk(to);
    MaterialPoint at = readMaterialPoint(from, reads, g.view, look);
    at.position -= g.view->scene;
    const uint place = placeNumber((PlacesHead*)g.placed.places, ask.place);
    LitSpot spot = place == kNoPlace ? spotOf(at.position, at.normal) : spotOf(g.placed, place);
    bool fits = false;
    Varied varied = variesNot();
    Surface s;
    uint kind, next = 0u, even = 0u;
    Lit* lit = surfaceOf(from, ask.pixel, ask.surface, at.position, s, kind);
#ifdef VIEW_THROUGH
    if ((litOf(g.shaded)->kinds & kFrontLit << kind) != 0u) spot.told = litOfFront(litOf(g.shaded), kind);
#else
    if (Longer) varied = variedAt(lit, (ShareChanges*)g.changes, ask.pixel, s, spot);
    else fits = changes((ShareChanges*)g.changes, ask.pixel, s);
#endif
    Arriving light = arrivingAt<Longer>(lit, ask.pixel, s, at, spot, told, look.lamps, to, lamps, varied, fits, even);
#ifndef VIEW_THROUGH
    if (Longer) next = writeWhile((ShareChanges*)g.changes, g.points, to, told, light, varied, look.lamps);
#endif
    if (!Longer && uint64_t(g.even) != 0u && s.lit) evenShares(lit, kind).keep(ask.pixel, s.index, even);
    writeArriving(to, told, light, next);
    return fits;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csGather(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint n = group.x + 64u * group.y;
    if (n >= g.slab->runs.load()) return;
    const MaterialRun run = g.runs[n];
    if (i >= run.count) return;
    const uint told = codeReads(g.tables, g.looks[g.points[run.first + 1u] & 0x7fffffffu].code);
    const uint at = run.first + i * (materialPointWords(told & 255u) + arrivingWords(told));
    // The ask lies where the answer goes: it is kept for the second time.
    uint* to = g.points + at + materialPointWords(told & 255u);
    const uint ask[kAskWords] = { to[0], to[1] };
    if (!gathered<false>(g.points + at)) return;
    if (uint64_t(g.even) == 0u) for (uint k = 0u; k < kAskWords; ++k) to[k] = ask[k];
    const uint place = g.fit->runs.add(1u);
    g.fits[2u * place] = at, g.fits[2u * place + 1u] = ask[0];
    if ((place & 4095u) == 0u) g.fit->y.add(1u);  // 64 groups to a row
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csFitted(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint n = 64u * (group.x + 64u * group.y) + i;
    if (n < g.fit->runs.load()) gathered<true>(g.points + g.fits[2u * n]);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csEvened(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint n = 64u * (group.x + 64u * group.y) + i;
    if (n >= g.fit->runs.load()) return;
    uint* from = g.points + g.fits[2u * n];
    MaterialLook look = g.looks[from[1] & 0x7fffffffu];
    const uint told = codeReads(g.tables, look.code), lamps = told >> 8 & 15u;
    uint* to = from + materialPointWords(told & 255u);
    const PaintedAsk ask = paintedAsk(g.fits[2u * n + 1u], kNoPlace);
    Surface s;
    uint kind;
    Lit* lit = surfaceOf(from, ask.pixel, ask.surface, asfloat(uint3(from[2], from[3], from[4])), s, kind);
    Near near = nearOf(lit);
    bool fits = false;
    if ((told & kUsesOpen) != 0u) writeOpen(to, told, openness<true>(lit, ask.pixel, s, near, fits));
    KeptEven kept = { evenShares(lit, kind), false };
    const uint own = kept.even.at(ask.pixel, s.index);
    if (!s.lit || own == 0u) return;  // of a stated place, or past the room for the others: that frame is drawn again
    // What it scatters and what it mirrors, and then the lamps by name.
    Amount much[2] = { Amount(0.0), Amount(0.0) };
    [loop] for (uint k = 0u; k < 2u; ++k) {
        kept.shines = k != 0u;
        const float here = evenPart(own, kept.shines);
        if (here < 0.0 || (told & (k != 0u ? kUsesShine : kUsesTogether)) == 0u) continue;
        const Amount v = fitted<KeptEven, true>(lit, ask.pixel, s, near, kept, here, kWideRings, kEvenGrain, fits).held(0.0, 1.0);
        if (k == 0u) much[0] = v;
        else much[1] = v;
    }
    writeHowMuch(to, told, much[0], much[1]);
    if (lamps == 0u) return;
    near.about = manyAbout(lit, ask.pixel, near.last);
    for (uint j = 0u; j < lamps; ++j) {
        const uint lamp = look.lamps >> (8u * j) & 255u;
        uint* record = arrivingLamp(to, told, j);
        if (lamp == kNoLamp || record[2] == 0u) continue;  // it sends nothing this way
        const KeptOfMany one = { lit, lamp, near.about };
        writeArrivingShare(record, fitted<KeptOfMany, true>(lit, ask.pixel, s, near, one, one.at(ask.pixel, s), kRings, 0.05, fits).held(0.0, 1.0));
    }
}
