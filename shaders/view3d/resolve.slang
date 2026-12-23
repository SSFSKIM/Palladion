// One per view, shared by every row range. Pack the pointer once so a
// dispatch can supply its origin without growing the 128-byte push.
struct ResolveReport {
    BumpCounter samples;
    Atomic<uint> layers;
    Atomic<uint> truncated;
};
#ifdef VIEW_IDS
#define SHADED gScene.shaded
#include "shade.slang"
// Its tail reads what the pixels' own pass has stored.
typealias Kept<T> = RWTexture2D<T>;
#else
typealias Kept<T> = WTexture2D<T>;
#endif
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
#ifdef VIEW_IDS
    Shaded* shaded;
#else
    DescriptorHandle<Texture2DMS<float4>> opaqueColor;
#endif
    DescriptorHandle<Texture2DMS<uint>> opaqueDraw;  // VIEW_IDS: the triangles' numbers
    DescriptorHandle<Texture2DMS<float>> opaqueDepth;
    DescriptorHandle<Kept<float4>> outOW;
    DescriptorHandle<Kept<float4>> outS;
    DescriptorHandle<Kept<uint>> outEdge;
    DescriptorHandle<WTexture2D<uint>> outEntity;
    DescriptorHandle<WTexture2D<float>> outDepth;
};
[[vk::push_constant]] ConstantBuffer<Resolve> gScene;
#define gRes gScene
