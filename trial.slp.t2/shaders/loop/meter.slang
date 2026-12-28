// engine.meter (cpp/render/view3d/include/palladion/render/view3d/meter.h): what a frame's light is before a look, and how far
// away what is seen stands, as numbers in the place of the frame's picture. Two of twelve bits a pixel, laid in its three
// 8-bit samples as engine.out.rgba8 codes them; meter.h has their meaning and its unpack() takes them back.

struct MeterParams {
    uint4* samples;
    uint4* overlay;
    uint4* overlayTiles;
    uint width, height;
    uint stored;    // records in the view's store; a larger edge names none
    uint flags;     // HAS_VIEW, HAS_OVERLAY; ABOVE: overlayOver's
    DescriptorHandle<Texture2D<float4>> ow;       // or a frame's without 3D: its picture
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float>> distance;
    DescriptorHandle<RWTexture2D<float4>> output;
};
struct MeterPush {
    uint64_t p;  // MeterParams: Metal takes no pushed pointer to handles
    uint row0, rows;
};
[[vk::push_constant]] ConstantBuffer<MeterPush> gPush;
#define gMeter (*(MeterParams*)gPush.p)
static const uint ABOVE = 4u;

// What compose_step.slang asks of its kernel. No look and no background is used here.
struct Unused { float* tables; uint flags; };
static const Unused g = { nullptr, 0u };
float3 viewLight(uint view, float3 x) { return x; }
#include "../regions/compose_step.slang"

static const float3 LUMINANCE = float3(0.2126, 0.7152, 0.0722);  // of the primaries that light has before a look: BT.709's
static const float LIGHT_FROM = 16.0, LIGHT_STEPS = 128.0, FAR_FROM = 8.0, FAR_STEPS = 170.0;  // meter.h's
uint code(float v, float from, float steps) {  // 0 for nothing, and for what is no number
    return v > 0.0 ? 1u + uint(clamp(floor((log2(v) + from) * steps + 0.5), 0.0, 4094.0)) : 0u;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csMeter(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gMeter.width || t.y >= gPush.rows) return;
    const uint2 xy = uint2(t.x, gPush.row0 + t.y);
    float3 light;
    float distance = 0.0;
    if ((gMeter.flags & HAS_VIEW) != 0u) {
        const OverlayRec ov = unpackOverlay((gMeter.flags & HAS_OVERLAY) != 0u ? overlayRecord(gMeter.overlay, gMeter.overlayTiles, xy, gMeter.width) : uint4(0u));
        const View view = { gMeter.samples, gMeter.stored, 1u, gMeter.ow, gMeter.s, gMeter.edge };
        StoredPlaces stored;
        if (storedAt(view, xy, stored)) {
            const AreaShares shares = stored.shares(ov);
            light = float3(0.0);
            [loop] for (uint k = 0; k < stored.lights; ++k) {
                const Parts at = stored.place(k);
                light += shareOfLight(shares, k) * (at.ow.xyz + fromLight(at.s.xyz));  // what is shown is linear sRGB, and so what this measures
            }
        } else {
            const Parts at = wholeOf(view, xy);
            light = at.ow.xyz + fromLight(at.s.xyz);
        }
        if (ov.a != 0.0 || any(ov.o != 0.0)) light = overlayOver(ov.o, ov.a, light, (gMeter.flags & ABOVE) != 0u);
        if (ov.a <= 0.5) distance = gMeter.distance.Load(int3(int2(xy), 0));
    } else {
        light = gMeter.ow.Load(int3(int2(xy), 0)).rgb;
    }
    const uint bright = code(dot(light, LUMINANCE), LIGHT_FROM, LIGHT_STEPS), away = code(distance, FAR_FROM, FAR_STEPS);
    const uint3 bytes = uint3(bright >> 4, (bright & 15u) << 4 | away >> 8, away & 255u);
    gMeter.output[xy] = float4(srgbDecode(float3(bytes) / 255.0), 1.0);
}
