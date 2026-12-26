// The composite of a frame with no Tier-1 content (composite_common.slang).
#define COMPOSITE_BACKDROP 0
#include "composite_common.slang"

// A frame whose Tier-1 section is empty: the background is the backdrop (W' = S' = 0).
[shader("compute")]
[numthreads(8, 8, 1)]
void csComposite2D(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gC.u.size.x || t.y >= gC.u.size.y) return;
    int2 p = int2(t.xy);
    uint pix = t.y * gC.u.size.x + t.x;
    OverlayRec ov = overlayAt(gC.u.overlay.y, pix);
    writeEntity(pix, 0u);
    accumulate(p, pix, everywhere({ float4(gC.u.background.rgb, 0.0), float4(0) }), ov);
}

