// What the images on a surface (package.fbs, SurfaceMap) make of it at a place of the picture: its colour and alpha, its
// roughness and metalness, the way it faces, how much of the light from all sides arrives, and what it gives off. Every
// path that shades a triangle asks here.
//
// A draw's images are entries among the draws' records (abi.h, ImageHead and SurfaceImage): the first is of what its
// corners hold, and one follows for each kind in meta.x, in the order of the kinds.
#pragma once
#include "corners.slang"
static const uint kImageKinds = 63u;  // of meta.x >> 2; meta.x >> 8 is the first entry
enum ImageKind : uint { Color = 0, MetalRough = 1, Normal = 2, Occlusion = 3, Emission = 4 };

struct ImageHead {
    uint uv[2];          // the corners' u and v, in words from the draw's vertices: two sets
    uint tangent;        // likewise four a corner
    uint across, down;   // of a surface given as a formula, the samples of its grid instead; 0 for a mesh
    uint pad[7];
};
struct SurfaceImage {
    float3 u;            // times (u, v, 1), the place on the image from its left edge to its right
    float strength;
    float3 v;            // and from its first row to its last
    uint bits;           // 1: the second set; 2: its alpha counts; then its width - 1 and its height - 1 in 14 bits each
    DescriptorHandle<Texture2D<float4>> image;
    DescriptorHandle<SamplerState> sampler;
};

bool hasImages(DrawRec d) { return (d.meta.x >> 2 & kImageKinds) != 0u; }

float2 cornerUv(ImageHead h, uint* vertices, uint i, uint set) {
    if (h.across != 0u) return float2(i % h.across, i / h.across) / float2(h.across - 1u, h.down - 1u);
    uint* at = vertices + h.uv[set] + 2u * i;
    return float2(asfloat(at[0]), asfloat(at[1]));
}
// The way in which u grows, and the side on which v does.
float4 cornerTangent(ImageHead h, uint* vertices, uint i) {
    if (h.across != 0u) {  // from the samples on both sides
        const uint x = i % h.across;
        const uint a = x > 0u ? i - 1u : i, b = x + 1u < h.across ? i + 1u : i;
        const float3 way = words3(vertices + 6u * b) - words3(vertices + 6u * a);
        return float4(way / max(length(way), 1e-30), 1.0);
    }
    uint* at = vertices + h.tangent + 4u * i;
    return float4(asfloat(at[0]), asfloat(at[1]), asfloat(at[2]), asfloat(at[3]));
}

