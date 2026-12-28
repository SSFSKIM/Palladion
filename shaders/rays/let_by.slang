// What a ray loses at a triangle that is not opaque: by its draw, what the glass takes, or what the images on it say at the
// place that the ray meets, and nothing where a cutter took the surface away (view3d/takes.h has the words and the records).
// For every kernel that asks rays of the scene.
#pragma once
#include "../view3d/cutter.slang"
#include "../view3d/surface_image.slang"
#include "../view3d/mark_cover.slang"
#include "../view3d/mark_tree.slang"

// In whole numbers, whose sum is the same in any order: half the light; and all of it, which blocks as a wall does.
static const uint kTakes = 1u << 20, kTakesAll = 1u << 30;
float lets(uint took) { return took == 0u ? 1.0 : exp2(-float(took) / float(kTakes)); }

// An image that lets light through its surface; view3d/abi.h's RayImage. By a Cut a place is a hole or it is none; an image
// whose alpha counts thins it.
struct RayImage {
    SurfaceImage image;
    uint* mesh;       // six words a vertex, a position first; 0 for a surface given as a formula
    uint uv;          // from there to the image's u and v, in words, two a vertex
    uint indices;     // and to the indices; of a formula 1 where its triangles wind the other way about (expr/abi.h, I)
    uint across, down;  // of a formula, the samples of its grid; of a mesh, 0 and 0; or where its places are not there but the frame's
                        // own, how much of u and v a square unit of it has in the mean, as a float's bits
    uint more;        // whether another image of the same surface follows
    float opacity;
    float* sizes;     // of a field, across is triangles per copy and sizes its row's constant scale, if any
    uint width;
    float volume;     // how much the transform below those matrices scales a volume
    uint* selected;   // of a field split by child: the rows of this one
    uint64_t pad;
};

