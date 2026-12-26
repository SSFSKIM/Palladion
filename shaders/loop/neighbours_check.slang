// What frames share with the frames beside them, in little (cpp/render/source/tests/neighbour_kinds.h): a record is the
// frame's picture in 3D, dimmer by its set, and the reader's picture is the mean of the frame's own and its five records.
struct SharePush {
    uint width;
    uint height;
    uint set;    // the record's
    uint count;  // the reader's records
    DescriptorHandle<Texture2D<float4>> shown;
    DescriptorHandle<RWTexture2D<float4>> picture;
    DescriptorHandle<Texture2D<float4>> record0;
    DescriptorHandle<Texture2D<float4>> record1;
    DescriptorHandle<Texture2D<float4>> record2;
    DescriptorHandle<Texture2D<float4>> record3;
    DescriptorHandle<Texture2D<float4>> record4;
};
[[vk::push_constant]] ConstantBuffer<SharePush> gShare;

[shader("compute")]
[numthreads(8, 8, 1)]
void csRecord(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gShare.width || t.y >= gShare.height) return;
    gShare.picture[t.xy] = float4(gShare.shown.Load(int3(int2(t.xy), 0)).rgb / float(1u + gShare.set), 1.0);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csShare(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gShare.width || t.y >= gShare.height) return;
    float3 sum = gShare.shown.Load(int3(int2(t.xy), 0)).rgb;
    const int3 at = int3(int2(t.xy), 0);
    if (gShare.count > 0u) sum += gShare.record0.Load(at).rgb;
    if (gShare.count > 1u) sum += gShare.record1.Load(at).rgb;
    if (gShare.count > 2u) sum += gShare.record2.Load(at).rgb;
    if (gShare.count > 3u) sum += gShare.record3.Load(at).rgb;
    if (gShare.count > 4u) sum += gShare.record4.Load(at).rgb;
    gShare.picture[t.xy] = float4(sum / float(1u + gShare.count), 1.0);
}
