// Finds the surfaces of each pixel (surfaces.slang) from the numbers of the triangles that its samples see (ids.slang):
// csFindSurfaces where that is one triangle, csFindLeft in the pixels that show several.
import palladion.gpu.bump;
import palladion.gpu.push;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "surfaces.slang"
#include "left_over.slang"

struct Find {
    Shaded* shaded;       // a SurfaceCamera follows its step's record
    [MayBeNullIn("csFindSurfaces")] BumpCounter* pool;    // of `rest`, in words
    uint4* rest;
    uint* left;           // left_over.slang's
    uint2 origin, end;    // px: a multiple of eight, and where the picture or the chunk ends
    uint from, copies;    // the first triangle's number that it looks for, of the scene's own and of the copies' after them: what a
                          // sample sees before that is none
    DescriptorHandle<Texture2DMS<uint>> ids;
    DescriptorHandle<WTexture2D<uint2>> k;
    DescriptorHandle<WTexture2D<uint2>> s;
    DescriptorHandle<WTexture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Find> g;

struct Found {
    float3 at, normal, flat;  // sums over its samples, of unit normals
    uint samples, first, draw, place;  // the place: two copies of one draw are two surfaces
};

// Towards the camera from a point.
float3 toCamera(float3 at) { return g.shaded->step[0].camPos.w > 0.5 ? g.shaded->step[0].camPos.xyz - at : g.shaded->step[0].camBack.xyz; }
float depthAt(float3 at) { return dot(g.shaded->step[0].camPos.xyz - at, g.shaded->step[0].camBack.xyz); }

// A triangle as each of its samples has it.
struct Seen {
    Placed place;
    bool lit;
    Corners t;
    float3 flat;
    bool back;  // seen from the side that its normals point away from
};
Seen seenOf(uint id, Chunk chunk) {
    Seen o;
    o.place = placeOf(chunk);
    o.lit = (chunk.looks & kFlagDisplay) == 0u;
    o.t = cornersOf(id, chunk, o.place);
    const float3 flat = o.place.normal(cross(o.t.pb - o.t.pa, o.t.pc - o.t.pa));
    o.flat = flat / max(length(flat), 1e-30);
    o.back = dot(o.flat, toCamera(o.place.point(o.t.pa))) < 0.0;
    if (o.back) o.flat = -o.flat;
    return o;
}
bool behind(Seen v) { return v.back; }
// The shading normal, turned as sceneRadiance turns it.
float3 normalOf(Seen v, float3 shares) {
    const float3 n = normalize(v.place.normal(v.t.normal(shares)));
    return behind(v) ? -n : n;
}

float2 middle(uint samples) {
    float2 sum = 0.0;
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        if ((samples >> s & 1u) != 0u) sum += kSurfaceSamples[s];
    return sum / float(max(countbits(samples), 1u));
}

// Triangles of one draw are on one surface where their normals are within 25 degrees and their planes within 1.5 pixels.
static const float kAlike = 0.9, kNear = 1.5;
// Where parts pass through one another the middle of what the samples see may lie inside one of them. A surface whose
// samples are further apart than this, in pixels along its normal, has its point at the sample nearest the middle.
static const float kApart = 0.1;

// The triangles of a pixel's samples, 0 for none; and the samples that have one.
uint trianglesOf(int2 p, out uint id[4]) {
    uint covered = 0;
    const uint scene = (g.shaded->count + g.shaded->pictures) << g.shaded->bits;  // the scene's last number
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        id[s] = loadMS(g.ids, p, int(s));
        if (id[s] < g.copies && (id[s] < g.from || id[s] > scene)) id[s] = 0u;
        if (id[s] != 0u) covered |= 1u << s;
    }
    return covered;
}

// Of a pixel that shows one triangle, or none. False for another.
bool findOne(int2 p, out uint lo, out uint hi) {
    uint id[4];
    const uint covered = trianglesOf(p, id), one = max(max(id[0], id[1]), max(id[2], id[3]));
    lo = min(min(id[0], id[1]), min(id[2], id[3]));
    hi = one;
    if (covered == 0u) {
        g.k.Store(p, uint2(0));
        return true;
    }
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        if (id[s] != one && id[s] != 0u) return false;
    const Seen v = seenOf(one, chunkOf(g.shaded, one));
    const float3 w = v.t.shares(float2(p) + middle(covered), pictureSize());
    g.k.Store(p, packK(depthAt(v.place.point(v.t.point(w))), v.flat, 1u));
    g.s.Store(p, packS(normalOf(v, w), covered, 0u, v.lit, behind(v), one));
    return true;
}

