// What a lamp's share goes through within the shutter: engine.lamp_changes writes it, up to three lamps in two words, and who gathers the
// light of painted surfaces reads it (view3d/arriving.slang). 0 where it does not change.
#pragma once
struct GoesBy {
    float low, high;  // the least and the greatest
    float turning;    // for how much of the shutter it goes from the one to the other, evenly; the rest of it, it is at either
};
static const uint kSevenths = 127u;
// Seven bits of each number. Two lamps have the lower 21 of a word each; the third what is left of both, four and three of its last.
uint2 packed(GoesBy g, uint lamp) {
    const uint3 v = uint3(saturate(float3(g.low, g.high, g.turning)) * float(kSevenths) + 0.5);
    const uint one = v.x | v.y << 7 | v.z << 14;
    if (lamp == 0u) return uint2(one, 0u);
    if (lamp == 1u) return uint2(0u, one);
    return uint2(v.x << 21 | (v.z & 15u) << 28, v.y << 21 | (v.z >> 4) << 28);
}
GoesBy unpackedGoesBy(uint2 w, uint lamp) {
    const uint one = lamp == 0u ? w.x : w.y;
    uint3 v = uint3(one, one >> 7, one >> 14) & kSevenths;
    if (lamp == 2u) v = uint3(w.x >> 21 & kSevenths, w.y >> 21 & kSevenths, w.x >> 28 | (w.y >> 28) << 4 & kSevenths);
    const float3 f = float3(v) * (1.0 / float(kSevenths));
    const GoesBy g = { f.x, f.y, f.z };
    return g;
}
