// A step's picture of the clouds from walks that were made for other moments of the scene (view3d/kept_walks.h). Between two
// of them hardly anything of a cloud changes but where it is seen. So a line of sight looks for what lies on it in the
// pictures of the two moments about it: what is there, and how far away, says where that was then, by the camera's and the
// clouds' ways between the moments; and what is found there is what this line sees.
//
//   csFar    of a walk, once: how far away the half of what a line of sight sees lies
//   csNone   of a step: no cell has anything yet
//   csCarry  each four texels of a moment's picture go to the cell of this step's where they are seen now, and the nearest stays:
//            so what comes from behind a cloud's edge, or goes behind it, is told from the first look on
//   csRead   the picture itself, in the form that a walk leaves (body.slang): light and cover from both moments, by how near
//            each is and how well its distance agrees with where it was looked for; the places along the line from the one that
//            counts for more
#include "body.slang"

// ---- of a walk ----
struct FarPush {
    uint* places;
    BodyRange range;
    uint across, tiles;
    uint2 size;
    DescriptorHandle<Texture2D<float4>> whole;
    DescriptorHandle<WTexture2D<float>> far;
};
[[vk::push_constant]] ConstantBuffer<FarPush> f;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFar(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= f.size)) return;
    BodyTexels b;
    b.body.places = f.places, b.body.whole = f.whole, b.scale = 1.0, b.across = f.across, b.tiles = f.tiles, b.last = int2(f.size) - 1, b.range = f.range, b.far = 0.0;
    const float4 end = b.whole(int2(t.xy));
    float s = 0.0;  // nothing is there
    if (any(end > 0.0)) {
        uint* r = b.record(int2(t.xy));
        const float from = f.range.at(r[0] & 0xffffu), to = f.range.at(r[0] >> 16);
        uint low[BODY_INNER], high[BODY_INNER];
        bodyBits(r, low, high);
        s = lerp(from, to, bodyReach(low, high, end, 0.5 * bodySeen(end)) / 1023.0);
    }
    f.far.Store(t.xy, s);
}

// ---- of a step ----
// A place of a picture q (-1 to 1 and up, as if the lens weren't moved) and a distance s are h = (s q, s, 1) together, or (q, s, 1) where
// the lines of sight are parallel: so what turns and goes from one moment to another is a map of h by rows.
struct Moment {
    float4 to[3], back[3];  // from this step's to that one's, and back
    float2 scale, first;    // a texel's middle to its place
    uint2 size;
    uint across, tiles;
    BodyRange range;
    float on, gain;         // how much it counts by the time, and what its light is multiplied by
};
struct ReadHead {
    float2 scale, first;
    uint2 size, cells;      // texels, and cells of 2 x 2 of them
    BodyRange range;
    uint tilesAcross, tiles;
    uint walked, perspective;
    uint moments, pad;
    Moment moment[2];       // and then the list of tiles, as a walk has it (bodies.slang)
};
struct ReadPush {
    ReadHead* head;
    uint* cells;
    uint* places;
    uint* recordsA; uint* recordsB;  // of the moments' walks
    uint first, which;
    DescriptorHandle<WTexture2D<float4>> whole;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<Texture2D<float>> farA, farB;
    DescriptorHandle<Texture2D<float4>> seenA, seenB;
};
[[vk::push_constant]] ConstantBuffer<ReadPush> g;
static const uint kPerRow = 64u;   // groups in a row; kept_walks.cpp
static const uint kNobody = ~0u;   // of a cell

float farAt(uint which, int2 p) { return which == 0u ? g.farA.Load(int3(p, 0)) : g.farB.Load(int3(p, 0)); }
float4 seenAt(uint which, int2 p) { return which == 0u ? g.seenA.Load(int3(p, 0)) : g.seenB.Load(int3(p, 0)); }
float4 seenBy(uint which, float2 at) { return which == 0u ? g.seenA.SampleLevel(g.linear, at, 0.0) : g.seenB.SampleLevel(g.linear, at, 0.0); }

