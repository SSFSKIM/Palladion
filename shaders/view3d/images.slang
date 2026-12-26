// What the images on a surface (package.fbs, SurfaceMap) make of it at a place of the picture: its colour and alpha, its
// roughness and metalness, the way it faces, how much of the light from all sides arrives, and what it gives off; the
// lines on it (SurfaceLines); and the colours that its corners have, or that the numbers there stand for. Every path that shades a triangle asks here.
// The colours of a lit surface go in as stated and come out as light.
//
// A draw's images are entries among the draws' records (abi.h, ImageHead and SurfaceImage): the first is of what its
// corners hold, and one follows for each kind in meta.x and then in its own bits (kHeadLater), in the order of the kinds, and one for the lines. A draw without images has the first one, too, where kFlagMore is set.
#pragma once
#include "palladion/light_colour.slang"
#include "corners.slang"
#include "surface_image.slang"
static const uint kImageKinds = 63u;  // of meta.x >> 2
static const uint kFlagMore = 2048u;  // of meta.x, and a chunk's: its entries say more than its images
static const uint kFirstImageFrom = 12u;  // of meta.x, above every flag (prepare.h)
static const uint kCutKind = 32u;   // among them, 1 << ImageKind.Cut
enum ImageKind : uint { Color = 0, MetalRough = 1, Normal = 2, Occlusion = 3, Emission = 4, Cut = 5, Specular = 6, Translucency = 11, TranslucentColor = 12 };

struct ImageHead {
    uint uv[2];          // the corners' u and v, in words from `skin`: two sets
    uint tangent;        // likewise four a corner
    uint color;          // and linear r, g, b and opacity at each corner, or 0
    uint across, down;   // of a surface given as a formula, the samples of its grid instead; 0 for a mesh
    uint* skin;          // what lies on a mesh, whose points may be the frame's own
    uint value;          // in words from the draw's vertices: a number at each corner that the surface's colour follows; or 0
    uint bits;           // kHead..., from kHeadStride on how many words those are apart, and from kHeadLater on
    float scale, shift;  // which make its place in the colours of it. Of a look that a shader gives: the bits of whole numbers,
                         // where the corners are at rest, in words from the draw's vertices, and how many words apart; 0: there
};
static const uint kHeadLines = 1u;  // SurfaceLines come after the images
static const uint kHeadSky = 2u;    // the image is a sky's, which is read by the direction from the middle of what shows it
static const uint kHeadSheet = 4u;  // a SurfaceSheet comes last
static const uint kHeadStride = 8u;
static const uint kHeadLater = 16u;  // a bit for each kind of its images after Cut, for which a look's flags have no room

struct SurfaceLines {
    float3 color;        // in linear light
    float opacity;
    float2 every, from;  // a line where every * (u, v) + from is a whole number, u and v from 0 to 1
    float width;         // px
    uint pad[3];
};

struct SurfaceSheet {
    float3 color;        // what is left of the light that goes through it, as stated;
    float share;         // and how much does
    uint own;            // 1: of the colour that the surface has there; 0: that is all of it
    uint pad[7];
};
// Of a surface that light goes through (kSheet), as wearImages leaves it: the colour of that light, and its share.
static float4 sSheet = 0.0;

// Whether a package's shader gives its material, whose record engine.materials holds (prepare.h, kWearsShader): of a look
// without images, whose first entry's place the bit takes.
bool wearsShader(Look d) { return (d.meta.x & (kImageKinds << 2 | kFlagMore)) == 0u && (d.meta.x >> kFirstImageFrom & 1u) != 0u; }
// Every module that shades is made twice (bind.py, with_images; cpp's images_step.h), and the one without VIEW_IMAGES is for
// what has none: asking each surface made frames without an image 7 to 10 % slower on an L4.
#ifdef VIEW_IMAGES  // `flags`: a look's meta.x, or a chunk's
PER_PIXEL bool hasImages(uint flags) { return (flags & (kImageKinds << 2 | kFlagMore)) != 0u; }  // or what else the entries say
PER_PIXEL bool leansBy(uint flags) { return (flags >> 2 & 1u << uint(ImageKind.Normal)) != 0u; }
PER_PIXEL bool isCut(uint flags) { return (flags >> 2 & kCutKind) != 0u; }
PER_PIXEL bool isSheet(Look d) { return (d.meta.y & kSheet) != 0u; }
#else
PER_PIXEL bool hasImages(uint flags) { return false; }
PER_PIXEL bool leansBy(uint flags) { return false; }
PER_PIXEL bool isCut(uint flags) { return false; }
PER_PIXEL bool isSheet(Look d) { return false; }
#endif

