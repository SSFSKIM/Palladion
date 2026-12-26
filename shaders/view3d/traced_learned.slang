// What the paths of a picture have learned of where light comes from, by cells of the world, for the ways that later ones take
// (traced.slang): light that a room gets through a window, a door ajar or from one lit patch of floor is found by few ways that
// lie as the cosine does, and by most of those that go where others found it.
//
// A cell is a cube, as wide as some pixels are at its distance from the eye, and one of 54 ways that a surface in it may face. It has
// no name: its number is scattered to a place in a table, and two that fall on one place learn together, which costs a little of what is
// won and changes no mean. So nothing hangs on the order in which a card finds them.
// The ways of a cell's half room lie in a square, each part of it with as much of the cosine as any other (Shirley and Chiu's disc).
#pragma once
static const uint kCells = 1u << 16, kWaysAcross = 8u, kWays = kWaysAcross * kWaysAcross;
static const uint kFacings = 54u;
static const float kHeardUnit = 1024.0, kHeardMost = 64.0, kSquareUnit = 16.0, kBackUnit = 128.0;  // of a radiance that is told, as whole numbers
struct Heard {             // of each part of the square: the light that came along ways in it, summed, and how many there were
    uint light[kWays], count[kWays];
    uint square[kWays];    // and the sum of its squares
    uint over[kWays];      // how often the two went past 32 bits: of the light, and of the squares << 16
    uint back, paths;      // what came back in all to paths that went on from here, by the light they found to their end; and how many told it
    uint backOver;
};
// Whether one of the terms of a sum took it past 32 bits: how many do hangs on the sum alone and not on their order.
uint past(uint before, uint more) { return before + more < before ? 1u : 0u; }
uint2 halved(uint2 whole) { return uint2(whole.x >> 1 | whole.y << 31, whole.y >> 1); }
float together(uint2 whole) { return float(whole.x) + 4294967296.0 * float(whole.y); }
struct Cell {              // and what comes of that
    uint rows[kWaysAcross / 2u], ways[kWays / 2u];  // how the ways to be taken lie: sums up to and with each row, and each part of a row, 16 bits each
    float light;           // the mean of the light over all of them: what a white surface sends back
    float heard;           // how many ways that rests on
};
uint sixteen(uint word, uint k) { return word >> 16u * (k & 1u) & 0xffffu; }

float3 facingOf(uint facing) {
    const uint axis = facing / 18u, side = facing / 9u % 2u;
    const float a = (float(facing % 3u) - 1.0) * (2.0 / 3.0), b = (float(facing / 3u % 3u) - 1.0) * (2.0 / 3.0), one = side == 0u ? 1.0 : -1.0;
    return normalize(axis == 0u ? float3(one, a, b) : axis == 1u ? float3(a, one, b) : float3(a, b, one));
}
uint facing(float3 normal) {
    const float3 to = abs(normal);
    const uint axis = to.x >= to.y && to.x >= to.z ? 0u : to.y >= to.z ? 1u : 2u;
    const float along = axis == 0u ? normal.x : axis == 1u ? normal.y : normal.z;
    const float2 of = (axis == 0u ? normal.yz : axis == 1u ? normal.xz : normal.xy) / abs(along);
    const uint2 at = min(uint2((of * .5 + .5) * 3.0), 2u);
    return axis * 18u + (along < 0.0 ? 9u : 0u) + at.y * 3u + at.x;
}
// Which cell a place is in, moved by up to half a cell in any way by `aside` (0 to 1 each), so that no edge of a cell is seen in the noise.
uint cellOf(float3 at, uint facing, float edge, float3 aside) {
    const float wide = exp2(floor(log2(edge)));
    const int3 to = int3(floor(at / wide + aside));
    return seedOf(seedOf(uint(to.x), uint(to.y)), seedOf(uint(to.z), facing + 64u * uint(asuint(wide) >> 23))) & (kCells - 1u);
}
float2 discOf(float2 square) {
    const float2 to = 2.0 * square - 1.0;
    if (all(to == 0.0)) return 0.0;
    const bool wide = abs(to.x) > abs(to.y);
    const float r = wide ? to.x : to.y, turn = wide ? kLampPi / 4.0 * (to.y / to.x) : kLampPi / 2.0 - kLampPi / 4.0 * (to.x / to.y);
    return r * float2(cos(turn), sin(turn));
}
float2 squareOf(float2 disc) {
    const float r = length(disc);
    float turn = atan2(disc.y, disc.x) * (4.0 / kLampPi);  // in eighths of a turn
    if (turn < -1.0) turn += 8.0;
    const float2 to = turn < 1.0 ? float2(r, turn * r) : turn < 3.0 ? float2((2.0 - turn) * r, r) : turn < 5.0 ? float2(-r, (4.0 - turn) * r) : float2((turn - 6.0) * r, -r);
    return saturate(to * .5 + .5);
}
uint partOf(float2 square) {
    const uint2 at = min(uint2(square * float(kWaysAcross)), kWaysAcross - 1u);
    return at.y * kWaysAcross + at.x;
}
