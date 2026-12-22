// A sample's stack ended by its opaque surface or the background.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    float4 oc = od != 0u ? loadMS(gRes.opaqueColor, p, int(s)) : float4(0);
    return endStack(acc, od, oc.rgb, oc.a > 0.5, gScene.step[0].background.rgb);
}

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

// The products of a pixel whose four samples end as `words`.
void storePixel(uint4 words[4], int2 p, uint front) {
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, sm, differ);
    uint edge = 0;
    if (differ) {
        uint base = bumpTakeGuarded((BumpCounter*)gRes.report, 16u);
        if (!bumpRefused(base)) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s)
                [ForceUnroll] for (uint k = 0; k < 4; ++k) gRes.store[base + 4 * s + k] = words[s][k];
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
