// How what the polished surfaces of a view mirror of the lamps and of the sky changes over the lens and while the shutter is open: engine.lens.mirrors
// (view3d/lens.h). A thing's highlight lies elsewhere on it for another point of the lens. So that light is asked for again from eight points of the
// lens, and from its middle when the shutter opens and when it closes, at the surface that the view shows.
#define VIEW_AROUND
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"
#include "view3d/poses.slang"
#include "common/palladion/disc.slang"

struct MirrorFrame {  // lens_mirrors.cpp's
    SurfaceCamera then[2];  // when the shutter opens and when it closes
    float2 depths[3];       // the raster's depth is x + y / distance: in the middle, then, then
    float kr, focus;        // a disc is kr (1 / distance - focus), px
    float radius;           // of the lens, in the world
    uint asked;             // three of the points that lie round the lens's middle, 4 bits each: they are asked first
    uint seen;              // whether the view's light is there to be compared with
    uint pad;
    float4 points[4];       // two each: of the lens, right and down of a unit disc, about which every k-th place of lens.slang lies
};
struct Mirrors {
    Shaded* shaded;
    MirrorFrame* frame;
    Posed* posed;
    Ways* ways;             // of what bends
    uint* left;             // the pixels that are looked at one by one: groups of a dispatch, how many, and x | y << 16 of each
    uint* tiles;            // of 16 px, a word each: whether something in it is polished so that the lens or the shutter shows it. The textures have
                            // something, if only nothings, in such a tile and in those round it alone
    uint2 size;
    DescriptorHandle<RWTexture2D<float4>> tint, turn0, turn1;  // the light itself from the middle of the lens; and how much brighter, or less so, from each of the points
    DescriptorHandle<RWTexture2D<float2>> when;   // and from the middle, when the shutter opens and when it closes
    DescriptorHandle<Texture2D<float4>> seen;    // the view's light; nothing for a layer
};
[[vk::push_constant]] ConstantBuffer<Mirrors> g;

float brightness(float3 c) { return lightLuminance(c); }
struct Mirrored { float3 light; uint2 gives; };  // `gives`: the lamps that give some of it
// Of each lamp, and of the sky: what the surface has of them wherever it is seen from. The first lamps' shares are at hand, for they are asked
// again for every point of the lens.
struct Arrives {
    float first[9];
    ArrivesAt at;
    Round round;
    float4 asked;
    uint2 lamps;
    PixelOn pixel;
    float share(uint lamp) { return lamp < 9u ? first[lamp] : at.share(lamp).y; }
};
Arrives arrivesAt(Lit* lit, Scattering s, ArrivesAt arriving, uint draw) {
    Arrives o = {};
    o.lamps = arriving.lamps() & lampsFor(lit, draw);
    o.pixel = pixelOn(lit, s.position, arriving.at.flat);
    o.at = arriving;
    for (uint k = 0; k < min(lit->lamps, 9u); ++k) o.first[k] = arriving.share(k).y;
    if ((lit->kinds & 1u << kLampSky) != 0u) o.round = arriving.around(lit, s.normal.z), o.asked = arriving.mirrored(lit);
    return o;
}
// Of the sky and of the lamps. What comes from all sides alike stays with the surface.
Mirrored mirroredBy(Lit* lit, Scattering s, float open, Arrives arrives, uint2 lamps_ = uint2(~0u)) {  // of these lamps
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    const bool round = (lit->kinds & 1u << kLampSky) != 0u;
    AroundLight* around = (AroundLight*)(lamps + lit->lamps);
    Lobe lobe = lobeOf(s);
    uint4* shapes = (uint4*)(around + (round ? 1 : 0));
    if (round || lampsNeedShape(lit->kinds & kLitLamps)) {
        const LobeTableAt table = { shapes };
        shapeLobe(lobe, s, table);
    }
    Mirrored o = {};
    if (round) {
        float3 fill, diffuse;
        o.light = mirroredRound(around, (lit->kinds & kApart) != 0u, (GlintLight*)(uint64_t(shapes) + uint64_t(kLobeTableBytes)), s, lobe, arrives.round, arrives.asked, fill, diffuse) * open;
    }
    for (uint k = 0; k < lit->lamps; ++k) {
        if (!hasLamp(lamps_ & arrives.lamps, k)) continue;
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k], arrives.pixel);
        if (one.cosine <= 0.0) continue;
        const float3 light = one.mirroredPart() * arrives.share(k);
        o.light += light;
        if (brightness(light) > 1e-4) o.gives[k >> 5u] |= 1u << (k & 31u);
    }
    return o;
}

