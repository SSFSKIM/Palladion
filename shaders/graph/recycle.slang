// graph-check's recycle arm (C12 N3, Fragment::recyclable; cpp/graph/check/kinds.cpp's register_recycle): a view that
// writes y10.v1's five components whole, its store's judged report, a fold that sums the views in step order, and a
// pointwise stage. Every value a view writes is exact in its component's format, so a recycled order and the staged one
// give equal bytes exactly when every fold step reads the view of its own step.
import testops;

// A byte of a hash as a binary16-exact fraction.
float q8(uint h) { return float(h & 255u) * (1.0 / 256.0); }

// g.rview's render: pixels [first, first + count) of the frame (a chunk, when the time rule cuts the render), each of
// the four textures of y10.v1 written from the view's seed; but nothing outside what is needed of the view
// (RecordContext::needed: the whole frame, unless it was granted less).
struct ViewPush {
    uint2 extent;
    uint first;
    uint count;
    uint seed;
    uint pad;
    uint2 neededOrigin;
    uint2 neededExtent;
    DescriptorHandle<RWTexture2D<float4>> ow;
    DescriptorHandle<RWTexture2D<float4>> s;
    DescriptorHandle<RWTexture2D<uint>> edge;
    DescriptorHandle<RWTexture2D<float>> depth;
};
[[vk::push_constant]] ConstantBuffer<ViewPush> gView;

[shader("compute")]
[numthreads(64, 1, 1)]
void csView(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gView.count) return;
    const uint i = gView.first + t.x;
    const uint2 xy = uint2(i % gView.extent.x, i / gView.extent.x);
    if (any(xy < gView.neededOrigin) || any(xy >= gView.neededOrigin + gView.neededExtent)) return;
    const uint h = gMix(xy.x, xy.y, gView.seed, 0x71E3u), k = gMix(xy.x, xy.y, gView.seed, 0x5u);
    gView.ow[xy] = float4(q8(h), q8(h >> 8), q8(h >> 16), q8(h >> 24));
    gView.s[xy] = float4(q8(k), q8(k >> 8), q8(k >> 16), 0);
    gView.edge[xy] = k >> 24;
    gView.depth[xy] = gUnit(h ^ k);
}

// g.rview's resolve: the store (y10.v1's fifth component) written whole, and the judged report: its first word the
// records the view needs where they exceed the store's (`demand`; 0 when it fits), the rest 0.
struct ResolvePush {
    uint* store;
    uint* report;
    uint words;
    uint seed;
    uint demand;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<ResolvePush> gResolve;

[shader("compute")]
[numthreads(64, 1, 1)]
void csResolve(uint3 t : SV_DispatchThreadID) {
    if (t.x < gResolve.words) gResolve.store[t.x] = gMix(t.x, gResolve.seed, 0x570Eu, 0u);
    if (t.x < 4u) gResolve.report[t.x] = t.x == 0u ? gResolve.demand : 0u;
}

// g.rfold and g.rfold.acc (g.rfold.4 and .8 write one view's term, a dispatch each): one step's view folded into the sum over the region, in step order: the first step starts
// the sum, each later one adds to it. Every component is read (the store at the pixel's word, modulo its words), inside
// the step's rectangle of the view alone (the whole of it but in the needed arm); a pixel outside adds nothing.
//   flags  1: the first step;  2: the sum written to the output;  4: the sum written to the accumulator
struct FoldPush {
    uint* store;
    uint2 origin;
    uint2 extent;
    uint width;
    uint storeWords;
    uint flags;
    uint pad;
    uint2 readOrigin;
    uint2 readExtent;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float>> depth;
    DescriptorHandle<RWTexture2D<float4>> acc;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<FoldPush> gFold;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFold(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gFold.extent)) return;
    const uint2 xy = gFold.origin + t.xy;
    const int3 at = int3(int2(xy), 0);
    const uint p = xy.y * gFold.width + xy.x;
    float4 v = 0;
    if (all(xy >= gFold.readOrigin) && all(xy < gFold.readOrigin + gFold.readExtent))
        v = gFold.ow.Load(at) + 0.5 * gFold.s.Load(at) +
            float4(q8(gFold.edge.Load(at)), gFold.depth.Load(at), q8(gFold.store[p % gFold.storeWords]), 0.25);
    const float4 sum = (gFold.flags & 1u) != 0u ? v : gFold.acc[xy] + v;
    if ((gFold.flags & 4u) != 0u) gFold.acc[xy] = sum;
    if ((gFold.flags & 2u) != 0u) gFold.output[xy] = sum;
}

// g.rfold.4 and g.rfold.8's second pass: a batch's terms added to the sum in step order.
//   flags  1: the first batch;  2: the sum written to the output
struct SumPush {
    uint2 origin;
    uint2 extent;
    uint count;
    uint flags;
    uint pad0;
    uint pad1;
    DescriptorHandle<Texture2D<float4>> t0;
    DescriptorHandle<Texture2D<float4>> t1;
    DescriptorHandle<Texture2D<float4>> t2;
    DescriptorHandle<Texture2D<float4>> t3;
    DescriptorHandle<Texture2D<float4>> t4;
    DescriptorHandle<Texture2D<float4>> t5;
    DescriptorHandle<Texture2D<float4>> t6;
    DescriptorHandle<Texture2D<float4>> t7;
    DescriptorHandle<RWTexture2D<float4>> acc;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<SumPush> gSum;

[shader("compute")]
[numthreads(8, 8, 1)]
void csSum(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gSum.extent)) return;
    const uint2 xy = gSum.origin + t.xy;
    const int3 at = int3(int2(xy), 0);
    float4 sum = (gSum.flags & 1u) != 0u ? float4(0) : gSum.acc[xy];
    sum += gSum.t0.Load(at);
    if (gSum.count > 1u) sum += gSum.t1.Load(at);
    if (gSum.count > 2u) sum += gSum.t2.Load(at);
    if (gSum.count > 3u) sum += gSum.t3.Load(at);
    if (gSum.count > 4u) sum += gSum.t4.Load(at);
    if (gSum.count > 5u) sum += gSum.t5.Load(at);
    if (gSum.count > 6u) sum += gSum.t6.Load(at);
    if (gSum.count > 7u) sum += gSum.t7.Load(at);
    gSum.acc[xy] = sum;
    if ((gSum.flags & 2u) != 0u) gSum.output[xy] = sum;
}

// g.rsep and g.rpost: input * gain + bias over the region.
struct PointPush {
    uint2 origin;
    uint2 extent;
    float gain;
    float bias;
    uint pad0;
    uint pad1;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<PointPush> gPoint;

[shader("compute")]
[numthreads(8, 8, 1)]
void csPoint(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gPoint.extent)) return;
    const uint2 xy = gPoint.origin + t.xy;
    gPoint.output[xy] = gPoint.input.Load(int3(int2(xy), 0)) * gPoint.gain + gPoint.bias;
}
