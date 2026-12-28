// How much of the light at one place of a body comes out at another: walks thrown at random through the body at rest, once for all of
// its films (engine.inside_shares). From a place's own spots a walk goes in by the cosine, meets something about every `way`, goes on
// from there anywhere, and ends where it meets the skin: light goes the same way back. What it carries is what of the light there
// comes out here. A row of these weights for every place is far too long to read in a frame, so it is told by at most `entries` of
// places and groups: it starts with the coarsest groups and opens, again and again, the one that is told worst.
import palladion.gpu.push;
#include "common/palladion/even_numbers.slang"
#include "body.slang"

struct Push {
    InsideHead* body;
    DescriptorHandle<RaytracingAccelerationStructure> skin;
    uint* came;        // by row, then place: what came, in kUnit, by colour
    GroupSum* groups;  // by row, then group
    InsideEntry* rows;
    uint first, count; // the rows of this dispatch
    uint walks;        // of each of a row's threads
    uint pad;
};
struct GroupSum {
    float3 sum;     // of its members
    float far;      // its size over its distance, counted by its light
    float3 wrong;   // by how much its light is told wrong where its area shares it out
    float all;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

static const uint kThreads = 64u;
static const float kUnit = 256.0, kMostCarried = 16.0;

struct Numbers {
    uint state;
    [mutating] float next() {
        state = state * 747796405u + 2891336453u;
        const uint w = ((state >> ((state >> 28) + 4u)) ^ state) * 277803737u;
        return unitOf(w >> 22 ^ w);
    }
};
float3 byCosine(float3 n, inout Numbers q) {
    const float turn = 6.28318530718 * q.next(), u = q.next(), r = sqrt(u);
    const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    return normalize(float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x) * (r * cos(turn)) + float3(b, s + n.y * n.y * a, -n.y) * (r * sin(turn)) + n * sqrt(max(1.0 - u, 0.0)));
}
float lift(float3 at) { return max(max(abs(at.x), abs(at.y)), max(abs(at.z), .01)) * 4e-6; }

// Of what meets something inside, the share that goes on, from the colour that a thick piece shows (van de Hulst; OpenPBR).
float3 goesOn(float3 c, float ahead) {
    c = clamp(c, 0.0, .999);
    const float3 s = 4.09712 + 4.20863 * c - sqrt(9.59217 + 41.6808 * c + 17.7126 * c * c);
    return (1.0 - s * s) / (1.0 - ahead * s * s);
}
// False: nothing of it comes out.
bool walk(InsideHead* h, float3 at, float3 out_, float3 on, inout Numbers q, out float3 carries, out uint triangle, out float2 corner) {
    const float3 meets = 1.0 / h->way.rgb;
    const float ahead = h->way.w;
    float3 way = byCosine(-out_, q);
    at -= out_ * lift(at), carries = 1.0, triangle = 0u, corner = 0.0;
    for (uint step = 0u; step < 4096u; ++step) {
        const float3 by = carries / (carries.r + carries.g + carries.b);
        const float u = q.next(), rate = u < by.r ? meets.r : u < by.r + by.g ? meets.g : meets.b, far = -log(1.0 - q.next()) / rate;
        RayDesc r;
        r.Origin = at, r.Direction = way, r.TMin = 0.0, r.TMax = far;
        RayQuery<RAY_FLAG_FORCE_OPAQUE> skin;
        skin.TraceRayInline(g.skin, RAY_FLAG_NONE, 0xFFu, r);
        skin.Proceed();
        if (skin.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
            const float3 left = exp(-meets * skin.CommittedRayT());
            carries *= left / dot(by, left);
            triangle = skin.CommittedPrimitiveIndex(), corner = skin.CommittedTriangleBarycentrics();
            return dot(triangleOf(h, triangle).normal(), way) > 0.0;  // else it met the skin from outside, by an edge or a hole
        }
        const float3 left = exp(-meets * far) * meets;
        carries *= on * left / dot(by, left), at += way * far;
        float z = 1.0 - 2.0 * q.next();
        const float turn = 6.28318530718 * q.next();
        if (abs(ahead) > 1e-3) {
            const float f = (1.0 - ahead * ahead) / (1.0 + ahead * z);
            z = clamp((1.0 + ahead * ahead - f * f) / (2.0 * ahead), -1.0, 1.0);
            const float s = way.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + way.z), b = way.x * way.y * a, side = sqrt(max(1.0 - z * z, 0.0));
            way = normalize(float3(1.0 + s * way.x * way.x * a, s * b, -s * way.x) * (side * cos(turn)) + float3(b, s + way.y * way.y * a, -way.y) * (side * sin(turn)) + way * z);
        } else {
            const float side = sqrt(max(1.0 - z * z, 0.0));
            way = float3(side * cos(turn), side * sin(turn), z);
        }
        const float most = max(carries.r, max(carries.g, carries.b));
        if (most < .25) {
            const float stays = max(2.0 * most, .02);
            if (q.next() >= stays) return false;
            carries /= stays;
        }
    }
    return false;
}
// The place that stands for the light there: the nearest one, and of two as near the one that faces its way.
uint placeOf(InsideHead* h, float3 at, float3 normal) {
    const uint2 about = placesAbout(h, at);
    uint* inside = wordsOf(h, h->inside);
    float least = 1e30;
    uint o = kNoneInside;
    for (uint k = 0u; k < about.y; ++k) {
        const uint j = inside[about.x + k];
        const InsideNode p = nodeOf(h, j);
        const float3 d = p.at.xyz - at;
        const float off = dot(d, d) / (p.at.w * p.at.w) + .14 * (1.0 - dot(p.normal.xyz, normal));
        if (off < least) least = off, o = j;
    }
    return o;
}