float3x3 across(float3 n) {
    const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    return float3x3(float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), float3(b, s + n.y * n.y * a, -n.y), n);
}
float3 viewWay(SurfaceCamera c, float2 px) { return c.ahead + c.across * px.x + c.down * px.y; }
float3 inView(SurfaceCamera c, float3 at) {  // where a point is seen, px, and how far off
    const float3 n = cross(c.across, c.down), to = at - c.origin;
    const float depth = dot(to, n) / dot(c.ahead, n);
    const float3 aside = to / depth - c.ahead;
    return float3(dot(aside, c.across) / dot(c.across, c.across), dot(aside, c.down) / dot(c.down, c.down), depth);
}

// A place of a thing when the shutter opens, or when it closes: where it is and the eye is, and how it has turned.
struct Moved {
    float3 at, eye;
    float3x3 was, now;
    float3 turned(float3 v) { return mul(mul(was, v), now); }
};
Moved movedTo(uint e, uint set, SurfaceCamera camera, float3 position, float3 normal, float2 px, float distance) {
    MirrorFrame* at = g.frame;
    const PoseRows then = poseAt(rowsOf(g.posed), set, float(e));
    const SurfaceCamera eye = at->then[e];
    const float size = 40.0 * distance * camera.pixel;
    Moved o;
    o.was = across(normal); o.eye = eye.origin;
    float3 stands[3];
    for (uint k = 0; k < 3u; ++k) {  // the point and two beside it, for how it turns
        float3 q = float3(px, at->depths[0].x + at->depths[0].y / distance);
        if (k > 0u) {
            const float3 from = inView(camera, position + o.was[k - 1u] * size);
            q = float3(from.xy, at->depths[0].x + at->depths[0].y / from.z);
        }
        const float3 on = goes(then, q.xy, q.z);
        stands[k] = eye.origin + viewWay(eye, on.xy) * (at->depths[1u + e].y / (on.z - at->depths[1u + e].x));
    }
    o.at = stands[0];
    const float3 u = normalize(stands[1] - stands[0]), n = normalize(cross(u, stands[2] - stands[0]));
    o.now = float3x3(u, cross(n, u), n);
    return o;
}

// How wide the lens or the shutter's turn has to look beside the lobe for what is mirrored to go its own way; and how much of the
// light a change has to be. A lobe that is wider changes evenly over the lens, which moves a disc by less than a twentieth of it.
static const float kNarrow = 0.15, kSlight = 0.03;
float2 pointOf(uint k) { return k % 2u == 0u ? g.frame->points[k / 2u].xy : g.frame->points[k / 2u].zw; }

