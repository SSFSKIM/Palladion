// What the edges bench's kernels read: a view's solids as solids.h has them, on the GPU.
#pragma once
struct Step {
    float4 camPos, camBack, env, lightDir[8], lightE[8], background;
    uint4 size, band;
};
struct Record {
    float4 mvp[4], model[4], normal[3], base, emission, params;
    uint4 meta;
};
// Of 1 << kChunkBits triangles of one draw. ring: for each side of its triangles, another triangle of the mesh that has it.
struct Chunk { uint draw, both, count, first; uint* mesh; uint* indices; uint* ring; uint64_t pad; };
static const uint kChunkBits = 7;
struct Scene {
    Step step;
    float4 origin, ahead, across, down;  // a place's line of sight (view3d/surfaces.slang's SurfaceCamera); w: perspective, -, a pixel's side, -
    float2 px;                           // clip units a pixel
    uint2 size;
    uint2 tiles;
    uint2 pad;
    Record* records;
    Chunk* chunks;
};
float3 at3(uint* w, uint i) { return float3(asfloat(w[i]), asfloat(w[i + 1]), asfloat(w[i + 2])); }

struct Tri {
    Record* r;
    uint draw;
    uint3 v;  // words of its corners in the mesh
    uint* mesh;
    float3 pa, pb, pc;
    float3 bc, ca, ab;  // of the corners' places crossed: x and y in pixels from the pixel's corner, times w, and w
    bool front, both;
    // The corners' shares of the plane's point at a place in the pixel.
    float3 shares(float2 place) {
        const float3 w = float3(dot(bc, float3(place, 1)), dot(ca, float3(place, 1)), dot(ab, float3(place, 1)));
        return w / (w.x + w.y + w.z);
    }
    float3 point(float3 w) { return pa * w.x + pb * w.y + pc * w.z; }
    // Its corners' normals mixed; not past its sides, where a thin one's would run away.
    float3 normal(float3 w) {
        w = max(w, 0), w /= w.x + w.y + w.z;
        return at3(mesh, v.x + 3) * w.x + at3(mesh, v.y + 3) * w.y + at3(mesh, v.z + 3) * w.z;
    }
};
float4 clipOf(Record* r, float3 p) { return r->mvp[0] * p.x + r->mvp[1] * p.y + r->mvp[2] * p.z + r->mvp[3]; }
// A corner about a place of the picture, in pixels, so that a small or thin triangle keeps its sides.
float3 aboutPixel(Scene* s, float4 q, int2 p) {
    return float3((q.xy - (float2(p) * s->px * float2(1, -1) + float2(-1, 1)) * q.w) * float2(1, -1) / s->px, q.w);
}
Tri triangleOf(Scene* s, uint id, int2 p) {
    Tri t;
    const Chunk c = s->chunks[(id - 1) >> kChunkBits];
    uint* i = c.indices + 3 * ((id - 1) & ((1u << kChunkBits) - 1));
    t.r = s->records + c.draw, t.draw = c.draw, t.v = uint3(i[0], i[1], i[2]) * 6, t.mesh = c.mesh, t.both = c.both != 0;
    t.pa = at3(c.mesh, t.v.x), t.pb = at3(c.mesh, t.v.y), t.pc = at3(c.mesh, t.v.z);
    const float3 a = aboutPixel(s, clipOf(t.r, t.pa), p), b = aboutPixel(s, clipOf(t.r, t.pb), p), g = aboutPixel(s, clipOf(t.r, t.pc), p);
    t.bc = cross(b, g), t.ca = cross(g, a), t.ab = cross(a, b);
    t.front = dot(a, t.bc) < 0;  // y runs down here
    return t;
}
float3 turned(Record* r, float3 n) { return (r->normal[0] * n.x + r->normal[1] * n.y + r->normal[2] * n.z).xyz; }
float3 worldOf(Record* r, float3 p) { return (r->model[0] * p.x + r->model[1] * p.y + r->model[2] * p.z + r->model[3]).xyz; }
float3 flatOf(Scene* s, Tri t) {
    const float3 n = normalize(turned(t.r, cross(t.pb - t.pa, t.pc - t.pa)));
    const float3 to = s->step.camPos.w > .5 ? s->step.camPos.xyz - worldOf(t.r, t.pa) : s->step.camBack.xyz;
    return dot(n, to) < 0 ? -n : n;
}
float3 shadingNormal(Tri t, float3 w) {
    const float3 n = normalize(turned(t.r, t.normal(w)));
    return t.front == (t.r->meta.y != 0) ? -n : n;
}
float depthOf(Scene* s, float3 world) { return dot(s->step.camPos.xyz - world, s->step.camBack.xyz); }

