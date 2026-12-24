// Writes what shade.slang's kernels read of a recording's addresses, which only the recording knows: a Shaded, then the
// meshes' and the surfaces' addresses. A dispatch writes as many as its push block holds.
struct Addresses {
    uint64_t* to;
    uint first;
    uint count;
    uint64_t at[14];
};
[[vk::push_constant]] ConstantBuffer<Addresses> g;
[shader("compute")]
[numthreads(1, 1, 1)]
void csAddresses() {
    for (uint i = 0; i < g.count; ++i) g.to[g.first + i] = g.at[i];
}
