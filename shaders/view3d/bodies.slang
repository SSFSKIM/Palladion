// The clouds of a frame, walked through for the views that read what lies before their things (body.slang): a group for each
// tile of 8 x 8 lines of sight that may meet one, and for the tiles around those one that says there is nothing.
#include "body.slang"
#include "cloud.slang"

struct WalkHead {
    float3 eye; uint perspective;
    float3 across; uint clouds;  // from a line of sight's place in the picture, -1 to 1 and up
    float3 up; uint tilesAcross;
    float3 ahead; uint tiles;    // of the whole picture; and then the list of those that are walked
    float2 scale, first;         // a texel's middle to that place
    BodyRange range;
    uint2 size;                  // texels
    uint walked;                 // of the list, the first; those after them are nothing
    uint cloudsAt;               // words from here
    uint pad0, pad1;
};
struct Push {
    WalkHead* head;
    uint* places;
    uint first, pad;             // of the list
    float2 one;                  // CloudShapes'
    DescriptorHandle<Texture2D<float2>> grids;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<WTexture2D<float4>> whole;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kPerRow = 64u;  // groups in a row; bodies.cpp

// A line of sight: at the distance s along the view it is at from + s * way.
struct Sight { float3 from, way; float metres; };
Sight sightOf(WalkHead* h, uint2 texel) {
    const float2 q = float2(texel) * h->scale + h->first;
    const float3 side = h->across * q.x + h->up * q.y;
    Sight o;
    o.from = h->eye, o.way = h->ahead;
    if (h->perspective != 0u) o.way += side;
    else o.from += side;
    o.metres = length(o.way);
    return o;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csWalkBodies(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID) {
    WalkHead* h = g.head;
    const uint slot = g.first + gid.y * kPerRow + gid.x;
    const uint tile = ((uint*)(h + 1))[slot];
    if (tile == 0xffffffffu) return;
    const uint2 texel = uint2(tile % h->tilesAcross, tile / h->tilesAcross) * BODY_SIDE + tid.xy;
    if (slot >= h->walked) {
        if (all(texel < h->size)) g.whole.Store(texel, float4(0));
        return;
    }
    if (all(tid.xy == 0u)) g.places[tile] = slot;
    if (any(texel >= h->size)) return;
    const Sight sight = sightOf(h, texel);
    const CloudShapes shapes = {g.one, g.grids, g.linear};
    Cloud* clouds = (Cloud*)((uint*)h + h->cloudsAt);

    // Where it goes through the grids.
    float s = 1e30, end = 0.0;
    uint met = 0u;
    for (uint k = 0u; k < h->clouds; ++k) {
        const Cloud c = clouds[k];
        const float3 p = float3(dot(c.own[0], float4(sight.from, 1.0)), dot(c.own[1], float4(sight.from, 1.0)), dot(c.own[2], float4(sight.from, 1.0)));
        float3 d = float3(dot(c.own[0].xyz, sight.way), dot(c.own[1].xyz, sight.way), dot(c.own[2].xyz, sight.way));
        d = select(abs(d) < 1e-20, 1e-20, d);
        const float3 a = -p / d, b = (float3(c.cells) - p) / d;
        const float3 lo = min(a, b), hi = max(a, b);
        const float in = max(max(lo.x, max(lo.y, lo.z)), 0.0), out = min(hi.x, min(hi.y, hi.z));
        if (in < out) met |= 1u << k, s = min(s, in), end = max(end, out);
    }
    float4 grown = float4(0);
    BodyWalk<10> walk;
    walk.begin(min(s, 1e30));
    bool begun = false, gap = false;
    float left = 1.0;
    for (uint step = 0u; step < 1024u && s < end && left > 0.0; ++step) {
        // How thick each cloud is here, and how far it is to the next thing.
        float thick = 0.0, on = 1e30, fine = 1e30;
        float3 light = float3(0);
        for (uint todo = met; todo != 0u; todo &= todo - 1u) {
            const Cloud c = clouds[firstbitlow(todo)];
            const float3 d = float3(dot(c.own[0].xyz, sight.way), dot(c.own[1].xyz, sight.way), dot(c.own[2].xyz, sight.way));
            const float cell = 1.0 / length(d);  // how far a cell is, along the view
            const float4 p = float4(sight.from + (s + 0.5 * cell) * sight.way, 1.0);
            const float2 there = shapes.at(c, float3(dot(c.own[0], p), dot(c.own[1], p), dot(c.own[2], p)));
            fine = min(fine, cell);
            on = min(on, max(there.y - 1.0, 0.0) * cell);
            const float t = there.x * c.thick * sight.metres;
            thick += t, light += t * c.colour;
        }
        if (!(thick > 0.0)) {
            s += max(on, fine), gap = begun;
            continue;
        }
        if (!begun) walk.begin(s), begun = true;
        else if (gap) walk.met(s, grown);
        gap = false;
        const float through = exp(-thick * fine);
        grown.rgb += left * (1.0 - through) * light / thick;
        left *= through;
        if (left < 0.001) grown.rgb += left * light / thick, left = 0.0;
        grown.a = 1.0 - left;
        s += fine;
        walk.met(s, grown);
    }
    g.whole.Store(texel, walk.end(h->range, g.places + bodyRecords(h->tiles) + (slot * (BODY_SIDE * BODY_SIDE) + tid.y * BODY_SIDE + tid.x) * BODY_RECORD));
}
