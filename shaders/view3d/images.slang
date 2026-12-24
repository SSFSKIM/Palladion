// What the images on a surface (package.fbs, SurfaceMap) make of it at a place of the picture: its colour and alpha, its
// roughness and metalness, the way it faces, how much of the light from all sides arrives, and what it gives off; the
// lines on it (SurfaceLines); and the colours that its corners have, or that the numbers there stand for. Every path that shades a triangle asks here.
//
// A draw's images are entries among the draws' records (abi.h, ImageHead and SurfaceImage): the first is of what its
// corners hold, and one follows for each kind in meta.x, in the order of the kinds, one for the lines, and those of the
// cutters that take part of it away. A draw without images has the first one, too, where kFlagMore or kFlagOpened is set.
#pragma once
#include "corners.slang"
#include "surface_image.slang"
static const uint kImageKinds = 63u;  // of meta.x >> 2
static const uint kFlagMore = 2048u;  // of meta.x, and a chunk's: its entries say more than its images
static const uint kFlagOpened = 4096u;  // likewise: cutters take part of it away
static const uint kFirstImageFrom = 13u;  // of meta.x, above every flag (prepare.h)
static const uint kCutKind = 32u;   // among them, 1 << ImageKind.Cut
enum ImageKind : uint { Color = 0, MetalRough = 1, Normal = 2, Occlusion = 3, Emission = 4, Cut = 5 };

struct ImageHead {
    uint uv[2];          // the corners' u and v, in words from the draw's vertices: two sets
    uint tangent;        // likewise four a corner
    uint across, down;   // of a surface given as a formula, the samples of its grid instead; 0 for a mesh
    uint lines;          // whether SurfaceLines come after the images
    uint color;          // as uv: linear r, g, b and opacity at each corner, or 0
    uint value, stride;  // as uv: a number at each corner, this many words apart, that the surface's colour follows; or 0
    float scale, shift;  // which make its place in the colours of it
    uint cutters;        // how many cutters take part of the draw away: CutterShapes and as many CutterPlaces come last
};
struct CutterShapes {
    uint shape[4];  // package.fbs, CutterShape
    uint pad[8];
};
struct CutterPlace {
    float4 rows[3];  // from the draw's own space to the cutter's
};

struct SurfaceLines {
    float3 color;        // in linear light
    float opacity;
    float2 every, from;  // a line where every * (u, v) + from is a whole number, u and v from 0 to 1
    float width;         // px
    uint pad[3];
};

// Every module that shades is made twice (bind.py, with_images; cpp's images_step.h), and the one without VIEW_IMAGES is for
// what has none: asking each surface made frames without an image 7 to 10 % slower on an L4.
#ifdef VIEW_IMAGES  // `flags`: a look's meta.x, or a chunk's
bool hasImages(uint flags) { return (flags & (kImageKinds << 2 | kFlagMore)) != 0u; }  // or what else the entries say
bool leansBy(uint flags) { return (flags >> 2 & 1u << uint(ImageKind.Normal)) != 0u; }
bool isHoled(uint flags) { return (flags >> 2 & kCutKind) != 0u; }
bool isOpened(uint flags) { return (flags & kFlagOpened) != 0u; }
bool isCut(uint flags) { return isHoled(flags) || isOpened(flags); }  // not all its samples show
#else
bool hasImages(uint flags) { return false; }
bool leansBy(uint flags) { return false; }
bool isHoled(uint flags) { return false; }
bool isOpened(uint flags) { return false; }
bool isCut(uint flags) { return false; }
#endif

float2 cornerUv(ImageHead h, uint* vertices, uint i, uint set) {
    if (h.across != 0u) return float2(i % h.across, i / h.across) / float2(h.across - 1u, h.down - 1u);
    uint* at = vertices + h.uv[set] + 2u * i;
    return float2(asfloat(at[0]), asfloat(at[1]));
}
float4 cornerColour(uint* colours, uint i) { return float4(words3(colours + 4u * i), asfloat(colours[4u * i + 3u])); }
// The way in which u grows, and the side on which v does.
float4 cornerTangent(ImageHead h, uint* vertices, uint i) {
    if (h.across != 0u) {  // from the samples on both sides
        const uint x = i % h.across;
        const uint a = x > 0u ? i - 1u : i, b = x + 1u < h.across ? i + 1u : i;
        const float3 way = words3(vertices + 6u * b) - words3(vertices + 6u * a);
        // A range given backwards turns the image and not the normal, which is by the formula's own parameters.
        const uint y = i / h.across, c = y > 0u ? i - h.across : i, d = y + 1u < h.down ? i + h.across : i;
        const float3 other = words3(vertices + 6u * d) - words3(vertices + 6u * c);
        const float side = dot(cross(words3(vertices + 6u * i + 3u), way), other) < 0.0 ? -1.0 : 1.0;
        return float4(way / max(length(way), 1e-30), side);
    }
    uint* at = vertices + h.tangent + 4u * i;
    return float4(asfloat(at[0]), asfloat(at[1]), asfloat(at[2]), asfloat(at[3]));
}

