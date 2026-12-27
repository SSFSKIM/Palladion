// The looks of the copies (copies.slang) whose surfaces wear a package's material, for the kernels round the authors' code
// (palladion/graph/material_points.slang): each place's own way into the space of its surface, its own colour, and where its
// shader is called with numbers of the row, a block of Params of its own: the draw's with those written over it. A thread a
// place. They lie after the draws' looks, by place, so a point names a look in either (find_materials.slang).
import palladion.graph.material_points;
#include "palladion/light_colour.slang"
#include "../../cpp/render/view3d/include/palladion/render/view3d/turning.h"
struct Place { float turn[9], high[3], low[3]; uint word; };          // copies.slang's
struct Look { float base[4], emission[4], params[4]; uint meta[4]; };
struct Wear { uint first, count, words, own; };  // of a draw's look: its Fields; the words of its Params; kOwnLook, kMatter
static const uint kOwnLook = 1u;  // its copies have looks of their own
static const uint kChanging = 4u; // the row's values follow the steps
static const uint kMatter = 2u;   // it is carved out of a Matter, whose metal and roughness are the look's `lamps` (material_points.slang)
struct Field { uint word, how; float low, high; };  // of a number of the row: which word of the Params, and what the field makes of it
static const uint kType = 3u, kHeld = 4u, kColour = 8u;  // of `how`: float, int, uint, bool; held to low and high; sRGB-encoded
static const uint kShown = 16u;                          // of the product: copies.slang's
struct Push {
    uint* copies;        // engine.copies' product
    Place* places;       // there, at the view's step
    Look* looks;
    uint* tables;        // find_materials.slang's
    MaterialLook* worn;  // the draws', and from `first` on the places'
    uint ownAt, ownStride;  // of the product: a place's draw and its numbers
    uint draws;          // words of `tables` where each draw's look is, 0 or 1 + its number
    uint wears;          // likewise a Wear for each look, and then the Fields
    uint first;
    uint values;         // where the places' own Params begin, in words from `worn`
    uint stride;         // of them, words
    uint room;           // places
    uint step, pad;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float decoded(float c) {
    const float a = abs(c);
    return (c < 0.0 ? -1.0 : 1.0) * (a <= 0.04045 ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4));
}
// As cpp/scene's shaders.cpp and cpp/eval's field_bits make a number of the scene one of a field's.
uint bitsOf(Field f, float v) {
    if ((f.how & kHeld) != 0u) v = clamp(v, f.low, f.high);
    switch (f.how & kType) {
    case 1u: return asuint(int(clamp(rint(v), -2147483648.0, 2147483520.0)));
    case 2u: return uint(clamp(rint(v), 0.0, 4294967040.0));
    case 3u: return v != 0.0 ? 1u : 0u;
    default: return v == 0.0 ? 0u : asuint((f.how & kColour) != 0u ? decoded(v) : v);
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csCopiedMaterials(uint3 t : SV_DispatchThreadID) {
    const uint place = t.x + 64u * 32768u * t.y;
    if (place >= g.room || place >= g.copies[kShown]) return;
    uint* own = g.copies + g.ownAt + place * g.ownStride;
    const uint look = g.tables[g.draws + own[0]];
    if (look == 0u) return;  // of the engine's own material
    MaterialLook o = g.worn[look - 1u];
    const Wear w = ((Wear*)(g.tables + g.wears))[look - 1u];
    const Place p = g.places[place];
    const float3 x = float3(p.turn[0], p.turn[1], p.turn[2]), y = float3(p.turn[3], p.turn[4], p.turn[5]), z = float3(p.turn[6], p.turn[7], p.turn[8]);
    const float3 a = cross(y, z), b = cross(z, x), c = cross(x, y);
    const float volume = dot(x, a), one = volume != 0.0 && isfinite(1.0 / volume) ? 1.0 / volume : 0.0;
    float3 base = float3(o.own[0].w, o.own[1].w, o.own[2].w);
    if ((w.own & kOwnLook) != 0u) {
        const Look l = g.looks[place];
        if ((w.own & kMatter) != 0u) o.lamps = uint(saturate(l.params[0]) * 65535.0 + 0.5) | uint(saturate(l.emission[3]) * 65535.0 + 0.5) << 16;
        base = float3(l.base[0], l.base[1], l.base[2]);
        if ((l.meta[0] & LOOK_SHOWN) == 0u && !LOOK_TURNS_AT_PIXEL(l.meta[0])) base = fromLight(base);  // a shader is told it as stated
    }
    o.own[0] = float4(a * one, base.x), o.own[1] = float4(b * one, base.y), o.own[2] = float4(c * one, base.z);
    if (w.count != 0u) {
        uint* words = (uint*)g.worn;
        uint* from = words + o.values;
        o.values = g.values + place * g.stride;
        uint* to = words + o.values;
        for (uint k = 0u; k < w.words; ++k) to[k] = from[k];
        Field* fields = (Field*)(g.tables + g.wears + 4u * w.first);
        const uint start = 1u + ((w.own & kChanging) != 0u ? g.step * w.count : 0u);
        for (uint k = 0u; k < w.count; ++k) to[fields[k].word] = bitsOf(fields[k], asfloat(own[start + k]));
    }
    g.worn[g.first + place] = o;
}
