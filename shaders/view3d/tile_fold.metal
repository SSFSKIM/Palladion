// tile_fold.slang's kernel: the layers of each sample of a tile, in order.
#include <metal_imageblocks>

struct TileSample {
    uint4 header [[color(0)]];
    uint4 first [[color(1)]];
};
constant uint kMostLayers = 4096u;  // tier1_list.slang's kMaxWalk
constant uint kLocal = 16u;         // ordered in registers: a larger array makes every pixel slower, with few layers too
constant uint kNoFront = 0xffffffffu;
constant uint kNodeBits = 26u, kNodeMask = (1u << kNodeBits) - 1u;  // tile_draw.metal's
static inline float nearOf(uint word) { return exp2(-0.5f * float(word >> kNodeBits)); }

// {depth, key, colour rg, colour ba}, as tier1_list.slang's inFront orders them.
static inline bool tileBefore(uint4 a, uint4 b) {
    const float za = as_type<float>(a.x), zb = as_type<float>(b.x);
    if (za != zb) return za > zb;
    if (a.y != b.y) return a.y > b.y;
    if (a.w != b.w) return a.w > b.w;
    return a.z > b.z;
}
// Triangles of one draw that meet at a sample are one layer.
static inline bool tileSame(uint4 a, uint4 b) { return as_type<float>(a.x) == as_type<float>(b.x) && a.y == b.y; }

// The nodes past a sample's first layer: five words each, the next and then a layer, reached by one more than their number.
struct TileNodes {
    device uint* words;
    device uint* node(uint at) const { return words + ulong(at - 1u) * 5u; }
    uint4 layer(uint at) const {
        device uint* n = node(at);
        return uint4(n[1], n[2], n[3], n[4]);
    }
    uint next(uint at) const { return node(at)[0] & kNodeMask; }
    float near(uint at) const { return nearOf(node(at)[0]); }
    void link(uint at, uint to) const { node(at)[0] = (node(at)[0] & ~kNodeMask) | to; }
};

// Two lists in order made one. A node belongs to one sample, and this kernel is the last to read it.
static uint tileMerge(uint a, uint b, TileNodes nodes) {
    if (a == 0u) return b;
    if (b == 0u) return a;
    uint4 la = nodes.layer(a), lb = nodes.layer(b);
    uint first = 0u, last = 0u;
    for (uint i = 0u; i < kMostLayers; ++i) {
        const bool takeA = tileBefore(la, lb);
        const uint at = takeA ? a : b, next = nodes.next(at);
        if (last != 0u) nodes.link(last, at);
        else first = at;
        last = at;
        if (next == 0u) {
            nodes.link(at, takeA ? b : a);
            break;
        }
        if (takeA) a = next, la = nodes.layer(a);
        else b = next, lb = nodes.layer(b);
    }
    return first;
}

// The first `count` nodes from `head` on as one list in order, `head` left after them: runs of kLocal, joined as the bits of
// a counter carry. A layer that found no room is counted and has no node.
static uint tileOrdered(uint count, thread uint& head, TileNodes nodes) {
    uint runs[8];  // 255 runs of 16
    uint made = 0u;
    while (count != 0u && head != 0u && made < 255u) {
        uint at[kLocal];
        uint4 layers[kLocal];
        uint n = 0u;
        while (n < kLocal && count != 0u && head != 0u) {
            const uint4 l = nodes.layer(head);
            uint j = n;
            for (; j > 0u && tileBefore(l, layers[j - 1u]); --j) layers[j] = layers[j - 1u], at[j] = at[j - 1u];
            layers[j] = l, at[j] = head;
            ++n, --count;
            head = nodes.next(head);
        }
        uint last = 0u;
        for (uint k = 1u; k < n; ++k) {
            if (tileSame(layers[k], layers[k - 1u])) continue;
            nodes.link(at[last], at[k]);
            last = k;
        }
        nodes.link(at[last], 0u);
        uint run = at[0], level = 0u;
        for (uint bits = made; (bits & 1u) != 0u; bits >>= 1u) run = tileMerge(runs[level++], run, nodes);
        runs[level] = run;
        ++made;
    }
    uint all = 0u;
    for (uint level = 0u; made != 0u; ++level, made >>= 1u)
        if ((made & 1u) != 0u) all = tileMerge(runs[level], all, nodes);
    return all;
}

