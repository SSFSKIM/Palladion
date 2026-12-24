//! targets spirv
// What the light from all round holds in each pixel, for the tests to read, sixteen bits a number.
// Components that another defines are read with it in one pass, which a copy can't.
struct Push {
    uint* light;
    uint* a;
    uint* b;
    Texture2D<float4>.Handle from, openA, openB;
    uint width, height;
};
[[vk::push_constant]]
Push g;
void put(uint* to, float4 v) {  // f32tof16 of four would ask the device for halves of its own
    to[0] = packHalf2x16(v.xy);
    to[1] = packHalf2x16(v.zw);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csReadBack(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    const int3 p = int3(int2(id.xy), 0);
    const uint at = id.y * g.width + id.x;
    put(g.light + 2 * at, g.from.Load(p));
    put(g.a + 2 * at, g.openA.Load(p));
    put(g.b + 2 * at, g.openB.Load(p));
}
