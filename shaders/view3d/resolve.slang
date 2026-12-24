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
#ifdef VIEW_RANGES
#include "edge_types.slang"
#endif
// Its tail reads what the pixels' own pass has stored.
#define Kept RWTexture2D
#else
#define Kept WTexture2D
#endif
#ifdef VIEW_GLASS
#ifdef VIEW_GIVEN
// Of engine.shutter.glass (view3d/shutter.h): over a view that another node has lit, in the stored view's form.
struct GlassLayer {      // as regions/shutter.slang's csRefs stores it
    uint flags;           // GLASS_*
    float range;          // draw_code.slang's
    uint records;         // of `samples`
    uint pad;
    uint4* samples;       // the lit view's, four a record
    uint* store;          // its own, of the pixels whose samples differ
    DescriptorHandle<Texture2DMS<float>> depth;   // the solid surfaces'
    DescriptorHandle<Texture2D<float4>> solidOW;
    DescriptorHandle<Texture2D<float4>> solidS;
    DescriptorHandle<Texture2D<uint>> solidEdge;
    DescriptorHandle<WTexture2D<float4>> light;   // as below
    DescriptorHandle<WTexture2D<float4>> display;
    DescriptorHandle<WTexture2D<float2>> near;
    DescriptorHandle<WTexture2D<float4>> outOW;   // the whole pixel, as a stored view has it
    DescriptorHandle<WTexture2D<float4>> outS;
    DescriptorHandle<WTexture2D<uint>> outEdge;
};
#else
// Of a view of engine.shutter: its transparent layer by itself (glass_pixel.slang), over the samples of its raster.
struct GlassLayer {      // as regions/shutter.slang's csRefs stores it
    uint extent;          // px of the frame, its height in the high half; it begins `margin` px in
    uint flags;           // the margin in the low half, then GLASS_*
    float range;          // draw_code.slang's
    uint pad0;
    uint* samples;        // glass_samples.slang's list, where the shutter has several overlays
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
#endif
struct Resolve {
    StepUniforms* step;
    DrawRec* draws;
    uint* heads;
    uint* nodes;
    ResolveReport* report;
    uint firstRow;
    uint width;
    GlassLayer* layer;
};
#elif defined(VIEW_EDGES)
// Of the pass that shades cleaned pixels (edges_shade.slang), over what the resolve has stored.
#include "edge_types.slang"
struct Resolve {
    StepUniforms* step;
    EdgeFrame* edges;     // the draws are `shaded`'s
    uint* heads;
    ResolveReport* report;
    uint* store;
    Shaded* shaded;
    EdgeCounts* counts;
    EdgeList* pixels;
    EdgeParts* parts;
    uint room;            // of `pixels`
    uint pad;
    uint2 entity;         // the films, or all ones
    DescriptorHandle<Texture2DMS<uint>> opaqueDraw;
    DescriptorHandle<Texture2DMS<float>> opaqueDepth;
    DescriptorHandle<Kept<float4>> outOW;
    DescriptorHandle<Kept<float4>> outS;
    DescriptorHandle<Kept<uint>> outEdge;
};
#else
struct Resolve {
    StepUniforms* step;
#ifdef VIEW_RANGES
    EdgeFrame* edges;     // the draws are `shaded`'s
#else
    DrawRec* draws;
#endif
    uint* heads;
    uint* nodes;
    uint* entities;
    ResolveReport* report;
    uint* store;
    uint firstRow;
    uint width;
#ifdef VIEW_IDS
    Shaded* shaded;
    uint2 entity;  // the entities' texture; where `entities` is null, the films' (see_through.slang), or all ones
#else
    DescriptorHandle<Texture2DMS<float4>> opaqueColor;
#endif
    DescriptorHandle<Texture2DMS<uint>> opaqueDraw;  // VIEW_IDS: the triangles' numbers
    DescriptorHandle<Kept<float4>> outOW;
    DescriptorHandle<Kept<float4>> outS;
    DescriptorHandle<Kept<uint>> outEdge;
#ifndef VIEW_IDS
    DescriptorHandle<WTexture2D<uint>> outEntity;
#endif
    DescriptorHandle<Texture2DMS<float>> opaqueDepth;  // where cards are read as pictures (flat_walk.slang)
};
#endif
[[vk::push_constant]] ConstantBuffer<Resolve> gScene;
#define gRes gScene
#ifdef VIEW_IDS
// Drawn by VulkanCore alone; Metal, which these modules are compiled for too, makes no handle of a number.
struct Entity {
    static void Store(int2 p, uint v) {
        __target_switch {
            case metal: return;
            default: DescriptorHandle<WTexture2D<uint>>(gRes.entity).Store(p, v);
        }
    }
};
float4 filmAt(int2 p, int s) {
    __target_switch {
        case metal: return float4(0.0);
        default: return loadMS(DescriptorHandle<Texture2DMS<float4>>(gRes.entity), p, s);
    }
}
#define ENTITY Entity
#else
#define ENTITY gRes.outEntity
#endif