struct RayCuts {  // view3d/abi.h's
    uint count, shape[4];
    uint next;  // what is left of the surface takes this: a word without cutters
    uint marks;  // what is painted onto it, as many RayMarks from `first` bytes behind this on
    uint first;
    float pane;  // of a painted one, how opaque it is by itself, but for what fades its paint too
    uint tree;   // a MarkTree of theirs, so many bytes behind this; 0: all are asked
    uint pad[2];
    CutterPlace places[4];
};
struct RayMark {  // view3d/abi.h's: of a mark whose paint stops light
    CutterPlace to;
    MarkShape shape;
    SurfaceImage image;
    uint* mesh;      // six words a vertex, a place and a normal; 0 where a ray can't tell the normal: then it counts whichever way it leans
    uint indices;    // and to the indices, in words
    uint bits;       // kRayMark...
    float opacity;
    uint pad[3];
};
static const uint kRayMarkPictured = 1u, kRayMarkSheet = 2u, kRayMarkFromScene = 4u, kRayMarkFront = 8u, kRayMarkBack = 16u;
// How a step in the scene lies in the mesh, by its rows: the whole way back, or a thin plate's paint would fade at its edges for the
// plate's thinness, and that of a sheared one not at all. One that is pressed flat has no way back: each of its own ways counts by
// itself, and one without a length not.
float3x3 backFrom(float3x4 placed) {
    float3 a = placed._m00_m10_m20, b = placed._m01_m11_m21, c = placed._m02_m12_m22;
    const float3 long = max(float3(length(a), length(b), length(c)), 1e-30);
    a /= long.x, b /= long.y, c /= long.z;
    const float room = dot(cross(a, b), c);
    if (abs(room) > 1e-5) return float3x3(cross(b, c) / (room * long.x), cross(c, a) / (room * long.y), cross(a, b) / (room * long.z));
    const float least = 1e-9 * max(long.x, max(long.y, long.z));
    return float3x3(long.x > least ? a / long.x : 0.0, long.y > least ? b / long.y : 0.0, long.z > least ? c / long.z : 0.0);
}
// How much of a place one leaves painted; bareAt's.
float paintAt(RayMark m, uint triangle, float2 corner, float3 at, float3 there, float3x3 back, float3x4 placed, float wide, float3 way) {
    const bool scene = (m.bits & kRayMarkFromScene) != 0u;
    const float3 q = m.to.into(scene ? there : at);
    // How far `wide` metres of the scene reach in the mark, along each of its axes.
    const float3 reach = wide * float3(length(scene ? m.to.rows[0].xyz : mul(m.to.rows[0].xyz, back)), length(scene ? m.to.rows[1].xyz : mul(m.to.rows[1].xyz, back)), length(scene ? m.to.rows[2].xyz : mul(m.to.rows[2].xyz, back)));
    const float3 x = float3(reach.x, 0.0, 0.0), y = float3(0.0, reach.y, 0.0);
    float share = markWithin(m.shape, q, x, y) * m.opacity;
    if (share > 0.0 && uint64_t(m.mesh) != 0u) {
        uint* corners = m.mesh + m.indices + 3u * triangle;
        const float3 w = float3(1.0 - corner.x - corner.y, corner);
        float3 n = 0.0, p[3];
        [ForceUnroll] for (uint c = 0u; c < 3u; ++c) {
            float* v = (float*)(m.mesh + 6u * corners[c]);
            n += w[c] * float3(v[3], v[4], v[5]), p[c] = float3(v[0], v[1], v[2]);
        }
        if (scene) {  // as Placed.normal has it
            const float3 a = placed._m00_m10_m20, b = placed._m01_m11_m21, d = placed._m02_m12_m22;
            n = (n.x * cross(b, d) + n.y * cross(d, a) + n.z * cross(a, b)) * (dot(cross(a, b), d) < 0.0 ? -1.0 : 1.0);
        }
        const float leans = markLeans(m.to, n);
        const bool sheet = (m.bits & kRayMarkSheet) != 0u, front = dot(cross(p[1] - p[0], p[2] - p[0]), way) < 0.0;
        if (sheet && any(way != 0.0) && (m.bits & ((leans > 0.0) == front ? kRayMarkFront : kRayMarkBack)) == 0u) return 0.0;
        share *= markFacing(m.shape, sheet ? abs(leans) : leans);
    }
    if (share > 0.0 && (m.bits & kRayMarkPictured) != 0u) share *= markPicture(m.image, m.shape, q, x, y).a;
    return share;
}
// How much of a place paint leaves free. `way`: the ray's, in the mesh's space, where it stands for an eye, which sees a sheet from one of
// its sides; 0 where it brings light, which paint on either stops.
float bareAt(RayMark* marks, uint count, MarkTree* tree, uint triangle, float2 corner, float3 at, float3x4 placed, float wide, float3 way) {
    const float3x3 back = backFrom(placed);
    const float3 there = mul(placed, float4(at, 1.0));
    const float reach = 0.5 * wide * sqrt(dot(back[0], back[0]) + dot(back[1], back[1]) + dot(back[2], back[2]));
    float bare = 1.0;
    uint from = 0u;
    while (true) {
        const NearMarks here = marksNear(tree, count, from, at, reach, there, 0.5 * wide);
        for (uint k = 0u; k < here.count; ++k) bare *= 1.0 - paintAt(marks[here.at[k]], triangle, corner, at, there, back, placed, wide, way);
        if (!here.more || bare == 0.0) return bare;
        from = here.at[kNearMarks - 1u] + 1u;
    }
}