PER_PIXEL float2 cornerUv(ImageHead h, uint i, uint set) {
    if (h.across != 0u) return float2(i % h.across, i / h.across) / float2(h.across - 1u, h.down - 1u);
    uint* at = h.skin + h.uv[set] + 2u * i;
    return float2(asfloat(at[0]), asfloat(at[1]));
}
PER_PIXEL float4 cornerColour(uint* colours, uint i) { return float4(words3(colours + 4u * i), asfloat(colours[4u * i + 3u])); }
// The way in which u grows, and the side on which v does.
PER_PIXEL float4 cornerTangent(ImageHead h, uint* vertices, uint i) {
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
    uint* at = h.skin + h.tangent + 4u * i;
    return float4(asfloat(at[0]), asfloat(at[1]), asfloat(at[2]), asfloat(at[3]));
}

// The same of a mesh that has none, whose points are the frame's own: its triangle's, by the rule that a mesh's are made by
// (python/palladion/core/meshes.py, with_tangents). It is laid across the smooth normal where it is used.
PER_PIXEL float4 triangleTangent(ImageHead h, Corners t, uint set) {
    const float2 a = cornerUv(h, t.at.x, set), b = cornerUv(h, t.at.y, set) - a, c = cornerUv(h, t.at.z, set) - a;
    const float side = b.x * c.y - c.x * b.y < 0.0 ? -1.0 : 1.0;
    const float3 way = ((t.pb - t.pa) * c.y - (t.pc - t.pa) * b.y) * side;
    return float4(way / max(length(way), 1e-30), side);
}
PER_PIXEL bool hasTangents(ImageHead h) { return h.across != 0u || h.tangent != 0u; }

// The corners' shares w = n / s of a place in a picture of `size`, and what they change by from this pixel to the next: n and
// s are linear in the place.
PER_PIXEL float3 sharesAt(Corners t, float2 place, float2 size, out float3 wx, out float3 wy) {
    const float3 to = float3(place / size * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0);
    const float3 n = float3(dot(t.bc, to), dot(t.ca, to), dot(t.ab, to));
    const float s = 1.0 / (n.x + n.y + n.z);
    const float3 nx = float3(t.bc.x, t.ca.x, t.ab.x) * (2.0 / size.x), ny = float3(t.bc.y, t.ca.y, t.ab.y) * (-2.0 / size.y);
    const float3 w = n * s;
    wx = (nx - w * (nx.x + nx.y + nx.z)) * s, wy = (ny - w * (ny.x + ny.y + ny.z)) * s;
    return w;
}
// The shares at the place of the triangle that is nearest in the picture to a place `w` just outside of it, where the middle of a
// pixel may lie that sees it. Setting to nothing the shares below nothing would slide it along a long thin triangle, by as much of
// the triangle's length as it lies outside by of its width.
PER_PIXEL float3 nearestIn(float3 w, float3 wx, float3 wy) {
    [ForceUnroll] for (uint i = 0u; i < 3u; ++i) {
        const float2 up = float2(wx[i], wy[i]);  // the way in which this share grows
        w += (up.x * wx + up.y * wy) * (max(-w[i], 0.0) / max(dot(up, up), 1e-30));
    }
    w = max(w, 0.0);  // past a corner
    return w / max(w.x + w.y + w.z, 1e-30);
}
// Past a few images a pixel the smallest copy is read whatever the number.
PER_PIXEL float2 imageBy(SurfaceImage m, float2 by) { return clamp(float2(dot(m.u.xy, by), dot(m.v.xy, by)), -8.0, 8.0); }

