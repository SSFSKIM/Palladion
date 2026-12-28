// A step's picture of the clouds from walks that were made for other moments of the scene (view3d/kept_walks.h). Between two
// of them hardly anything of a cloud changes but where it is seen. So a line of sight looks for what lies on it in the
// pictures of the two moments about it: what is there, and how far away, says where that was then, by the camera's and the
// clouds' ways between the moments; and what is found there is what this line sees.
//
//   csFar    of a walk, once: how far away the half of what a line of sight sees lies; of one that sees two things with a gap between
//            them, a veil before a tower, the edge of a heap before another, how far each of the two
//   csNone   of a step: no cell has anything yet
//   csCarry  each four texels of a moment's picture go to the cell of this step's where they are seen now, and the nearest stays:
//            so what comes from behind a cloud's edge, or goes behind it, is told from the first look on
//   csRead   the picture itself, in the form that a walk leaves (body.slang): light and cover from both moments, by how near
//            each is and how well its distance agrees with where it was looked for; the places along the line from the one that
//            counts for more. Where two things lie behind each other each is read where it was, since they go by at different speeds, and
//            laid over the other again
#include "body.slang"

// ---- of a walk ----
struct FarPush {
    uint* places;
    BodyRange range;
    uint across, tiles;
    uint2 size;
    DescriptorHandle<Texture2D<float4>> whole;
    DescriptorHandle<WTexture2D<float2>> far;
};
[[vk::push_constant]] ConstantBuffer<FarPush> f;
static const float kGap = 0.01, kSome = 0.02;  // of how far away it is; of all that is seen

[shader("compute")]
[numthreads(8, 8, 1)]
void csFar(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= f.size)) return;
    BodyTexels b;
    b.body.places = f.places, b.body.whole = f.whole, b.scale = 1.0, b.across = f.across, b.tiles = f.tiles, b.last = int2(f.size) - 1, b.range = f.range, b.far = 0.0;
    const float4 end = b.whole(int2(t.xy));
    float2 s = float2(0.0);  // nothing is there
    if (any(end > 0.0)) {
        uint* r = b.record(int2(t.xy));
        const float from = f.range.at(r[0] & 0xffffu), to = f.range.at(r[0] >> 16), all_ = bodySeen(end);
        uint low[BODY_INNER], high[BODY_INNER];
        bodyBits(r, low, high);
        // The longest way on which nothing comes, with something before it and something behind it.
        float2 last = float2(0.0);
        float gap = kGap * from / max(to - from, 1e-20) * 1023.0, by = 0.0;
        [ForceUnroll] for (uint k = 0u; k <= BODY_INNER; ++k) {
            const float2 here = k < BODY_INNER ? float2(float(low[k] & 1023u), bodySeen(bodyShares(low[k], high[k]) * end)) : float2(1023.0, all_);
            if (last.y > kSome * all_ && last.y < (1.0 - kSome) * all_ && here.y - last.y < kSome * all_ && here.x - last.x > gap) gap = here.x - last.x, by = 0.5 * (last.y + here.y);
            last = here;
        }
        const float first = bodyReach(low, high, end, 0.5 * (by > 0.0 ? by : all_));
        s = from + (to - from) / 1023.0 * float2(first, by > 0.0 ? bodyReach(low, high, end, 0.5 * (by + all_)) : first);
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
    float4 taken;           // light of these clouds gets through them by this power of what their cover leaves open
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
    DescriptorHandle<Texture2D<float2>> farA, farB;
    DescriptorHandle<Texture2D<float4>> seenA, seenB;
};
[[vk::push_constant]] ConstantBuffer<ReadPush> g;
static const uint kPerRow = 64u;   // groups in a row; kept_walks.cpp
static const uint kNobody = ~0u;   // of a cell
static const float kHidden = 0.2;  // of what is behind another thing, seen
static const float kApart = 0.35;  // texels by which two things have to go apart for each to be read where it was

float2 farAt(uint which, int2 p) {  // of the nearer and of the farther of two, or of the one twice
    return which == 0u ? g.farA.Load(int3(p, 0)) : g.farB.Load(int3(p, 0));
}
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
        const float s = all(p < m.size) ? farAt(g.which, int2(p)).x : 0.0;
        if (s > 0.0) near = min(near, s);
    }
    if (near == 1e30) return;
    const float3 now = goes(m.back, (float2(at) + 0.5) * m.scale + m.first, near);
    if (!(now.z > 0.0)) return;
    const float2 cell = floor(((now.xy - h->first) / h->scale + 0.5) * 0.5);
    if (any(cell < 0.0) || any(cell >= float2(h->cells))) return;
    InterlockedMin(g.cells[uint(cell.y) * h->cells.x + uint(cell.x)], asuint(now.z));
}

