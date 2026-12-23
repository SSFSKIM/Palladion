// Where the kept layers that a step reads are (engine.overlay2d's port `layers`), written into a buffer that the kernels
// that read them are pointed at: a pass's pushed block has room for few addresses.
struct Products {
    uint64_t* out;
    uint first, count;
    uint64_t at[13];
};
[[vk::push_constant]] ConstantBuffer<Products> g;

[shader("compute")]
[numthreads(16, 1, 1)]
void coverage_products(uint lane : SV_GroupIndex) {
    if (lane < g.count) g.out[g.first + lane] = g.at[lane];
}
