// Battery passes whose groups hold one resource per role, so the barriers derived synchronisation records can be
// counted pass by pass (gate K2.b: none where there is no hazard, stage-precise where there is).
struct FillParams {
    RWStructuredBuffer<uint> data;
};
ParameterBlock<FillParams> gFill;
struct CopyParams {
    StructuredBuffer<uint> src;
    RWStructuredBuffer<uint> dst;
};
ParameterBlock<CopyParams> gCopy;
struct ImageParams {
    RWTexture2D<float4> image;
};
ParameterBlock<ImageParams> gImage;
struct SampleParams {
    Texture2D<float4> image;
    RWStructuredBuffer<uint> dst;
};
ParameterBlock<SampleParams> gSample;

[shader("compute")]
[numthreads(64, 1, 1)]
void csFill(uint3 t : SV_DispatchThreadID) { gFill.data[t.x] = t.x * 3u + 5u; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csCopy(uint3 t : SV_DispatchThreadID) { gCopy.dst[t.x] = gCopy.src[t.x] + 1u; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csImage(uint3 t : SV_DispatchThreadID) { gImage.image[t.xy] = float4(float(t.x) / 255.0, float(t.y) / 255.0, 0.0, 1.0); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csSampleImage(uint3 t : SV_DispatchThreadID) {
    float4 v = gSample.image.Load(int3(t.xy, 0));
    gSample.dst[t.y * 8u + t.x] = uint(v.x * 255.0 + 0.5) | (uint(v.y * 255.0 + 0.5) << 8);
}
