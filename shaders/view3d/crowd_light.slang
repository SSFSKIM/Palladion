// The light that copies of flat pictures send (cpp's crowd.h): each copy's at its middle, which all of it takes, at each of its poses,
// between which it goes evenly. So one that turns under a lamp goes from its one light to its other as it does in a film,
// and does not keep that of one moment.
#define VIEW_LIT_THROUGH
#include "scene_types.slang"
#include "triangles.slang"
#include "lamps_of.slang"
#include "crowd.h.slang"
struct CrowdLit {
    uint* shares[8];        // engine.placed_light's of each group of lamps: two words a copy that is seen
    StepUniforms* step;
    uint room, pad;         // copies in each of those
};
struct Push {
    CrowdHead* head;
    float* copies;
    uint* seen;             // of each copy a place in `copies` that has it
    uint* light;            // crowdLightAt
    uint* lit;              // lamps_of.slang's Lit, of no surfaces: its `shares` says which of the next is a lamp's
    CrowdLit* of;           // after it
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
Lit* litBy() { return (Lit*)gPush.lit; }

struct ComesToCopy : IArriving {
    uint copy;
    uint2 lamps() { return ~0u; }
    float2 share(uint lamp) {  // of its middle, for what it scatters and what it mirrors
        const uint place = sharesPlace(litBy(), lamp);
        if (place == 0u || copy >= gPush.of->room) return 1.0;
        const uint j = (place - 1u) % 3u;
        return float(gPush.of->shares[(place - 1u) / 3u][2u * copy + (j >> 1)] >> (16u * (j & 1u)) & 65535u) * (1.0 / 65535.0);
    }
    bool own(out float3 normal) { normal = 0.0; return false; }  // none leans
    Round around(Lit* lit, float up) { return allArrives(up); }  // what stands round it is not asked of the sky
    float4 mirrored(Lit* lit) { return 0.0; }
}
float largest(float3 v) { return max(max(v.x, v.y), max(v.z, 0.0)); }

// What its colour is times to be the light that it sends as it stands so, and what it sends besides.
void lightOf(Leaf l, float* look, float3 colour, uint thing, float specular, ComesToCopy comes, out float3 by, out float3 beside) {
    CrowdHead* head = gPush.head;
    const float3 middle = l.corner + 0.5 * (l.across + l.up);
    float3 n = cross(l.across, l.up);
    if (dot(n, middle) > 0) n = -n;  // the side that is seen
    const float3 world = float3(dot(head->scene[0], float4(middle, 1)), dot(head->scene[1], float4(middle, 1)), dot(head->scene[2], float4(middle, 1)));
    n = float3(dot(head->scene[0].xyz, n), dot(head->scene[1].xyz, n), dot(head->scene[2].xyz, n));
    const float large = dot(n, n);
    if (large > 0) n /= sqrt(large);
    else n = float3(0, 0, 1);
    StepUniforms* step = gPush.of->step;
    const float3 toEye = step->camPos.w > 0.5 ? normalize(step->camPos.xyz - world) : step->camBack.xyz;
    beside = litLight(litBy(), metalRough(0.0, look[7], look[11], 0.0, world, n, toEye, specular), n, step->env.rgb, 1.0, thing, comes);
    by = (litLight(litBy(), metalRough(colour, look[7], look[11], 0.0, world, n, toEye, specular), n, step->env.rgb, 1.0, thing, comes) - beside) / colour;
}
Leaf between(Leaf a, Leaf b, float f) {
    const Leaf l = { lerp(a.corner, b.corner, f), lerp(a.across, b.across, f), lerp(a.up, b.up, f) };
    return l;
}
// The cosine of how far it turns from one pose to the next.
float turnOf(Leaf a, Leaf b) {
    const float3 na = cross(a.across, a.up), nb = cross(b.across, b.up);
    return dot(na, nb) / max(sqrt(dot(na, na) * dot(nb, nb)), 1e-30);
}
// Leaves it, and says how much light of `tint` comes to at most: turned into light no channel of a colour is more than its largest.
float sent(uint* to, float3 by, float3 beside, float3 tint) {
    const float3 a = clamp(by, 0.0, 65504.0), b = clamp(beside, 0.0, 65504.0);
    to[0] = packHalf2(a.x, a.y), to[1] = packHalf2(a.z, b.x), to[2] = packHalf2(b.y, b.z);
    return largest(a) * largest(tint) + largest(b);
}

[numthreads(64, 1, 1)]
void crowdLight(uint3 id : SV_DispatchThreadID) {
    const uint copy = id.x + 65536u * id.y;
    const CrowdHead head = *gPush.head;
    if (copy >= crowdFound(gPush.head)->seen) return;
    const uint at = gPush.seen[copy];
    float* look = gPush.copies + at * crowdStride(head.poses) + 9 * head.poses;
    const uint which = asuint(look[4]);
    CrowdWear* wear = crowdWears(gPush.head) + crowdDrawOf(which);
    const uint flags = wear->flags;
    const float3 tint = float3At(look), gives = float3At(look + 8);
    const uint thing = wear->draw;
    // What a surface sends goes straight with its colour, but for a metal's, whose colour is in all of it: so it is asked at the
    // copy's own, which an image's is near.
    float3 colour = lookTurnsAtPixel(flags) ? toLight(tint) : tint;
    colour = select(colour > 1e-3, colour, 1.0);
    const ComesToCopy comes = { copy };
    const bool isShown = (which & kCrowdShown) != 0;
    const bool apart = (flags & (kCrowdSame | kCrowdGlow)) != 0;  // what it gives off has a picture
    // What an author's shader sends is known by its texels alone: as bright as the light on a sunlit white thing about.
    float most = (flags & kCrowdPainted) != 0 ? 16.0 : isShown ? largest(tint) : 0.0;
    if ((flags & kCrowdOpaque) != 0) {
        if (!isShown) {
            float turns = 1.0;
            for (uint k = 0; k < head.slices; ++k) turns = min(turns, turnOf(leafAt(gPush.copies, head.poses, at, k), leafAfter(gPush.copies, head.poses, at, k)));
            // A glint of a rather smooth one lies within a tenth of a radian: a part is a sixteenth, or as short as there is room for.
            const uint parts = min(turns > 0.998 ? 1u : turns > 0.992 ? 2u : turns > 0.968 ? 4u : 8u, head.cardLight);
            uint* to = crowdCardLight(gPush.head, gPush.light, copy);
            *to++ = parts;
            [loop] for (uint n = 0; n <= head.slices * parts; ++n) {
                const uint k = min(n / parts, head.slices - 1u);
                float3 one, more;
                lightOf(between(leafAt(gPush.copies, head.poses, at, k), leafAfter(gPush.copies, head.poses, at, k), float(n - k * parts) / float(parts)), look, colour, thing, wear->specular, comes, one, more);
                most = max(most, sent(to + kCrowdLightEach * n, one, apart ? more : more + gives, tint));
            }
        }
        InterlockedMax(gPush.light[0], asuint(min(apart ? most + largest(gives) : most, 65504.0)));
        return;
    }
    float3 by[kCrowdPoses], beside[kCrowdPoses];
    float weight[kCrowdPoses];
    [ForceUnroll] for (uint k = 0; k < kCrowdPoses; ++k) by[k] = isShown ? 1.0 : 0.0, beside[k] = 0.0, weight[k] = 0.0;
    // One that turns far within a slice, whose light may come and go between its poses, is asked in between too: a pose has the mean
    // of what lies about it, by how near, so that a glint counts for as long as it lasts. Each side of it has its own light.
    for (uint k = 0; !isShown && k < head.poses; ++k) {
        const uint next = min(k + 1, head.poses - 1);
        const Leaf a = leafAt(gPush.copies, head.poses, at, k), b = next == k ? a : leafAfter(gPush.copies, head.poses, at, k);
        const float turns = turnOf(a, b);
        const uint parts = turns > 0.99 ? 1u : turns > 0.9 ? 2u : 4u;
        const bool same = areaOf(a) * areaOf(b) >= 0.0;
        for (uint j = 0; j < parts; ++j) {
            const float f = float(j) / float(parts);
            const Leaf l = between(a, b, f);
            float3 one, more;
            lightOf(l, look, colour, thing, wear->specular, comes, one, more);
            // By how large it is in the picture then: what flashes up as it is seen from its edge is a thin line.
            const float mine = areaOf(l), late = same ? f : mine * areaOf(a) >= 0.0 ? 0.0 : 1.0, large = abs(mine) + 1e-12;
            by[k] += (1.0 - late) * large * one, beside[k] += (1.0 - late) * large * more, weight[k] += (1.0 - late) * large;
            by[next] += late * large * one, beside[next] += late * large * more, weight[next] += late * large;
        }
    }
    for (uint k = 0; k < head.poses; ++k) {
        if (weight[k] > 0.0) by[k] /= weight[k], beside[k] /= weight[k];
        if (!isShown && !apart) beside[k] += gives;
        most = max(most, sent(crowdLightAt(gPush.light, head.poses, copy, k), by[k], beside[k], tint));
    }
    if (apart) most += largest(gives);
    InterlockedMax(gPush.light[0], asuint(min(most, 65504.0)));
}