// Of layers that touch, the later draw is in front: tier1_held.slang's, for a list that nothing in the air is a part of.
constant uint kHeld = 4u;
struct TileHeld {
    uint4 all[kHeld];
    float end;
    uint count;
};

// A sample's layers from the nearest on, under one another.
static void tileLayers(TileSample s, TileNodes nodes, thread float4& ow, thread float4& st, thread uint& front,
                       KernelContext_0 thread* kernelContext) {
    const uint count = s.header.z;
    if (count == 0u) return;
    if (count == 1u) {
        tileUnder_0(s.first, &ow, &st, &front, kernelContext);
        return;
    }
    uint head = s.header.w & kNodeMask, far = 0u;
    if (count > kLocal) far = tileOrdered(count - kLocal, head, nodes);
    uint4 near[kLocal];
    float touch[kLocal];
    uint n = 1u;
    near[0] = s.first, touch[0] = nearOf(s.header.w);
    for (; head != 0u && n < kLocal; head = nodes.next(head), ++n) {
        const uint4 l = nodes.layer(head);
        uint j = n;
        for (; j > 0u && tileBefore(l, near[j - 1u]); --j) near[j] = near[j - 1u], touch[j] = touch[j - 1u];
        near[j] = l, touch[j] = nodes.near(head);
    }
    uint4 last = uint4(0u);
    TileHeld held;
    held.count = 0u, held.end = 0.0f;
    uint k = 0u;
    for (uint i = 0u; i <= count; ++i) {
        const bool more = i < count && (k < n || far != 0u);
        uint4 l = k < n ? near[k] : uint4(0u);
        float reach = k < n ? touch[k] : 0.0f;
        bool stored = false;
        if (far != 0u) {
            const uint4 f = nodes.layer(far);
            if (k == n || tileBefore(f, l)) l = f, stored = true, reach = nodes.near(far);
        }
        if (stored) far = nodes.next(far);
        else ++k;
        if (more && i != 0u && tileSame(l, last)) continue;
        last = l;
        const float z = as_type<float>(l.x);
        const uint gone = !more || (held.count != 0u && z < held.end) ? held.count : held.count == kHeld ? 1u : 0u;
        for (uint h = 0u; h < gone; ++h) tileUnder_0(held.all[h], &ow, &st, &front, kernelContext);
        if (!more) break;
        if (gone == held.count) {
            held.all[0] = l, held.end = z - reach, held.count = 1u;
            continue;
        }
        if (gone != 0u) {
            for (uint h = 1u; h < kHeld; ++h) held.all[h - 1u] = held.all[h];
            --held.count;
        }
        uint to = held.count++;
        for (; to > 0u && (held.all[to - 1u].y >> 16) < (l.y >> 16); --to) held.all[to] = held.all[to - 1u];
        held.all[to] = l;
    }
}

// As many as a tile has pixels: tile.cpp's.
[[max_total_threads_per_threadgroup(512)]]
kernel void tkTileFold(imageblock<TileSample, imageblock_layout_implicit> tile, ushort2 at [[thread_position_in_threadgroup]],
                       uint2 p [[thread_position_in_grid]], Resolve_0 constant* gScene [[buffer(0)]]) {
    KernelContext_0 kernelContext;
    kernelContext.gScene_0 = gScene;
    if (!tileAsked_0(p, &kernelContext)) return;
    const TileNodes nodes = {gScene->nodes_0};
    uint4 words[4];
    uint front = kNoFront;
    for (ushort s = 0; s < 4; ++s) {
        const TileSample t = tile.read(at, s, imageblock_data_rate::sample);
        float4 ow = float4(0.0f), st = float4(0.0f, 0.0f, 0.0f, 1.0f);
        uint nearest = kNoFront;
        if (t.header.z > kMostLayers) tileTooLong_0(&kernelContext);
        else tileLayers(t, nodes, ow, st, nearest, &kernelContext);
        words[s] = tileEnd_0(t.header.xy, ow, st, &nearest, &kernelContext);
        if (s == 0) front = nearest;
    }
    tileStore_0(p, words[0], words[1], words[2], words[3], front, &kernelContext);
}