// The corners' shares w = n / s of a place in a picture of `size`, and what they change by from this pixel to the next: n and
// s are linear in the place.
float3 sharesAt(Corners t, float2 place, float2 size, out float3 wx, out float3 wy) {
    const float3 to = float3(place / size * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0);
    const float3 n = float3(dot(t.bc, to), dot(t.ca, to), dot(t.ab, to));
    const float s = 1.0 / (n.x + n.y + n.z);
    const float3 nx = float3(t.bc.x, t.ca.x, t.ab.x) * (2.0 / size.x), ny = float3(t.bc.y, t.ca.y, t.ab.y) * (-2.0 / size.y);
    const float3 w = n * s;
    wx = (nx - w * (nx.x + nx.y + nx.z)) * s, wy = (ny - w * (ny.x + ny.y + ny.z)) * s;
    return w;
}
// Past a few images a pixel the smallest copy is read whatever the number.
float2 imageBy(SurfaceImage m, float2 by) { return clamp(float2(dot(m.u.xy, by), dot(m.v.xy, by)), -8.0, 8.0); }

static const float2 kSamplePlaces[4] = {float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875)};

// Which of a pixel's four samples see the triangle, where an image cuts holes into its surface. Seen from near, a sample
// sees it where the image's alpha is over the threshold; where a sample covers many texels, the image also says how much of
// them is no hole (pictures.h, Kind::Cut), and so large a share of the samples sees it. Of the sixteen
// samples of a block of four pixels exactly that share, and which ones another draw, triangle and block has at random, so
// that what lies behind shows through several layers by as much as it should.
uint cutCover(Look d, DrawRec* draws, Corners t, uint2 pixel, float2 size, uint draw, uint triangle) {
    SurfaceImage* entry = (SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom);
    const ImageHead head = *(ImageHead*)entry;
    const SurfaceImage m = entry[countbits(d.meta.x >> 2 & kImageKinds)];  // the last kind
    const uint set = m.bits & 1u;
    const float2 a = cornerUv(head, t.vertices, t.at.x, set), b = cornerUv(head, t.vertices, t.at.y, set) - a,
                 c = cornerUv(head, t.vertices, t.at.z, set) - a;
    float3 wx, wy;
    sharesAt(t, float2(pixel) + 0.5, size, wx, wy);
    // A sample stands for a square of half a pixel's side.
    const float2 dx = imageBy(m, b * wx.y + c * wx.z) * 0.5, dy = imageBy(m, b * wy.y + c * wy.z) * 0.5;
    const float2 texels = texelsOf(m);
    const float far = saturate(log2(max(max(length(dx * texels), length(dy * texels)), 1.0)));
    uint turn = draw * 0x9e3779b9u + triangle;
    turn = (turn ^ turn >> 15) * 0x85ebca6bu + (pixel.x >> 1);
    turn = (turn ^ turn >> 13) * 0xc2b2ae35u + (pixel.y >> 1);
    turn = (turn ^ turn >> 16) * 0x9e3779b1u >> 28;
    const uint block = ((pixel.x ^ pixel.y) & 1u) * 2u + (pixel.y & 1u);
    uint cover = 0u;
    for (uint s = 0u; s < 4u; ++s) {
        const float3 w = t.shares(float2(pixel) + kSamplePlaces[s], size);
        const float2 over = nonuniform(m.image).SampleGrad(nonuniform(m.sampler), imageAt(m, a + b * w.y + c * w.z), dx, dy).rg;
        const float some = (float((s ^ turn & 3u) * 4u + (block ^ turn >> 2)) + 0.5) / 16.0;
        if (lerp(over.r, over.g, far) >= lerp(m.strength, some, far)) cover |= 1u << s;
    }
    return cover;
}

