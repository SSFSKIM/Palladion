// A see-through fragment takes the pixel's next place with a word (numbers.slang).
#include "numbers.slang"
void putNumber(int2 p, uint word) {
    const uint2 size = gScene.step.size.xy;
    const uint cell = uint(p.y) * size.x + uint(p.x), k = gScene.heads[size.x * size.y + cell].add(1u);
    if (k < kNear) {
        gScene.nodes[numberPlace(uint2(p), size.x, k)] = word;
        return;
    }
    const uint base = bumpTakeGuarded(gScene.counter, 2u);
    if (bumpRefused(base)) return;  // the frame is drawn again with a pool for all of them
    uint* node = gScene.nodes + numberWords(size) + base;
    node[0] = gScene.heads[cell].exchange(base / 2u + 1u);
    node[1] = word;
}
