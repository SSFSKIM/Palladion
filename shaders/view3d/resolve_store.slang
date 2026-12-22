// Four owners finish their stacks in parallel, then a workgroup barrier
// precedes the sample-zero owner's combine. Use the same 20-word layout
// and sample order whether this group owns one pixel or eight.
uint finishSample(uint start, int2 p, uint s, Acc a, uint layers) {
    Acc acc = a;
    uint4 w = endSample(acc, p, s);
    for (uint k = 0; k < 4; ++k) groupWords[start + 4 * s + k] = w[k];
    groupWords[start + 16 + s] = layers;
    return acc.front;
}

#ifdef VIEW_COMPOSED
// No picture of the view: the four composed samples of a pixel with a list, for the pass that goes on to read them
// (shaders/loop/fused_picture.slang, FUSED_LISTS). Its head holds one more than its record by now (pixels.slang).
void finishPixel(uint start, int2 p, uint front) {
    uint most = 0;
    for (uint s = 0; s < 4; ++s) most = max(most, groupWords[start + 16 + s]);
    if (most > 0) gRes.report->layers.max(most);
    const uint record = gRes.heads[uint(p.y) * gScene.step[0].size.x + uint(p.x)] - 1u;
    for (uint k = 0; k < 16; ++k) gRes.store[16u * record + k] = groupWords[start + k];
}
#else
void finishPixel(uint start, int2 p, uint front) {
    uint4 words[4];
    uint most = 0;
    for (uint s = 0; s < 4; ++s) {
        uint i = start + 4 * s;
        words[s] = uint4(groupWords[i], groupWords[i + 1], groupWords[i + 2], groupWords[i + 3]);
        most = max(most, groupWords[start + 16 + s]);
    }
    if (most > 0) gRes.report->layers.max(most);
    storePixel(words, p, front);
}
#endif
