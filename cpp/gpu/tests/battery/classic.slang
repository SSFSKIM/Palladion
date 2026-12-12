// The validation control's kernel (validation_test.cpp): one storage buffer through a classic descriptor set (set 0,
// binding 0), which the layer's own modules never use. Built to SPIR-V alone by plain slangc; recorded through the
// native seam on Vulkan only. It keeps the hang rule (its index is the thread id, its group count the CPU's), so the
// control declares its Native pass mutation-safe (NativeSafety), which a mutated device on KosmicKrisp requires.
[[vk::binding(0, 0)]] RWStructuredBuffer<uint> buffer;

[shader("compute")]
[numthreads(64, 1, 1)]
void main(uint3 t : SV_DispatchThreadID) {
    buffer[t.x] = buffer[t.x] + 1u;
}
