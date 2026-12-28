// A see-through fragment takes the pixel's next place with its four words (fragments.slang).
#include "fragments.slang"
void keepFragment(int2 p, uint4 words) {
    const uint2 size = gScene.step[0].size.xy;
    const uint cell = cellOf(uint2(p), size.x), k = gScene.heads[cellCount(size) + cell].add(1u);
    uint* to = gScene.nodes + placeAt(cell, k);
    if (k >= kNear) {
        const uint base = bumpTakeGuarded(gScene.counter, 8u);
        if (bumpRefused(base)) return;  // the frame is drawn again with a pool for all of them
        uint* node = gScene.nodes + placeWords(size) + base;
        node[0] = gScene.heads[cell].exchange(base / 8u + 1u);
        to = node + 4u;
    }
    *(uint4*)to = words;
}
