// What a lamp's share goes through within the shutter: engine.lamp_changes writes it, up to three lamps in two words, and who gathers the
// light of painted surfaces reads it (view3d/arriving.slang). 0 where it does not change.
//
// It is kept as how far the share goes to either side of its mean, and not as the least and the greatest themselves: those are found by
// few rays and the mean, which is fitted to what is round about, by others, and between two numbers of different rays a share that hardly
// changes would seem to change by what the rays differ. Only of a shadow that comes and goes whole is it said that at one time none
// arrives, or all.
#pragma once
struct GoesBy {
    float down, up;  // from the mean to the least, and to the greatest
    float turning;   // for how much of the shutter it goes from the one to the other, evenly; the rest of it, it is at either
    bool none, all;  // the least is none of the light; the greatest all of it
    float more() { return down + up; }
};
// Seven bits of both ways, five of `turning`, and a bit each of the last. Two lamps have the lower 21 of a word each; the third what is
// left of both, four and three of its last.
uint2 packed(GoesBy g, uint lamp) {
    const uint2 v = uint2(saturate(float2(g.down, g.up)) * 127.0 + 0.5);
    const uint rest = uint(saturate(g.turning) * 31.0 + 0.5) | (g.none ? 32u : 0u) | (g.all ? 64u : 0u), one = v.x | v.y << 7 | rest << 14;
    if (lamp == 0u) return uint2(one, 0u);
    if (lamp == 1u) return uint2(0u, one);
    return uint2(v.x << 21 | (rest & 15u) << 28, v.y << 21 | (rest >> 4) << 28);
}
GoesBy unpackedGoesBy(uint2 w, uint lamp) {
    const uint one = lamp == 0u ? w.x : w.y;
    uint3 v = uint3(one, one >> 7, one >> 14) & 127u;
    if (lamp == 2u) v = uint3(w.x >> 21 & 127u, w.y >> 21 & 127u, w.x >> 28 | (w.y >> 28) << 4 & 127u);
    const GoesBy g = { float(v.x) * (1.0 / 127.0), float(v.y) * (1.0 / 127.0), float(v.z & 31u) * (1.0 / 31.0), (v.z & 32u) != 0u, (v.z & 64u) != 0u };
    return g;
}