// Which of a pixel's four samples see the triangle, where an image cuts holes into its surface. Seen from near, a sample
// sees it where the image's alpha is over the threshold; where a sample covers many texels, the image also says how much of
// them is no hole (pictures.h, Kind::Cut), and so large a share of the samples sees it. Of the sixteen
// samples of a block of four pixels exactly that share, and which ones another draw, triangle and block has at random, so
// that what lies behind shows through several layers by as much as it should.
PER_PIXEL uint cutCover(Look d, DrawRec* draws, Corners t, uint2 pixel, float2 size, uint draw, uint triangle) {
    static const float2 kSamples[4] = {float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875)};
    SurfaceImage* entry = (SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom);
    const ImageHead head = *(ImageHead*)entry;
    const SurfaceImage m = entry[countbits(d.meta.x >> 2 & kImageKinds)];  // the last kind
    const uint set = m.bits & 1u;
    const float2 a = cornerUv(head, t.at.x, set), b = cornerUv(head, t.at.y, set) - a,
                 c = cornerUv(head, t.at.z, set) - a;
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
        const float3 w = t.shares(float2(pixel) + kSamples[s], size);
        const float2 over = nonuniform(m.image).SampleGrad(nonuniform(m.sampler), imageAt(m, a + b * w.y + c * w.z), dx, dy).rg;
        const float some = (float((s ^ turn & 3u) * 4u + (block ^ turn >> 2)) + 0.5) / 16.0;
        if (lerp(over.r, over.g, far) >= lerp(m.strength, some, far)) cover |= 1u << s;
    }
    return cover;
}

// How much of a square pixel lies on the lines at the whole numbers of `at`, which changes by `by` from this pixel to the
// next ones: as a stroke's edge has it, by the way across the line. Where the lines come so close that their widths would
// run together they fade, and are gone before they could beat with the pixels.
PER_PIXEL float linesCover(float at, float2 by, float width) {
    const float apart = 1.0 / max(length(by), 1e-30), off = abs(at - round(at)) * apart, reach = 0.5 * width;
    const float covered = saturate(min(off + 0.5, reach) - max(off - 0.5, -reach));
    return covered * smoothstep(2.0, 6.0, apart / max(width, 1.0));
}

// A sky's picture (package.fbs, Light.picture) seen from the middle of it along `way`, which changes by wx and wy from this
// pixel to the next: the middle column lies along +Y, a quarter of the picture further right +X, and the top row +Z. The way
// has no seam and no poles, so what the place on the picture changes by is worked out from it.
PER_PIXEL float3 skyAlong(SurfaceImage m, float3 way, float3 wx, float3 wy) {
    static const float kTurn = 0.15915494309;  // 1 / 2 pi
    const float flat2 = max(dot(way.xy, way.xy), 1e-20 * way.z * way.z + 1e-30), flat = sqrt(flat2), all2 = flat2 + way.z * way.z;
    const float2 uv = float2(0.5 + atan2(way.x, way.y) * kTurn, atan2(flat, way.z) * (2.0 * kTurn));
    const float2 about = float2(way.y, -way.x) * (kTurn / flat2), away = way.xy / flat;
    const float2 dx = float2(dot(about, wx.xy), (dot(away, wx.xy) * way.z - flat * wx.z) * (2.0 * kTurn) / all2),
                 dy = float2(dot(about, wy.xy), (dot(away, wy.xy) * way.z - flat * wy.z) * (2.0 * kTurn) / all2);
    return nonuniform(m.image).SampleGrad(nonuniform(m.sampler), uv, clamp(dx, -0.5, 0.5), clamp(dy, -0.5, 0.5)).rgb;
}

