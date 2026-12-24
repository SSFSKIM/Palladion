// The tiles' lists: every tile asks every layer's ball whether one of its rays may pass it. `rows` are the balls (middle
// before the camera, x and y over the view's half sides, and radius), already sorted; a tile gets a count and up to 31 numbers.
struct Push { uint* layers; float4* balls; uint* tiles; uint* lists; uint2* solids; uint* outAt; uint2 size; uint count; uint pad; float2 half_; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[shader("compute")]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const uint2 tiles = (g.size + 15) / 16;
    if (any(id.xy >= tiles)) return;
    const float2 q = (float2(id.xy) * 16.0 + 8.0) / float2(g.size) * 2.0 - 1.0;
    const float3 d = normalize(float3(q * float2(1.0, -1.0) * g.half_, 1.0));
    const float wide = 8.0 * 1.41421 * 2.0 * g.half_.y / float(g.size.y);
    uint* to = g.outAt + 32 * (id.y * tiles.x + id.x);
    uint n = 0;
    for (uint i = 0; i < g.count; ++i) {
        const float4 b = g.balls[i];
        const float along = max(dot(d, b.xyz), 0.0), reach = b.w + wide * (along + b.w);
        const float3 off = b.xyz - along * d;
        if (dot(off, off) <= reach * reach && n < 31) to[++n] = i;
    }
    to[0] = n;
}
