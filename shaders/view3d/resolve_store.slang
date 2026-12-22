// Four owners finish their stacks in parallel, then a workgroup barrier
// precedes the sample-zero owner's combine. Use the same 20-word layout
// and sample order whether this group owns one pixel or eight.
uint finishSample(uint start, int2 p, uint s, Acc a, uint layers) {
    Acc acc = a;
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    float4 oc = od != 0u ? loadMS(gRes.opaqueColor, p, int(s)) : float4(0);
    uint4 w = endStack(acc, od, oc.rgb, oc.a > 0.5, gScene.step[0].background.rgb);
    for (uint k = 0; k < 4; ++k) groupWords[start + 4 * s + k] = w[k];
    groupWords[start + 16 + s] = layers;
    return acc.front;
}

#ifdef VIEW_COMPOSED
// No picture of the view: the four composed samples of a pixel with a list, for the pass that goes on to read them
// (shaders/loop/fused_picture.slang, FUSED_LISTS). Its head holds one more than its record by now (shallow.slang).
void finishPixel(uint start, int2 p, uint front) {
    uint most = 0;
    for (uint s = 0; s < 4; ++s) most = max(most, groupWords[start + 16 + s]);
    if (most > 0) gRes.report->layers.max(most);
    const uint record = gRes.heads[uint(p.y) * gScene.step[0].size.x + uint(p.x)] - 1u;
    if (record >= ((BumpCounter*)gRes.report)->capacity / 16u) return;  // refused: the frame is made again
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
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, sm, differ);
    uint edge = 0;
    if (differ) {
        uint base = bumpTakeGuarded((BumpCounter*)gRes.report, 16u);
        if (!bumpRefused(base)) {
            for (uint k = 0; k < 16; ++k) gRes.store[base + k] = groupWords[start + k];
            edge = base / 16 + 1;
        }
    }
    gRes.outOW.Store(p, ow);
    gRes.outS.Store(p, float4(sm, 0.0));
    gRes.outEdge.Store(p, edge);
    if (gRes.entities != nullptr)
        gRes.outEntity.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
    gRes.outDepth.Store(p, loadMS(gRes.opaqueDepth, p, 0));
}
#endif