static const float2 kFour[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };
static const float2 kEight[8] = { float2(9, 5) / 16, float2(7, 11) / 16, float2(13, 9) / 16, float2(5, 3) / 16, float2(3, 13) / 16, float2(1, 7) / 16, float2(11, 15) / 16, float2(15, 1) / 16 };

uint octahedral(float3 n, uint bits) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const float2 e = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    const uint2 u = uint2(saturate(e * 0.5 + 0.5) * float((1u << bits) - 1u) + 0.5);
    return u.x | u.y << bits;
}
float3 fromOctahedral(uint p, uint bits) {
    const uint m = (1u << bits) - 1u;
    const float2 e = float2(p & m, p >> bits & m) / float(m) * 2.0 - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    return normalize(n);
}
// A pixel's first surface lies in two pictures of two words, as surfaces.slang has it: k is the depth, and the flat normal in
// 28 bits with a count in 4 (0: the background alone; 1: this surface alone, everywhere; else the pixel's surfaces are in
// `rest`, one after another from where `more` says, how many the first one tells); s is the shading normal in 22 bits with
// the place in the pixel in 10, and the triangle.
struct Seen { float depth; float3 flat, normal; float2 place; uint triangle; };
uint3 packSurface(Seen f) {
    const uint2 at = uint2(saturate(f.place) * 31 + .5);
    return uint3(octahedral(f.flat, 14), octahedral(f.normal, 11) | at.x << 22 | at.y << 27, f.triangle);
}
Seen unpackSurface(uint depth, uint3 w) {
    Seen f;
    f.depth = asfloat(depth), f.flat = fromOctahedral(w.x & 0xfffffffu, 14), f.normal = fromOctahedral(w.y & 0x3fffffu, 11);
    f.place = float2(w.y >> 22 & 31u, w.y >> 27) / 31, f.triangle = w.z;
    return f;
}
struct Rest { uint depth, flat, normal, triangle; uint2 mask; uint count, places; };  // mask: of so many places in the pixel
// Of two pixels' tags (find1.slang): another draw, or another way it faces.
bool differ(uint a, uint b) {
    if (a == b) return false;
    if ((a >> 22) == (b >> 22) && abs(int(a & 2047) - int(b & 2047)) < 180 && abs(int(a >> 11 & 2047) - int(b >> 11 & 2047)) < 180) return false;  // no more than about 20 degrees
    return (a >> 22) != (b >> 22) || dot(fromOctahedral(a & 0x3fffffu, 11), fromOctahedral(b & 0x3fffffu, 11)) < .9;
}
// A shown colour in OKLab times 100 in 32 bits: ten for L, eleven each for a and b (shade.slang's SHOWN, apart.slang).
uint3 labBits(float3 v) { return uint3(clamp(float3(v.x * 10, (v.y + 50) * 20, (v.z + 50) * 20), 0, float3(1023, 2047, 2047)) + .5); }
float3 labOf(uint w) { return float3(w & 1023, w >> 10 & 2047, w >> 21) * float3(.1, .05, .05); }
// About how a colour shows, in OKLab times 100: the look only bends what is near white or above it, so it is cut there.
float3 shownLab(float3 c) {
    c = saturate(c);
    const float3 m = pow(float3(dot(c, float3(.4122, .5363, .0514)), dot(c, float3(.2119, .6807, .1074)), dot(c, float3(.0883, .2817, .6300))), 1 / 3.0);
    return float3(dot(m, float3(21.05, 79.36, -.41)), dot(m, float3(197.8, -242.86, 45.06)), dot(m, float3(2.59, 78.28, -80.87)));
}
