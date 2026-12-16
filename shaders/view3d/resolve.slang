// One per view, shared by every row range. Pack the pointer once so a
// dispatch can supply its origin without growing the 128-byte push.
struct ResolveReport {
    BumpCounter samples;
    Atomic<uint> layers;
    Atomic<uint> truncated;
};
struct Resolve {
    StepUniforms* step;
#ifdef VIEW_PAIRED
    uint* retained;  // draw records follow StepUniforms in this variant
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

// Links are 1-based. Only the capture sets bit 31, including on the
// links within its list. A mover can prepend but cannot mutate that list.
uint* nodeAt(uint link) {
#ifdef VIEW_PAIRED
    if ((link & 0x80000000u) != 0)
        return gRes.retained + ((link & 0x7fffffffu) - 1u) * 8u;
#endif
    return gRes.nodes + (link - 1u) * 8u;
}

#ifdef VIEW_PAIRED
// Same comparison as tier1_abuf.inFrontOfOpaque, now against this
// step's actual depth, including the opaque draw-order tiebreak.
bool visibleAt(uint link, int2 p, uint s, float z, uint key) {
    if ((link & 0x80000000u) == 0) return true;
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    if (od == 0u) return true;
    float zo = loadMS(gRes.opaqueDepth, p, int(s));
    return z > zo || (z == zo && (key >> 16) + 1u > od);
}
#endif
