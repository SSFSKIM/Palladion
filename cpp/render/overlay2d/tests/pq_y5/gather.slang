// Diagnostic only. Read one Y5 record per output pixel; no composite,
// rounding, ID access, or history update. One bit even for transparent clears.
struct Gather {
    uint4* dense;
    uint4* strip;
    uint2* directory;
    uint4* result;
    uint width;
    uint height;
    uint tilesX;
    uint n;
};
[[vk::push_constant]] ConstantBuffer<Gather> gY;

[shader("compute")]
[numthreads(8,8,1)]
void gather_y5(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gY.width || t.y >= gY.height) return;
    uint i = t.y * gY.width + t.x;
    uint tile = (t.y >> 2) * gY.tilesX + (t.x >> 6);
    uint2 d = gY.directory[tile >> 5];
    uint bit = 1u << (tile & 31u);
    if ((d.x & bit) == 0u) {
        gY.result[i] = gY.dense[i];
    } else {
        uint k = d.y + countbits(d.x & (bit - 1u));
        // Make an invalid directory visible without an out-of-bounds read.
        if (k >= gY.n) { gY.result[i] = uint4(~0u); return; }
        uint offset = (4u * k + (t.y & 3u)) * 64u + (t.x & 63u);
        gY.result[i] = gY.strip[offset];
    }
}
