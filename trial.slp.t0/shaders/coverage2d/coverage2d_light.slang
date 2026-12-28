// Encoded, premultiplied values as light, for what is averaged as light: a drawing on a plane. As cards are laid
// (shaders/view3d/card_cells.slang's cardLight1), and what a colour has beyond its alpha is light that was added.
#pragma once
float decoded1(float x) { return x <= 0.04045f ? x / 12.92f : pow((x + 0.055f) / 1.055f, 2.4f); }
float encoded1(float x) { return x <= 0.0031308f ? x * 12.92f : 1.055f * pow(x, 1.0f / 2.4f) - 0.055f; }
float light1(float v, float a) { return (a > 0.0f ? decoded1(min(v / a, 1.0f)) * a : 0.0f) + decoded1(max(v - a, 0.0f)); }
float unlight1(float l, float a) { return (a > 0.0f ? encoded1(min(l / a, 1.0f)) * a : 0.0f) + encoded1(max(l - a, 0.0f)); }
float4 lightOf(float4 c) { return float4(light1(c.x, c.w), light1(c.y, c.w), light1(c.z, c.w), c.w); }
float4 unlightOf(float4 l) { return float4(unlight1(l.x, l.w), unlight1(l.y, l.w), unlight1(l.z, l.w), l.w); }
// Of the front passes' colours, 2^24 for one.
float4 lightOfFixed(uint4 c) { return lightOf(float4(c) * (1.0f / 16777216.0f)); }
uint4 fixedOfLight(float4 l) { return uint4(max(unlightOf(l), float4(0.0f)) * 16777216.0f + 0.5f); }
// What is there where something covers a part of it, of 65536.
uint4 mixedLight(uint4 below, uint4 above, uint cov) {
    return cov >= 65536u ? above : cov == 0u ? below : fixedOfLight(lerp(lightOfFixed(below), lightOfFixed(above), float(cov) * (1.0f / 65536.0f)));
}