// `d` gets what its images say at `p`, in pixels of a picture of `size`; params.z the share of the light from all
// sides that does not arrive. True where an image leans the surface: `normal` is then its normal in the scene.
PER_PIXEL bool wearImagesAt(inout Look d, Placed place, DrawRec* draws, Corners t, float3 past, float3 wx, float3 wy, out float3 normal);
PER_PIXEL bool wearImages(inout Look d, Placed place, DrawRec* draws, Corners t, float2 p, float2 size, out float3 normal) {
    float3 wx, wy, w = sharesAt(t, p, size, wx, wy);
    return wearImagesAt(d, place, draws, t, w, wx, wy, normal);
}
// The same where the corners' shares are `past`, averaged over what `wx` and `wy` change them by.
PER_PIXEL bool wearImagesAt(inout Look d, Placed place, DrawRec* draws, Corners t, float3 past, float3 wx, float3 wy, out float3 normal) {
    const float3 w = nearestIn(past, wx, wy);  // a pixel's centre may lie outside of what it sees
    normal = 0.0;

    SurfaceImage* entry = (SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom);
    const ImageHead head = *(ImageHead*)entry;
    if ((head.bits & kHeadSky) != 0u) {  // past its edge a face of the box goes on to where the next one's points lie the same way
        const SurfaceImage m = entry[1];
        d.base.rgb = toLight(d.emission.rgb * skyAlong(m, t.point(past), t.point(wx), t.point(wy)));  // radiance, as it was stated
        return false;
    }
    if (head.value != 0u) {
        const uint apart = head.bits >> kHeadStride & 255u;
        const float3 n = float3(asfloat(t.vertices[head.value + apart * t.at.x]), asfloat(t.vertices[head.value + apart * t.at.y]),
                                asfloat(t.vertices[head.value + apart * t.at.z]));
        const float at = saturate(dot(n, w) * head.scale + head.shift) * 255.0;
        const uint i = min(uint(at), 254u);  // tier1_geometry.slang's colours: 256, four to a record
        d.base.rgb = lerp(draws[d.meta.w + (i >> 2)].mvp[i & 3u].rgb, draws[d.meta.w + (i + 1u >> 2)].mvp[i + 1u & 3u].rgb, at - float(i));
    }
    if (head.color != 0u) {
        const float4 c = cornerColour(head.skin + head.color, t.at.x) * w.x + cornerColour(head.skin + head.color, t.at.y) * w.y +
                         cornerColour(head.skin + head.color, t.at.z) * w.z;
        d.base.rgb *= c.rgb;
        if ((d.meta.x & 1u) != 0u) d.base.a *= c.a;
    }
    float4 sheet = 1.0;  // what the images make of it
    bool leans = false;
    uint have = 2u;
    float2 uv = 0.0, ux = 0.0, uy = 0.0;
    // The cut's entry is the last of the flags' kinds, and nothing here reads it.
    const uint told = d.meta.x >> 2 & kImageKinds;
    const uint later = head.bits >> kHeadLater << 6;
    for (uint kinds = later == 0u ? told & ~kCutKind : told | later; kinds != 0u; kinds &= kinds - 1u) {
        const SurfaceImage m = *++entry;
        if ((kinds & ~(kinds - 1u)) == kCutKind) continue;
        if ((m.bits & 1u) != have) {
            have = m.bits & 1u;
            const float2 a = cornerUv(head, t.at.x, have), b = cornerUv(head, t.at.y, have) - a,
                         c = cornerUv(head, t.at.z, have) - a;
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
                float4 a;
                float3 on;
                if (hasTangents(head)) {
                    a = cornerTangent(head, t.vertices, t.at.x);
                    on = a.xyz * w.x + cornerTangent(head, t.vertices, t.at.y).xyz * w.y + cornerTangent(head, t.vertices, t.at.z).xyz * w.z;
                } else a = triangleTangent(head, t, have), on = a.xyz;
                // In the scene, so that a surface that is stretched unevenly leans as far as another.
                const float3 upright = t.normal(w);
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
                if (emissionTurnsAtPixel(d.meta.x)) d.emission.rgb = toLight(d.emission.rgb);
                break;
            case ImageKind::Specular:
                d.params.w = specularOf(d) * c.a - 1.0;
                break;
            case ImageKind::Translucency:
                sheet.a = c.a;
                break;
            case ImageKind::TranslucentColor:
                sheet.rgb = c.rgb;
                break;
            default: break;
        }
    }
    if ((head.bits & kHeadLines) != 0u) {  // a formula's, whose u and v are one set
        const SurfaceLines l = *(SurfaceLines*)((SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom) + 1 + countbits(told) + countbits(later));
        const float2 a = cornerUv(head, t.at.x, 0u), b = cornerUv(head, t.at.y, 0u) - a,
                     c = cornerUv(head, t.at.z, 0u) - a;
        // Lines run on past the triangle's edge, or they would break where two meet. Where a triangle is seen so much from
        // the side that this leads far, they are too close to be seen.
        const float2 at = (a + b * past.y + c * past.z) * l.every + l.from;
        const float2 dx = (b * wx.y + c * wx.z) * l.every, dy = (b * wy.y + c * wy.z) * l.every;
        const float along = linesCover(at.x, float2(dx.x, dy.x), l.width), across = linesCover(at.y, float2(dx.y, dy.y), l.width);
        d.base.rgb = lerp(d.base.rgb, l.color, (along + across - along * across) * l.opacity);
    }
    if ((head.bits & kHeadSheet) != 0u) {
        const SurfaceSheet s = *(SurfaceSheet*)((SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom) + 1 + countbits(told) + countbits(later) + (head.bits & kHeadLines));
        sheet *= float4(s.color, s.share);
        sSheet = float4(toLight(s.own != 0u ? sheet.rgb * d.base.rgb : sheet.rgb), sheet.a);
    }
    if (lookTurnsAtPixel(d.meta.x)) d.base.rgb = toLight(d.base.rgb);  // whole now
    return leans;
}
