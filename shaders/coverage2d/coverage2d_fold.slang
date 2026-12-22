// Test-only: a composite that keeps every step, one after another.
struct Fold {
    uint4* step;
    uint4* kept;
    uint pixels;
    uint first;
};
[[vk::push_constant]] ConstantBuffer<Fold> gFold;

[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_fold(uint3 id : SV_DispatchThreadID) {
    if (id.x < gFold.pixels) gFold.kept[gFold.first + id.x] = gFold.step[id.x];
}
