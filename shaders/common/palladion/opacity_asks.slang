// Places where rays go through a surface whose shader says how much of what lies behind it covers (palladion.shader's
// withOpacity), and which nobody asks but for that. A kernel that follows rays writes each into the list of its shader; then the
// kernels round the authors' code go over the lists, a dispatch for each shader, and add what each place takes to a word of its
// ray's. cpp/render/opacity/opacity.h lays the lists out, runs those kernels, and says how to use it all. What gets through along a
// ray is a product, and what they add is its logarithm in whole numbers (taken.slang): the same sum in whatever order a card
// writes the lists and answers them, and whatever else adds to that word.
//
// This file is the one place that says how such an entry lies: who writes one and who reads it include it.
// Include as "palladion/opacity_asks.slang".
#ifndef PALLADION_OPACITY_ASKS
#define PALLADION_OPACITY_ASKS
#include "palladion/taken.slang"

// An entry, kOpacityAskWords words:
//   0  the ray's word, by its place among the asker's words
//   1  the triangle, by its place in the draw
//   2  how much the triangle's second and third corner count there, 16 bits each
//   3  the instance, by its place in the structure that the ray was asked of (InstanceIndex)
//   4  the draw's look, 16 bits, and from bit 16 on how wide the ray is there, in metres, a half; or less than 0: no one ray is meant,
//      but what comes from all round in front (opacity/kept.slang), as wide as so much of the triangle's sides, and `way` says nothing
//   5  the way of the ray, octahedral, 14 bits an axis, and from bit 28 on its moment of the shutter, 0 to 7
struct OpacityAsk {
    uint word;
    uint triangle;
    float2 corner;
    uint instance;
    uint look;
    float wide;
    float3 way;   // unit, from where the ray begins
    uint moment;  // rays::kMoments'; 0 where nothing moves
};
static const uint kOpacityAskWords = 6u, kMostOpacityCodes = 64u;

// The lists' head. What lies behind it is told in words from its beginning.
struct OpacityAsks {
    uint draws;   // for each draw a word: 0, its shader lets nothing through or it wears none; else its look + 1, and from bit 16 on its shader
    uint codes;   // how many shaders have a list
    uint frame;   // the rest is what the kernels that answer read (view3d/opacity_alone.slang)
    uint pad;
    uint2 list[kMostOpacityCodes];            // of each shader: where its list begins, and for how many entries it has room
    Atomic<uint> count[kMostOpacityCodes];    // and how many were written to it, or would have been: what passes the room is lost, and asks for more
    Atomic<uint> most[kMostOpacityCodes];     // the most of that since the frame began
};
// For a draw that a ray meets: what askOpacity takes as `asked`, or 0 where nothing is to be asked.
uint asksOpacity(OpacityAsks* a, uint draw) { return ((uint*)a)[a->draws + draw]; }

uint halfOfWide(float v) {
    const float2 both = float2(v, 0.0);
    __target_switch {
    case spirv: return spirv_asm { result:$$uint = OpExtInst glsl450 PackHalf2x16 $both };
    default: return f32tof16(v);
    }
}
float wideOfHalf(uint v) {
    __target_switch {
    case spirv: return (spirv_asm { result:$$float2 = OpExtInst glsl450 UnpackHalf2x16 $v }).x;
    default: return f16tof32(v & 0xffffu);
    }
}
uint wordOfWay(float3 v) {
    v /= max(abs(v.x) + abs(v.y) + abs(v.z), 1e-30);
    const float2 e = v.z >= 0.0 ? v.xy : (1.0 - abs(v.yx)) * select(v.xy >= 0.0, float2(1.0), float2(-1.0));
    const uint2 u = uint2(saturate(e * 0.5 + 0.5) * 16382.0 + 0.5);  // an even count, so that an axis is exact
    return u.x | u.y << 14;
}
float3 wayOfWord(uint w) {
    const float2 e = float2(w & 16383u, w >> 14 & 16383u) / 8191.0 - 1.0;
    float3 v = float3(e, 1.0 - abs(e.x) - abs(e.y));
    if (v.z < 0.0) v.xy = (1.0 - abs(v.yx)) * select(v.xy >= 0.0, float2(1.0), float2(-1.0));
    return normalize(v);
}

// Puts a place on its shader's list. `asked`: asksOpacity's, not 0; `e.look` is taken from it.
void askOpacity(OpacityAsks* a, uint asked, OpacityAsk e) {
    const uint code = asked >> 16;
    const uint2 list = a->list[code];
    const uint n = a->count[code].add(1u);
    if (n >= list.y) return;
    uint* to = (uint*)a + (list.x + kOpacityAskWords * n);
    const uint2 corner = uint2(saturate(e.corner) * 65535.0 + 0.5);
    to[0] = e.word, to[1] = e.triangle, to[2] = corner.x | corner.y << 16, to[3] = e.instance;
    to[4] = (asked & 0xffffu) - 1u | halfOfWide(clamp(e.wide, -65504.0, 65504.0)) << 16;
    to[5] = wordOfWay(e.way) | (e.moment & 7u) << 28;
}
OpacityAsk readOpacityAsk(uint* from) {
    OpacityAsk e;
    e.word = from[0], e.triangle = from[1], e.instance = from[3];
    e.corner = float2(from[2] & 0xffffu, from[2] >> 16) / 65535.0;
    e.look = from[4] & 0xffffu, e.wide = wideOfHalf(from[4] >> 16);
    e.way = wayOfWord(from[5]), e.moment = from[5] >> 28 & 7u;
    return e;
}

// Adds to a ray's word what a place takes. Of a word that has kTakesAll or more nothing gets through, whatever else is added: so whoever
// reads one takes min(word, kTakesAll), and lets() of that.
void takeFrom(Atomic<uint>* word, uint takes) {
    if (takes >= kTakesAll) word->max(kTakesAll);  // four of them, added, would come round to nothing taken
    else if (takes != 0u) word->add(takes);
}
#endif
