#ifndef VIEW_GLASS  // whose are resolve_glass.slang's
// Four owners finish their stacks in parallel, then a workgroup barrier
// precedes the sample-zero owner's combine. Use the same layout of kPixelWords
// and sample order whether this group owns one pixel or eight.
uint finishSample(uint start, int2 p, uint s, Acc a, uint layers) {
    Acc acc = a;
    uint4 w = endSample(acc, p, s);
    for (uint k = 0; k < 4; ++k) groupWords[start + 4 * s + k] = w[k];
    groupWords[start + 16 + s] = layers;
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
    if (most > 0) gRes.report->layers.max(most);
    storePixel(words, p, front);
}
#endif
