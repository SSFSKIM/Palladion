// The tiles of a view in which a lens that is open, or things that move, see behind its nearest surfaces (view3d/lens.h): there the
// next surface behind them is drawn too (engine.surfaces.behind.wide). A place of the lens sees past the edge of what is near a stretch of
// what is far that the view hides, as wide as the two discs are apart, and as the two go apart while the shutter is open. So
// a tile is opened that lies within that of such an edge, and has something nearer than what the edge shows beyond it.
//
// Of what lies behind a pixel one surface is drawn, and it has to be one that the lens sees there. Past an edge that lies d pixels away it sees
// only what is d farther out of focus than what hides it: under the middle of a wide thing that is neither its own other side nor what stands
// close behind it. So here is said, for each pixel of those tiles, from which depth on that surface is looked for.

struct Edge { float reach, far, nearest, pad; };  // of a tile: how wide the widest stretch is, px; the farthest disc beyond an edge; its nearest one
struct Push {
    float kr, focus;       // disc = kr (1 / distance - focus), px
    uint2 size;            // of the view
    float deep, pad;       // so much of the raster's depth is one px of disc
    Edge* edges;
    uint* most;            // the widest stretch of all, a float's bits
    uint* tiles;           // {6, count, 0, 0}, {count, 1, 1, 0}, then each one's column | row << 16
    DescriptorHandle<Texture2D<uint2>> k;        // engine.surfaces'
    DescriptorHandle<Texture2D<float2>> motion;  // from the shutter's opening to its close, px
    DescriptorHandle<Texture2D<uint2>> shown;    // engine.shutter.need's `near`
    DescriptorHandle<RWTexture2D<uint2>> near;   // from which depth on what lies behind a pixel is looked for, as that
    DescriptorHandle<RWTexture2D<float4>> far;   // the farthest disc of 2 x 2 pixels and how that moves, then of 4 x 4, up to 128
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kTile = 16u;
static const float kLeast = 0.5;     // px: of a narrower stretch nobody sees that it is missing
static const float kReach = 256.0;   // lens.slang's
uint2 tiles() { return (g.size + kTile - 1u) / kTile; }

float discIn(int2 at) {
    const uint2 k = g.k.Load(int3(clamp(at, int2(0), int2(g.size) - 1), 0));
    return g.kr * ((k.y >> 28u != 0u ? 1.0 / max(asfloat(k.x), 1e-6) : 0.0) - g.focus);
}
float2 motionIn(int2 at) { return g.motion.Load(int3(clamp(at, int2(0), int2(g.size) - 1), 0)); }

// Where a level of `far` lies, whose cells are 2^l pixels wide: the first by itself, the others below each other beside it.
int2 levelAt(uint l) {
    const int2 all = int2(tiles());
    if (l == 1u) return 0;
    if (l < 5u) return int2(8 * all.x, 8 * all.y - (16 * all.y >> (l - 1u)));
    return int2(8 * all.x, 7 * all.y + (l > 5u ? (all.y + 1) / 2 : 0) + (l > 6u ? (all.y + 3) / 4 : 0));
}
int2 levelSize(uint l) { return max((int2(tiles()) * int(kTile) + (1 << l) - 1) >> l, 1); }

groupshared uint sharedReach, sharedFar, sharedNear;
groupshared float sharedDisc[256];
groupshared float4 sharedCell[64];
uint keyOf(float f) { const uint u = asuint(f); return (u >> 31u) != 0u ? ~u : u | 0x80000000u; }
float ofKey(uint k) { return asfloat((k >> 31u) != 0u ? k & 0x7fffffffu : ~k); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csEdges(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    if (thread == 0u) { sharedReach = 0u; sharedFar = keyOf(1e6); sharedNear = keyOf(-1e6); }
    GroupMemoryBarrierWithGroupSync();
    sharedDisc[thread] = 1e6;
    if (all(i.xy < g.size)) {
        const int2 at = int2(i.xy);
        const float c = discIn(at);
        InterlockedMax(sharedNear, keyOf(c));
        sharedDisc[thread] = c;
        for (uint axis = 0; axis < 2u; ++axis) {
            const int2 on = axis == 0u ? int2(1, 0) : int2(0, 1);
            if (any(at + on >= int2(g.size))) continue;
            // What a surface that goes on here would change by from pixel to pixel is no edge.
            const float next = discIn(at + on), step = next - c, before = c - discIn(at - on), after = discIn(at + 2 * on) - next;
            const float apart = abs(step) - min(abs(before), abs(after));
            if (apart < 0.1) continue;
            const float reach = apart + 0.5 * length(motionIn(at + on) - motionIn(at));
            if (reach < kLeast) continue;
            InterlockedMax(sharedReach, asuint(reach));
            InterlockedMin(sharedFar, keyOf(min(c, next)));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(group.xy >= tiles())) return;
    const uint2 in = i.xy & 15u;
    if (all((in & 1u) == 0u)) {
        uint who = thread;
        for (uint k = 1; k < 4u; ++k) { const uint o = thread + (k & 1u) + 16u * (k >> 1u); if (sharedDisc[o] < sharedDisc[who]) who = o; }
        const float4 cell = float4(sharedDisc[who], motionIn(int2(group.xy * kTile + uint2(who & 15u, who >> 4u))), 0.0);
        sharedCell[in.x / 2u + 4u * in.y] = cell;
        g.far.Store(levelAt(1u) + int2(i.xy / 2u), cell);
    }
    [ForceUnroll] for (uint l = 2u; l <= 4u; ++l) {
        GroupMemoryBarrierWithGroupSync();
        const uint width = 16u >> l, half = 1u << (l - 2u);  // of a cell of the level before, in those of the first
        if (thread >= width * width) continue;
        const uint2 at = uint2(thread % width, thread / width) * 2u * half;
        const uint first = at.x + 8u * at.y;
        float4 cell = sharedCell[first];
        for (uint k = 1; k < 4u; ++k) { const float4 o = sharedCell[first + half * ((k & 1u) + 8u * (k >> 1u))]; if (o.x < cell.x) cell = o; }
        g.far.Store(levelAt(l) + int2(group.xy * width + at / (2u * half)), cell);
        sharedCell[first] = cell;
    }
    if (thread != 0u) return;
    const float reach = asfloat(sharedReach);  // 0: it has no edge
    g.edges[group.y * tiles().x + group.x] = { reach, ofKey(sharedFar), ofKey(sharedNear), 0.0 };
    InterlockedMax(*g.most, asuint(reach));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csOpenTiles(uint3 i : SV_DispatchThreadID) {
    const int2 all_ = int2(tiles()), at = int2(i.xy);
    if (all(i.xy == 0u)) { g.tiles[0] = 6u; g.tiles[5] = 1u; g.tiles[6] = 1u; }  // the rest of the list's head is zero
    if (any(at >= all_)) return;
    const float most = min(asfloat(*g.most), kReach), nearest = g.edges[at.y * all_.x + at.x].nearest;
    if (most < kLeast) return;
    const int wide = int(ceil(most / float(kTile))) + 1;
    bool open = false;
    [loop] for (int y = max(at.y - wide, 0); y <= min(at.y + wide, all_.y - 1) && !open; ++y)
        [loop] for (int x = max(at.x - wide, 0); x <= min(at.x + wide, all_.x - 1) && !open; ++x) {
            const Edge e = g.edges[y * all_.x + x];
            const float2 away = max(abs(float2(int2(x, y) - at)) * float(kTile) - float(kTile), 0.0);
            open = e.reach >= kLeast && dot(away, away) <= e.reach * e.reach && nearest > e.far + 0.1;
        }
    if (!open) return;
    uint n;
    InterlockedAdd(g.tiles[1], 1u, n);
    InterlockedAdd(g.tiles[4], 1u);
    g.tiles[8u + n] = i.x | i.y << 16u;
}

// The levels whose cells are wider than a tile.
[shader("compute")]
[numthreads(8, 8, 1)]
void csWide(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    const uint2 in = i.xy & 7u;
    sharedCell[thread] = all(i.xy < tiles()) ? g.far.Load(levelAt(4u) + int2(i.xy)) : float4(1e6, 0.0, 0.0, 0.0);
    [ForceUnroll] for (uint l = 5u; l <= 7u; ++l) {
        GroupMemoryBarrierWithGroupSync();
        const uint width = 128u >> l, half = 1u << (l - 5u);
        if (thread >= width * width) continue;
        const uint2 at = uint2(thread % width, thread / width) * 2u * half;
        const uint first = at.x + 8u * at.y;
        float4 cell = sharedCell[first];
        for (uint k = 1; k < 4u; ++k) { const float4 o = sharedCell[first + half * ((k & 1u) + 8u * (k >> 1u))]; if (o.x < cell.x) cell = o; }
        const int2 to = int2(group.xy * width + at / (2u * half));
        if (all(to < levelSize(l))) g.far.Store(levelAt(l) + to, cell);
        sharedCell[first] = cell;
    }
}

// How far from `at` a cell begins; and whether past it, where something farther shows, the lens sees behind a thing whose disc is `c`.
float cellAway(float2 at, int2 cell, uint l) {
    const float side = float(1u << l);
    const float2 low = float2(cell) * side;
    return length(max(max(low - at, at - low - side), 0.0));
}
bool seesPast(float4 cell, float c, float2 moves, float away) {
    const float gap = c - cell.x;
    return gap > 0.5 && gap + 0.5 * length(cell.yz - moves) >= away;
}
// And whether it does nearly: then what lies behind is drawn here, for who reads between pixels too.
bool wantedBy(float4 cell, float c, float2 moves, float away) {
    const float gap = c - cell.x;
    return gap > 0.1 && 1.4 * gap + 0.5 * length(cell.yz - moves) + 2.0 >= away;
}
// For the pixels of a tile that is opened, 2 x 2 together.
[shader("compute")]
[numthreads(8, 8, 1)]
void csFrom(uint3 group : SV_GroupID, uint3 in : SV_GroupThreadID) {
    const uint packed = g.tiles[8u + group.x];
    const int2 at = int2(uint2(packed & 0xffffu, packed >> 16u) * kTile + 2u * in.xy);
    float c = -1e6;
    int2 who = at;
    for (uint k = 0; k < 4u; ++k) { const int2 q = at + int2(k & 1u, k >> 1u); const float its = discIn(q); if (its > c) c = its, who = q; }
    const float2 moves = motionIn(who), middle = float2(at) + 1.0;
    float away = 1e6, moved = 0.0, least = 1e6;  // the last: how much farther the nearest is of what shows there
    bool wanted = false;
    [loop] for (uint l = 1u; l <= 7u && away > 1e5; ++l) {
        const int2 own = at >> l, from = levelAt(l), size = levelSize(l), below = levelAt(l - 1u), parts = levelSize(l - 1u);
        for (uint n = 0; n < 9u; ++n) {
            const int2 cell = own + int2(n % 3u, n / 3u) - 1;
            if (any(cell < 0) || any(cell >= size)) continue;
            const float4 f = g.far.Load(from + cell);
            float d = cellAway(middle, cell, l);
            wanted = wanted || wantedBy(f, c, moves, d);
            if (!seesPast(f, c, moves, d)) continue;
            least = min(least, c - f.x);
            if (d >= away) continue;
            float nearer = 1e6;
            if (l > 1u) for (uint k = 0; k < 4u; ++k) {
                const int2 part = 2 * cell + int2(k & 1u, k >> 1u);
                if (any(part >= parts)) continue;  // the last cell of a wide level may have fewer than four
                const float e = cellAway(middle, part, l - 1u);
                if (e < nearer && seesPast(g.far.Load(below + part), c, moves, e)) nearer = e;
            }
            d = max(nearer < 1e5 ? nearer : d, l > 1u ? float(1u << (l - 1u)) : 0.0);  // the level before had none
            if (d < away) away = d, moved = 0.5 * length(f.yz - moves);
        }
    }
    // And not what stands close behind it before all that shows about it: a hair behind a hair, which is no wider, and has the face behind both.
    const float apart = away < 1e5 ? max(0.8 * away - moved - 2.0, 0.1 * least) : 0.0;
    for (uint k = 0; k < 4u; ++k) {
        const int2 q = at + int2(k & 1u, k >> 1u);
        if (any(q >= int2(g.size))) continue;
        const uint2 shown = g.shown.Load(int3(q, 0));
        const float depth = wanted || away < 1e5 ? asfloat(shown.x & ~15u) : 0.0;  // else no place of the lens sees past it here
        g.near.Store(q, uint2(depth > 0.0 ? asuint(max(depth - apart * g.deep, 1e-20)) : 0u, shown.y));
    }
}