groupshared uint gOpen[256];
groupshared float gWrong[256];

[shader("compute")]
[numthreads(64, 1, 1)]
void csShares(uint3 group: SV_GroupID, uint thread: SV_GroupIndex) {
    InsideHead* h = g.body;
    const uint row = g.first + group.x, places = h->places;
    if (group.x >= g.count) return;
    uint* came = g.came + 3u * places * group.x;
    GroupSum* groups = g.groups + (h->level[kInsideLevels] - places) * group.x;
    for (uint i = thread; i < 3u * places; i += kThreads) came[i] = 0u;
    AllMemoryBarrierWithGroupSync();

    const float3 on = goesOn(h->color.rgb, h->way.w);
    Numbers q = { seedOf(row, thread) };
    InsideSpot* spots = (InsideSpot*)wordsOf(h, h->spots) + kInsideSpots * row;
    for (uint k = 0u; k < g.walks; ++k) {
        const InsideSpot spot = spots[(k + thread) % kInsideSpots];
        const InsideTriangle from = triangleOf(h, spot.triangle);
        float3 carries;
        uint triangle;
        float2 corner;
        if (!walk(h, from.at(float2(spot.u, spot.v)), from.normal(), on, q, carries, triangle, corner)) continue;
        const InsideTriangle to = triangleOf(h, triangle);
        const uint place = placeOf(h, to.at(corner), to.normal());
        if (place == kNoneInside) continue;
        const uint3 light = uint3(min(carries, kMostCarried) * kUnit + q.next());
        InterlockedAdd(came[3u * place], light.r), InterlockedAdd(came[3u * place + 1u], light.g), InterlockedAdd(came[3u * place + 2u], light.b);
    }
    AllMemoryBarrierWithGroupSync();

    // The groups' sums; and by how much each would be told wrong if its area shared its light out: the near side of a group sends the most,
    // and there it is often the darkest. Less what chance alone makes of it.
    const float walks = float(g.walks * kThreads), one = 1.0 / (kUnit * walks);
    const float3 mine = nodeOf(h, row).at.xyz;
    uint* first = wordsOf(h, h->first);
    uint* members = wordsOf(h, h->members);
    for (uint level = 1u; level < kInsideLevels; ++level) {
        for (uint j = h->level[level] + thread; j < h->level[level + 1u]; j += kThreads) {
            const InsideNode n = nodeOf(h, j);
            GroupSum o = { 0.0, 0.0, 0.0, 0.0 };
            for (uint k = first[j]; k < first[j + 1u]; ++k) {
                const uint m = members[k];
                if (m < places) o.sum += float3(came[3u * m], came[3u * m + 1u], came[3u * m + 2u]) * one;
                else o.sum += groups[m - places].sum, o.wrong += .5 * groups[m - places].wrong, o.far += .5 * groups[m - places].far;
            }
            o.all = o.sum.r + o.sum.g + o.sum.b;
            if (o.all > 0.0) {
                for (uint k = first[j]; k < first[j + 1u]; ++k) {
                    const uint m = members[k];
                    const float3 is = m < places ? float3(came[3u * m], came[3u * m + 1u], came[3u * m + 2u]) * one : groups[m - places].sum, even = o.sum * (nodeOf(h, m).normal.w / n.normal.w);
                    o.wrong += max(abs(is - even) - sqrt(1.5 * even / walks), 0.0);
                }
                const float3 d = n.at.xyz - mine;
                const float wide = n.normal.w / 3.14159265;
                o.far += .3 * o.all * min(wide / max(dot(d, d), .25 * wide), 1.0);  // however even its shares are, half of it may lie in shadow
            }
            groups[j - places] = o;
        }
        AllMemoryBarrierWithGroupSync();
    }
    if (thread != 0u) return;

    const uint top = h->level[kInsideLevels - 1u], end = h->level[kInsideLevels], most = min(h->entries, 256u);
    float3 whole = 0.0;
    for (uint j = top; j < end; ++j) whole += groups[j - places].sum;
    const float3 each = 1.0 / max(whole, 1e-6);  // by colour, each beside what the place gets in it: a dark red matters as much as a bright one
    const float every = 1.0 / max(whole.r + whole.g + whole.b, 1e-6);
    uint many = 0u;
    for (uint j = top; j < end && many < most; ++j) {
        const GroupSum s = groups[j - places];
        if (s.all > 0.0) gOpen[many] = j, gWrong[many] = dot(s.wrong, each) + s.far * every, ++many;
    }
    for (;;) {
        uint worst = kNoneInside;
        float by = 0.0;
        for (uint i = 0u; i < many; ++i)
            if (gWrong[i] > by) worst = i, by = gWrong[i];
        if (worst == kNoneInside) break;
        const uint j = gOpen[worst];
        uint room = 0u;
        for (uint k = first[j]; k < first[j + 1u]; ++k) {
            const uint m = members[k];
            room += (m < places ? came[3u * m] + came[3u * m + 1u] + came[3u * m + 2u] > 0u : groups[m - places].all > 0.0) ? 1u : 0u;
        }
        if (room == 0u || many + room - 1u > most) {
            gWrong[worst] = 0.0;
            continue;
        }
        bool begins = true;  // the first of them takes the group's own entry
        for (uint k = first[j]; k < first[j + 1u]; ++k) {
            const uint m = members[k];
            float wrong = 0.0;
            if (m < places) {
                if (came[3u * m] + came[3u * m + 1u] + came[3u * m + 2u] == 0u) continue;
            } else {
                const GroupSum s = groups[m - places];
                if (!(s.all > 0.0)) continue;
                wrong = dot(s.wrong, each) + s.far * every;
            }
            const uint to = begins ? worst : many++;
            gOpen[to] = m, gWrong[to] = wrong, begins = false;
        }
    }
    InsideEntry* out_ = g.rows + h->entries * row;
    for (uint i = 0u; i < h->entries; ++i) {
        InsideEntry e = { kNoneInside, 0u };
        if (i < many) {
            const uint m = gOpen[i];
            e.whose = m, e.weights = packedShares(m < places ? float3(came[3u * m], came[3u * m + 1u], came[3u * m + 2u]) * one : groups[m - places].sum);
        }
        out_[i] = e;
    }
}
