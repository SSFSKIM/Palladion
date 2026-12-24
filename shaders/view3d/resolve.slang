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
#ifdef GLASS_CARDS
#include "shade.slang"
#include "card_picture.slang"
#endif
#ifdef VIEW_GLASS
// Of a view of engine.shutter: its transparent layer by itself (glass_pixel.slang), over the samples of its raster.
struct GlassLayer {      // as regions/shutter.slang's csRefs stores it
    uint extent;          // px of the frame, its height in the high half; it begins `margin` px in
    uint flags;           // the margin in the low half, then GLASS_*
    float range;          // draw_code.slang's
    uint pad0;
    uint2 pad1;
    uint4* overlay;       // the shutter's one overlay, or null where it has none or several
    uint4* overlayTiles;  // (../regions/overlay_record.slang)
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<Texture2D<float2>> solid;     // the solid surfaces' depth and code
    DescriptorHandle<WTexture2D<float4>> ow;       // their light, as motion.slang leaves it
    DescriptorHandle<WTexture2D<float4>> s;
    DescriptorHandle<WTexture2D<float4>> light;    // radiance and the coverage of what has it
    DescriptorHandle<WTexture2D<float4>> display;  // display-linear light, and all that is taken from what lies behind
    DescriptorHandle<WTexture2D<float2>> near;     // the nearest one's depth and code
    DescriptorHandle<WTexture2D<float4>> sharpOw;  // the pixel with what lies behind, as a frame of one step has it
    DescriptorHandle<WTexture2D<float4>> sharpS;
};
struct Resolve {
    StepUniforms* step;
    DrawRec* draws;
    uint* heads;
    uint* nodes;
    ResolveReport* report;
    uint firstRow;
    uint width;
    GlassLayer* layer;
#ifdef GLASS_CARDS
    Shaded* shaded;
    uint* seen;  // motion.slang's
    uint2 view;  // px of the view, in textures that may be larger
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<Texture2DMS<float>> opaqueDepth;
#endif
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
