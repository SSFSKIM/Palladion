// A see-through fragment takes the pixel's next place with its four words (fragments.slang).
#include "fragments.slang"
void keepFragment(int2 p, uint4 words) {
    const uint2 size = gScene.step.size.xy;
    const uint cell = cellOf(uint2(p), size.x), k = gScene.heads[cellCount(size) + cell].add(1u);
    uint* to = gScene.nodes + placeAt(cell, k);
#ifdef KEEP_WAYS
    if (kWays && k < kNear) keepWay(nullptr, placeAt(cell, k));
#endif
    if (k >= kNear) {
        const uint base = bumpTakeGuarded(gScene.counter, 8u);
        if (bumpRefused(base)) return;  // the frame is drawn again with a pool for all of them
        uint* node = gScene.nodes + placeWords(size) + base;
        node[0] = gScene.heads[cell].exchange(base / 8u + 1u);
        to = node + 4u;
#ifdef KEEP_WAYS
        if (kWays) keepWay(node, 0u);
#endif
    }
    *(uint4*)to = words;
}
