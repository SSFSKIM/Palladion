// How much of a pixel each surface has, as shares of the 64 places that curves use too (coverage2d's sample_layout.h), and of
// whom it has its light.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#define VIEW_CARDS  // whose numbers a view has too
#include "shade.slang"
uint shownLook() { return 1u; }
float ocioTableAt(uint i) { return 0.0; }
#include "finished.slang"
#include "edges.slang"
#include "edges_plane.slang"

static const float kKey = 0.97;   // triangles of one draw whose planes' normals agree so far, and whose depths agree, are one surface
static const float kReach = 1.5;  // to so many pixels' sides
static const float kTie = 0.02;   // and what is nearer to each other than this share of one is in front as the raster has it
static const float kSame = 1e-5;  // nearer than this share of its depth it is in one plane, where the later drawn is in front
static const uint kNone = ~0u;    // the draw of what lies behind all

// At which places a x + b y + c is not below zero, with x and y from the pixel's corner.
uint2 halfPlane(float a, float b, float c) {
    const float size = sqrt(a * a + b * b), d = (c + 0.5 * (a + b)) / size;
    if (d >= 0.7072) return ~0u;
    if (!(d > -0.7072)) return 0u;
    const float u = b / (abs(a) + abs(b));  // a square's way round
    const float turn = a >= 0.0 ? 1.0 + u : 3.0 - u;
    return g.frame->half[(uint(turn * 128.0 + 0.5) & 511u) * 128u + min(uint((d + 0.7072) * (128.0 / 1.4144)), 127u)];
}
uint2 covered(EdgePlane t, float3 here) {
    const float a = dot(t.a, here), b = dot(t.b, here), c = dot(t.c, here);
    uint2 m = ~0u;
    if (a + min(t.a.x, 0.0) + min(t.a.y, 0.0) < 0.0) m &= halfPlane(t.a.x, t.a.y, a);
    if (b + min(t.b.x, 0.0) + min(t.b.y, 0.0) < 0.0) m &= halfPlane(t.b.x, t.b.y, b);
    if (c + min(t.c.x, 0.0) + min(t.c.y, 0.0) < 0.0) m &= halfPlane(t.c.x, t.c.y, c);
    return m;
}
// Of a pixel's side at this depth of the raster, how much depth the raster has.
float sideOf(float z) { return g.frame->perspective != 0.0 ? g.frame->pixel * max(z - g.frame->depth.x, 0.0) : g.frame->pixel * abs(g.frame->depth.y); }

struct Slot {
    uint2 places;
    uint id, draw, most;  // the triangle that has most of it, and how many places
    float3 z, way;
};
static const uint kSlots = 6u;
static const uint kMany = 64u;  // triangles that touch a pixel: one with more stays as the samples have it

// What the pixel's own samples see: the draw, kNone for nothing opaque.
struct Own { uint draw[4]; };
Own ownOf(int2 p) {
    uint id[4];
    Own o;
    seenAt(p, id);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) o.draw[s] = id[s] == 0u ? kNone : s != 0u && id[s] == id[s - 1u] ? o.draw[s - 1u] : drawOf(g.shaded, id[s]);
    return o;
}
// Which of two surfaces the pixel's samples show in the places that have both: 1 the first, 2 the second.
uint shown(Own own, uint first, uint second, uint2 both) {
    uint out = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        if (has2(both, sampleAt(s))) out |= own.draw[s] == first ? 1u : own.draw[s] == second ? 2u : 0u;
    return out;
}

