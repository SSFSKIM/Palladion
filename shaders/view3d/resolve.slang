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
#define Kept RWTexture2D
#else
#define Kept WTexture2D
#endif
#ifdef VIEW_GLASS
// Of a view of engine.shutter: its transparent layer by itself (glass_pixel.slang), over the samples of its raster.
struct Resolve {
    StepUniforms* step;
    DrawRec* draws;
    uint* heads;
    uint* nodes;
    ResolveReport* report;
    uint firstRow;
    uint width;
    uint4* overlay;       // the shutter's one overlay, or null
    uint4* overlayTiles;  // (../regions/overlay_record.slang)
    uint extent;          // px of the frame, its height in the high half; it begins `margin` px in
    uint flags;           // the margin in the low half, then GLASS_*
    float range;          // draw_code.slang's
    uint pad;
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<WTexture2D<float4>> light;    // radiance and the coverage of what has it
    DescriptorHandle<WTexture2D<float4>> display;  // display-linear light, and all that is taken from what lies behind
    DescriptorHandle<WTexture2D<float2>> near;     // the nearest one's depth and code
    DescriptorHandle<WTexture2D<float4>> sharpOw;  // the pixel with what lies behind, as a frame of one step has it
    DescriptorHandle<WTexture2D<float4>> sharpS;
};
#else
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
#endif
[[vk::push_constant]] ConstantBuffer<Resolve> gScene;
#define gRes gScene
