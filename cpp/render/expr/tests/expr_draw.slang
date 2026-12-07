// A draw of the pre-pass's two streams as given (abi.h), for the GPU test: the draw stream as vertex attributes, the
// index stream as indices, an orthographic view of x, y in [-1.25, 1.25], the normal as colour.
struct VSIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
};
struct VSOut {
    float4 pos : SV_Position;
    float3 nrm : NORMAL;
};

[shader("vertex")]
VSOut vsDraw(VSIn i) {
    VSOut o;
    o.pos = float4(i.pos.xy * 0.8, 0.5, 1.0);
    o.nrm = i.nrm;
    return o;
}

[shader("fragment")]
float4 fsDraw(VSOut i) : SV_Target0 {
    return float4(i.nrm * 0.5 + 0.5, 1.0);
}