// What a pixel's first surface mirrors of the lamps and of the sky, from the middle of the lens and of the shutter; how much brighter it does from
// each of the points and at the shutter's ends.
struct Shines { float3 tint; float turns[8]; float2 when; };
bool shines(int2 p, out Shines o) {
    o = {};
    Lit* lit = litOf(g.shaded);
    MirrorFrame* at = g.frame;
    if (surfaceCount(lit->surfaces, p) == 0u) return false;
    const Surface f = surfaceAt(lit->surfaces, p, 0u);
    if (!f.lit) return false;
    const SurfaceCamera camera = *lit->camera;
    const uint draw = drawOf(g.shaded, f.triangle), set = setsOf(g.posed)[draw];
    const bool bending = bends(set), moving = !bending && posesIn(set) > 1u;
    // Most surfaces are too rough for a lens to see, and their look says so before anything is worked out: the depth is no more than the distance below.
    const Chunk chunk = chunkOf(g.shaded, f.triangle);
    if (!moving && !hasImages(chunk.looks)) {
        Look its = lookOf(chunk);
        holdMaterial(its);
        if (!wearsShader(its) && at->radius <= kNarrow * 2.0 * max(its.emission.w * its.emission.w, 1e-3) * f.depth) return false;
    }
    Look d;
    bool leans, alone;
    float open;
    const Scattering s = scatteringOf(lit->camera, lit, f, p, d, leans, open, alone);
    if (wearsShader(d)) return false;
    const float distance = length(s.position - camera.origin);
    // Where the lobe is wider than the lens looks from the surface, what is mirrored stays with it; and so with what the shutter turns.
    const float wide = max(2.0 * s.width, 1e-5), sees = at->radius / distance / wide;
    if (sees <= kNarrow && !moving) return false;
    const float2 px = float2(p) + f.place;
    bool2 turns = false;
    Moved moved[2] = {};
    if (moving) for (uint e = 0; e < 2u; ++e) {
        moved[e] = movedTo(e, set, camera, s.position, s.normal, px, f.depth);
        const float3 normal = moved[e].turned(s.normal), toEye = normalize(moved[e].eye - moved[e].at);
        turns[e] = length(reflect(-toEye, normal) - reflect(-s.toEye, s.normal)) > kNarrow * wide;
    }
    if (sees <= kNarrow && !any(turns)) return false;
    ArrivesAt arriving = { lit, f, p, leans };
    if ((lit->kinds & kManyLit) != 0u) arriving.known = manyAt(lit->many, camera, p, f, s.position);
    const Arrives arrives = arrivesAt(lit, s, arriving, draw);
    const Mirrored shows = mirroredBy(lit, s, open, arrives);
    const float bright = brightness(shows.light), much = saturate(d.base.a);  // of glass, what its layer has
    if (bright < 1e-5) return false;
    for (uint e = 0; e < 2u; ++e) if (turns[e]) {
        Scattering then = s;
        then.position = moved[e].at; then.normal = moved[e].turned(s.normal);
        then.toEye = normalize(moved[e].eye - then.position); then.nv = viewCosine(then.normal, then.toEye);
        o.when[e] = brightness(mirroredBy(lit, then, open, arrives).light) - bright;
    }
    // Three points first: where they and the middle lie on one plane, the others do too. And a lamp that none of these see gives the others nothing.
    if (sees > kNarrow) {
        const float3 right = normalize(camera.across) * at->radius, down = normalize(camera.down) * at->radius;
        uint left = 255u;
        uint2 gives = shows.gives;
        for (uint n = 0; n < 8u && left != 0u; ++n) {
            const uint k = n < 3u ? at->asked >> 4u * n & 15u : firstbitlow(left);
            left &= ~(1u << k);
            const float2 to = pointOf(k);
            Scattering then = s;
            then.toEye = normalize(camera.origin + right * to.x + down * to.y - s.position);
            then.nv = viewCosine(then.normal, then.toEye);
            const Mirrored there = mirroredBy(lit, then, open, arrives, n < 3u ? uint2(~0u) : gives);
            gives |= there.gives;
            o.turns[k] = brightness(there.light) - bright;
            if (n == 2u) {
                const uint3 of = uint3(at->asked & 15u, at->asked >> 4u & 15u, at->asked >> 8u & 15u);
                const float2 a = pointOf(of.x), b = pointOf(of.y) - a, c = pointOf(of.z) - a;
                const float over = 1.0 / (b.x * c.y - b.y * c.x), e = o.turns[of.y] - o.turns[of.x], h = o.turns[of.z] - o.turns[of.x];
                const float2 rises = float2(e * c.y - h * b.y, h * b.x - e * c.x) * over;
                if (abs(o.turns[of.x] - dot(rises, a)) > kSlight * bright) continue;
                for (uint m = 0; m < 8u; ++m) if ((left >> m & 1u) != 0u) o.turns[m] = o.turns[of.x] + dot(rises, pointOf(m) - a);
                break;
            }
        }
    }
    o.tint = shows.light;
    for (uint k = 0; k < 8u; ++k) o.turns[k] *= much;
    o.when *= much;
    return true;
}
// Of a pixel without any it is nothing, and not left as it was: who reads between pixels has a share of each.
void store(int2 p, bool some, Shines o) {
    if (!some) o = {};
    g.tint.Store(p, some ? float4(roundHalf3(o.tint), 1.0) : float4(0));
    g.turn0.Store(p, float4(o.turns[0], o.turns[1], o.turns[2], o.turns[3]));
    g.turn1.Store(p, float4(o.turns[4], o.turns[5], o.turns[6], o.turns[7]));
    g.when.Store(p, o.when);
}

