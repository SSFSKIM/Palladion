// Probe: a root pointer plus pushed data, buffers reached by pointer, a texture from a global table.
struct Words { uint w[1]; };
struct Root {
    uint* words;
    float4* out;
    uint count;
    uint pad;
};
struct Push {
    Root* root;
    uint step;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;

[shader("compute")]
[numthreads(64, 1, 1)]
void cs(uint3 t : SV_DispatchThreadID) {
    Root* r = gPush.root;
    if (t.x >= r.count) return;
    uint v = r.words[t.x];
    r.out[t.x] = float4(float(v), float(gPush.step), 0, 1);
}
