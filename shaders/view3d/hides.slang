// What stands before a lamp that a polished surface mirrors: told by how far off its own rays met things (mirror.slang), read where the
// lamp's light is added (lamps_of.slang). Those distances fall into two parts where the gap between them is widest: a word holds the
// farthest of the near part and the nearest of the far one, 12 bits each; how many the first are of all, 5; and what the see-through
// things on the way let by, 3, from 1 on. 0: nothing is known.
#pragma once
static const float kNoneFar = 1e6;  // what a ray meets past this is nothing
// 2^-10 to 2^20 metres, half a hundredth a step.
uint farCode(float far) { return far >= kNoneFar ? 4095u : uint(clamp((log2(max(far, 1e-6)) + 10.0) * (4095.0 / 30.0), 0.0, 4094.0)); }
struct Standing {
    uint at[8];  // farCode, the least first
    uint count;
    float lets;
    [mutating] void met(float far, float before) {
        const uint code = farCode(far);
        uint k = min(count, 7u);
        for (; k > 0u && at[k - 1u] > code; --k) at[k] = at[k - 1u];
        at[k] = code, count = min(count + 1u, 8u), lets += before;
    }
    uint told() {
        if (count == 0u) return 0u;
        uint most = 0u, last = 0u;
        for (uint k = 0u; k + 1u < count; ++k)
            if (at[k + 1u] - at[k] >= most) most = at[k + 1u] - at[k], last = k + 1u;
        const uint near = last == 0u ? 0u : at[last - 1u], far = at[last];
        return near | far << 12 | uint(31.0 * float(last) / float(count) + .5) << 24 | uint(1.5 + 6.0 * saturate(lets / float(count))) << 29;
    }
};
Standing noneStands() {
    Standing o;
    for (uint k = 0u; k < 8u; ++k) o.at[k] = 0u;
    o.count = 0u, o.lets = 0.0;
    return o;
}
// How much comes of a light so far off, by that word. What meets a ray a hundredth or two before the lamp is what the lamp is on.
float past(uint word, float far) {
    const float at = float(farCode(far)) - 6.0, near = float(word & 4095u), beyond = float(word >> 12 & 4095u);
    const float hidden = beyond >= 4095.0 || at < beyond ? float(word >> 24 & 31u) * (1.0 / 31.0) * saturate((at - near) * .25) : 1.0;
    return (1.0 - hidden) * float((word >> 29) - 1u) * (1.0 / 6.0);
}
// How far off a lamp is where a mirror at `from` that sends the eye along `way` has it, or its place next to that.
float farOff(Lamp lamp, float3 from, float3 way) {
    if (lamp.kind == kLampRectangle) {
        const float3 to = lamp.at - from, facing = cross(lamp.x, lamp.y);
        const float along = dot(way, facing), far = dot(to, facing) / (abs(along) < 1e-12 ? 1e-12 : along);
        const float3 on = (far > 0.0 ? way * far : to) - to;
        return length(to + lamp.x * clamp(dot(on, lamp.x) / max(dot(lamp.x, lamp.x), 1e-20), -1.0, 1.0) + lamp.y * clamp(dot(on, lamp.y) / max(dot(lamp.y, lamp.y), 1e-20), -1.0, 1.0));
    }
    return lamp.kind == kLampSphere ? max(distance(lamp.at, from) - lamp.size, 1e-3) : kNoneFar;
}
