// The light that copies of flat pictures send (cpp's crowd.h): each copy's at its middle, which all of it takes, as it stands at
// both ends of each slice of the shutter. So one that turns under a lamp goes from its one light to its other as it does in a
// film, and does not keep that of one moment.
#define VIEW_LIT_THROUGH
#include "scene_types.slang"
#include "triangles.slang"
#include "lamps_of.slang"
#include "crowd.h.slang"
struct CrowdLit {
    Lit lit;                // first, as Metal takes no address of a member: lamps_of.slang's, of no surfaces: its `shares` says which of the next is a lamp's
    uint* shares[8];        // engine.placed_light's of each group of lamps: two words a copy that is seen
    StepUniforms* step;
    uint room, pad;         // copies in each of those
};
struct Push {
    CrowdHead* head;
    float* copies;
    uint* seen;             // of each copy a place in `copies` that has it
    uint* light;            // crowdLightAt
    CrowdLit* of;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;

struct ComesToCopy : IArriving {
    uint copy;
    float share(uint lamp) {
        const uint place = sharesPlace((Lit*)gPush.of, lamp);
        if (place == 0u || copy >= gPush.of->room) return 1.0;
        const uint j = (place - 1u) % 3u;
        return float(gPush.of->shares[(place - 1u) / 3u][2u * copy + (j >> 1)] >> (16u * (j & 1u)) & 65535u) * (1.0 / 65535.0);
    }
    Round around(Lit* lit, float up) { return allArrives(up); }  // what stands round it is not asked of the sky
}
float largest(float3 v) { return max(max(v.x, v.y), max(v.z, 0.0)); }

[numthreads(64, 1, 1)]
void crowdLight(uint3 id : SV_DispatchThreadID) {
    const uint copy = id.x + 65536u * id.y;
    const CrowdHead head = *gPush.head;
    if (copy >= crowdFound(gPush.head)->seen) return;
    const uint at = gPush.seen[copy];
    float* look = gPush.copies + at * crowdStride(head.poses) + 9 * head.poses;
    const uint which = asuint(look[4]);
    CrowdWear* wear = crowdWears(gPush.head) + (which & ~kCrowdShown);
    const uint flags = wear->flags;
    const float3 tint = float3At(look), gives = float3At(look + 8);
    float3 by[kCrowdPoses], beside[kCrowdPoses];
    const uint thing = wear->draw;
    // What a surface sends goes straight with its colour, but for a metal's, whose colour is in all of it: so it is asked at the
    // copy's own, which an image's is near.
    float3 colour = lookTurnsAtPixel(flags) ? toLight(tint) : tint;
    colour = select(colour > 1e-3, colour, 1.0);
    const ComesToCopy comes = { copy };
    for (uint k = 0; k < head.poses; ++k) {
        by[k] = 1.0, beside[k] = 0.0;
        if ((which & kCrowdShown) != 0) continue;
        const Leaf l = leafAt(gPush.copies, head.poses, at, k);
        const float3 middle = l.corner + 0.5 * (l.across + l.up);
        float3 n = cross(l.across, l.up);
        if (dot(n, middle) > 0) n = -n;  // the side that is seen
        const float3 world = float3(dot(head.scene[0], float4(middle, 1)), dot(head.scene[1], float4(middle, 1)), dot(head.scene[2], float4(middle, 1)));
        n = float3(dot(head.scene[0].xyz, n), dot(head.scene[1].xyz, n), dot(head.scene[2].xyz, n));
        const float large = dot(n, n);
        if (large > 0) n /= sqrt(large);
        else n = float3(0, 0, 1);
        StepUniforms* step = gPush.of->step;
        const float3 toEye = step->camPos.w > 0.5 ? normalize(step->camPos.xyz - world) : step->camBack.xyz;
        Lit* lit = (Lit*)gPush.of;
        beside[k] = litLight(lit, metalRough(0.0, look[7], look[11], 0.0, world, n, toEye), n, step->env.rgb, 1.0, thing, comes);
        by[k] = (litLight(lit, metalRough(colour, look[7], look[11], 0.0, world, n, toEye), n, step->env.rgb, 1.0, thing, comes) - beside[k]) / colour;
        if ((flags & (kCrowdSame | kCrowdGlow)) == 0) beside[k] += gives;
    }
    float most = 0;
    for (uint s = 0; s < head.slices; ++s) {
        const uint next = min(s + 1, head.poses - 1);
        const float3 a = clamp(0.5 * (by[s] + by[next]), 0.0, 65504.0), b = clamp(0.5 * (beside[s] + beside[next]), 0.0, 65504.0);
        most = max(most, largest(a) * largest(tint) + largest(b));  // turned into light no channel of a colour is more than its largest
        const uint3 x = f32tof16(a), y = f32tof16(b);
        uint* to = crowdLightAt(gPush.light, head.slices, copy, s);
        to[0] = x.x | x.y << 16, to[1] = x.z | y.x << 16, to[2] = y.y | y.z << 16;
    }
    if ((flags & (kCrowdSame | kCrowdGlow)) != 0) most += largest(gives);
    InterlockedMax(gPush.light[0], asuint(min(most, 65504.0)));
}
