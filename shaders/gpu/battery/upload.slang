//! mutation-safe
// The upload cost row's reader (cpp/gpu/tests/battery/upload_cost_test.cpp): every word of `src` read `turns` times, a
// thread's 64 in a row and each turn elsewhere, and one word written for 64. Closed-form; the loops are bounded (the hang
// rule).
import palladion.gpu.push;

struct ReadPush {
    uint* dst;
    uint* src;
    uint rows;  // of 64 words
    uint turns;
};
[[vk::push_constant]] ConstantBuffer<ReadPush> gRead;

// dst[r] = the sum over the turns t and the words k of row (r + 4099 t) % rows, of src * (2 k + 1) + t.
[shader("compute")]
[numthreads(64, 1, 1)]
void csReadRows(uint3 id : SV_DispatchThreadID) {
    if (id.x >= gRead.rows) return;
    uint sum = 0;
    for (uint t = 0; t < min(gRead.turns, 16u); ++t) {
        const uint row = (id.x + t * 4099u) % gRead.rows;
        for (uint k = 0; k < 64u; ++k) sum += gRead.src[row * 64u + k] * (2u * k + 1u) + t;
    }
    gRead.dst[id.x] = sum;
}