// The pixel's surfaces; false for a pixel that is left as it is. Where there are more of them than have room, one more is
// taken for the same as another of its draw, or as the least.
bool surfaces(int2 p, EdgePixel t, Own own, out Slot e[kSlots]) {
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) e[j].places = 0u, e[j].id = 0u, e[j].draw = kNone, e[j].most = 0u, e[j].z = 0.0, e[j].way = 0.0;
    const uint many = countOf(t);
    if (many > kMany) return false;
    const uint2 at = uint2(p) & 7u;
    const float3 here = float3(float2(at), 1.0), middle = float3(float2(at) + 0.5, 1.0);
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        uint2 m = covered(plane, here);
        if (all(m == 0u)) continue;
        if ((plane.flags & kPlaneLeaves) != 0u) return false;
        const float3 way = fromOctahedral(plane.flat, 14);
        const float zm = dot(plane.z, middle), side = sideOf(zm);
        const uint most = count2(m);
        uint same = kSlots, free = kSlots;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            if (same == kSlots && e[j].draw == plane.draw && dot(e[j].way, way) > kKey && abs(dot(e[j].z, middle) - zm) < kReach * side) { same = j; continue; }
            const uint2 both = e[j].places & m;
            if (any(both != 0u)) {
                const float3 d = plane.z - e[j].z;
                const float d0 = dot(d, here), low = d0 + min(d.x, 0.0) + min(d.y, 0.0), high = d0 + max(d.x, 0.0) + max(d.y, 0.0);
                uint2 nearer;
                uint by = 0u;
                if (max(abs(low), abs(high)) < kTie * side && e[j].draw != plane.draw) by = shown(own, plane.draw, e[j].draw, both);
                if (by == 1u || by == 2u) nearer = by == 1u ? ~0u : 0u;
                else if (max(abs(low), abs(high)) < kSame * zm) nearer = plane.id > e[j].id ? ~0u : 0u;
                else if (low > 0.0) nearer = ~0u;
                else if (high < 0.0) nearer = 0u;
                else if (plane.id > e[j].id) nearer = halfPlane(d.x, d.y, d0);
                else nearer = ~halfPlane(-d.x, -d.y, -d0);
                m &= ~(both & ~nearer), e[j].places &= ~(both & nearer);
            }
            if (all(e[j].places == 0u)) free = min(free, j), e[j].draw = kNone;
        }
        if (all(m == 0u)) continue;
        uint to = same != kSlots ? same : free;
        if (to == kSlots) {
            uint least = ~0u;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                const uint its = count2(e[j].places) + (e[j].draw == plane.draw ? 0u : 64u);
                if (its < least) least = its, to = j;
            }
            same = to;
        }
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j)
            if (j == to) {
                e[j].places |= m;
                if (same == kSlots || most > e[j].most) e[j].id = plane.id, e[j].draw = plane.draw, e[j].most = most, e[j].z = plane.z, e[j].way = way;
            }
    }
    return true;
}

