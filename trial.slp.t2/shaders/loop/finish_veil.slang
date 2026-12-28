// The veil's own passes (finish.h, "The veil"); its light comes onto their grids by finish_spread.slang's csSplat and csDown.
//
//   csVeilWide    all that is wider than a cell of its coarse grid
//   csVeil        the rest of it on its own grid, and both together
#include "palladion/look_light.slang"
#include "finish_grids.slang"
#include "../tier1/half16.slang"

#define gVeil (*(Veil*)g.spread)

// Which cells of the coarse grid have light, a bit each: few of them do, and only those are asked.
static const uint MASK_WORDS = 2400u;  // of a picture 16384 px on a side
groupshared uint lit[MASK_WORDS];

[shader("compute")]
[numthreads(8, 8, 1)]
void csVeilWide(uint3 t : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const int2 has = int2(padded(gVeil.grid[1]));
    const uint across = uint(has.x + 31) / 32u, all = uint(has.x * has.y);
    for (uint w = lane; w < MASK_WORDS; w += 64u) lit[w] = 0u;
    GroupMemoryBarrierWithGroupSync();
    for (uint c = lane; c < all; c += 64u) {
        const uint2 at = uint2(c % uint(has.x), c / uint(has.x));
        const uint word = at.y * across + at.x / 32u;
        if (word < MASK_WORDS && any(g.input.Load(int3(int2(at), 0)).rgb != 0.0)) InterlockedOr(lit[word], 1u << (at.x & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(int2(t.xy) >= has)) return;
    // Directions from the eye, so that the angles are the lens's own whatever it takes in.
    const float cell = float(gVeil.cell * 4u), per = gVeil.perPixel;
    const float2 first = ((0.5 - float(PAD)) * cell - 0.5 * float2(gVeil.extent)) * per;
    const float3 here = normalize(float3(first + float2(t.xy) * cell * per, 1.0));
    const float area = cell * per * cell * per;
    float3 sum = float3(0.0);
    for (uint word = 0u; word < min(uint(has.y) * across, MASK_WORDS); ++word)
        for (uint left = lit[word]; left != 0u; left &= left - 1u) {
            const int2 at = int2(int(word % across * 32u + firstbitlow(left)), int(word / across));
            const float3 light = g.input.Load(int3(at, 0)).rgb;
            const float3 to = float3(first + float2(at) * cell * per, 1.0);
            const float one = rsqrt(dot(to, to));
            const float3 off = to * one - here;
            const float chord = dot(off, off);
            const float angle = chord * (1.0 + chord * (1.0 / 12.0 + chord * (1.0 / 90.0))) * (57.29577951 * 57.29577951);  // squared, degrees
            float k = gVeil.rest;
            for (uint i = 0; i < VEIL_WIDE; ++i) k += gVeil.wide[i].y * exp2(-gVeil.wide[i].x * angle);
            sum += light * (k * area * one * one * one);
        }
    g.output[t.xy] = kept(float4(sum, 1.0));
}

// The two narrow widths go across and then down within a group, which has its cells and those round them.
static const int VEIL_REACH = 9, VEIL_SIDE = 8 + 2 * VEIL_REACH;
groupshared uint2 veilCells[VEIL_SIDE * VEIL_SIDE];  // as halves, which the grid holds: Metal gives a group 32 KiB for all of a module's
float3 veilCell(int at) { return float3(unpackHalf2(veilCells[at].x), unpackHalf2(veilCells[at].y).x); }
groupshared float3 veilAcross[2][8 * VEIL_SIDE];

[shader("compute")]
[numthreads(8, 8, 1)]
void csVeil(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 in_ : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const int2 has = int2(padded(gVeil.grid[0])), corner = int2(group.xy) * 8 - VEIL_REACH;
    const int reach = min(int(gVeil.narrow.reach), VEIL_REACH);
    for (int c = int(lane); c < VEIL_SIDE * VEIL_SIDE; c += 64) {
        const int2 at = corner + int2(c % VEIL_SIDE, c / VEIL_SIDE);
        const float3 light = all(at >= 0) && all(at < has) ? g.input.Load(int3(at, 0)).rgb : float3(0.0);
        veilCells[c] = uint2(packHalf2(light.r, light.g), packHalf2(light.b, 0.0));
    }
    GroupMemoryBarrierWithGroupSync();
    for (int r = int(lane); r < 8 * VEIL_SIDE; r += 64) {
        const int at = r / 8 * VEIL_SIDE + VEIL_REACH + r % 8;
        float3 one = float3(0.0), two = float3(0.0);
        for (int i = -reach; i <= reach; ++i) {
            const float3 light = veilCell(at + i);
            one += gVeil.narrow.at[abs(i)].x * light;
            two += gVeil.narrow.at[abs(i)].y * light;
        }
        veilAcross[0][r] = one;
        veilAcross[1][r] = two;
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(int2(t.xy) >= has)) return;
    float3 sum = float3(0.0);
    for (int j = -reach; j <= reach; ++j) {
        const int at = (int(in_.y) + VEIL_REACH + j) * 8 + int(in_.x);
        sum += gVeil.narrow.at[abs(j)].x * veilAcross[0][at] + gVeil.narrow.at[abs(j)].y * veilAcross[1][at];
    }
    float3 veil = gVeil.amount * (sum + readUp(g.wide, gVeil.grid[1], int2(t.xy) - PAD, 4.0).rgb);
    if (gVeil.look != 0u) veil = lookLight(gVeil.look - 1u, srgbInScene(veil));
    g.output[t.xy] = kept(float4(veil, 1.0));
}

