// Where a surface wears a package's material, found by the kernel round the author's code from what engine.surfaces says of the
// pixel (surfaces.slang) and the triangle there: no pass writes the points, and none but this kernel reads them. It is written into
// that kernel when a package is built (cpp/shaderc), so it holds to how the engine's records lie: what changes those is another
// version, in the kernel's name (cpp/shaderc/src/wrapper.cpp).
module found_points;
import palladion.shader;
import palladion.graph.material_points;
#include "scene_types.slang"
#include "triangles.slang"
#include "surfaces.slang"
#include "found_point.slang"

// How many points a run has.
public uint pointsIn(MaterialView* view, MaterialRun run) {
    if ((run.count & kPacked) != 0u) return view->packed((uint*)view + (view->listed + (run.count & ~kPacked)), run.first);
    return run.count & ~(kWholeTile | kFills);
}

public struct FoundPoint {
    public MaterialPoint at;  // as readMaterialPoint has it before `completed`
    public uint target;       // materialTarget, or kOfRest and a place
    public uint look;
    public SeenBy by;
    public float3 light;      // of a cut face, that its body is said to send inside: on top of a surface's own, and in place of what a Matter leaves unsaid
};
FoundPoint found(Shaded* v, MaterialView* view, uint* draws, Surface on, int2 p, uint target, uint reads, uint moved) {
    FoundPoint o;
    o.by = {};
    o.target = target;
    const Chunk chunk = chunkOf(v, on.triangle);
    const uint look = draws[chunk.draw] - 1u;
    o.look = isCopy(v, on.triangle) ? view->copies + chunk.place : look;
    // surfacePoint's.
    const float2 at = float2(p) + on.place;
    const float3 aside = view->across * at.x + view->down * at.y;
    const float3 position = view->origin + view->ahead * on.depth + aside * (view->perspective != 0.0 ? on.depth : 1.0);
    ImageHead* of = (ImageHead*)(draws + view->heads) + look;
    o.light = of->bits != 0u ? words3((uint*)of + of->bits + 12) : 0.0;
    o.at = heldPoint(pointOf(v, chunk, of, on, position, p, reads, moved), reads, view->none);
    o.by.ownX = o.at.ownX, o.by.ownY = o.at.ownY, o.by.carried = (reads & kReadsCarried) != 0u;
    return o;
}
// Where the record of the point at a materialPlace goes.
public uint targetAt(uint place, DescriptorHandle<Texture2D<uint>> more) {
    const int2 p = int2(place & 32767u, place >> 15 & 32767u);
    return place >> 30 == 0u ? materialTarget(p) : kOfRest | (more.Load(int3(p, 0)) + (place >> 30) - 1u);
}
// Point `i` of a run, or with `again` the one at the materialPlace `at`. `shaded`: the frame's Shaded; `points`: the pool of what the runs
// list; `draws`: for each draw 1 + its look; `rest`, `k`, `s` and `more`: the view's Surfaces; `moved`: where its hits were moved to, or null
// (moved_place.slang). Whatever is asked for is found by one call of found(), or a kernel has its code several times.
public FoundPoint foundPoint(uint* shaded, MaterialView* view, uint* points, uint* draws, MaterialRun run, uint i, bool again, uint at, uint reads,
                             uint4* rest, DescriptorHandle<Texture2D<uint2>> k, DescriptorHandle<Texture2D<uint2>> s, DescriptorHandle<Texture2D<uint>> more, uint* moved) {
    if (!again && view->through == kAsked) {
        uint* from = points + (view->asked + view->stride * points[view->lists + view->room * (run.count & ~kPacked) + kRunPoints * run.first + i]);
        ImageHead* of = (ImageHead*)(draws + view->heads) + (from[1] & 0x7fffffffu);
        const FoundPoint o = { storedPoint(from, reads), from[0], from[1] & 0x7fffffffu, readSeen(from + materialPointWords(reads)), of->bits != 0u ? words3((uint*)of + of->bits + 12) : 0.0 };
        return o;
    }
    const bool through = !again && view->through != 0u;
    Surface on;
    int2 p;
    uint target, moves = 0u;
    if (through) {
        uint* e = points + (run.first + kThroughWords * i);
        p = int2(e[0] & 0xffffu, e[0] >> 16);
        on.samples = e[2] >> 28, on.triangle = e[3];
        float2 sum = 0.0;
        [ForceUnroll] for (uint j = 0u; j < 4u; ++j)
            if ((on.samples >> j & 1u) != 0u) sum += kSurfaceSamples[j];
        on.place = sum / float(max(countbits(on.samples), 1u));
        on.depth = asfloat(e[1]), on.flat = throughFlat(e);
        target = kOfRest | e[4];
    } else {
        const uint place = again ? at : (run.count & kWholeTile) != 0u ? run.first + (i & 7u) + (i >> 3 << 15)
                         : points[((run.count & kPacked) != 0u ? view->lists + view->room * (run.count & ~kPacked) + kRunPoints * run.first : run.first) + i];
        p = int2(place & 32767u, place >> 15 & 32767u);
        const Surfaces all = { rest, k, s, more };
        on = surfaceAt(all, p, place >> 30);
        target = place >> 30 == 0u ? materialTarget(p) : kOfRest | on.index;
        moves = movedWord(moved, uint2(((Shaded*)shaded)->step[0].size.xy), on, p);
    }
    FoundPoint o = found((Shaded*)shaded, view, draws, on, p, target, reads, moves);
    if (through) o.at.flatNormal = on.flat;  // which writeThrough has held already
    return o;
}
