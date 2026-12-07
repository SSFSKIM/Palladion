// Draws workstream: shared declarations of the many-draw benchmark (renderer/draws_bench.cpp). Included by
// draws_data.slang, draws_bindless.slang and draws_grouptex.slang, so group 0 (gFrame) is the same block in
// all three and a vertex shader of one pairs with a fragment shader of another.
#pragma once

struct DrawRec {
    float4 rect;     // clip-space x0, y0, width, height of the draw's quad
    float4 color;    // straight RGBA
    uint4 meta;      // x = texture index (texture modes)
};
struct FrameU { float4 tint; };
struct FrameParams {
    ConstantBuffer<FrameU> u;
    StructuredBuffer<DrawRec> draws;   // the draw table: per-draw records indexed by firstInstance
};
ParameterBlock<FrameParams> gFrame;

struct DrawVOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float4 color : COLOR0;
    nointerpolation uint tex : TEXIDX;
};

DrawVOut placeDraw(float4 rect, float4 color, uint4 meta, float2 p) {
    DrawVOut o;
    o.pos = float4(rect.xy + p * rect.zw, 0.0, 1.0);
    o.uv = p;
    o.color = color * gFrame.u.tint;
    o.tex = meta.x;
    return o;
}
