// Four owners finish their stacks in parallel, then a workgroup barrier
// precedes the sample-zero owner's combine. Use the same layout
// and sample order whether this group owns one pixel or eight: four words
// a sample, a word each of their layers or fronts, and four of what no
// sample sees of a pixel by area.
#ifdef VIEW_AREAS
static const uint kPixelWords = 24u;
#else
static const uint kPixelWords = 20u;
#endif
uint finishSample(uint start, int2 p, uint s, Acc a, uint layers) {
    Acc acc = a;
#ifdef VIEW_AREAS
    // In a pixel by area what no sample sees lies behind the same things as the sample nearest to it.
    const uint edge = gRes.outEdge.Load(p);
    const uint turns = (edge & kByArea) != 0u && areaShares(recordAt(edge)).nearest == s ? 2u : 1u;
#ifdef VIEW_AIR
    const LineWalk walk = gWalk;  // which endSample ends
#endif
    [loop] for (uint turn = 0; turn < turns; ++turn) {
        Acc its = a;
#ifdef VIEW_AIR
        gWalk = walk;
#endif
        const uint4 w = endSample(its, p, turn == 0u ? s : kAreaFifth);
        for (uint k = 0; k < 4; ++k) groupWords[start + (turn == 0u ? 4 * s : 20u) + k] = w[k];
        if (turn == 0u) acc = its;
    }
#else
    uint4 w = endSample(acc, p, s);
    for (uint k = 0; k < 4; ++k) groupWords[start + 4 * s + k] = w[k];
#endif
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
#ifdef VIEW_GLASS
        most = max(most, groupWords[start + 16 + s]);
#else
        most = max(most, groupWords[start + 16 + s]);
#endif
    }
#ifdef VIEW_GLASS
    storePixel(words, p, most);
#else
    if (most > 0) gRes.report->layers.max(most);
#ifdef VIEW_IDS
#ifdef VIEW_AREAS
    const uint edge = gRes.outEdge.Load(p);
    if ((edge & kByArea) != 0u) {
        storeAreas(words, uint4(groupWords[start + 20], groupWords[start + 21], groupWords[start + 22], groupWords[start + 23]), edge, p, front);
        return;
    }
#endif
    storePixel(words, p, front, true);
#else
    storePixel(words, p, front);
#endif
#endif
}
