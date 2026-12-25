// What a dense formula surface that changes is built from (cpp/render/rays/src/clusters.cpp): its grid in tiles of 8 x 4
// cells, each a cluster that a template of the same tile lying flat is filled into.
//   csTemplates  the templates, one a thread: what to build and from where, and to ask how much a filled one takes.
//   csMost       the most that any of them takes, after those.
//   csTiles      a tile a thread: which template its points of now go into, and where. A cluster may name no point that has no
//                place, so a tile with a hole in it is filled as csCorners has triangles: each with corners of its own, and
//                one that the surface leaves out in a point.
import palladion.gpu.clusters;

static const uint kAcross = 8, kDown = 4;        // cells
static const uint kShapes = kAcross * kDown;     // of the tiles at a grid's far edges, and the whole one last: (down - 1) * 8 + across - 1
static const uint kTemplates = 3 * kShapes;      // sharing points, as the triangles go; or as those of a domain that runs backwards; or sharing none
static const uint kCorners = 6 * kShapes;        // the most of a tile that shares none
static const uint kFlagPosition = 4;             // the point has no place, and lies at zero

uint shapeOf(uint across, uint down) { return (down - 1) * kAcross + across - 1; }

struct TemplatesPush {
    uint64_t* named;  // where the templates go
    uint64_t told;    // Told, below
    uint row;         // points from one row of the grid to the next
    uint each;        // a template's room
    uint opaque;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<TemplatesPush> gTemplates;

// The parts of `told`, one after another: the records of the builds, where they go, the records that measure, each template's
// indices, points without neighbours that a template of shared points lies on, and corners of the others.
static const uint kPlaces = 72 * kTemplates, kAsked = kPlaces + 8 * kTemplates, kIndices = kAsked + 32 * kTemplates;
static const uint kApart = kIndices + 4 * kCorners * kTemplates, kFlat = kApart + 12 * kCorners * kShapes;

void put(uint64_t points, uint i, uint2 at) {
    float* p = (float*)points + 3 * i;
    p[0] = float(at.x), p[1] = float(at.y), p[2] = 0.0;
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csTemplates(uint3 id: SV_DispatchThreadID) {
    const uint k = id.x;
    if (k >= kTemplates) return;
    const uint shape = k % kShapes, kind = k / kShapes, across = shape % kAcross + 1, down = shape / kAcross + 1, cells = across * down;
    const uint64_t told = gTemplates.told, to = told + kIndices + 4 * kCorners * k, apart = told + kApart + 12 * kCorners * shape;
    uint* indices = (uint*)to;
    for (uint c = 0; c < cells; ++c) {
        const uint2 at = uint2(c % across, c / across);
        // Of two triangles, where corner i of the cell is (i & 1, i >> 1).
        static const uint kTurns[2][6] = { { 0, 1, 3, 0, 3, 2 }, { 0, 3, 1, 0, 2, 3 } };
        for (uint i = 0; i < 6; ++i) {
            const uint turn = kTurns[kind & 1][i];
            const uint2 p = at + uint2(turn & 1, turn >> 1);
            indices[6 * c + i] = kind == 2 ? 6 * c + i : p.y * gTemplates.row + p.x;
            if (kind == 2) put(apart, 6 * c + i, p);
        }
    }
    if (shape == kShapes - 1 && kind == 0)
        for (uint y = 0; y <= kDown; ++y)
            for (uint x = 0; x <= kAcross; ++x) put(told + kFlat, y * gTemplates.row + x, uint2(x, y));
    ClusterTemplateRecord t;
    t.cluster = clusterOf(0, 2 * cells, kind == 2 ? 6 * cells : (across + 1) * (down + 1), gTemplates.opaque != 0, to, kind == 2 ? apart : told + kFlat, 12);
    t.bounds = 0;
    ClusterFillRecord ask;
    ask.id = 0, ask.geometry = 0, ask.from = gTemplates.named[0] + uint64_t(k) * gTemplates.each, ask.vertices = 0, ask.vertexStride = 0;
    ((ClusterTemplateRecord*)told)[k] = t;
    ((uint64_t*)(told + kPlaces))[k] = ask.from;
    ((ClusterFillRecord*)(told + kAsked))[k] = ask;
}

struct MostPush {
    uint* sizes;  // of a filled cluster of each template, in bytes; then the most of those that share points, and of the others
};
[[vk::push_constant]] ConstantBuffer<MostPush> gMost;

[shader("compute")]
[numthreads(1, 1, 1)]
void csMost() {
    uint most[2] = { 0, 0 };
    for (uint k = 0; k < kTemplates; ++k) most[k / (2 * kShapes)] = max(most[k / (2 * kShapes)], gMost.sizes[k]);
    gMost.sizes[kTemplates] = most[0], gMost.sizes[kTemplates + 1] = most[1];
}

struct TilesPush {
    float* points;     // expr.streams.v1 of one step: six a point
    uint* flags;       // one a point
    uint* indices;     // six a cell
    uint64_t* named;   // where the templates are, and the structures that are built
    uint* sizes;       // csMost's
    uint64_t told;     // what the builds of all steps read, below
    float* corners;    // of this step's tiles with holes
    uint* state;       // State, which the CPU reads
    uint64_t at;       // this step's structure, in bytes from the first
    uint u, v;         // points
    uint step, steps;
    uint holes;        // how many tiles with holes there is room for at a step
    uint each, holed;  // the bytes for a cluster, and for one of those
    uint under;        // the bytes of the structure over them, which the clusters follow
    uint eachTemplate;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<TilesPush> gTiles;

// `told`: how many clusters are to be filled; for each step how its structure is put together, and where it goes; the clusters
// that are in it, of each step; where each cluster goes; and how each is filled. All up to the clusters is zero at first.
static const uint kLists = 16;

// `state`: what there was room for and what was needed (clusters.cpp, State).
static const uint kCounted = 8;

[shader("compute")]
[numthreads(64, 1, 1)]
void csTiles(uint3 id: SV_DispatchThreadID) {
    const uint2 cells = uint2(gTiles.u, gTiles.v) - 1, tiles = (cells + uint2(kAcross, kDown) - 1) / uint2(kAcross, kDown);
    const uint count = tiles.x * tiles.y, k = id.x, steps = gTiles.steps;
    if (k >= count) return;
    const uint64_t own = gTiles.named[1] + gTiles.at;
    const uint most = gTiles.sizes[kTemplates], mostHoled = gTiles.sizes[kTemplates + 1];
    // Clusters that would take more than their room are not made at all: the frame is made again, and until it knows, this
    // step's structure is over one cluster of nothing.
    const bool fits = most <= gTiles.each && mostHoled <= gTiles.holed;
    const uint64_t row = 8 * uint64_t(count), among = gTiles.told + kLists + 24 * steps, places = among + row * steps, records = places + row * steps;
    ClusterListRecord* list = (ClusterListRecord*)(gTiles.told + kLists) + gTiles.step;
    const uint first = fits ? count * gTiles.step : gTiles.step;
    if (k == 0) {
        list->stride = 8, list->clusters = among + row * gTiles.step;
        ((uint64_t*)(gTiles.told + kLists + 16 * steps))[gTiles.step] = own;
        if (gTiles.step == 0) {
            *(uint*)gTiles.told = fits ? count * steps : steps;
            gTiles.state[0] = gTiles.each, gTiles.state[1] = most, gTiles.state[2] = gTiles.holed, gTiles.state[3] = mostHoled, gTiles.state[4] = gTiles.holes;
        }
    } else if (!fits) {
        return;
    }
    const uint2 tile = uint2(k % tiles.x, k / tiles.x), at = tile * uint2(kAcross, kDown), size = min(uint2(kAcross, kDown), cells - at);
    const uint corner = at.y * gTiles.u + at.x, cell = at.y * cells.x + at.x, shape = shapeOf(size.x, size.y);
    bool holes = false;
    uint kept = ~0u;
    for (uint y = 0; y <= size.y; ++y)
        for (uint x = 0; x <= size.x; ++x) {
            const uint p = corner + y * gTiles.u + x;
            if ((gTiles.flags[p] & kFlagPosition) != 0) holes = true;
            else kept = p;
        }
    // Unless there is something to show, all of the tile lies in one point.
    ClusterFillRecord r;
    r.id = k, r.geometry = 0;
    uint from = shape;
    uint64_t place = own + gTiles.under + uint64_t(k) * gTiles.each;
    r.vertices = uint64_t(gTiles.points + 6 * (kept == ~0u ? corner : kept)), r.vertexStride = 0;
    if (fits && !holes) {
        if (gTiles.indices[6 * cell + 1] != corner + 1) from += kShapes;
        r.vertices = uint64_t(gTiles.points + 6 * corner), r.vertexStride = 24;
    } else if (fits && kept != ~0u) {
        uint n;
        InterlockedAdd(gTiles.state[kCounted + gTiles.step], 1, n);
        if (n < gTiles.holes) {
            float* to = gTiles.corners + 3 * kCorners * n;
            for (uint c = 0; c < size.x * size.y; ++c) {
                uint* of = gTiles.indices + 6 * (cell + c / size.x * cells.x + c % size.x);
                for (uint i = 0; i < 6; ++i) {
                    const uint a = i / 3 * 3, p = of[a] == of[a + 1] ? kept : of[i];
                    for (uint x = 0; x < 3; ++x) to[3 * (6 * c + i) + x] = gTiles.points[6 * p + x];
                }
            }
            from += 2 * kShapes;
            place = own + gTiles.under + uint64_t(count) * gTiles.each + uint64_t(n) * gTiles.holed;
            r.vertices = uint64_t(to), r.vertexStride = 12;
        }
    }
    r.from = gTiles.named[0] + uint64_t(from) * gTiles.eachTemplate;
    // Of a tile without a single point nothing is there to be met. Left in, all such lie in one place, and a structure over
    // thousands of clusters in one place is hundreds of times dearer to ask. The first is, so that no structure is over none.
    if (kept != ~0u || k == 0) {
        uint n;
        InterlockedAdd(list->count, 1, n);
        ((uint64_t*)(among + row * gTiles.step))[n] = place;
    }
    ((uint64_t*)places)[first + k] = place;
    ((ClusterFillRecord*)records)[first + k] = r;
}
