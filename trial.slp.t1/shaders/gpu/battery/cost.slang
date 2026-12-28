//! mutation-safe
// The encoder cost row's draw (cpp/gpu/tests/battery/encoder_cost_test.cpp), a module of its own so the other
// modules' text, and the figures of the cases that compile them, stay as they were: a full-target triangle whose
// fragments blend a constant colour over what the target holds, so a pass that follows another on the same target
// needs what the first stored. Closed-form; nothing read from memory (the hang rule).

struct BlendPush {
    float alpha;
    float depth;
    uint pad0;
    uint pad1;
};
[[vk::push_constant]] ConstantBuffer<BlendPush> gBlend;

struct VsPos {
    float4 position : SV_Position;
};

[shader("vertex")]
VsPos vsCover(uint vid : SV_VertexID) {
    VsPos o;
    o.position = float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, gBlend.depth, 1.0);
    return o;
}

[shader("fragment")]
float4 fsBlend(VsPos i) : SV_Target0 {
    return float4(0.25, 0.5, 0.75, gBlend.alpha);
}
