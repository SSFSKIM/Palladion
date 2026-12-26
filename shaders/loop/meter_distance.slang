// engine.meter.distance (cpp/render/view3d/include/palladion/render/view3d/meter.h): how far along the camera's axis the
// nearest solid surface stands, of each pixel's first sample; 0 where there is none.
#include "palladion/msaa.slang"

struct Distance {
    float2 raster;  // the depth's at a distance d: x + y / d, or x + y d without a perspective
    uint perspective;
    uint width, row0, rows;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<RWTexture2D<float>> output;
};
[[vk::push_constant]] ConstantBuffer<Distance> gDistance;

[shader("compute")]
[numthreads(8, 8, 1)]
void csDistance(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gDistance.width || t.y >= gDistance.rows) return;
    const uint2 xy = uint2(t.x, gDistance.row0 + t.y);
    const float depth = loadMS(gDistance.depth, int2(xy), 0);
    const float past = depth - gDistance.raster.x;
    gDistance.output[xy] = depth <= 0.0 ? 0.0 : gDistance.perspective != 0u ? gDistance.raster.y / past : past / gDistance.raster.y;
}