// Whether a place lies in a cutter by more than `least` a direction, and so far in that it does even a little beside its
// place on the screen, over which it changes by `x` and `y`: the skin goes on for a 64th of a pixel under the edge of the
// cut face, whose corners are rounded otherwise than the skin's, so that no sample falls between the two.
bool withinCutter(uint shape, float3 q, float3 x, float3 y, float3 least) {
    static const float kRim = 1.0 / 64.0;
    if (shape == 0u) return q.z > least.z + kRim * length(float2(x.z, y.z));
    if (shape == 1u) return all(0.5 - abs(q) > least + kRim * sqrt(x * x + y * y));
    const float3 way = shape == 2u ? q : float3(q.xy, 0.0);
    const float off = length(way), by = 1.0 / max(off, 1e-30);
    if (!(0.5 - off > max(max(least.x, least.y), least.z) + kRim * by * length(float2(dot(way, x), dot(way, y))))) return false;
    return shape == 2u || 0.5 - abs(q.z) > least.z + kRim * length(float2(x.z, y.z));
}

// Which of a pixel's four samples see the triangle, of a draw that cutters take part of away.
uint openCover(Look d, DrawRec* draws, Corners t, uint2 pixel, float2 size) {
    SurfaceImage* entry = (SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom);
    const ImageHead head = *(ImageHead*)entry;
    entry = entry + 1u + countbits(d.meta.x >> 2 & kImageKinds) + (head.lines != 0u ? 1u : 0u);
    const CutterShapes shapes = *(CutterShapes*)entry;
    CutterPlace* places = (CutterPlace*)(entry + 1);
    float3 wx, wy;
    sharesAt(t, float2(pixel) + 0.5, size, wx, wy);
    const float3 px = t.pa * wx.x + t.pb * wx.y + t.pc * wx.z, py = t.pa * wy.x + t.pb * wy.y + t.pc * wy.z;
    uint cover = 15u;
    for (uint c = 0u; c < head.cutters && cover != 0u; ++c) {
        const float4 r0 = places[c].rows[0], r1 = places[c].rows[1], r2 = places[c].rows[2];
        const uint shape = shapes.shape[c];
        // What the sums below can be off by: a skin that lies in the cutter's own surface stays.
        const float3 far = max(max(abs(t.pa), abs(t.pb)), abs(t.pc));
        const float3 least = 2e-6 * float3(dot(abs(r0), float4(far, 1.0)), dot(abs(r1), float4(far, 1.0)), dot(abs(r2), float4(far, 1.0)));
        #define INTO(p) float3(dot(r0.xyz, p) + r0.w, dot(r1.xyz, p) + r1.w, dot(r2.xyz, p) + r2.w)
        // Every shape is convex.
        if (withinCutter(shape, INTO(t.pa), 0.0, 0.0, least) && withinCutter(shape, INTO(t.pb), 0.0, 0.0, least) && withinCutter(shape, INTO(t.pc), 0.0, 0.0, least)) return 0u;
        const float3 x = float3(dot(r0.xyz, px), dot(r1.xyz, px), dot(r2.xyz, px)), y = float3(dot(r0.xyz, py), dot(r1.xyz, py), dot(r2.xyz, py));
        for (uint s = 0u; s < 4u; ++s) {
            if ((cover >> s & 1u) == 0u) continue;
            const float3 p = t.point(t.shares(float2(pixel) + kSamplePlaces[s], size));
            if (withinCutter(shape, INTO(p), x, y, least)) cover &= ~(1u << s);
        }
        #undef INTO
    }
    return cover;
}

// How much of a square pixel lies on the lines at the whole numbers of `at`, which changes by `by` from this pixel to the
// next ones: as a stroke's edge has it, by the way across the line. Where the lines come so close that their widths would
// run together they fade, and are gone before they could beat with the pixels.
float linesCover(float at, float2 by, float width) {
    const float apart = 1.0 / max(length(by), 1e-30), off = abs(at - round(at)) * apart, reach = 0.5 * width;
    const float covered = saturate(min(off + 0.5, reach) - max(off - 0.5, -reach));
    return covered * smoothstep(2.0, 6.0, apart / max(width, 1.0));
}