// Of each 2 x 2 pixels the first. Of the others those between such that are of one draw and show nearly the same have a mean of it, where the view
// shows them as bright as these; and the rest are looked at one by one.
static const float kAlike = 0.15;
static const uint kRow = 256u;  // the groups of the dispatch over the rest lie in rows of so many
uint2 tilesOver() { return (g.size + 15u) / 16u; }
groupshared uint groupSome;
[shader("compute")]
[numthreads(8, 8, 1)]
void csLead(uint3 i : SV_DispatchThreadID, uint3 tile : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0u) groupSome = 0u;
    GroupMemoryBarrierWithGroupSync();
    const int2 p = int2(2u * i.xy);
    const bool in = all(p < int2(g.size));
    Shines o = {};
    const bool some = in && shines(p, o);
    if (some) InterlockedOr(groupSome, 1u);
    GroupMemoryBarrierWithGroupSync();
    if (in && groupSome != 0u) store(p, some, o);
    if (lane == 0u) g.tiles[tile.y * tilesOver().x + tile.x] = groupSome;
}
bool tileShines(int2 at) { return g.tiles[at.y * int(tilesOver().x) + at.x] != 0u; }
// Of a pixel's tile: 1 where something in it shines, 2 where something in one beside it does, or 0.
uint shinesBy(uint2 px) {
    const int2 at = int2(px / 16u), across = int2(tilesOver());
    if (tileShines(at)) return 1u;
    for (int y = -1; y < 2; ++y) for (int x = -1; x < 2; ++x) {
        const int2 q = at + int2(x, y);
        if (all(q >= 0) && all(q < across) && tileShines(q)) return 2u;
    }
    return 0u;
}
groupshared uint groupLeft[2];
groupshared uint groupFirst;
uint drawAt(int2 p) {
    const Surfaces v = litOf(g.shaded)->surfaces;
    return surfaceCount(v, p) == 0u ? ~0u : drawOf(g.shaded, surfaceAt(v, p, 0u).triangle);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csSpread(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint by_ = shinesBy(8u * group.xy);
    if (by_ == 0u) return;
    if (by_ == 2u) { if (all(i.xy < g.size)) store(int2(i.xy), false, {}); return; }
    if (lane < 2u) groupLeft[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const int2 p = int2(i.xy);
    bool mine = all(i.xy < g.size) && any((i.xy & 1u) != 0u);
    if (mine) {
        const uint draw = drawAt(p);
        const int2 first = p & ~1, more = p & 1;
        const uint n = (1u + uint(more.x)) * (1u + uint(more.y));
        bool same = true, some = false, none = false;
        float4 tint = 0.0, lo0 = 1e9, hi0 = -1e9, lo1 = 1e9, hi1 = -1e9, sum0 = 0.0, sum1 = 0.0;
        float2 lo2 = 1e9, hi2 = -1e9, sum2 = 0.0;
        float bright = 0.0, seen = 0.0;
        for (uint k = 0; k < n && same; ++k) {
            const int2 q = first + 2 * (more.x == 0 ? int2(0, int(k)) : int2(int(k & 1u), int(k >> 1u)));
            if (any(q >= int2(g.size)) || drawAt(q) != draw) { same = false; break; }
            if (!tileShines(q / 16)) { none = true; continue; }  // csLead has left it, and another group clears it meanwhile
            const float4 t = g.tint.Load(q);
            if (t.a <= 0.0) { none = true; continue; }
            some = true;
            const float4 a = g.turn0.Load(q), b = g.turn1.Load(q);
            const float2 c = g.when.Load(q);
            lo0 = min(lo0, a); hi0 = max(hi0, a); lo1 = min(lo1, b); hi1 = max(hi1, b); lo2 = min(lo2, c); hi2 = max(hi2, c);
            tint += t; sum0 += a; sum1 += b; sum2 += c;
            bright = max(bright, brightness(t.rgb));
            if (g.frame->seen != 0u) seen += brightness(g.seen.Load(int3(q, 0)).rgb);
        }
        if (draw == ~0u) { mine = false; store(p, false, {}); }
        else if (same && !(some && none)) {
            const float4 a = hi0 - lo0, b = hi1 - lo1;
            const float2 c = hi2 - lo2;
            const float most = max(max(max(a.x, a.y), max(a.z, a.w)), max(max(max(b.x, b.y), max(b.z, b.w)), max(c.x, c.y)));
            const float by = 1.0 / float(n);
            if (!some) { mine = false; store(p, false, {}); }
            else if (most < kAlike * bright && (g.frame->seen == 0u || abs(brightness(g.seen.Load(int3(p, 0)).rgb) - seen * by) < kAlike * max(bright, seen * by))) {
                mine = false;
                g.tint.Store(p, tint * by); g.turn0.Store(p, sum0 * by); g.turn1.Store(p, sum1 * by); g.when.Store(p, sum2 * by);
            }
        }
        if (mine) InterlockedOr(groupLeft[lane >> 5u], 1u << (lane & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 left = uint2(groupLeft[0], groupLeft[1]);
    const uint all = countbits(left.x) + countbits(left.y);
    if (all == 0u) return;
    if (lane == 0u) {
        uint n;
        InterlockedAdd(g.left[3], all, n);
        const uint groups = (n + all + 63u) / 64u;
        InterlockedMax(g.left[0], min(groups, kRow));
        InterlockedMax(g.left[1], (groups + kRow - 1u) / kRow);
        InterlockedMax(g.left[2], 1u);
        groupFirst = n;
    }
    GroupMemoryBarrierWithGroupSync();
    if (mine) g.left[4u + groupFirst + (lane < 32u ? countbits(left.x & ((1u << lane) - 1u)) : countbits(left.x) + countbits(left.y & ((1u << (lane - 32u)) - 1u)))] = i.x | i.y << 16u;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csRest(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = 64u * (group.y * kRow + group.x) + lane;
    if (n >= g.left[3]) return;
    const uint at = g.left[4u + n];
    const int2 p = int2(at & 0xffffu, at >> 16u);
    Shines o;
    const bool some = shines(p, o);
    store(p, some, o);
}
