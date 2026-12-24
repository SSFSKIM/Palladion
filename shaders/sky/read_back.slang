//! targets spirv
// What the light from all round holds in each pixel, for the tests to read: of the light sixteen bits a channel, of where a
// surface is open eight. Components that another defines are read with it in one pass, which a copy can't.
struct Push {
    uint* light;
    uint* a;
    uint* b;
    Texture2D<float4>.Handle from, openA, openB;
    uint width, height;
};
[[vk::push_constant]]
Push g;
uint bytes(float4 v) {
    const uint4 u = uint4(round(saturate(v) * 255.0));
    return u.x | u.y << 8 | u.z << 16 | u.w << 24;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csReadBack(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    const int3 p = int3(int2(id.xy), 0);
    const uint at = id.y * g.width + id.x;
    const float4 v = g.from.Load(p);  // f32tof16 of four would ask the device for halves of its own
    g.light[2 * at] = packHalf2x16(v.xy);
    g.light[2 * at + 1] = packHalf2x16(v.zw);
    g.a[at] = bytes(g.openA.Load(p));
    g.b[at] = bytes(g.openB.Load(p));
}