// This line of sight in a moment's picture: `at` is where on it a distance along this one lies there, and back.
struct Line {
    float2 q;
    float times, add;
    __init(Moment m, float2 q) {
        const bool deep = g.head->perspective != 0u;
        const float side = dot(m.to[2].xy, q);
        this.q = q, times = m.to[2].z + (deep ? side : 0.0), add = m.to[2].w + (deep ? 0.0 : side);
    }
    float there(float s) { return times * s + add; }
    float here(float s) { return max((s - add) / times, 1e-20); }
    float2 place(Moment m, float s) { return (goes(m.to, q, s).xy - m.first) / m.scale; }  // which texel, its middle being a whole number
};
// What a line of sight finds at a moment.
struct Found {
    float2 at;    // the texel
    float s;      // this line's distance there
    float behind; // and that of the farthest that lies behind it with a gap between them in the texels about there, or the same
    float off;    // texels: how far beside that place the distance found there would have it
    bool sees;    // the place is in that picture
    bool empty;   // and nothing is there
    bool has() { return sees && !empty; }
};
// The first, unless it found nothing, or nothing that is where it was looked for, and the second did.
Found better(Found a, Found b) { return b.has() && (a.has() ? a.off > 0.5 && b.off < a.off : b.off < 0.5) ? b : a; }
bool within(Moment m, float2 at) { return all(at >= -0.5) && all(at < float2(m.size) - 0.5); }
Found find(Moment m, uint which, float2 q, float s) {
    const Line l = Line(m, q);
    Found o;
    o.s = o.behind = s, o.off = 0.0, o.sees = o.empty = false;
    o.at = l.place(m, s);
    [loop] for (uint k = 0u; k < 3u; ++k) {
        o.sees = within(m, o.at);
        if (!o.sees) return o;
        const float2 there = farAt(which, int2(floor(o.at + 0.5)));
        o.empty = !(there.x > 0.0);
        if (o.empty) return o;
        o.s = l.here(there.x);
        const float2 next = l.place(m, o.s);
        o.off = length(next - o.at), o.at = next;
        if (o.off < 0.05) break;
    }
    float last = 0.0;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) last = max(last, farAt(which, clamp(int2(floor(o.at)) + int2(k & 1u, k >> 1u), int2(0), int2(m.size) - 1)).y);
    o.behind = max(o.s, last > 0.0 ? l.here(last) : 0.0);
    return o;
}
// Where what lies before `split` was, or behind it, from the distance s on.
float2 findPart(Moment m, uint which, float2 q, float s, float split, bool behind) {
    const Line l = Line(m, q);
    float2 at = l.place(m, s);
    [loop] for (uint k = 0u; k < 3u && within(m, at); ++k) {
        const float2 seen = farAt(which, int2(floor(at + 0.5)));
        const float there = behind ? seen.y : seen.x, here = l.here(there);
        if (!(there > 0.0) || behind != (here >= split)) break;  // nothing, or the other part is all that is seen there
        const float2 next = l.place(m, here);
        const float off = length(next - at);
        at = next;
        if (off < 0.05) break;
    }
    return at;
}
// The picture between its texels, as sharp as it can be read: a cubic through the four about the place each way, by five looks. It goes hardly
// beyond the four texels right about the place, or a bright edge would have a dark line beside it.
float4 sharp(uint which, float2 at, float2 size) {
    const float2 whole = floor(at), t = at - whole;
    const float2 a = t * (-0.5 + t * (1.0 - 0.5 * t)), b = 1.0 + t * t * (-2.5 + 1.5 * t), c = t * (0.5 + t * (2.0 - 1.5 * t)), d = t * t * (-0.5 + 0.5 * t);
    const float2 inner = b + c, one = 1.0 / size, middle = (whole + 0.5 + c / inner) * one, low = (whole - 0.5) * one, high = (whole + 2.5) * one;
    const float w[5] = {inner.x * a.y, a.x * inner.y, inner.x * inner.y, d.x * inner.y, inner.x * d.y};
    float4 sum = seenBy(which, float2(middle.x, low.y)) * w[0] + seenBy(which, float2(low.x, middle.y)) * w[1] + seenBy(which, middle) * w[2] + seenBy(which, float2(high.x, middle.y)) * w[3] +
                 seenBy(which, float2(middle.x, high.y)) * w[4];
    sum /= w[0] + w[1] + w[2] + w[3] + w[4];
    float4 low4 = float4(1e30), high4 = float4(0);
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        const float4 near = seenAt(which, clamp(int2(whole) + int2(k & 1u, k >> 1u), int2(0), int2(size) - 1));
        low4 = min(low4, near), high4 = max(high4, near);
    }
    const float4 more = (high4 - low4) / 16.0;
    sum = clamp(sum, low4 - more, high4 + more);
    return float4(max(sum.rgb, 0.0), saturate(sum.a));
}

