// Where a lamp's map lies (sun_map.slang): over what both casts and can darken something in sight. The texels hold still in the
// scene and have one of a few sizes, so that a shadow's edge doesn't swim while the camera or a thing moves.
#include "scene_types.slang"
#include "sun_map.slang"
import palladion.gpu.push;

// sun_step.cpp's. Places are as a surface's vertices have them.
struct SunAsk {
    float4 across, up, back;      // the map's axes, and the way to the lamp
    float4 start[4], way[4];      // the lines of sight at the picture's corners, one after another round it
    float4 litLow, litHigh;       // the box round all that a lamp lights, as far as the processor knows it, and
    float4 castLow, castHigh;     // round what casts; turned inside out where it knows of none
    uint2 size;
    uint lamp, pad;
};
struct Fit {
    StepUniforms* step;
    SunAsk* ask;
    [MayBeNull] uint* reach;  // what vsSunReach found beside it: of each box the lowest and the highest corner (reachWord), 0 for nothing
    SunMap* to;
};
[[vk::push_constant]] ConstantBuffer<Fit> g;

float reached(uint word) { return (word >> 31) != 0u ? asfloat(word & 0x7fffffffu) : asfloat(~word); }
struct Box { float3 low, high; };
Box boxOf(float3 low, float3 high, uint at) {
    Box b = { low, high };
    if (g.reach == nullptr) return b;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        if (g.reach[at + k] != 0u) b.low[k] = min(b.low[k], -reached(g.reach[at + k]));
        if (g.reach[at + 3u + k] != 0u) b.high[k] = max(b.high[k], reached(g.reach[at + 3u + k]));
    }
    return b;
}

struct Seen { float2 low, high; };  // in the map's axes
void take(inout Seen s, float3 p) {
    const float2 at = float2(dot(g.ask->across.xyz, p), dot(g.ask->up.xyz, p));
    s.low = min(s.low, at), s.high = max(s.high, at);
}
// What of the line p + t d, t from `t.x` to `t.y`, lies where n p >= w.
void cut(inout float2 t, float3 n, float w, float3 p, float3 d) {
    const float at = dot(n, p) - w, by = dot(n, d);
    if (by > 0.0) t.x = max(t.x, -at / by);
    else if (by < 0.0) t.y = min(t.y, -at / by);
    else if (at < 0.0) t.y = -1e30;
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csSunFit() {
    SunAsk* ask = g.ask;
    SunMap to;
    to.view = g.step[0];
    to.size = float2(ask->size), to.texel = 1.0, to.slack = 0.0, to.lamp = 0u;
    to.pad = { 0u, 0u, 0u };
    const Box lit = boxOf(ask->litLow.xyz, ask->litHigh.xyz, 0u), cast = boxOf(ask->castLow.xyz, ask->castHigh.xyz, 6u);
    Seen seen = { float2(1e30), float2(-1e30) };
    if (all(lit.low <= lit.high) && all(cast.low <= cast.high)) {
        // The corners of what is both in sight and in the box lie on an edge of one of the two.
        const float3 room = 1e-5 * (lit.high - lit.low) + 1e-6;
        const float3 low = lit.low - room, high = lit.high + room;
        for (uint i = 0; i < 4; ++i) {
            float2 t = float2(0.0, 1e30);
            [ForceUnroll] for (uint k = 0; k < 3; ++k) {
                float3 n = 0.0;
                n[k] = 1.0;
                cut(t, n, low[k], ask->start[i].xyz, ask->way[i].xyz), cut(t, -n, -high[k], ask->start[i].xyz, ask->way[i].xyz);
            }
            if (t.x > t.y) continue;
            take(seen, ask->start[i].xyz + t.x * ask->way[i].xyz), take(seen, ask->start[i].xyz + t.y * ask->way[i].xyz);
        }
        float3 inside = 0.0;
        for (uint i = 0; i < 4; ++i) inside += 0.25 * (ask->start[i].xyz + ask->way[i].xyz);
        float4 side[4];
        for (uint i = 0; i < 4; ++i) {
            const uint j = (i + 1u) & 3u;
            const float3 p = ask->start[i].xyz;
            float3 n = cross(ask->way[i].xyz, ask->start[j].xyz + ask->way[j].xyz - p);
            if (dot(n, inside - p) < 0.0) n = -n;
            side[i] = float4(n, dot(n, p));
        }
        for (uint e = 0; e < 12u; ++e) {
            const uint axis = e >> 2, u = (axis + 1u) % 3u, v = (axis + 2u) % 3u;
            float3 p = low, d = 0.0;
            p[u] = (e & 1u) != 0u ? high[u] : low[u], p[v] = (e & 2u) != 0u ? high[v] : low[v];
            d[axis] = high[axis] - low[axis];
            float2 t = float2(0.0, 1.0);
            [ForceUnroll] for (uint i = 0; i < 4; ++i) cut(t, side[i].xyz, side[i].w, p, d);
            if (t.x > t.y) continue;
            take(seen, p + t.x * d), take(seen, p + t.y * d);
        }
        Seen all_ = { float2(1e30), float2(-1e30) };
        float2 deep = float2(1e30, -1e30);
        for (uint c = 0; c < 8u; ++c) {
            const float3 p = select(bool3((c & 1u) != 0u, (c & 2u) != 0u, (c & 4u) != 0u), cast.high, cast.low);
            take(all_, p);
            const float z = dot(ask->back.xyz, p);
            deep = float2(min(deep.x, z), max(deep.y, z));
        }
        seen.low = max(seen.low, all_.low), seen.high = min(seen.high, all_.high);
        const float2 wide = seen.high - seen.low;
        if (all(wide > 0.0) && all(wide < 1e20)) {
            const float2 room2 = to.size - 12.0;
            const float s = exp2(ceil(log2(max(wide.x / room2.x, wide.y / room2.y)) * 4.0) * 0.25);
            const float2 middle = round(0.5 * (seen.low + seen.high) / s) * s;
            const float2 by = 2.0 / (s * to.size);
            const float far = max(deep.y - deep.x, s), down = 0.98 / far;
            const float3 x = ask->across.xyz * by.x, y = ask->up.xyz * by.y, z = ask->back.xyz * down;
            [ForceUnroll] for (uint k = 0; k < 3; ++k) to.view.toClip[k] = float4(x[k], y[k], z[k], 0.0);
            to.view.toClip[3] = float4(-middle * by, 0.01 - deep.x * down, 1.0);
            to.view.size = uint4(ask->size, to.view.size.zw);
            to.texel = s, to.slack = s * down, to.lamp = ask->lamp;
        }
    }
    g.to[0] = to;
}