// The normal of a triangle's own plane, on the side that its corners wind for (EdgePlane::flat).
float3 flatOf(uint id) {
    const Numbered n = numbered(id);
    if (!hasSides(n.chunk)) return 0.0;
    const Mesh mesh = ((Mesh*)(g.shaded + 1))[n.chunk.mesh];
    uint* at = mesh.indices + 3u * n.own;
    const float3 a = words3(mesh.vertices + 6u * at[0]), b = words3(mesh.vertices + 6u * at[1]), c = words3(mesh.vertices + 6u * at[2]);
    const float3 flat = placeOf(n.chunk).normal(cross(b - a, c - a));
    return flat / max(length(flat), 1e-30);
}
static const float kFacing = 0.95;
// Of a surface that is narrower than a pixel, as a bevel is that lies far off, the light. It bends within its width and so shows another light on one
// side than on the other, and a sample meets it at one height, or passes it by: along an edge the samples would show a dotted line. But from pixel to
// pixel they meet it at other heights, each .25 px on: so its light is the mean over the samples that see it along itself, both ways, as far as
// that goes on by one such step.
static const float kNarrow = 1.0;  // px
bool narrowLight(int2 p, EdgePixel t, uint2 places, uint id, uint draw, float3 way, out uint4 words) {
    words = 0u;
    EdgePlane plane = {};
    for (uint k = 0; k < countOf(t); ++k) { const EdgePlane its = planes()[g.triangles[t.first + k]]; if (its.id == id) { plane = its; break; } }
    if (plane.id != id || id == 0u) return false;
    const float2 middle = middleOf(places);
    const float3 at = float3(float2(uint2(p) & 7u) + middle, 1.0);
    const float3 a = plane.a / length(plane.a.xy), b = plane.b / length(plane.b.xy), c = plane.c / length(plane.c.xy);
    const float ab = dot(a.xy, b.xy), bc = dot(b.xy, c.xy), ca = dot(c.xy, a.xy);
    const bool first = ab <= bc && ab <= ca, second = !first && bc <= ca;  // the two sides that look the most away from each other
    const float3 u = first ? a : second ? b : c, v = first ? b : second ? c : a;
    if (dot(u.xy, v.xy) > -0.7 || dot(u, at) + dot(v, at) > kNarrow) return false;
    const float2 n = u.xy - v.xy, goes = float2(-n.y, n.x);
    const bool across = abs(goes.x) > abs(goes.y);
    const float2 step = goes / (across ? goes.x : goes.y);
    const float reach = clamp(0.25 / max(across ? abs(step.y) : abs(step.x), 1e-3), 3.0, 16.0);
    float2 sum[4] = { float2(0), float2(0), float2(0), float2(0) };
    float all = 0.0;
    uint last = 0u;
    bool faces = false;
    [loop] for (int k = -int(reach); k <= int(reach); ++k) {
        const float2 on = middle + step * float(k);
        const float in = across ? on.y - floor(on.y) : on.x - floor(on.x);
        const int2 aside = (across ? int2(0, 1) : int2(1, 0)) * (in > 0.5 ? 1 : -1);
        for (uint e = 0; e < 2u; ++e) {
            const int2 q = p + int2(floor(on)) + (e == 0u ? int2(0) : aside);
            if (!has(q)) continue;
            uint its[4];
            seenAt(q, its);
            [loop] for (uint s = 0; s < 4; ++s) {
                if (its[s] == 0u) continue;
                if (its[s] != last) { last = its[s]; faces = last == id || (drawOf(g.shaded, last) == draw && dot(flatOf(last), way) > kFacing); }
                if (!faces) continue;
                const uint4 light = storedWords(q, s);
                const float w = 1.0 - abs(float(k)) / (reach + 1.0);
                [ForceUnroll] for (uint m = 0; m < 4; ++m) sum[m] += unpackHalf2(light[m]) * w;
                all += w;
            }
        }
    }
    if (all <= 0.0) return false;
    [ForceUnroll] for (uint m = 0; m < 4; ++m) { const float2 x = sum[m] / all; words[m] = packHalf2(x.x, x.y); }
    return true;
}
// Of a surface that no sample of the pixel sees, the light of the nearest sample round it that does: one of the same draw, on
// the surface's plane, that faces the same way, or else of the face beside it. The pixels next to it are looked through, from the one that the
// surface's places lie next to on.
bool lent(int2 p, uint2 places, uint id, uint draw, float3 z, float3 way, out uint4 words) {
    words = 0u;
    const float2 middle = middleOf(places) - 0.5;
    const int2 corner = p & ~7;
    float best = 1e9, other = 1e9;
    int2 from = 0, others = 0;
    uint whom = 4u, whose = 4u, last = 0u;
    bool faces = false;
    [loop] for (int k = 0; k < 8; ++k) {
        const int side = k / 2, along = k % 2 - 1;
        const int2 q = p + (side == 0 ? int2(along, -1) : side == 1 ? int2(1, along) : side == 2 ? int2(-along, 1) : int2(-1, -along));
        if (!has(q)) continue;
        uint its[4];
        seenAt(q, its);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const float2 at = float2(q - p) + kEdgeSamples[s] - 0.5;
            const float far = distance(at, middle);
            if ((far >= best && far >= other) || (its[s] == 0u) != (draw == kNone)) continue;
            bool same = true;
            if (its[s] != 0u && its[s] != id) {
                const float there = loadMS(g.depth, q, int(s));
                if (abs(dot(z, float3(float2(p - corner) + 0.5 + at, 1.0)) - there) > kReach * sideOf(there) || drawOf(g.shaded, its[s]) != draw) continue;
                if (its[s] != last) { last = its[s]; faces = dot(flatOf(last), way) > kFacing; }
                same = faces;
            }
            if (same && far < best) best = far, whom = s, from = q;
            if (!same && far < other) other = far, whose = s, others = q;
        }
    }
    if (whom == 4u) whom = whose, from = others;
    if (whom == 4u) return false;
    words = storedWords(from, whom);
    return true;
}

