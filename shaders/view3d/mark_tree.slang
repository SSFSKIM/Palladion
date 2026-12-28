// Which of the marks on a surface can reach a place on it, where there are too many to ask each: a tree of the boxes round them
// (cpp/render/view3d/src/mark_tree.cpp), so that a place costs what lies there and not what lies on the whole surface.
// A guard and not #pragma once: a kernel may meet it under two paths.
#ifndef PALLADION_MARK_TREE
#define PALLADION_MARK_TREE
struct MarkTree {     // view3d/abi.h's: after it `always` numbers of marks that have no edge, in whole 48 bytes, then the nodes
    uint always;
    uint own, scene;  // the nodes of those whose places are told from the draw's own space, and from the scene; the first of each is its root
    float spreadOwn, spreadScene;  // how much farther a mark may reach round a place than the place itself does (markWithin)
    uint pad[7];
};
struct MarkNode {     // view3d/abi.h's
    float3 lo;
    uint steps;       // of a 255th of its box, as powers of two over 2^-127: x, y, z from the lowest byte
    uint boxes[12];   // of its eight, a byte each: the lowest x in two words, y, z, then the highest
    uint child[8];    // a mark's number; with the upper bit a node's, by the root; kNoMark
};
static const uint kNoMark = 0xffffffffu, kNearMarks = 8u;

// Numbers of marks that may be at a place, ascending, as they lie over one another: the lowest eight from `from` on, and whether there are more.
struct NearMarks {
    uint at[kNearMarks];
    uint count;
    bool more;
    [mutating] PER_PIXEL void take(uint m) {
        if (count == kNearMarks) {
            more = true;
            if (m > at[kNearMarks - 1u]) return;
            --count;
        }
        uint k = count++;
        for (; k > 0u && at[k - 1u] > m; --k) at[k] = at[k - 1u];
        at[k] = m;
    }
    [mutating] PER_PIXEL void within(MarkNode* nodes, float3 p, float reach, uint from) {
        uint2 left[8];  // a node, and those of its eight that are still to be looked at: eight deep are 16 million marks
        uint depth = 0u, node = 0u;
        bool enter = true;
        while (true) {
            if (enter) {
                const MarkNode n = nodes[node];
                const float3 by = asfloat((n.steps >> uint3(0u, 8u, 16u) & 255u) << 23);
                const float3 low = (p - reach - n.lo) / by, high = (p + reach - n.lo) / by;
                uint hit = 0u;
                if (all(low < 256.0) && all(high >= 0.0)) {
                    const uint3 a = uint3(clamp(low, 0.0, 255.0)), b = uint3(clamp(high, 0.0, 255.0));
                    for (uint c = 0u; c < 8u; ++c) {
                        const uint w = c >> 2, s = 8u * (c & 3u);
                        const uint3 lo = uint3(n.boxes[w], n.boxes[2u + w], n.boxes[4u + w]) >> s & 255u, hi = uint3(n.boxes[6u + w], n.boxes[8u + w], n.boxes[10u + w]) >> s & 255u;
                        if (n.child[c] != kNoMark && all(lo <= b) && all(hi >= a)) hit |= 1u << c;
                    }
                }
                left[depth] = uint2(node, hit);
                enter = false;
            }
            if (left[depth].y == 0u) {
                if (depth == 0u) return;
                --depth;
                continue;
            }
            const uint c = firstbitlow(left[depth].y);
            left[depth].y &= left[depth].y - 1u;
            const uint next = nodes[left[depth].x].child[c];
            if ((next >> 31) != 0u) ++depth, node = next & 0x7fffffffu, enter = true;
            else if (next >= from) take(next);
        }
    }
};
// `own` and `scene`: the place in both spaces, `reachOwn` and `reachScene` how far a pixel or a ray goes from it there at the most.
// `tree`: null where all are asked, of which there are `count`.
PER_PIXEL NearMarks marksNear(MarkTree* tree, uint count, uint from, float3 own, float reachOwn, float3 scene, float reachScene) {
    NearMarks o;
    o.count = 0u, o.more = false;
    if (uint64_t(tree) == 0u) {
        for (; o.count < min(count - from, kNearMarks); ++o.count) o.at[o.count] = from + o.count;
        o.more = count - from > kNearMarks;
        return o;
    }
    const MarkTree t = *tree;
    uint* always = (uint*)(tree + 1);
    uint first = 0u, last = t.always;  // ascending: the first from `from` on, and no more of them than tell whether there are more
    while (first < last) {
        const uint middle = (first + last) >> 1;
        if (always[middle] < from) first = middle + 1u;
        else last = middle;
    }
    for (uint k = first; k < min(first + kNearMarks + 1u, t.always); ++k) o.take(always[k]);
    MarkNode* nodes = (MarkNode*)(tree + 1u + (t.always + 11u) / 12u);
    if (t.own != 0u) o.within(nodes, own, reachOwn * t.spreadOwn, from);
    if (t.scene != 0u) o.within(nodes + t.own, scene, reachScene * t.spreadScene, from);
    return o;
}
#endif
