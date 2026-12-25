// The coarse layer of a frame's copies of flat pictures (crowd.h.slang), before a place: for the copies that are drawn sharp
// and for what lies behind all of them.
#pragma once
#include "crowd.h.slang"
// What the coarse copies nearer than `distance` show at `at`, px of the frame, and what they cover. 
float4 crowdLow(CrowdHead* head, DescriptorHandle<Texture2D<float4>> sums, float2 at, float distance) {
    const CrowdFound* found = crowdFound(head);
    // How many levels are wholly nearer.
    uint before = 0;
    [ForceUnroll] for (uint half = kCrowdLevels / 2; half > 0; half /= 2)
        if (found->levels[before + half - 1].y < distance) before += half;
    if (found->levels[before].y < distance) ++before;
    const uint across = head->lowBeside.x;
    const float2 low = clamp(at / float(head->coarse), 0.5, float2(head->low) - 0.5), size = float2(head->low * head->lowBeside);
    float4 near = 0.0;
    if (before > 0) near = sums.SampleLevel(head->between, (low + float2(head->low * uint2((before - 1) % across, (before - 1) / across))) / size, 0);
    if (before == kCrowdLevels) return near;
    // Within a level its copies are taken as spread evenly.
    const float2 l = found->levels[before];
    const float share = saturate((distance - l.x) / max(l.y - l.x, 1e-6 * l.y));
    if (share <= 0.0) return near;
    return lerp(near, sums.SampleLevel(head->between, (low + float2(head->low * uint2(before % across, before / across))) / size, 0), share);
}
