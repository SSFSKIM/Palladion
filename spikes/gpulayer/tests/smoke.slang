// The GPU layer's smoke kernels (smoke_test.cpp): pushed blocks with pointers, a texture through its handle,
// indirect arguments written by the GPU, and a GPU bump allocator.

struct AddPush {
    uint* src;     // n words (a Stream arena, or a Region)
    uint* dst;     // n words
    uint n;
    uint add;
};
[[vk::push_constant]] ConstantBuffer<AddPush> gAdd;

[shader("compute")]
[numthreads(64, 1, 1)]
void csAdd(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gAdd.n) return;
    gAdd.dst[t.x] = gAdd.src[t.x] + gAdd.add;
}