float3 goes(float4 row[3], float2 q, float s) {
    const bool deep = g.head->perspective != 0u;
    const float4 h = float4(deep ? s * q : q, s, 1.0);
    const float3 o = float3(dot(row[0], h), dot(row[1], h), dot(row[2], h));
    return float3(deep ? o.xy / (o.z > 0.0 ? o.z : 1e-20) : o.xy, o.z);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void csNone(uint3 t : SV_DispatchThreadID) {
    const uint i = t.y * (kPerRow * 256u) + t.x;
    if (i < g.head->cells.x * g.head->cells.y) g.cells[i] = kNobody;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csCarry(uint3 t : SV_DispatchThreadID) {
    ReadHead* h = g.head;
    const Moment m = h->moment[g.which];
    const uint2 at = 2u * t.xy;
    if (any(at >= m.size)) return;
    float near = 1e30;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        const uint2 p = at + uint2(k & 1u, k >> 1u);
        const float s = all(p < m.size) ? farAt(g.which, int2(p)) : 0.0;
        if (s > 0.0) near = min(near, s);
    }
    if (near == 1e30) return;
    const float3 now = goes(m.back, (float2(at) + 0.5) * m.scale + m.first, near);
    if (!(now.z > 0.0)) return;
    const float2 cell = floor(((now.xy - h->first) / h->scale + 0.5) * 0.5);
    if (any(cell < 0.0) || any(cell >= float2(h->cells))) return;
    InterlockedMin(g.cells[uint(cell.y) * h->cells.x + uint(cell.x)], asuint(now.z));
}

// What a line of sight finds at a moment.
struct Found {
    float2 at;    // which texel, its middle being a whole number
    float s;      // this line's distance there
    float off;    // texels: how far beside that place the distance found there would have it
    bool sees;    // the place is in that picture
    bool empty;   // and nothing is there
    bool has() { return sees && !empty; }
};
// The first, unless it found nothing, or nothing that is where it was looked for, and the second did.
Found better(Found a, Found b) { return b.has() && (a.has() ? a.off > 0.5 && b.off < a.off : b.off < 0.5) ? b : a; }
Found find(Moment m, uint which, float2 q, float s) {
    const bool deep = g.head->perspective != 0u;
    // The distance along that line, for one along this.
    const float side = dot(m.to[2].xy, q), times = m.to[2].z + (deep ? side : 0.0), add = m.to[2].w + (deep ? 0.0 : side);
    Found o;
    o.s = s, o.off = 0.0, o.sees = o.empty = false;
    o.at = (goes(m.to, q, s).xy - m.first) / m.scale;
    [loop] for (uint k = 0u; k < 3u; ++k) {
        o.sees = all(o.at >= -0.5) && all(o.at < float2(m.size) - 0.5);
        if (!o.sees) return o;
        const float there = farAt(which, int2(floor(o.at + 0.5)));
        o.empty = !(there > 0.0);
        if (o.empty) return o;
        o.s = max((there - add) / times, 1e-20);
        const float2 next = (goes(m.to, q, o.s).xy - m.first) / m.scale;
        o.off = length(next - o.at), o.at = next;
        if (o.off < 0.05) break;
    }
    return o;
}
// The picture between its texels, as sharp as it can be read: a cubic through the four about the place each way, by five looks.
float4 sharp(uint which, float2 at, float2 size) {
    const float2 whole = floor(at), t = at - whole;
    const float2 a = t * (-0.5 + t * (1.0 - 0.5 * t)), b = 1.0 + t * t * (-2.5 + 1.5 * t), c = t * (0.5 + t * (2.0 - 1.5 * t)), d = t * t * (-0.5 + 0.5 * t);
    const float2 inner = b + c, one = 1.0 / size, middle = (whole + 0.5 + c / inner) * one, low = (whole - 0.5) * one, high = (whole + 2.5) * one;
    const float w[5] = {inner.x * a.y, a.x * inner.y, inner.x * inner.y, d.x * inner.y, inner.x * d.y};
    float4 sum = seenBy(which, float2(middle.x, low.y)) * w[0] + seenBy(which, float2(low.x, middle.y)) * w[1] + seenBy(which, middle) * w[2] + seenBy(which, float2(high.x, middle.y)) * w[3] +
                 seenBy(which, float2(middle.x, high.y)) * w[4];
    sum /= w[0] + w[1] + w[2] + w[3] + w[4];
    return float4(max(sum.rgb, 0.0), saturate(sum.a));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csRead(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID) {
    ReadHead* h = g.head;
    const uint slot = g.first + gid.y * kPerRow + gid.x;
    const uint tile = ((uint*)(h + 1))[slot];
    if (tile == 0xffffffffu) return;
    const uint2 texel = uint2(tile % h->tilesAcross, tile / h->tilesAcross) * BODY_SIDE + tid.xy;
    if (slot < h->walked && all(tid.xy == 0u)) g.places[tile] = slot;
    if (any(texel >= h->size)) return;
    // The nearest thing about here, and the one right here.
    uint near = kNobody;
    const int2 cell = int2(texel / 2u);
    if (slot < h->walked)
        [ForceUnroll] for (int y = -1; y <= 1; ++y)
            [ForceUnroll] for (int x = -1; x <= 1; ++x) {
                const int2 c = cell + int2(x, y);
                if (all(c >= 0) && all(c < int2(h->cells))) near = min(near, g.cells[uint(c.y) * h->cells.x + uint(c.x)]);
            }
    if (near == kNobody) {
        g.whole.Store(texel, float4(0));
        return;
    }
    const uint own = g.cells[uint(cell.y) * h->cells.x + uint(cell.x)];
    const float2 q = float2(texel) * h->scale + h->first;
    Found found[2];
    [loop] for (uint k = 0u; k < h->moments; ++k) {
        found[k] = find(h->moment[k], k, q, asfloat(near));
        // Where the nearest is not on this line after all, what lies behind it is: found from its own distance, as from the nearer one the
        // line looks past it.
        if (own != near && own != kNobody) found[k] = better(found[k], find(h->moment[k], k, q, asfloat(own)));
    }
    // And what only one moment has found the other looks for where that one found it.
    if (h->moments == 2u && found[0].has() != found[1].has()) {
        const uint k = found[0].has() ? 1u : 0u;
        found[k] = better(found[k], find(h->moment[k], k, q, found[1u - k].s));
    }
    float4 seen[2] = {float4(0), float4(0)};
    float counts[2] = {0.0, 0.0};
    [loop] for (uint k = 0u; k < h->moments; ++k) {
        if (!found[k].sees) continue;
        const Moment m = h->moment[k];
        seen[k] = sharp(k, found[k].at, float2(m.size));
        seen[k].rgb *= m.gain;
        const float off = found[k].off / 0.35;
        counts[k] = (m.on + 1e-3) * (1.0 / (1.0 + off * off) + 1e-3);
    }
    const float all_ = counts[0] + counts[1];
    float4 grown = all_ > 0.0 ? (seen[0] * counts[0] + seen[1] * counts[1]) / all_ : float4(0);
    // The places along the line, from the texel nearest to where most of it was found.
    uint* record = nullptr;
    uint which = 0u;
    if (any(grown > 0.0))
        [loop] for (uint n = 0u; n < h->moments && record == nullptr; ++n) {
            which = counts[1] > counts[0] ? 1u - n : n;
            if (!(counts[which] > 0.0)) continue;
            const Moment m = h->moment[which];
            const float2 at = found[which].at;
            int2 best = int2(0);
            float much = 0.0;
            [ForceUnroll] for (uint k = 0u; k < 5u; ++k) {  // that one, if it has anything; else the one beside it that has the most
                if (k > 0u && much > 1e-4) break;
                const int2 p = clamp(k == 0u ? int2(floor(at + 0.5)) : int2(floor(at)) + int2((k - 1u) & 1u, (k - 1u) >> 1u), int2(0), int2(m.size) - 1);
                const float has = bodySeen(seenAt(which, p));
                if (has > much) much = has, best = p;
            }
            if (!(much > 0.0)) continue;
            const uint2 t = uint2(best) / BODY_SIDE, i = uint2(best) % BODY_SIDE;
            uint* places = which == 0u ? g.recordsA : g.recordsB;
            record = places + bodyRecords(m.tiles) + (places[t.y * m.across + t.x] * (BODY_SIDE * BODY_SIDE) + i.y * BODY_SIDE + i.x) * BODY_RECORD;
        }
    if (record == nullptr) grown = float4(0);
    g.whole.Store(texel, grown);
    if (record == nullptr) return;
    const Moment m = h->moment[which];
    const bool deep = h->perspective != 0u;
    const float side = dot(m.to[2].xy, q), times = m.to[2].z + (deep ? side : 0.0), add = m.to[2].w + (deep ? 0.0 : side);
    uint4 a = ((uint4*)record)[0];
    const float2 ends = (float2(m.range.at(a.x & 0xffffu), m.range.at(a.x >> 16)) - add) / times;
    const uint from = min(h->range.code(ends.x), 0xfffeu);
    a.x = from | max(h->range.code(ends.y), from + 1u) << 16;
    uint4* to = (uint4*)(g.places + bodyRecords(h->tiles) + (slot * (BODY_SIDE * BODY_SIDE) + tid.y * BODY_SIDE + tid.x) * BODY_RECORD);
    to[0] = a, to[1] = ((uint4*)record)[1];
}