// Which of the pixel's samples see a surface: those of its draw at whose own places it lies, or that are of no other.
uint seenBy(Own own, uint draw, uint2 places, uint others) {
    uint by = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) by |= (own.draw[s] == draw && (others == 0u || has2(places, sampleAt(s))) ? 1u : 0u) << s;
    return by;
}

// Where the shares of a group's pixels lie: one addition for all of them.
groupshared uint groupShares[64];
groupshared uint groupFirst;

[shader("compute")]
[numthreads(64, 1, 1)]
void csAreas(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    const bool some = n < min(g.pixels->count, g.frame->pixels);
    Slot e[kSlots];
    EdgeShare share[kSlots + 1u];
    uint4 light[kSlots + 1u];
    uint count = 0u, more = 0u;
    if (some) {
        const EdgePixel t = openPixels()[n];
        const int2 p = int2(t.at & 0xffffu, t.at >> 16u);
        const Own own = ownOf(p);
        // Where a tile's triangles are cut, what it sees may have holes, through which the background would show.
        if ((t.count & kEdgeCut) == 0u && surfaces(p, t, own, e)) {
            // What none covers is the background's, if a sample round the pixel sees that; else a crack, and the largest's.
            uint2 none = ~0u;
            uint big = 0u, best = 0u;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                none &= ~e[j].places;
                const uint has = count2(e[j].places);
                if (has > best) best = has, big = j;
            }
            const bool sky = any(none != 0u) && (t.count & kEdgeSky) != 0u;
            if (any(none != 0u) && !sky) [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == big) e[j].places |= none;
            for (uint j = 0; j <= kSlots; ++j) {
                const bool behind = j == kSlots;
                const uint2 places = behind ? (sky ? none : 0u) : e[j].places;
                if (all(places == 0u)) continue;
                const uint draw = behind ? kNone : e[j].draw;
                uint others = 0u;
                if (!behind) [ForceUnroll] for (uint i = 0; i < kSlots; ++i) others += i != j && e[i].draw == draw && any(e[i].places != 0u) ? 1u : 0u;
                uint by = seenBy(own, draw, places, others), from = 0u;
                if (!behind && narrowLight(p, t, places, e[j].id, draw, e[j].way, light[more])) by = 0u, from = more++;
                else if (by == 0u) {
                    if (count2(places) <= g.frame->tune[0] || !lent(p, places, behind ? 0u : e[j].id, draw, behind ? float3(0) : e[j].z, behind ? float3(0) : e[j].way, light[more])) continue;
                    from = more++;
                }
                share[count++] = shareOf(places, by, from, behind ? 0u : draw + 1u, behind ? 0.0 : dot(e[j].z, float3(float2(uint2(p) & 7u) + middleOf(places), 1.0)));
            }
            if (count == 1u && share[0].by() == 15u) count = 0u;  // as it is already
            if (count == 0u) more = 0u;
        }
    }
    groupShares[lane] = count + more;
    GroupMemoryBarrierWithGroupSync();
    uint before = 0u, all64 = 0u;
    [ForceUnroll] for (uint k = 0; k < 64; ++k) {
        const uint c = groupShares[k];
        before += k < lane ? c : 0u, all64 += c;
    }
    if (lane == 0u) {
        uint first = 0u;
        if (all64 != 0u) InterlockedAdd(g.parts->shares, all64, first);
        groupFirst = first;
    }
    GroupMemoryBarrierWithGroupSync();
    const bool fits = groupFirst + all64 <= g.frame->shares;  // or the frame is drawn again
    const uint at = groupFirst + before;
    if (some) partsOf(g.parts)[n] = fits && count != 0u ? at | count << 28u : 0u;
    if (!fits || count == 0u) return;  // one that stays as it is has no room
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels);
    for (uint k = 0; k < count; ++k) shares[at + k] = share[k];
    for (uint k = 0; k < more; ++k) ((uint4*)shares)[at + count + k] = light[k];
}
