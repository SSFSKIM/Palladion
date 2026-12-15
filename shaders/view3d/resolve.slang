// One per view, shared by every row range. Pack the pointer once so a
// dispatch can supply its origin without growing the 128-byte push.
struct ResolveReport {
    BumpCounter samples;
    Atomic<uint> layers;
    Atomic<uint> truncated;
};
struct Resolve {
    StepUniforms* step;
    DrawRec* draws;
    uint* heads;
    uint* nodes;
    uint* entities;
    ResolveReport* report;
    uint* store;
    uint firstRow;
    uint width;
#ifdef VIEW_REPLAY
    uint* hits;
    uint* links;
#else
    DescriptorHandle<Texture2DMS<float4>> opaqueColor;
    DescriptorHandle<Texture2DMS<uint>> opaqueDraw;
    DescriptorHandle<Texture2DMS<float>> opaqueDepth;
#endif
    DescriptorHandle<WTexture2D<float4>> outOW;
    DescriptorHandle<WTexture2D<float4>> outS;
    DescriptorHandle<WTexture2D<uint>> outEdge;
    DescriptorHandle<WTexture2D<uint>> outEntity;
    DescriptorHandle<WTexture2D<float>> outDepth;
};
[[vk::push_constant]] ConstantBuffer<Resolve> gScene;
#define gRes gScene
