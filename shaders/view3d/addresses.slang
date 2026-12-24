// Copies the addresses that a recording has written for its own kernels (view.cpp's record_addresses) from the memory that
// the CPU writes to the GPU's: a Shaded (shade.slang), then the meshes' and the surfaces' addresses.
struct Addresses {
    uint64_t* from;
    uint64_t* to;
    uint words;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Addresses> g;
[shader("compute")]
[numthreads(64, 1, 1)]
void csAddresses(uint3 t : SV_DispatchThreadID) {
    if (t.x < g.words) g.to[t.x] = g.from[t.x];
}
