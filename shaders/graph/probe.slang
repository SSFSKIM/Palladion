// The pin's evidence probe (graph-check's PinEvidenceRecorded; recorded, failing nothing). No N3 kernel that produces a
// product in a graph calls fma: this probe is the exception. It belongs to no graph, no chain and no required library,
// and only records what the device does with its arithmetic, on inputs read at run time (pushed, never constants the
// compiler could fold): per triple (a, b, c), the word of a * b + c as written, and the word of fma(a, b, c).
//
// Built twice (shaders/graph/CMakeLists.txt): with contraction pinned off, where a * b + c must be the twice-rounded
// word and what the explicit fma gives is recorded; and without the pin, where whether the driver contracts the unmarked
// a * b + c is recorded. The triples are chosen so that the exactly rounded fused result and the twice-rounded result
// differ in binary32 (cpp/graph/check/exact.cpp, which computes both words on the CPU).
//
// Straight-line, one thread, no loop and no index taken from data: nothing in it can hang a GPU. Its pushed block is
// 64 bytes on both targets (ProbePush in cpp/graph/check/pushes.h).
struct ProbePush {
    float4 a;
    float4 b;
    float4 c;
    uint* words;  // 8 words: per triple i, words[2i] = a*b+c, words[2i+1] = fma(a, b, c)
    uint2 pad;
};
[[vk::push_constant]] ConstantBuffer<ProbePush> gProbe;

void probe(uint i, float a, float b, float c) {
    gProbe.words[2u * i] = asuint(a * b + c);
    gProbe.words[2u * i + 1u] = asuint(fma(a, b, c));
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csProbe(uint3 t : SV_DispatchThreadID) {
    probe(0u, gProbe.a.x, gProbe.b.x, gProbe.c.x);
    probe(1u, gProbe.a.y, gProbe.b.y, gProbe.c.y);
    probe(2u, gProbe.a.z, gProbe.b.z, gProbe.c.z);
    probe(3u, gProbe.a.w, gProbe.b.w, gProbe.c.w);
}
