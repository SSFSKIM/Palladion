// The composite of a one-step exposure of an opaque view, in the place of a stored picture (fused_picture.slang), from
// the raster's four samples themselves. The view's resolve would store what is here in registers: the same halves, since
// the raster writes representable ones, and at an edge the same four samples.
//
// The target's alpha says what a sample holds: 1 radiance, 0 a display-linear colour. It is cleared to the background,
// which is one such.
//
// The including kernel declares its push block `g`: compose_step.slang's fields, `uint4* overlay`, `extent` and `chunk`
// as in fused_picture.slang, and the raster's `color`.
#include "views.slang"
#include "../regions/compose_step.slang"
#include "output_codes.slang"
#include "../common/palladion/msaa.slang"

uint low(uint v) { return v & 0xffffu; }
uint high(uint v) { return v >> 16; }
uint2 source() { return uint2(low(g.extent), high(g.extent)); }
uint2 even() { return (source() + 1u) & ~1u; }

struct Composed : IPicture {
    float3 linearAt(uint2 xy) {
        uint4 overlay = uint4(0u);
        if ((g.flags & HAS_OVERLAY) != 0u) overlay = g.overlay[xy.y * low(g.extent) + xy.x];
        const OverlayRec ov = unpackOverlay(overlay);
        float4 c[4];
        [ForceUnroll] for (uint j = 0; j < 4; ++j) c[j] = loadMS(g.color, int2(xy), int(j));
        float4 ow;
        float3 s;
        if (all(c[1] == c[0]) && all(c[2] == c[0]) && all(c[3] == c[0])) {
            const bool lit = c[0].a > 0.5;
            ow = lit ? float4(0, 0, 0, 1) : float4(c[0].rgb, 0);
            s = lit ? c[0].rgb : float3(0);
        } else {
            float4 q = float4(1) - ov.b;
            const float total = q.x + q.y + q.z + q.w;
            q = total > 0.0 ? q / total : float4(0.25);
            ow = float4(0); s = float3(0);
            [ForceUnroll] for (uint k = 0; k < 4; ++k) {
                const bool lit = c[k].a > 0.5;
                ow += q[k] * (lit ? float4(0, 0, 0, 1) : float4(c[k].rgb, 0));
                s += q[k] * (lit ? c[k].rgb : float3(0));
            }
        }
        return closeRun(ow, float4(s, 1), ov);
    }
};
