import palladion.shader;

// A value in 0 to 1 for each cell round `at`, mixed across them.
float cells(float2 at, uint seed) {
    const int2 cell = int2(floor(at));
    const float2 f = at - float2(cell);
    const float low = lerp(random(seed, 0, int3(cell, 0)), random(seed, 0, int3(cell + int2(1, 0), 0)), f.x);
    const float high = lerp(random(seed, 0, int3(cell + int2(0, 1), 0)), random(seed, 0, int3(cell + 1, 0)), f.x);
    return lerp(low, high, f.y);
}
