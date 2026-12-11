// The Metal backend's render probe (barrier_probe.cpp): a full-target triangle whose colour the vertex stage pulls
// through a pointer in the pushed block, and whose fragment stage reads a second word through the same block.
struct DrawPush {
    uint* color;   // RGBA8 codes, written by a compute pass in the same list
    uint* tint;    // added to red in the fragment stage
};
[[vk::push_constant]] ConstantBuffer<DrawPush> gDraw;

struct VOut {
    float4 pos : SV_Position;
    nointerpolation uint color : COLOR0;
};

[shader("vertex")]
VOut vsFull(uint vid : SV_VertexID) {
    const float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    VOut o;
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
    o.color = gDraw.color[0];
    return o;
}

[shader("fragment")]
float4 fsFlat(VOut i) : SV_Target {
    const uint c = i.color + gDraw.tint[0];
    return float4(float(c & 255u), float((c >> 8) & 255u), float((c >> 16) & 255u), float(c >> 24)) / 255.0;
}