// `d` gets what its images say at `place`, in pixels of a picture of `size`; params.z the share of the light from all
// sides that does not arrive. True where an image leans the surface: `normal` is then its normal in the scene.
bool wearImages(inout DrawRec d, DrawRec* draws, Corners t, float2 place, float2 size, out float3 normal) {
    // The corners' shares, w = n / s, and what they change by from this pixel to the next: n and s are linear in the place.
    const float3 to = float3(place / size * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0);
    const float3 n = float3(dot(t.bc, to), dot(t.ca, to), dot(t.ab, to));
    const float s = 1.0 / (n.x + n.y + n.z);
    const float3 nx = float3(t.bc.x, t.ca.x, t.ab.x) * (2.0 / size.x), ny = float3(t.bc.y, t.ca.y, t.ab.y) * (-2.0 / size.y);
    float3 w = n * s;
    const float3 wx = (nx - w * (nx.x + nx.y + nx.z)) * s, wy = (ny - w * (ny.x + ny.y + ny.z)) * s;
    w = max(w, 0.0);  // a pixel's centre may lie outside of what it sees
    w /= max(w.x + w.y + w.z, 1e-30);
    normal = 0.0;

    SurfaceImage* entry = (SurfaceImage*)draws + (d.meta.x >> 8);
    const ImageHead head = *(ImageHead*)entry;
    bool leans = false;
    uint have = 2u;
    float2 uv = 0.0, ux = 0.0, uy = 0.0;
    for (uint kinds = d.meta.x >> 2 & kImageKinds; kinds != 0u; kinds &= kinds - 1u) {
        const SurfaceImage m = *++entry;
        if ((m.bits & 1u) != have) {
            have = m.bits & 1u;
            const float2 a = cornerUv(head, t.vertices, t.at.x, have), b = cornerUv(head, t.vertices, t.at.y, have) - a,
                         c = cornerUv(head, t.vertices, t.at.z, have) - a;
            uv = a + b * w.y + c * w.z;
            ux = b * wx.y + c * wx.z, uy = b * wy.y + c * wy.z;
        }
        // Past a few images a pixel the smallest copy is read whatever the number.
        const float2 at = float2(dot(m.u.xy, uv) + m.u.z, dot(m.v.xy, uv) + m.v.z);
        const float2 dx = clamp(float2(dot(m.u.xy, ux), dot(m.v.xy, ux)), -8.0, 8.0);
        const float2 dy = clamp(float2(dot(m.u.xy, uy), dot(m.v.xy, uy)), -8.0, 8.0);
        const float4 c = nonuniform(m.image).SampleGrad(nonuniform(m.sampler), at, dx, dy);
        switch (ImageKind(firstbitlow(kinds))) {
            case ImageKind::Color:
                d.base.rgb *= c.rgb;
                if ((m.bits & 2u) != 0u) d.base.a *= c.a;
                break;
            case ImageKind::MetalRough:
                d.emission.w *= c.g;
                d.params.x *= c.b;
                break;
            case ImageKind::Normal: {
                const float3 lean = c.rgb * 2.0 - 1.0;
                const float4 a = cornerTangent(head, t.vertices, t.at.x), b = cornerTangent(head, t.vertices, t.at.y),
                             e = cornerTangent(head, t.vertices, t.at.z);
                // In the scene, so that a surface that is stretched unevenly leans as far as another.
                const float3 upright = t.normal(w), on = a.xyz * w.x + b.xyz * w.y + e.xyz * w.z;
                const float3 up = normalize((d.normal[0] * upright.x + d.normal[1] * upright.y + d.normal[2] * upright.z).xyz);
                float3 along = (d.model[0] * on.x + d.model[1] * on.y + d.model[2] * on.z).xyz;
                along -= up * dot(up, along);
                along /= max(length(along), 1e-30);
                const float side = dot(cross(d.model[0].xyz, d.model[1].xyz), d.model[2].xyz) < 0.0 ? -a.w : a.w;
                // The image's two ways, by u and v: it leans along them, however it lies.
                const float2 right = m.u.xy / max(length(m.u.xy), 1e-30), upwards = m.v.xy / -max(length(m.v.xy), 1e-30);
                const float2 by = (right * lean.x + upwards * lean.y) * m.strength;
                normal = along * by.x + cross(up, along) * (side * by.y) + up * lean.z;
                // Where a pixel covers many of the image's normals their mean is short by as much as they differ, and
                // the surface as much rougher (Toksvig). A little is left out: 8 bits do not hold a length of one.
                const float2 texels = float2((m.bits >> 2 & 16383u) + 1u, (m.bits >> 16 & 16383u) + 1u);
                const float covers = max(length(dx * texels), length(dy * texels));
                const float r = clamp(length(lean) + 0.01, 0.1, 1.0), rough = d.emission.w * d.emission.w;
                const float wider = min(2.0 * (1.0 - r) / r * m.strength * m.strength * saturate(covers - 1.0), 0.18);  // as widthInPixel's
                if (wider > 0.0) d.emission.w = sqrt(sqrt(min(rough * rough + wider, 1.0)));
                leans = true;
                break;
            }
            case ImageKind::Occlusion:
                d.params.z = m.strength * (1.0 - c.r);
                break;
            case ImageKind::Emission:
                d.emission.rgb *= c.rgb;
                break;
            default: break;
        }
    }
    return leans;
}