// `d` gets what its images say at `p`, in pixels of a picture of `size`; params.z the share of the light from all
// sides that does not arrive. True where an image leans the surface: `normal` is then its normal in the scene.
bool wearImages(inout Look d, Placed place, DrawRec* draws, Corners t, float2 p, float2 size, out float3 normal) {
    float3 wx, wy, w = sharesAt(t, p, size, wx, wy);
    const float3 past = w;
    w = max(w, 0.0);  // a pixel's centre may lie outside of what it sees
    w /= max(w.x + w.y + w.z, 1e-30);
    normal = 0.0;

    SurfaceImage* entry = (SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom);
    const ImageHead head = *(ImageHead*)entry;
    if (head.value != 0u) {
        const float3 n = float3(asfloat(t.vertices[head.value + head.stride * t.at.x]), asfloat(t.vertices[head.value + head.stride * t.at.y]),
                                asfloat(t.vertices[head.value + head.stride * t.at.z]));
        const float at = saturate(dot(n, w) * head.scale + head.shift) * 255.0;
        const uint i = min(uint(at), 254u);  // tier1_geometry.slang's colours: 256, four to a record
        d.base.rgb = lerp(draws[d.meta.w + (i >> 2)].mvp[i & 3u].rgb, draws[d.meta.w + (i + 1u >> 2)].mvp[i + 1u & 3u].rgb, at - float(i));
    }
    if (head.color != 0u) {
        const float4 c = cornerColour(t.vertices + head.color, t.at.x) * w.x + cornerColour(t.vertices + head.color, t.at.y) * w.y +
                         cornerColour(t.vertices + head.color, t.at.z) * w.z;
        d.base.rgb *= c.rgb;
        if ((d.meta.x & 1u) != 0u) d.base.a *= c.a;
    }
    bool leans = false;
    uint have = 2u;
    float2 uv = 0.0, ux = 0.0, uy = 0.0;
    for (uint kinds = d.meta.x >> 2 & kImageKinds & ~kCutKind; kinds != 0u; kinds &= kinds - 1u) {
        const SurfaceImage m = *++entry;
        if ((m.bits & 1u) != have) {
            have = m.bits & 1u;
            const float2 a = cornerUv(head, t.vertices, t.at.x, have), b = cornerUv(head, t.vertices, t.at.y, have) - a,
                         c = cornerUv(head, t.vertices, t.at.z, have) - a;
            uv = a + b * w.y + c * w.z;
            ux = b * wx.y + c * wx.z, uy = b * wy.y + c * wy.z;
        }
        const float2 dx = imageBy(m, ux), dy = imageBy(m, uy);
        const float4 c = nonuniform(m.image).SampleGrad(nonuniform(m.sampler), imageAt(m, uv), dx, dy);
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
                const float3 up = normalize(place.normal(upright));
                float3 along = place.way(on);
                along -= up * dot(up, along);
                along /= max(length(along), 1e-30);
                const float side = a.w * place.side;
                // The image's two ways, by u and v: it leans along them, however it lies.
                const float2 right = m.u.xy / max(length(m.u.xy), 1e-30), upwards = m.v.xy / -max(length(m.v.xy), 1e-30);
                const float2 by = (right * lean.x + upwards * lean.y) * m.strength;
                normal = along * by.x + cross(up, along) * (side * by.y) + up * lean.z;
                // Where a pixel covers many of the image's normals their mean is short by as much as they differ, and
                // the surface as much rougher (Toksvig). A little is left out: 8 bits do not hold a length of one.
                const float2 texels = texelsOf(m);
                const float covers = max(length(dx * texels), length(dy * texels));
                const float r = clamp(length(lean) + 0.01, 0.1, 1.0), held = saturate(d.emission.w), rough = held * held;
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
    if (head.lines != 0u) {  // a formula's, whose u and v are one set
        const SurfaceLines l = *(SurfaceLines*)((SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom) + 1 + countbits(d.meta.x >> 2 & kImageKinds));
        const float2 a = cornerUv(head, t.vertices, t.at.x, 0u), b = cornerUv(head, t.vertices, t.at.y, 0u) - a,
                     c = cornerUv(head, t.vertices, t.at.z, 0u) - a;
        // Lines run on past the triangle's edge, or they would break where two meet. Where a triangle is seen so much from
        // the side that this leads far, they are too close to be seen.
        const float2 at = (a + b * past.y + c * past.z) * l.every + l.from;
        const float2 dx = (b * wx.y + c * wx.z) * l.every, dy = (b * wy.y + c * wy.z) * l.every;
        const float along = linesCover(at.x, float2(dx.x, dy.x), l.width), across = linesCover(at.y, float2(dx.y, dy.y), l.width);
        d.base.rgb = lerp(d.base.rgb, l.color, (along + across - along * across) * l.opacity);
    }
    return leans;
}