void find(int2 p) {
    uint id[4];
    const uint covered = trianglesOf(p, id);
    SurfaceCamera* camera = (SurfaceCamera*)(g.shaded->step + 1);
    // Each triangle is read once, for all of its samples, which stay together.
    float3 at[4], flat[4];
    Found found[4];
    uint count = 0, todo = covered, lit = 0, back = 0;
    while (todo != 0u) {
        const uint which = id[firstbitlow(todo)];
        const Chunk chunk = chunkOf(g.shaded, which);
        const Seen v = seenOf(which, chunk);
        Found t;
        t.at = 0.0, t.normal = 0.0, t.flat = 0.0, t.samples = 0u;
        t.first = firstbitlow(todo), t.draw = chunk.draw, t.place = chunk.place;
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if (id[s] == which) {
                const float3 w = v.t.shares(float2(p) + kSurfaceSamples[s], pictureSize());
                at[s] = v.place.point(v.t.point(w)), flat[s] = v.flat;
                t.at += at[s], t.normal += normalOf(v, w), t.flat += v.flat;
                t.samples |= 1u << s;
            }
        todo &= ~(t.samples | 1u << t.first);  // with its own, whatever the target reads the second time: a loop without an end hangs the card
        if (v.lit) lit |= t.samples;
        if (behind(v)) back |= t.samples;
        const float3 mean = t.at / float(countbits(t.samples)), normal = normalize(t.normal);
        const float near = kNear * camera->pixel * (camera->perspective != 0.0 ? depthAt(mean) : 1.0);
        uint k = 0;
        for (; k < count; ++k)
            if (found[k].draw == t.draw && found[k].place == t.place && dot(normalize(found[k].normal), normal) > kAlike &&
                abs(dot(mean - found[k].at / float(countbits(found[k].samples)), normalize(found[k].flat))) < near) break;
        if (k == count) {
            found[count++] = t;
            continue;
        }
        found[k].at += t.at, found[k].normal += t.normal, found[k].flat += t.flat;
        found[k].samples |= t.samples;
    }

    uint rest = 0;
    if (count > 1u) {
        const uint words = bumpTakeGuarded(g.pool, 4u * (count - 1u));
        if (bumpRefused(words)) count = 1u;  // the frame is drawn again
        else rest = words / 4u, g.more.Store(p, rest);
    }
    for (uint k = 0; k < count; ++k) {
        const Found f = found[k];
        const float3 mean = f.at / float(countbits(f.samples));
        const float2 place = middle(f.samples);
        float3 up = f.flat / max(length(f.flat), 1e-30);
        // Where the line of sight at the samples' middle meets the surface's plane, within the samples' depths.
        const float2 px = float2(p) + place;
        const float3 aside = camera->across * px.x + camera->down * px.y;
        const float3 way = camera->ahead + (camera->perspective != 0.0 ? aside : float3(0));
        const float3 from = camera->origin + (camera->perspective != 0.0 ? float3(0) : aside);
        float nearest = 1e30, farthest = -1e30, apart = 0.0, best = 9.0;
        uint middlemost = 0;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            if ((f.samples >> s & 1u) == 0u) continue;
            const float depth = depthAt(at[s]);
            nearest = min(nearest, depth), farthest = max(farthest, depth);
            apart = max(apart, abs(dot(at[s] - mean, up)));
            const float off = distance(kSurfaceSamples[s], place);
            if (off < best - 1e-4) best = off, middlemost = s;
        }
        float depth = dot(mean - from, up) / dot(way, up);
        depth = depth >= nearest ? min(depth, farthest) : nearest;  // and where the plane is seen from its edge
        uint named = 0, of = f.first;
        if (apart > kApart * camera->pixel * (camera->perspective != 0.0 ? depth : 1.0)) {
            named = 1u + middlemost, of = middlemost;
            depth = depthAt(at[of]), up = flat[of];
        }
        const uint2 a = packK(depth, up, k == 0u ? count : 0u);
        const uint2 b = packS(normalize(f.normal), f.samples, named, (lit >> of & 1u) != 0u, (back >> of & 1u) != 0u, id[of]);
        if (k == 0u) g.k.Store(p, a), g.s.Store(p, b);
        else g.rest[rest + k - 1u] = uint4(a, b);
    }
}

// Study 18. The head of each 8x8 in "more" is spare unless the head pixel has a
// second surface, in which case csFindLeft replaces it with a rest address (<2^30).
// A high bit proves the whole tile is one chunk, including where the triangles
// change within a pixel. Bit 30: in that case the pixel may have a second surface.
// ~0 means completely empty. Chunks identify copies, not just their parent.
groupshared uint leastId, mostId;
[shader("compute")]
[numthreads(8, 8, 1)]
void csFindSurfaces(uint3 t : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const uint2 p = t.xy + g.origin;
    bool left = false;
    uint lo = 0, hi = 0;
    if (all(p < g.end)) left = !findOne(int2(p), lo, hi);
    if (lane == 0u) leastId = ~0u, mostId = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint least = WaveActiveMin(lo), most = WaveActiveMax(hi);
    if (WaveIsFirstLane()) {
        InterlockedMin(leastId, least);
        InterlockedMax(mostId, most);
    }
    fileLeft(g.left, int2(p), left, lane);
    if (lane == 0u) {
        const uint first = (leastId - 1u) >> g.shaded->bits;
        const bool one = leastId != 0u && first == ((mostId - 1u) >> g.shaded->bits) && first < 0x3fffffffu;
        const bool edges = (groupLeft[0] | groupLeft[1]) != 0u;
        const uint word = mostId == 0u ? ~0u : one ? 0x80000000u | (edges ? 0x40000000u : 0u) | first : 0u;
        g.more.Store(p, word);
        if (uint64_t(g.pool) != 0u) {
            uint* counts = (uint*)(g.pool + 1);
            InterlockedAdd(counts[mostId == 0u ? 0 : !one ? 4 : leastId == mostId ? 1 : edges ? 3 : 2], 1u);
            InterlockedAdd(counts[5], countbits(groupLeft[0]) + countbits(groupLeft[1]));
        }
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csFindLeft(uint3 t : SV_DispatchThreadID) {
    int2 p;
    if (leftPixel(g.left, t.xy, g.end.x, g.origin.y, p)) find(p);
}
