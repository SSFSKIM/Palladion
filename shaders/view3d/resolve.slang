// 128 bytes. The first two diagnostics are the maximum layer count and a truncated walk.
// The edge store is a separate pool: one request for the four samples of a pixel.
struct Resolve {
    StepUniforms* step;
    DrawRec* draws;
    uint* heads;
    uint* nodes;
    uint* entities;
    Atomic<uint>* diagnostics;
    BumpCounter* counter;
    uint* store;
    DescriptorHandle<Texture2DMS<float4>> opaqueColor;
    DescriptorHandle<Texture2DMS<uint>> opaqueDraw;
    DescriptorHandle<Texture2DMS<float>> opaqueDepth;
    DescriptorHandle<WTexture2D<float4>> outOW;
    DescriptorHandle<WTexture2D<float4>> outS;
    DescriptorHandle<WTexture2D<uint>> outEdge;
    DescriptorHandle<WTexture2D<uint>> outEntity;
    DescriptorHandle<WTexture2D<float>> outDepth;
};
[[vk::push_constant]] ConstantBuffer<Resolve> gScene;
#define gRes gScene
