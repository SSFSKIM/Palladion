// Where copies of flat pictures ask for their light (view3d/crowd.h): each at its middle in the middle of the shutter, in the
// order in which they are seen.
#include "../view3d/crowd.h.slang"
#include "../view3d/surfaces.slang"
#include "light_places.slang"
struct Push {
    CrowdHead* head;
    float* copies;
    uint* seen;
    LightPlaces* places;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;

[numthreads(1, 1, 1)]
void csCrowdHead() {
    CrowdFound* found = crowdFound(gPush.head);
    gPush.places->groups = found->lit.xyz, gPush.places->count = found->seen;
}
[numthreads(64, 1, 1)]
void csCrowdPlaces(uint3 id : SV_DispatchThreadID) {
    const uint copy = id.x + 64u * kPlaceRow * id.y;
    const CrowdHead head = *gPush.head;
    if (copy >= crowdFound(gPush.head)->seen) return;
    const Leaf l = leafAt(gPush.copies, head.poses, gPush.seen[copy], head.poses / 2);
    const float3 middle = l.corner + 0.5 * (l.across + l.up);
    float3 n = cross(l.across, l.up);
    n = dot(n, n) > 0 ? normalize(n) : float3(0, 0, 1);
    LightPlace p = {};
    p.at = float3(dot(head.scene[0], float4(middle, 1)), dot(head.scene[1], float4(middle, 1)), dot(head.scene[2], float4(middle, 1)));
    p.normal = octahedral(normalize(float3(dot(head.scene[0].xyz, n), dot(head.scene[1].xyz, n), dot(head.scene[2].xyz, n))), 16);
    p.clear = 1e-3 * max(length(l.across), length(l.up));  // it itself lies in the plane that they start beside
    ((LightPlace*)(uint64_t(gPush.places) + 32))[copy] = p;  // LightPlaces::first
}