// A draw's word: with the upper bit, where its images are, in sixteens of a byte from `base`; with the one below it too, its
// cutters; else what it takes.
bool imaged(uint word) { return (word >> 31) != 0u; }
// By the images whose word it is.
uint takenByImages(uint64_t base, uint word, uint triangle, float2 corner, float3 at, float3x4 placed, float wide) {
    float share = 1.0;
    for (RayImage* h = (RayImage*)(base + 16u * uint64_t(word & 0x3fffffffu));; ++h) {
        const SurfaceImage m = h->image;
        float2 a, b, c;
        float finer = 0.0;  // texels to a metre
        if (uint64_t(h->mesh) == 0u) {
            const uint cell = triangle >> 1, first = cell / (h->across - 1u) * h->across + cell % (h->across - 1u);
            uint second = first + 1u, third = first + h->across + 1u;
            if ((triangle & 1u) != 0u) second = third, third = first + h->across;
            if (h->indices != 0u) { const uint other = second; second = third, third = other; }
            const float2 sides = 1.0 / float2(h->across - 1u, h->down - 1u);
            a = float2(first % h->across, first / h->across) * sides;
            b = float2(second % h->across, second / h->across) * sides - a;
            c = float2(third % h->across, third / h->across) * sides - a;
        } else {
            const uint each = h->across;
            uint* corners = h->mesh + h->indices + 3u * (each != 0u ? triangle % each : triangle);
            const uint3 i = uint3(corners[0], corners[1], corners[2]);
            float2* uv = (float2*)(h->mesh + h->uv);
            a = uv[i.x], b = uv[i.y] - a, c = uv[i.z] - a;
            if (h->down == 0u) {
                float* v = (float*)h->mesh;
                const float3 o = float3(v[6u * i.x], v[6u * i.x + 1u], v[6u * i.x + 2u]);
                const float3 p = mul(placed, float4(float3(v[6u * i.y], v[6u * i.y + 1u], v[6u * i.y + 2u]) - o, 0.0));
                const float3 q = mul(placed, float4(float3(v[6u * i.z], v[6u * i.z + 1u], v[6u * i.z + 2u]) - o, 0.0));
                const float2 s = float2(dot(m.u.xy, b), dot(m.v.xy, b)), t = float2(dot(m.u.xy, c), dot(m.v.xy, c)), n = texelsOf(m);
                const float area = length(cross(p, q));
                if (area > 0.0) finer = sqrt(abs(s.x * t.y - s.y * t.x) * n.x * n.y / area);
            } else {
                const float2 n = texelsOf(m);
                float larger = abs(dot(placed[0].xyz, cross(placed[1].xyz, placed[2].xyz)));  // what it holds, by the way it is placed
                if (each != 0u) {
                    larger *= h->volume;
                    if (h->width != 0u) {
                        const uint row = triangle / each;
                        float* atSize = h->sizes + (uint64_t(h->selected) == 0u ? row : h->selected[row]) * h->width;
                        larger *= abs(h->width == 1u ? atSize[0] * atSize[0] * atSize[0] : atSize[0] * atSize[1] * atSize[2]);
                    }
                }
                if (larger > 0.0) finer = sqrt(abs(m.u.x * m.v.y - m.u.y * m.v.x) * n.x * n.y * asfloat(h->down)) / pow(larger, 1.0 / 3.0);
            }
        }
        const float level = log2(max(wide * finer, 1.0));
        const float4 over = nonuniform(m.image).SampleLevel(nonuniform(m.sampler), imageAt(m, a + b * corner.x + c * corner.y), level);
        share *= h->opacity * ((m.bits & 2u) != 0u ? over.a : lerp(over.r >= m.strength ? 1.0 : 0.0, over.g, saturate(level)));
        if (h->more == 0u) break;
    }
    return share > 0.998 ? kTakesAll : uint(-log2(1.0 - max(share, 0.0)) * float(kTakes) + 0.5);
}
// `corner`: how much the triangle's second and third corner count at the place, and `at`: where that is in the mesh;
// `placed`: from the mesh to the scene.
// `wide`: how far the rays that share an answer are apart there. As far as it is less than a texel each asks the image
// itself; past that, what the image says of its smaller copies, or a mesh of leaves far off would be noise.
// `way`: bareAt's.
uint takenAt(uint64_t base, uint word, uint triangle, float2 corner, float3 at, float3x4 placed, float wide, float3 way = 0.0) {
    if ((word >> 30) == 3u) {
        RayCuts* cuts = (RayCuts*)(base + 16u * uint64_t(word & 0x3fffffffu));
        for (uint c = 0u; c < cuts->count; ++c) {
            const CutterPlace p = cuts->places[c];
            if (inCutter(cuts->shape[c], p.into(at), p.least(abs(at)))) return 0u;
        }
        word = cuts->next;
        if (cuts->marks != 0u) {  // painted, it stops what the paint does and of the rest what it stops itself
            // As a view shows it: the paint goes where an image leaves the surface out, and fades as it does.
            MarkTree* boxes = nullptr;
            if (cuts->tree != 0u) boxes = (MarkTree*)((uint64_t)cuts + cuts->tree);
            const float bare = bareAt((RayMark*)((uint64_t)cuts + cuts->first), cuts->marks, boxes, triangle, corner, at, placed, wide, way);
            const uint own = imaged(word) ? takenByImages(base, word, triangle, corner, at, placed, wide) : word;
            if (bare == 1.0 || !(cuts->pane > 0.0)) return own;
            const float all = (own >= kTakesAll ? 1.0 : 1.0 - lets(own)) * (1.0 - (1.0 - cuts->pane) * bare) / cuts->pane;
            return all > 0.998 ? kTakesAll : uint(-log2(1.0 - all) * float(kTakes) + 0.5);
        }
        if (!imaged(word)) return word;
    }
    return takenByImages(base, word, triangle, corner, at, placed, wide);
}
