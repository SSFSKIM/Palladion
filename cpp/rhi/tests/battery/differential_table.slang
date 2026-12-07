// The differential generator's resource-table reader (differential_test.cpp): a read-only table of the table's buffer
// in a group of its own, and each reader's capture in another, so no writable binding is shared between readers.
static const uint kWords = 128 * 128;

struct TableParams {
    StructuredBuffer<uint> data[3];  // the same buffer in each element
};
ParameterBlock<TableParams> gT;  // group 0
struct ResultParams {
    RWStructuredBuffer<uint> data;
};
ParameterBlock<ResultParams> gR;  // group 1

[shader("compute")]
[numthreads(64, 1, 1)]
void csTableRead(uint3 t : SV_DispatchThreadID) {
    // Each invocation picks its element: the index is non-uniform and marked so (rhi.h).
    if (t.x < kWords) gR.data[t.x] = gT.data[NonUniformResourceIndex(t.x % 3)][t.x];
}
