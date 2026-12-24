// A see-through fragment takes the pixel's next place with its four words (numbers.slang).
#include "numbers.slang"
void putNumber(int2 p, uint4 words) {
    const uint2 size = gScene.step.size.xy;
    const uint cell = uint(p.y) * size.x + uint(p.x), k = gScene.heads[size.x * size.y + cell].add(1u);
    uint* to = gScene.nodes + numberPlace(uint2(p), size.x, k);
    if (k >= kNear) {
        const uint base = bumpTakeGuarded(gScene.counter, 6u);
        if (bumpRefused(base)) return;  // the frame is drawn again with a pool for all of them
        to = gScene.nodes + numberWords(size) + base + 1u;
        to[-1] = gScene.heads[cell].exchange(base / 2u + 1u);
    }
    *(uint4*)to = words;
}
