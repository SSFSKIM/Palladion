// The looks of the copies (copies.slang) whose surfaces wear a package's material, for the kernels round the authors' code
// (palladion/graph/material_points.slang): each place's own way into the space of its surface, its own colour, and where its
// shader is called with numbers of the row, a block of Params of its own: the draw's with those written over it. A thread a
// place. They lie after the draws' looks, by place, so a point names a look in either (find_materials.slang).
import palladion.graph.material_points;
#include "palladion/light_colour.slang"
#include "../../cpp/render/view3d/include/palladion/render/view3d/turning.h"
struct Place { float turn[9], high[3], low[3]; uint word; };          // copies.slang's
struct Look { float base[4], emission[4], params[4]; uint meta[4]; };
#include "copy_values.slang"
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
    uint from, pad;      // of a part of the pass, where a device holds a dispatch to some milliseconds: its first group
};
[[vk::push_constant]] ConstantBuffer<Push> g;

// A Mac's dispatches are such parts, of one row each.
uint firstGroup() {
    __target_switch {
    case metal: return g.from;
    default: return 0u;
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csCopiedMaterials(uint3 t : SV_DispatchThreadID) {
    const uint place = 64u * firstGroup() + t.x + 64u * 32768u * t.y;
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
        for (uint k = 0u; k < w.count; ++k) to[fields[k].word] = bitsOf(fields[k], own[1u + k]);
    }
    g.worn[g.first + place] = o;
}
