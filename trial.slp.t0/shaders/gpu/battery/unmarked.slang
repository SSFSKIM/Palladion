// A module without the mutation-safe mark (cpp/gpu/tests/battery/hang_rule_test.cpp): a mutated device on an Apple GPU
// refuses a pipeline from it (the hang rule, kept by the device).
struct UnmarkedPush {
    uint* dst;
    uint n;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<UnmarkedPush> gUnmarked;

[shader("compute")]
[numthreads(64, 1, 1)]
void csUnmarked(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gUnmarked.n) return;
    gUnmarked.dst[t.x] = t.x;
}
