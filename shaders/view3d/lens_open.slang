// The tiles of a view in which a lens that is open, or things that move, see behind its nearest surfaces (view3d/lens.h): there the
// next surface behind them is drawn too (engine.surfaces.behind.wide). A place of the lens sees past the edge of what is near a stretch of
// what is far that the view hides, as wide as the two discs are apart, and as the two go apart while the shutter is open. So
// a tile is opened that lies within that of such an edge, and has something nearer than what the edge shows beyond it.

struct Edge { float reach, far, nearest, pad; };  // of a tile: how wide the widest stretch is, px; the farthest disc beyond an edge; its nearest one
struct Push {
    float kr, focus;       // disc = kr (1 / distance - focus), px
    uint2 size;            // of the view
    Edge* edges;
    uint* most;            // the widest stretch of all, a float's bits
    uint* tiles;           // {6, count, 0, 0}, {count, 1, 1, 0}, then each one's column | row << 16
    uint2 all;             // trial
    DescriptorHandle<Texture2D<uint2>> k;        // engine.surfaces'
    DescriptorHandle<Texture2D<float2>> motion;  // from the shutter's opening to its close, px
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

groupshared uint sharedReach, sharedFar, sharedNear;
uint keyOf(float f) { const uint u = asuint(f); return (u >> 31u) != 0u ? ~u : u | 0x80000000u; }
float ofKey(uint k) { return asfloat((k >> 31u) != 0u ? k & 0x7fffffffu : ~k); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csEdges(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    if (thread == 0u) { sharedReach = 0u; sharedFar = keyOf(1e6); sharedNear = keyOf(-1e6); }
    GroupMemoryBarrierWithGroupSync();
    if (all(i.xy < g.size)) {
        const int2 at = int2(i.xy);
        const float c = discIn(at);
        InterlockedMax(sharedNear, keyOf(c));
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
    if (thread != 0u || any(group.xy >= tiles())) return;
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
    if (most < kLeast && g.all.x == 0u) return;
    const int wide = int(ceil(most / float(kTile))) + 1;
    bool open = g.all.x != 0u;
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
