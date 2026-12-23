// Four owners finish their stacks in parallel, then a workgroup barrier
// precedes the sample-zero owner's combine. Use the same 20-word layout
// and sample order whether this group owns one pixel or eight.
uint finishSample(uint start, int2 p, uint s, Acc a, uint layers) {
    Acc acc = a;
    uint4 w = endSample(acc, p, s);
    for (uint k = 0; k < 4; ++k) groupWords[start + 4 * s + k] = w[k];
#ifdef VIEW_GLASS
    groupWords[start + 16 + s] = acc.front == kNoDraw ? 0u : acc.front;  // the largest of a pixel's is the nearest
#else
    groupWords[start + 16 + s] = layers;
#endif
    return acc.front;
}

void finishPixel(uint start, int2 p, uint front) {
    uint4 words[4];
    uint most = 0;
    for (uint s = 0; s < 4; ++s) {
        uint i = start + 4 * s;
        words[s] = uint4(groupWords[i], groupWords[i + 1], groupWords[i + 2], groupWords[i + 3]);
        most = max(most, groupWords[start + 16 + s]);
    }
#ifdef VIEW_GLASS
    storePixel(words, p, most);
#else
    if (most > 0) gRes.report->layers.max(most);
#ifdef VIEW_IDS
    storePixel(words, p, front, true);
#else
    storePixel(words, p, front);
#endif
#endif
}
