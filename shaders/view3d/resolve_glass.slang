// What a pixel keeps of its glass alone (view3d/glass_step.h), over whatever is behind it: what the glass adds and how much
// it covers, the mean of the four samples, and which draw its nearest surface is of, at what depth. It takes the place of
// resolve_pixel.slang's and resolve_store.slang's in the kernels compiled with VIEW_GLASS: the lists, their queues and
// their order are the stored view's.
//
//   outS       the radiance added and the coverage, one less the light let through
//   outOW      only where `store` is not null: the display-linear colour added, and the coverage by radiance
//   outEntity  one more than the nearest draw, 0 where there is no glass
//   outDepth   its depth, 0 there
static const uint kPixelWords = 28u;  // of a pixel in groupWords: six of each sample, then their layers

void storeGlass(int2 p, float4 ow, float4 s, uint draw, float near) {
    if (gRes.store != nullptr) gRes.outOW.Store(p, ow);
    gRes.outS.Store(p, s);
    gRes.outEntity.Store(p, draw);
    gRes.outDepth.Store(p, near);
}
void storeNothing(int2 p) { storeGlass(p, float4(0), float4(0), 0u, 0.0); }
void resolvePixel(int2 p) { storeNothing(p); }

uint finishSample(uint start, int2 p, uint s, Acc acc, uint layers) {
    const uint at = start + 6u * s;
    groupWords[at] = packHalf2(acc.O.r, acc.O.g);
    groupWords[at + 1] = packHalf2(acc.O.b, acc.W);
    groupWords[at + 2] = packHalf2(acc.S.r, acc.S.g);
    groupWords[at + 3] = packHalf2(acc.S.b, 1.0 - acc.T);
    groupWords[at + 4] = acc.front;
    groupWords[at + 5] = asuint(acc.near);
    groupWords[start + 24u + s] = layers;
    return acc.front;
}

void finishPixel(uint start, int2 p, uint unused) {
    float4 ow = float4(0), light = float4(0);
    uint front = kNoDraw, most = 0;
    float near = 0.0;
    for (uint s = 0; s < 4; ++s) {
        const uint at = start + 6u * s;
        ow += float4(unpackHalf2(groupWords[at]), unpackHalf2(groupWords[at + 1]));
        light += float4(unpackHalf2(groupWords[at + 2]), unpackHalf2(groupWords[at + 3]));
        const uint id = groupWords[at + 4];
        const float z = asfloat(groupWords[at + 5]);
        if (id != kNoDraw && (front == kNoDraw || z > near || (z == near && id > front))) {
            front = id;
            near = z;
        }
        most = max(most, groupWords[start + 24u + s]);
    }
    if (most > 0) gRes.report->layers.max(most);
    storeGlass(p, roundHalf4(ow * 0.25), roundHalf4(light * 0.25), front != kNoDraw ? (front >> 16) + 1u : 0u, near);
}