// How much comes through what covers so much: light, and cover. Of light in a cloud a part that is thrown goes on nearly as it came, so
// that it gets through where nothing else does.
float4 through(float cover) { return float4(pow(max(1.0 - cover, 1.0 / 512.0), g.head->taken.rgb), 1.0 - cover); }

// What lies before a distance along a moment's line, or behind it, between its texels.
struct Part {
    float4 light;  // and cover, of what is before; or what what is behind adds to that
    float4 left;   // how much of what is behind is seen: its light, its cover
    bool alone;    // the other part isn't there: the picture itself shows this one
};
Part part(Moment m, uint which, float2 at, float split, bool behind) {
    BodyTexels b;
    b.body.places = which == 0u ? g.recordsA : g.recordsB, b.body.whole = which == 0u ? g.seenA : g.seenB, b.scale = 1.0;
    b.across = m.across, b.tiles = m.tiles, b.last = int2(m.size) - 1, b.range = m.range, b.far = 0.0;
    const float2 low = floor(at), t = at - low;
    Part o;
    o.light = o.left = float4(0), o.alone = true;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        const uint2 c = uint2(k & 1u, k >> 1u);
        float4 before, whole;
        b.met(clamp(int2(low) + int2(c), int2(0), b.last), split, 1e30, before, whole);
        const float w = (c.x == 1u ? t.x : 1.0 - t.x) * (c.y == 1u ? t.y : 1.0 - t.y);
        const float4 rest = max(whole - before, 0.0);
        const bool more = bodySeen(rest) > 0.004 * bodySeen(whole);  // if not it may be hidden, or nothing is there
        o.light += w * (behind ? select(more, rest, float4(0.0)) : before), o.left += w * (more ? through(before.a) : float4(1.0 - before.a));
        o.alone = o.alone && !(behind ? bodySeen(before) > 0.004 * bodySeen(whole) : more);
    }
    if (o.alone) o.light = sharp(which, at, float2(m.size)), o.left = behind ? float4(1.0) : o.left;
    o.light.rgb *= m.gain;
    return o;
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
    // The nearest thing about here, the farthest, and the one right here.
    uint near = kNobody, deep = 0u;
    const int2 cell = int2(texel / 2u);
    if (slot < h->walked)
        [ForceUnroll] for (int y = -1; y <= 1; ++y)
            [ForceUnroll] for (int x = -1; x <= 1; ++x) {
                const int2 c = cell + int2(x, y);
                const uint has = all(c >= 0) && all(c < int2(h->cells)) ? g.cells[uint(c.y) * h->cells.x + uint(c.x)] : kNobody;
                if (has != kNobody) near = min(near, has), deep = max(deep, has);
            }
    if (near == kNobody) {
        g.whole.Store(texel, float4(0));
        return;
    }
    const uint own = g.cells[uint(cell.y) * h->cells.x + uint(cell.x)];
    const float2 q = float2(texel) * h->scale + h->first;
    Found found[2] = {};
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
    // Two things behind each other that go by at different speeds?
    float first = 1e30, second = 0.0;
    [loop] for (uint k = 0u; k < h->moments; ++k)
        if (found[k].has()) first = min(first, found[k].s), second = max(second, found[k].behind);
    if (first < 1e30) first = min(first, asfloat(near)), second = max(second, asfloat(own != kNobody && own > near ? own : deep));
    float apart = 0.0;
    if (first < second)
        [loop] for (uint k = 0u; k < h->moments; ++k) {
            const Line l = Line(h->moment[k], q);
            apart = max(apart, length(l.place(h->moment[k], first) - l.place(h->moment[k], second)));
        }
    float2 at[2] = {found[0].at, found[1].at};  // where most of it is found, and how much each moment counts for that
    float counts[2] = {0.0, 0.0};
    float4 grown = float4(0);
    if (apart > kApart) {
        const float split = sqrt(first * second);
        float2 places[2][2] = {};
        float4 light[2] = {float4(0), float4(0)};
        float much[2][2] = {{0.0, 0.0}, {0.0, 0.0}}, all_[2] = {0.0, 0.0};
        float4 left = float4(0);
        [loop] for (uint n = 0u; n < 2u * h->moments; ++n) {
            const uint k = n >> 1u, side = n & 1u;
            const Moment m = h->moment[k];
            const Line l = Line(m, q);
            const float start = side == 0u ? (found[k].has() && found[k].s < split ? found[k].s : first) : found[k].has() && found[k].behind >= split ? found[k].behind : second;
            places[side][k] = findPart(m, k, q, start, split, side == 1u);
            if (!within(m, places[side][k])) continue;
            const Part of = part(m, k, places[side][k], l.there(split), side == 1u);
            const float w = m.on + 1e-3;
            light[side] += w * of.light, all_[side] += w, much[side][k] = side == 0u ? w : w * of.left.g;
            if (side == 1u) left += w * of.left;
        }
        if (all_[0] > 0.0) light[0] /= all_[0];
        light[1] /= max(left, max(all_[1] / 64.0, 1e-9));
        // Hidden at both moments, as in a notch between two heads: a little that comes through a thick part says nothing sure of what is behind
        // it (a record holds shares by some thousandths). Then it is as what is seen now in the same notch then.
        const float known = left.a / max(kHidden * all_[1], 1e-9);
        [branch] if (known < 1.0) {
            float4 beside = float4(0), open = float4(0);
            float all1 = 0.0;
            [loop] for (uint k = 0u; k < h->moments; ++k) {
                const Moment m = h->moment[k];
                if (!within(m, places[0][k])) continue;
                const Part of = part(m, k, places[0][k], Line(m, q).there(split), true);
                const float w = m.on + 1e-3;
                beside += w * of.light, open += w * of.left, all1 += w;
                if (known < 0.5) places[1][k] = places[0][k], much[1][k] = w * of.left.g;
            }
            if (open.a > kHidden * all1) light[1] = lerp(beside / max(open, 1e-9), light[1], known);
        }
        light[1].a = saturate(light[1].a);
        const float4 rest = through(light[0].a) * light[1];
        grown = light[0] + rest;
        const uint most = bodySeen(rest) > bodySeen(light[0]) ? 1u : 0u;
        at[0] = places[most][0], at[1] = places[most][1], counts[0] = much[most][0], counts[1] = much[most][1];
    } else {
        [loop] for (uint k = 0u; k < h->moments; ++k) {
            if (!found[k].sees) continue;
            const Moment m = h->moment[k];
            float4 seen = sharp(k, at[k], float2(m.size));
            seen.rgb *= m.gain;
            const float off = found[k].off / 0.35;
            counts[k] = (m.on + 1e-3) * (1.0 / (1.0 + off * off) + 1e-3);
            grown += counts[k] * seen;
        }
        const float all_ = counts[0] + counts[1];
        grown = all_ > 0.0 ? grown / all_ : float4(0);
    }
    // The places along the line, from the texel nearest to where most of it was found.
    uint* record = nullptr;
    uint which = 0u;
    if (any(grown > 0.0))
        [loop] for (uint n = 0u; n < h->moments && record == nullptr; ++n) {
            which = counts[1] > counts[0] ? 1u - n : n;
            if (!(counts[which] > 0.0)) continue;
            const Moment m = h->moment[which];
            const float2 place = at[which];
            int2 best = int2(0);
            float much = 0.0;
            [ForceUnroll] for (uint k = 0u; k < 5u; ++k) {  // that one, if it has anything; else the one beside it that has the most
                if (k > 0u && much > 1e-4) break;
                const int2 p = clamp(k == 0u ? int2(floor(place + 0.5)) : int2(floor(place)) + int2((k - 1u) & 1u, (k - 1u) >> 1u), int2(0), int2(m.size) - 1);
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
    const Line l = Line(m, q);
    uint4 a = ((uint4*)record)[0];
    const float2 ends = float2(l.here(m.range.at(a.x & 0xffffu)), l.here(m.range.at(a.x >> 16)));
    const uint from = min(h->range.code(ends.x), 0xfffeu);
    a.x = from | max(h->range.code(ends.y), from + 1u) << 16;
    uint4* to = (uint4*)(g.places + bodyRecords(h->tiles) + (slot * (BODY_SIDE * BODY_SIDE) + tid.y * BODY_SIDE + tid.x) * BODY_RECORD);
    to[0] = a, to[1] = ((uint4*)record)[1];
}
