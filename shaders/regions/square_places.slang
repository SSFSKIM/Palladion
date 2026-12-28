#pragma once
// A square of 16x16 pixels by a group of 256 threads: each has a pixel, and looks at it as one light. The pixels whose places have to
// be looked at one by one, few and near each other, are left for after that, and then place by place shared out among all of
// the group: where a thread takes its own pixel's four, all that go on with it wait.
static const uint kSquare = 16u;
interface ISquare {
    int pixel(uint2 at, out Parts light);                // DONE; ONE where `light` is the pixel's; or APART where that is left
    Parts place(uint2 at, uint j, out float share);      // place j's, and what it counts for (place_picture.slang's shareOf)
    float4 front(uint2 at);  // placePicture's
    void join(uint2 at, float3 picture);
}
static const int DONE = 0, ONE = 1, APART = 2;
groupshared uint squareLeft, squarePixels[kSquare * kSquare / 2u];
groupshared float3 squarePlaces[kSquare * kSquare];
// Round 0 is the pixels', each one after it that of 64 of those that are left: in one loop, so that there is one copy of the view.
void bySquare<S : ISquare>(S s, uint2 at, uint i) {
    static const uint kThreads = kSquare * kSquare;
    if (i == 0u) squareLeft = 0u;
    if (i < kThreads / 2u) squarePixels[i] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint left = 0u;
    [loop] for (uint round = 0u; round == 0u || (round - 1u) * (kThreads / 4u) < left; ++round) {
        const uint n = (round - 1u) * (kThreads / 4u) + (i >> 2u), word = squarePixels[min(n, kThreads - 1u) >> 1u] >> (16u * (n & 1u));
        uint2 pixel = at;
        float share = 1.0;
        int is = DONE;
        Parts light = { float4(0), float4(0) };
        if (round == 0u) is = s.pixel(at, light);
        else if (n < left) {
            pixel = uint2(word & 0xffu, word >> 8u & 0xffu);
            light = s.place(pixel, i & 3u, share);
            is = ONE;
        }
        float3 picture = float3(0);
        if (is == ONE && share > 0.0) picture = share * placePicture(light, 1.0, s.front(pixel));
        if (round == 0u) {
            if (is == ONE) s.join(at, picture);
            if (is == APART) {
                uint k;
                InterlockedAdd(squareLeft, 1u, k);
                InterlockedOr(squarePixels[k >> 1u], (at.y << 8u | at.x) << (16u * (k & 1u)));
            }
        } else squarePlaces[i] = picture;
        GroupMemoryBarrierWithGroupSync();
        if (round == 0u) left = squareLeft;
        else if (is == ONE && (i & 3u) == 0u) s.join(pixel, ((squarePlaces[i] + squarePlaces[i + 1u]) + squarePlaces[i + 2u]) + squarePlaces[i + 3u]);
        GroupMemoryBarrierWithGroupSync();
    }
}
